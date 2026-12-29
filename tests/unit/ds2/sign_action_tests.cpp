// A sign from the wheel (#184) against a made-up manager of the game: it fills the list only when it is asked, and puts down the first
// sign whose command is requested. The file under test is taken in whole.
#include "ds2/sign_action.cpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "sign action: %s\n", why);
    std::exit(1);
}

struct Block {
    std::vector<std::byte> bytes;
    explicit Block(std::size_t size) : bytes(size) {}
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    template <class T>
    void Set(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    template <class T>
    T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        return value;
    }
};

constexpr std::size_t kRows = 0xFEA0;
struct Game {
    Block manager{0x400}, holder{0x100}, lists{0x10A00}, commands{4 * 71};
    Address manager_at = manager.at(), holder_at = holder.at(), none = 0;
    std::array<std::uint8_t, 3> answers{0x12, 0x12, 0};  // of the signs 5, 12 and 30
    int fills = 0, put = -1;
    bool grows = true;
    Game() { holder.Set(0x58, lists.at()), manager.Set(0xA8, 7); }
} g_game;

void Fill(void* manager) {
    auto& g = g_game;
    Check(manager == reinterpret_cast<void*>(g.manager.at()), "the game's own manager fills it");
    ++g.fills;
    constexpr std::array<std::uint8_t, 3> types{5, 12, 30}, kinds{31, 34, 35};
    for (std::size_t i = 0; i < types.size(); ++i) {
        const auto row = kRows + i * 0x28;
        const bool may = g.answers[i] == 0x12;
        g.commands.Set(i * 4, std::array<std::uint8_t, 4>{0x0E, may, may, 0});
        g.lists.Set(row, kinds[i]), g.lists.Set(row + 1, types[i]), g.lists.Set(row + 2, g.answers[i]);
        g.lists.Set(row + 0x18, 1), g.lists.Set(row + 0x20, g.commands.at() + i * 4);
    }
    g.lists.Set(0xFE9B, std::uint8_t{3});
}

// As the game's own consumer does it, 0x12AA400.
void Serve(void*, float) {
    auto& g = g_game;
    for (std::size_t i = 0; i < 3; ++i) {
        if (!g.commands.Get<std::uint8_t>(i * 4 + 3)) continue;
        g.commands.Set(i * 4 + 3, std::uint8_t{0});
        g.put = g.lists.Get<std::uint8_t>(kRows + i * 0x28 + 1);
        if (g.grows) g.manager.Set(0xA8, g.manager.Get<int>(0xA8) + 1);
        return;
    }
}

bool g_steered = true, g_other = false;
std::atomic<double> g_on = 1;
std::atomic<std::int32_t> g_inside = 0;
decima::ServeSigns* g_detour = nullptr;

void Update() { g_detour(reinterpret_cast<void*>(g_game.manager.at()), .016f); }
std::string Ask(const char* request) {
    char answer[2048] = "";
    Check(ds2::SignCommand(request, answer, sizeof answer), "a request of its own");
    return answer;
}
bool Says(const char* what) { return Ask("sign status").find(what) != std::string::npos; }

}  // namespace

namespace ds2 {
bool Steered(std::uint64_t) { return g_steered; }
bool AnotherCamera() { return g_other; }
const void* PlayerEntity() { return nullptr; }
}  // namespace ds2

