// The like by hand (issue 157) against a made-up step of the game: it looks only while SUBJECT_CAMERA is down, and gives only for an
// answered prompt. The file under test is taken in whole.
#include "ds2/like_action.cpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

using Address = std::uintptr_t;
constexpr std::size_t kPrompt = 0x25140 + 167 * 0xD8;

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

struct World {
    Block player{0x5800}, controller{0x7600}, plugin{0x1000}, pad{0x38400}, actions{8}, holder{0x2B0}, parameters{0x600};
    bool structure = true, liked = false;
    int runs = 0, likes = 0;
} * g_world = nullptr;

bool g_steered = true;
std::atomic<double> g_value = 0;
std::atomic<std::int32_t> g_inside = 0;
decima::LikeStep* g_detour = nullptr;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "like action: %s\n", why);
    std::exit(1);
}

// As the game's own step does it, 0xFBA840.
void Step(void*, float) {
    auto& w = *g_world;
    ++w.runs;
    w.plugin.Set(0xC90, 0u);
    if (w.parameters.Get<std::uint32_t>(0x5D0) & 4) return w.plugin.Set(0xCE4, ~0u);
    if (!w.structure) return;
    w.plugin.Set(0xC90, 0x1234u), w.plugin.Set(0xCE4, 77u), w.plugin.Set(0xCAE, static_cast<std::uint8_t>(w.liked));
    if (w.pad.Get<std::uint32_t>(kPrompt + 0x4C) != 77 || w.pad.Get<std::uint8_t>(kPrompt + 0x16) != static_cast<std::uint8_t>(w.liked))
        w.pad.Set(kPrompt + 0xA8, std::uint8_t{0});
    w.pad.Set(kPrompt + 4, 167u), w.pad.Set(kPrompt + 0x4C, 77u), w.pad.Set(kPrompt + 0x16, static_cast<std::uint8_t>(w.liked));
    if (w.liked || !w.pad.Get<std::uint8_t>(kPrompt + 0xA8)) return;
    w.plugin.Set(0xC94, 0x1234u), w.plugin.Set(0xDEC, 1.f), w.plugin.Set(0xCE4, ~0u);
    w.liked = true;
    ++w.likes;
}

struct Session : World {
    Session() {
        g_world = this;
        player.Set(0x5658, controller.at()), player.Set(0x56E0, pad.at());
        plugin.Set(0x28, controller.at()), plugin.Set(0x30, player.at()), plugin.Set(0x60, pad.at()), plugin.Set(0x50, holder.at());
        holder.Set(0x2A8, parameters.at());
        controller.Set(0x73A0, actions.at()), controller.Set(0x94 + 9 * 0x30 + 5 * 4, 1u << 7);
        parameters.Set(0x5D0, 4u);  // the game's first person
        plugin.Set(0xCE4, ~0u);
        Run();
        Run();
    }
    void Run() {
        g_detour(reinterpret_cast<void*>(plugin.at()), .011f);
        Check(parameters.Get<std::uint32_t>(0x5D0) == 4, "first person is up again after each run");
    }
    std::string Ask(const char* request) {
        char answer[512] = "";
        Check(ds2::LikeCommand(request, answer, sizeof answer), "a request of its own");
        return answer;
    }
    bool Taken() { return Ask("like ask").find("\"taken\": true") != std::string::npos; }
};

}  // namespace

namespace ds2 {
bool Steered(std::uint64_t) { return g_steered; }
const void* PlayerEntity() { return reinterpret_cast<const void*>(g_world->player.at()); }
}  // namespace ds2

int main() {
    live::Host host{};
    static int target;
    static std::string said;
    host.log = [](const char* text) { said = text; };
    host.inside = &g_inside;
    host.guard = [](void (*body)(void*), void* context) { return body(context), true; };
    host.value = [](const char* name, double start) -> const std::atomic<double>* {
        Check(std::string_view(name) == "like.thumb", "its switch has the name that the trial and docs/LIVE.md use");
        return g_value = start, &g_value;
    };
    host.find = [](const char* name, const char*) -> void* { return name == decima::kLikeStep.name ? &target : nullptr; };
    host.hook = [](void* place, void* detour, void** original) {
        Check(place == &target, "only the step is hooked");
        g_detour = reinterpret_cast<decima::LikeStep*>(detour);
        *original = reinterpret_cast<void*>(&Step);
        return true;
    };
    ds2::StartLikes(host);
    Check(g_value == 1, "the like by hand is on from the start");
    char other[64] = "";
    Check(!ds2::LikeCommand("like", other, sizeof other) && !ds2::LikeCommand("arms cargo", other, sizeof other), "other requests are others'");

    {
        Session s;
        for (const char* ask : {"like status", "like look"})
            Check(s.Ask(ask).find("\"offered\": true") != std::string::npos, "the game offers one in first person");
        s.Run();
        Check(!s.likes, "and gives none before he asks");
        Check(s.Taken(), "the wish is taken");
        s.Run();
        Check(s.likes == 1, "and the next run gives it");
        for (int i = 0; i < 5; ++i) s.Run();
        Check(s.likes == 1 && !s.Taken(), "once, and never twice to the same one");
        Check(ds2::LikesGiven() == 1, "and it is counted for the sign over his hand");
    }
    {
        Session s;
        s.structure = false;
        s.Run();
        s.Run();
        said.clear();
        Check(!s.Taken(), "without a structure nothing is taken");
        Check(said.find("offers no like") != std::string::npos, "and the log has why his thumb did nothing");
        s.structure = true;
        for (int i = 0; i < 3; ++i) s.Run();
        Check(!s.likes, "and a refused wish does not wait for the next one");
    }
    {
        Session s;
        Check(s.Taken(), "a wish for one that goes away");
        s.structure = false;
        s.Run();
        s.structure = true;
        for (int i = 0; i < 3; ++i) s.Run();
        Check(!s.likes, "gives nothing, also not to the next one");
    }
    {
        g_value = 0;
        Session s;
        Check(!s.Taken() && !s.plugin.Get<std::uint32_t>(0xC90), "switched off, the game goes on as it was");
        g_value = 1;
        g_steered = false;
        s.Run();
        Check(!s.plugin.Get<std::uint32_t>(0xC90), "nor does it look while the mod does not turn his view");
        g_steered = true;
    }
    std::puts("like action: ok");
}
