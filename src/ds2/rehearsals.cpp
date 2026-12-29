#include "ds2/rehearsals.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

#include "core/json_read.h"

namespace ds2 {
namespace {

bool PlanId(std::string_view text) {
    const auto letter = [](char c) { return c >= 'a' && c <= 'z'; };
    return !text.empty() && text != "default" && text.size() <= 64 && letter(text.front()) &&
        std::ranges::all_of(text, [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; });
}

std::optional<std::string> ReadLocal(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error ||
        std::filesystem::file_size(path, error) > core::kJsonMaxBytes || error) return {};
    // The index cannot redirect a mark to a profile or to a reparse target outside the catalog.
    if (std::filesystem::canonical(path, error) != path || error) return {};
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {};
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

}  // namespace

std::optional<RehearsalCatalog> ReadRehearsalCatalog(const std::filesystem::path& path, std::string& why) {
    const auto fail = [&why](std::string text) -> std::optional<RehearsalCatalog> { why = std::move(text); return {}; };
    const auto root = path.parent_path();
    const auto name = path.stem().wstring();
    if (!path.is_absolute() || root.filename() != L"launcher-rehearsals" || path.extension() != L".json" ||
        (name != L"catalog" && !name.starts_with(L"catalog-"))) return fail("invalid rehearsal catalog path");
    const auto text = ReadLocal(path);
    const auto json = text ? core::ReadJson(*text, why) : std::nullopt;
    if (!json) return fail("cannot read the rehearsal catalog");
    const auto* plans = json->Find("plans");
    const auto* initial = json->Find("selected");
    if (!plans || !plans->IsArray() || plans->items.empty() || plans->items.size() > 40 ||
        (initial && !initial->IsString() && !initial->IsNull())) return fail("invalid rehearsal catalog");
    RehearsalCatalog catalog;
    for (const auto& entry : plans->items) {
        const auto* id = entry.Find("id");
        const auto* version = entry.Find("revision");
        if (!id || !id->IsString() || !PlanId(id->text) || !version || !version->IsNumber() ||
            version->number < 1 || version->number >= 2147483648.0 || std::trunc(version->number) != version->number)
            return fail("invalid rehearsal entry");
        if (std::ranges::any_of(catalog.plans, [&](const RehearsalPlan& plan) { return plan.id == id->text; }))
            return fail("duplicate rehearsal entry");
        const auto revision = static_cast<unsigned>(version->number);
        const auto file = root / id->text / std::to_string(revision) / "checklist.json";
        const auto copy = ReadLocal(file);
        auto sheet = copy ? core::ReadChecklist(*copy, why) : std::nullopt;
        if (!sheet) return fail("cannot read a rehearsal checklist");
        if (initial && initial->IsString() && initial->text == id->text) catalog.selected = catalog.plans.size();
        catalog.plans.push_back({id->text, revision, file, std::move(*sheet)});
    }
    if (initial && initial->IsString() && !catalog.selected) return fail("the initial rehearsal is absent");
    return catalog;
}

std::optional<RehearsalCatalog> StartingRehearsals(std::string& why) {
    std::wstring name(32768, L'\0');
    const auto size = GetEnvironmentVariableW(L"DS2VR_REHEARSALS", name.data(), static_cast<DWORD>(name.size()));
    if (size && size < name.size()) {
        name.resize(size);
        return ReadRehearsalCatalog(name, why);
    }
    return {};
}

}  // namespace ds2