int main() {
    const auto folder = std::filesystem::temp_directory_path() / ("ds2vr-signs-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "signs-latest.txt") << "12\n400\n30\n";
    core::Ideas::Hear([](const char* name, double) { return std::string_view(name) == "idea.sign" ? &g_on : nullptr; });

    live::Host host{};
    static std::array<std::uint8_t, 0x40> fill{};
    fill[0x0F] = fill[0x2B] = 0x48, fill[0x10] = fill[0x2C] = 0x8B, fill[0x11] = fill[0x2D] = 0x05;
    static int serve;
    const auto path = folder.wstring();
    host.folder = path.c_str();
    host.log = [](const char*) {};
    host.inside = &g_inside;
    host.guard = [](void (*body)(void*), void* context) { return body(context), true; };
    host.find = [](const char* name, const char*) -> void* {
        return name == decima::kFillSigns.name ? static_cast<void*>(fill.data()) : name == decima::kServeSigns.name ? &serve : nullptr;
    };
    host.hook = [](void* place, void* detour, void** original) {
        Check(place == &serve, "only the consumer is hooked");
        g_detour = reinterpret_cast<decima::ServeSigns*>(detour);
        *original = reinterpret_cast<void*>(&Serve);
        return true;
    };
    ds2::StartSigns(host);
    ds2::g_fill = &Fill;
    ds2::g_tables = decima::SignTables{reinterpret_cast<Address>(&g_game.manager_at), reinterpret_cast<Address>(&g_game.holder_at),
                                       reinterpret_cast<Address>(&g_game.none), 0};
    char other[64] = "";
    Check(!ds2::SignCommand("sign", other, sizeof other) && !ds2::SignCommand("like status", other, sizeof other), "other requests are others'");

    using core::SignGroup;
    decima::HandState hands;
    hands.action = 1, hands.flags[0] = 1u << 19;
    Check(ds2::SignsOffered(hands), "he walks, and the game lets him");
    hands.action = 14;
    Check(!ds2::SignsOffered(hands), "not in a vehicle");

    for (int i = 0; i < 5; ++i) Update();
    Check(!g_game.fills && g_game.put < 0, "unasked, the game's list is left alone");
    auto now = GetTickCount64();
    Check(!ds2::SignWheel(SignGroup::Latest, 0, now), "the first page waits for the game");
    Update(), Update();
    now = GetTickCount64();
    const auto page = ds2::SignWheel(SignGroup::Latest, 0, now);
    Check(g_game.fills == 1 && page && page->count == 2, "one look is enough, and the call for help is on its own view");
    Check(page->rows[0].slot == core::SlotOfSign(12), "the one that he used last, in an earlier session, is first");
    Check(page->next_group == SignGroup::Symbols && !page->more, "A goes on to the symbols");
    Check(!ds2::SignWheel(SignGroup::Latest, 0, now + 5000), "a list of a while ago is asked for again");
    Update();

    ds2::PutSign(core::SlotOfSign(5), GetTickCount64());
    Update();
    Check(g_game.put == 5 && Says("\"taken\": 1") && Says("\"result\": \"stands\""), "the chosen one is put down, and stands in the world");
    Check(ds2::SignWheel(SignGroup::Latest, 0, GetTickCount64())->rows[0].slot == core::SlotOfSign(5), "and is the last used now");
    g_game.put = -1;
    for (int i = 0; i < 5; ++i) Update();
    Check(g_game.put < 0, "once");

    // Between the page and the choice he has walked too near to another one.
    g_game.answers[1] = 0;
    ds2::PutSign(core::SlotOfSign(12), GetTickCount64());
    Update();
    Check(g_game.put < 0 && Says("\"result\": \"refused\""), "what the game refuses by then is not put down");
    g_game.answers[1] = 0x12;

    const auto refuses = [&](const char* why) {
        ds2::PutSign(core::SlotOfSign(12), GetTickCount64());
        Update();
        Check(g_game.put < 0 && Says("\"result\": \"not now\""), why);
    };
    g_steered = false, refuses("not without him at the controls"), g_steered = true;
    g_other = true, refuses("not in a scene of the game"), g_other = false;
    g_game.lists.Set(0xFE9C, std::uint8_t{1}), refuses("not while the game's own list is open"), g_game.lists.Set(0xFE9C, std::uint8_t{0});
    ds2::PutSign(core::SlotOfSign(12), GetTickCount64() - 5000);
    Update();
    Check(g_game.put < 0 && Says("\"result\": \"too late\""), "a wish that the game left waiting is over");

    g_on = 0;
    ds2::PutSign(core::SlotOfSign(12), GetTickCount64());
    ds2::SignWheel(SignGroup::Latest, 0, GetTickCount64());
    const int fills = g_game.fills;
    Update();
    hands.action = 1;
    Check(g_game.put < 0 && g_game.fills == fills && !ds2::SignsOffered(hands) && Says("\"on\": false"), "turned off it does nothing at all");
    g_on = 1;
    Check(Ask("sign put 12").find("\"ok\": true") != std::string::npos && Ask("sign put 90").find("\"ok\": false") != std::string::npos &&
              Ask("sign put x").find("\"ok\": false") != std::string::npos, "by number from a trial, and only a number of the game");
    Update();
    Check(g_game.put == 12, "the same way");

    ds2::StopSigns();
    std::ifstream saved(folder / "signs-latest.txt");
    int first = 0, second = 0;
    Check(saved >> first >> second && first == 12 && second == 5, "the last used are kept for the next session");
    saved.close();
    std::filesystem::remove_all(folder);
    std::puts("sign_action: ok");
}
