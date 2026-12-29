#include "loader/live/pipe.h"

#include <sddl.h>

#include <memory>
#include <type_traits>
#include <vector>

namespace ds2vr {
namespace {

constexpr std::size_t kLongestRequest = 1 << 20;

// Full access for the user this process runs as, and for nobody else.
PSECURITY_DESCRIPTOR OnlyThisUser() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return nullptr;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<char> user(size);
    LPWSTR sid = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetTokenInformation(token, TokenUser, user.data(), size, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid, &sid)) {
        const std::wstring rule = L"D:P(A;;GA;;;" + std::wstring(sid) + L")";
        ConvertStringSecurityDescriptorToSecurityDescriptorW(rule.c_str(), SDDL_REVISION_1, &descriptor, nullptr);
        LocalFree(sid);
    }
    CloseHandle(token);
    return descriptor;
}

struct Connection {
    HANDLE pipe;
    std::function<std::string(const std::string&)> respond;  // a command can outlive the listener
};

void CALLBACK Talk(PTP_CALLBACK_INSTANCE, void* context) {
    const std::unique_ptr<Connection> connection(static_cast<Connection*>(context));
    std::string request;
    char piece[4096];
    DWORD count = 0;
    while (request.find('\n') == std::string::npos && request.size() < kLongestRequest &&
           ReadFile(connection->pipe, piece, sizeof piece, &count, nullptr) && count > 0) {
        request.append(piece, count);
    }
    if (const std::size_t end = request.find('\n'); end != std::string::npos) {
        const std::string answer = connection->respond(request.substr(0, end)) + "\n";
        WriteFile(connection->pipe, answer.data(), static_cast<DWORD>(answer.size()), &count, nullptr);
        FlushFileBuffers(connection->pipe);
    }
    DisconnectNamedPipe(connection->pipe);
    CloseHandle(connection->pipe);
}

}  // namespace

void ServePipe(const std::function<std::string(const std::string&)>& respond, Log& log) {
    const std::wstring name = L"\\\\.\\pipe\\ds2vr-" + std::to_wstring(GetCurrentProcessId());
    SECURITY_ATTRIBUTES access{sizeof access, OnlyThisUser(), FALSE};
    if (!access.lpSecurityDescriptor) {
        log.Line("no commands: this user cannot be told from the others");
        return;
    }
    // A live session polls for many minutes. Reuse command workers without occupying
    // the game's pool: a connection can block while a caller reads the reply.
    const std::unique_ptr<std::remove_pointer_t<HLOCAL>, decltype(&LocalFree)>
        descriptor(static_cast<HLOCAL>(access.lpSecurityDescriptor), LocalFree);
    const std::unique_ptr<std::remove_pointer_t<PTP_POOL>, decltype(&CloseThreadpool)>
        workers(CreateThreadpool(nullptr), CloseThreadpool);
    if (!workers) {
        log.Line("no commands: cannot create the worker pool");
        return;
    }
    TP_CALLBACK_ENVIRON callbacks{};
    InitializeThreadpoolEnvironment(&callbacks);
    SetThreadpoolCallbackPool(&callbacks, workers.get());
    // The first instance has to be ours: another program may have taken the name to listen in.
    for (DWORD first = FILE_FLAG_FIRST_PIPE_INSTANCE;; first = 0) {
        const HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | first,
                                             PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                             PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &access);
        if (pipe == INVALID_HANDLE_VALUE) {
            log.Line("no more commands: Windows error " + std::to_string(GetLastError()));
            DestroyThreadpoolEnvironment(&callbacks);
            return;
        }
        if (first) log.Line("commands at " + Utf8(name));
        if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
            CloseHandle(pipe);
            continue;
        }
        auto* connection = new Connection{pipe, respond};
        if (!TrySubmitThreadpoolCallback(Talk, connection, &callbacks)) {
            delete connection;
            CloseHandle(pipe);
        }
    }
}

}  // namespace ds2vr
