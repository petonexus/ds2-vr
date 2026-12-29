#include "loader/faults.h"

#include <windows.h>
#include <dbghelp.h>

#include <fstream>
#include <memory>
#include <sstream>

#include "loader/fault_files.h"
#include "loader/host.h"
#include "core/json.h"

namespace ds2vr {
namespace {

namespace fs = std::filesystem;
fs::path g_folder;
FaultMode g_mode = FaultMode::Minidump;
std::mutex g_symbols;  // DbgHelp has process-wide state.

void Stack(std::ostream& text, CONTEXT context) {
    HANDLE process = GetCurrentProcess();
    const auto previous = SymGetOptions();
    SymSetOptions(previous | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
    // A private symbol session, with no symbol server. Load the exact PDB that was copied with each DLL.
    // With explicit module loads DbgHelp needs only a unique key, not a process handle.
    HANDLE session = &g_symbols;
    const bool symbols = SymInitializeW(session, g_folder.c_str(), FALSE);
    // Unwind from the saved machine context, before SEH has removed the mod's frames.
    for (int depth = 0; depth < 32; ++depth) {
        const DWORD64 pc = context.Rip;
        if (!pc) break;
        text << "0x" << std::hex << pc << std::dec;
        MEMORY_BASIC_INFORMATION memory{};
        if (VirtualQuery(reinterpret_cast<void*>(pc), &memory, sizeof memory) && memory.Type == MEM_IMAGE) {
            const auto module = static_cast<HMODULE>(memory.AllocationBase);
            wchar_t path[2048]{};
            GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
            const auto base = reinterpret_cast<DWORD64>(module);
            text << " " << Utf8(fs::path(path).filename().wstring()) << "+0x" << std::hex << pc - base << std::dec;
            const auto pdb = fs::path(path).replace_extension(L".pdb");
            if (symbols && !SymGetModuleBase64(session, pc) && GetFileAttributesW(pdb.c_str()) != INVALID_FILE_ATTRIBUTES)
                SymLoadModuleExW(session, nullptr, pdb.c_str(), nullptr, base, static_cast<DWORD>(RangeOf(module).size), nullptr, 0);
        }
        alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
        symbol->SizeOfStruct = sizeof *symbol;
        symbol->MaxNameLen = MAX_SYM_NAME;
        if (symbols && SymFromAddr(session, pc, nullptr, symbol)) text << " " << symbol->Name;
        IMAGEHLP_LINE64 line{sizeof line};
        DWORD offset = 0;
        if (symbols && SymGetLineFromAddr64(session, pc, &offset, &line)) text << " " << line.FileName << ":" << line.LineNumber;
        text << '\n';
        DWORD64 base = 0, establisher = 0;
        void* handler = nullptr;
        const auto sp = context.Rsp;
        if (auto entry = RtlLookupFunctionEntry(pc, &base, nullptr)) {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, pc, entry, &context, &handler, &establisher, nullptr);
        } else {
            if (!ReadProcessMemory(process, reinterpret_cast<void*>(sp), &context.Rip, sizeof context.Rip, nullptr)) break;
            context.Rsp += sizeof context.Rip;
        }
        if (context.Rsp <= sp) break;
    }
    if (symbols) SymCleanup(session);
    SymSetOptions(previous);
}

// The dump is written from the exception filter in this process. Suspending a thread in
// DLL_THREAD_ATTACH (for example a new pipe worker) can deadlock DbgHelp on the loader lock.
// IncludeThreadCallback runs before suspension. Keep the exception thread and all modules.
BOOL CALLBACK FaultThreadOnly(void* context, const PMINIDUMP_CALLBACK_INPUT input, PMINIDUMP_CALLBACK_OUTPUT) {
    if (input->CallbackType == IncludeThreadCallback)
        return input->IncludeThread.ThreadId == static_cast<const MINIDUMP_EXCEPTION_INFORMATION*>(context)->ThreadId;
    return TRUE;
}

void PlayerOffset(std::ostream& report, DWORD64 pc) {
    MEMORY_BASIC_INFORMATION memory{};
    if (!pc || !VirtualQuery(reinterpret_cast<void*>(pc), &memory, sizeof memory) || memory.Type != MEM_IMAGE) return;
    const auto module = static_cast<HMODULE>(memory.AllocationBase);
    wchar_t path[2048]{};
    const auto size = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    if (!size || size >= std::size(path)) return;
    const auto name = fs::path(path).filename().native();
    for (const auto* known : {L"version.dll", L"DS2.exe"}) {
        if (CompareStringOrdinal(name.c_str(), -1, known, -1, TRUE) != CSTR_EQUAL) continue;
        report << Utf8(known) << "+0x" << std::hex << pc - reinterpret_cast<DWORD64>(module) << '\n';
        return;
    }
}

void Record(EXCEPTION_POINTERS* info) noexcept try {
    std::unique_lock lock(g_symbols, std::try_to_lock);
    if (!lock) return;
    const fault_files::Folder folder(g_folder, true);
    if (!folder) return;
    FILETIME stamp{};
    GetSystemTimePreciseAsFileTime(&stamp);
    const auto ticks = (static_cast<ULONG64>(stamp.dwHighDateTime) << 32) | stamp.dwLowDateTime;
    const auto process = GetCurrentProcessId();
    const auto stem = "fault-" + std::to_string(ticks) + "-" + std::to_string(process);
    const auto file = g_folder / (stem + ".txt");
    const bool control = g_mode == FaultMode::Control;
    auto data = file;
    data.replace_extension(control ? fault_files::kControlExtension : L".dmp");
    if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) return;
    const HANDLE attachment = CreateFileW(data.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (attachment == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS) return;
    // Keep the new handle until the matching text is durable. Discard it if the text fails.
    bool keep = false;
    auto finish = [&keep](HANDLE owned) noexcept {
        if (!keep) fault_files::Discard(owned);
        CloseHandle(owned);
    };
    std::unique_ptr<void, decltype(finish)> pending(attachment == INVALID_HANDLE_VALUE ? nullptr : attachment, finish);
    const fault_files::Cause cause{GetCurrentThreadId(), info->ExceptionRecord->ExceptionCode};
    bool wrote_attachment = false;
    if (pending) {
        if (control) wrote_attachment = fault_files::WriteControl(attachment, {ticks, process}, cause, *info->ContextRecord);
        else {
            MINIDUMP_EXCEPTION_INFORMATION exception{cause.thread, info, FALSE};
            MINIDUMP_CALLBACK_INFORMATION callbacks{FaultThreadOnly, &exception};
            wrote_attachment = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), attachment, MiniDumpNormal,
                                                 &exception, nullptr, &callbacks) != FALSE;
        }
    }
    std::ostringstream report;
    report << "thread " << cause.thread << " exception 0x" << std::hex << cause.code << '\n';
    if (control) PlayerOffset(report, info->ContextRecord->Rip);
    else Stack(report, *info->ContextRecord);
    const auto text = report.str();
    if (!report || text.size() > MAXDWORD) return;
    const auto out = CreateFileW(file.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return;
    DWORD written{};
    const bool saved = WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                       written == text.size() && FlushFileBuffers(out);
    if (!saved) fault_files::Discard(out);
    CloseHandle(out);
    keep = saved && wrote_attachment;
    pending.reset();
    if (saved) fault_files::Prune(g_folder);
} catch (...) {
    // Even a full disk must leave the game running.
}

}  // namespace

std::string RecentFaults() {
    const std::lock_guard lock(g_symbols);
    std::string list = "[";
    for (auto file : fault_files::Reports(g_folder)) {
        if (list.size() > 1) list += ", ";
        std::ifstream stream(file);
        std::ostringstream stack;
        stack << stream.rdbuf();
        file.replace_extension(".dmp");
        list += core::Json().Add("stack", stack.str()).Add("dump", GetFileAttributesW(file.c_str()) ==
                                 INVALID_FILE_ATTRIBUTES ? "" : Utf8(file.wstring())).Text();
    }
    return core::Json().Add("ok", true).Raw("reports", list + "]").Text();
}

void SaveFaults(const fs::path& folder, FaultMode mode) {
    const std::lock_guard lock(g_symbols);
    g_folder = folder / "faults";
    g_mode = mode;
    ReportTo(Record);
}

}  // namespace ds2vr
