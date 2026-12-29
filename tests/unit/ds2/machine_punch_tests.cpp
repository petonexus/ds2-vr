// A side attachment has its own hit target. A punch should trigger a single immediate reaction on the correct side.
#include "blow_game.h"

#include <cstring>
#include <string>

#include "ds2/fist_touch.h"

namespace {

using Place = std::array<double, 3>;
constexpr std::uint64_t kMachine = 0x3300000000000042, kThing = 0x0300000000000007;
constexpr float kPush = 30;

core::Vec3 Apart(const Place& a, const Place& b) {
    return {static_cast<float>(b[0] - a[0]), static_cast<float>(b[1] - a[1]), static_cast<float>(b[2] - a[2])};
}

// A target as the game has it in memory. Its parts are balls of 12 cm.
struct Target {
    std::uint64_t who;
    std::vector<core::Vec3> parts;  // from the player's place: right, ahead, up
    Block entity{0x400}, model{0x100}, list;
    std::vector<Place> places;
    std::vector<core::Vec3> pushes;  // each damage that it got, in the player's own directions
    std::vector<int> met;            // and at which part

    Target(std::uint64_t handle, std::vector<core::Vec3> at, const decima::BodyFrame& body) : who(handle), parts(std::move(at)), list(0x140 * parts.size()) {
        const auto put = [](Block& block, std::size_t offset, const auto& value) { std::memcpy(block.bytes.data() + offset, &value, sizeof value); };
        put(entity, 0x320, who);
        put(entity, 0x10C, body.forward * -1.f);  // it faces him
        put(entity, 0xC8, model.at());
        put(model, 0x58, static_cast<std::int32_t>(parts.size()));
        put(model, 0x60, list.at());
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto from = body.right * parts[i].x + body.forward * parts[i].y + body.up * parts[i].z;
            places.push_back({body.position[0] + from.x, body.position[1] + from.y, body.position[2] + from.z});
            put(list, i * 0x140 + 0x40, places.back());
        }
    }
};

// Hand index and impact location in centimetres to the right, ahead and up.
struct Blow { std::size_t side; int right, ahead, up; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_machine_contacts.inl"
#else
constexpr std::array<Blow, 4> kContacts{{{0, -20, 35, 140}, {1, -10, 45, 150}, {0, -25, 40, 130}, {1, -15, 45, 135}}};
#endif

struct Trial {
    Blow blow{};
    float at = -1;          // the thing is on his left of it, or on his right with 1
    float away = .30f;      // level metres from the thing to the machine's middle, sideways
    float deeper = .25f;    // and ahead
    int rate = 30;          // the game's updates in a second
    int lag = 40;           // milliseconds from the recognised punch to the game's blow
    bool listed = true;     // the game's list has the machine
    bool thing = true;
    bool thrown = true;     // or the button alone
    std::size_t few = 25;   // the machine's parts
};
struct Result {
    std::vector<core::Vec3> pushes;
    std::vector<int> parts;
    std::size_t thing = 0;
    int first = 0;  // milliseconds from the recognised punch to the first damage of the machine
    unsigned felt = 0;
    std::string line;
};

Result Punch(const Trial& trial) {
    constexpr std::uint64_t kStart = 8'000'000;
    Game game;
    game.body = {{4000, -3000, 70}, {std::cos(.7f), std::sin(.7f), 0}, {-std::sin(.7f), std::cos(.7f), 0}, {0, 0, 1}};
    const core::Vec3 met{.01f * static_cast<float>(trial.blow.right), .01f * static_cast<float>(trial.blow.ahead), .01f * static_cast<float>(trial.blow.up)};
    const core::Vec3 middle{met.x - trial.at * trial.away, met.y + .08f + trial.deeper, 0};
    std::vector<core::Vec3> body;
    for (std::size_t i = 0; i < 25; ++i) {  // a trunk and a head, two arms, two legs
        const auto k = static_cast<float>(i % 5);
        const auto column = i / 5;
        body.push_back(middle + (column == 0 ? core::Vec3{0, 0, .95f + .2f * k}
                                             : core::Vec3{(column % 2 ? -1.f : 1.f) * (column < 3 ? .24f : .10f), 0, (column < 3 ? .90f : .05f) + .13f * k}));
    }
    body.resize(trial.few);
    Target machine(kMachine, body, game.body), thing(kThing, {met + core::Vec3{0, .13f, .06f}, met + core::Vec3{0, .13f, -.06f}}, game.body);
    // The game's own sphere goes by the animation, here with a foot at the belly.
    game.animated = 0x16;
    game.player.In<int>(0x774 + 0x16 * 4) = 50;
    game.Pose(50, middle + core::Vec3{0, -.10f, 1.05f});

    Result result;
    std::uint64_t at = 0, punched = 0;
    // What the hook of the sphere does, with the callback of the game: it remembers each target once, and agrees every time.
    static thread_local Game* playing;
    static thread_local Target* hits;
    playing = &game;
    game.query = [&](const ds2::FistBlows::Glance& glance, std::uint64_t now) {
        at = now;
        core::Vec3 push = game.body.forward * kPush;
        if (core::Length(glance.way) > .01f) push = glance.way * (kPush / core::Length(glance.way));
        const auto agrees = [](void*, void*, void*, void*) -> std::uint64_t {
            auto* ring = &playing->plugin.In<std::uint64_t>(0x488);
            if (std::find(ring, ring + 10, hits->who) == ring + 10) *std::find(ring, ring + 10, kNobody) = hits->who;
            return 1;
        };
        const auto query = [&](decima::HitAsked* ask, void* asker) {
            std::int32_t count = 0;
            for (auto* target : {&thing, &machine}) {
                if (target == &thing && !trial.thing) continue;
                for (std::size_t i = 0; i < target->places.size(); ++i) {
                    const auto to = Apart(target->places[i], glance.at);
                    const float away = core::Length(to);
                    if (away > .20f * glance.size + .12f) continue;
                    Block hit{0xC0};
                    const auto on = away > 0 ? to * (std::min(away, .12f) / away) : core::Vec3{};
                    hit.In<std::array<float, 4>>(0x10) = {push.x, push.y, push.z, push.z};
                    hit.In<std::int32_t>(0x68) = static_cast<std::int32_t>(i);
                    hit.In<Place>(0x98) = {target->places[i][0] + on.x, target->places[i][1] + on.y, target->places[i][2] + on.z};
                    hit.In<std::uint8_t>(0xB0) = 1;
                    hits = target;
                    if (!((ask ? ask(nullptr, target->entity.bytes.data(), hit.bytes.data(), asker) : 1) & 0xFF)) continue;
                    const auto given = hit.In<std::array<float, 4>>(0x10);
                    const core::Vec3 went{given[0], given[1], given[2]};
                    target->pushes.push_back({core::Dot(went, game.body.right), core::Dot(went, game.body.forward), given[2]});
                    target->met.push_back(static_cast<int>(i));
                    if (target == &machine && target->pushes.size() == 1) result.first = static_cast<int>(now - punched);
                    ++count;
                    break;
                }
            }
            return count;
        };
        if (!glance.hits) return ds2::SeeNearest(glance.at, query);
        std::optional<ds2::FistTouch> touch;
        ds2::HitNearest(glance.at, push, agrees, nullptr, query, touch, glance.aim);
        return touch;
    };

    ds2::FistBlows blows;
    std::string line;
    const core::Vec3 guard = met - core::Vec3{0, .33f, .06f};
    bool said = false, began = false;
    for (int i = 0; i * 1000 / trial.rate < 1100; ++i) {
        const int ms = i * 1000 / trial.rate;
        const auto now = kStart + static_cast<std::uint64_t>(ms);
        const float t = static_cast<float>(ms) - 100;
        const float u = trial.thrown ? std::clamp(t < 130 ? t / 130 : 1 - (t - 150) / 260, 0.f, 1.f) : 0;
        const auto fist = guard + (met + core::Vec3{0, .12f, 0} - guard) * u;
        if (ms >= 150 && !said) {
            said = true, punched = now;
            if (trial.thrown) blows.Answer(now, trial.blow.side, line);
        }
        if (said && now >= punched + static_cast<std::uint64_t>(trial.lag) && !began) began = true, game.Begin();
        else game.Frame(&blows, now, 1.f / static_cast<float>(trial.rate));
        const core::Vec3 rest{trial.blow.side ? -.2f : .2f, .15f, 1.2f};
        game.Pose(trial.blow.side ? 40 : 20, fist - core::Vec3{0, .08f, 0});
        game.Pose(trial.blow.side ? 20 : 40, rest - core::Vec3{0, .08f, 0});
        ds2::FistBlows::Hands hands{now, game.player.at(), {}, 1, true, {}, game.body};
        hands.knuckles[trial.blow.side] = fist, hands.knuckles[1 - trial.blow.side] = rest;
        const auto stands = game.body.right * middle.x + game.body.forward * middle.y;
        hands.enemies.count = trial.listed;
        hands.enemies.who[0] = kMachine;
        hands.enemies.at[0] = {game.body.position[0] + stands.x, game.body.position[1] + stands.y, game.body.position[2]};
        blows.Feel(hands);
    }
    result.pushes = machine.pushes, result.parts = machine.met, result.thing = thing.pushes.size();
    const auto report = blows.Answer(kStart + 5000, {}, result.line);
    result.felt = report.touches[trial.blow.side];
    return result;
}

void Must(bool ok, const char* what, const Trial& t, const Result& r) {
    if (ok) return;
    char text[700];
    std::snprintf(text, sizeof text, "%s: hand %zu at %d %d %d, thing %.0f, %.2f and %.2f m to him, %d updates, %d ms: %zu damages, the first %.1f %.1f after %d ms, thing %zu, felt %u, %s",
                  what, t.blow.side, t.blow.right, t.blow.ahead, t.blow.up, t.at, t.away, t.deeper, t.rate, t.lag, r.pushes.size(),
                  r.pushes.empty() ? 0 : r.pushes[0].x, r.pushes.empty() ? 0 : r.pushes[0].y, r.first, r.thing, r.felt, r.line.c_str());
    Check(false, text);
}
bool Says(const Result& r, const char* text) { return r.line.find(text) != r.line.npos; }

// Mirror each contact to cover attachments on both sides.
void Things() {
    for (auto blow : kContacts)
        for (const float at : {-1.f, 1.f})
            for (const auto& [away, deeper] : {std::array{.30f, .25f}, std::array{.45f, .10f}, std::array{.40f, .55f}})
                for (const int rate : {30, 45, 60, 90})
                    for (const int lag : {0, 40, 90}) {
                        Trial t{blow, at, away, deeper, rate, lag};
                        if (at > 0) t.blow.side = 1 - blow.side, t.blow.right = -blow.right;
                        const auto r = Punch(t);
                        Must(r.pushes.size() == 1, "one punch, one reaction", t, r);
                        Must(r.thing == 1, "and the thing takes its own, once", t, r);
                        Must(r.first <= lag + 170, "while the fist is there", t, r);
                        Must(-at * r.pushes[0].x > .8f * kPush, "from the side that it met", t, r);
                        Must(Says(r, "\"by_fist\": 1, \"by_game\": 0") && Says(r, "\"thing\": 3, \"thing_parts\": 2"), "and the log says so", t, r);
                        Must(Says(r, "\"own_kind\": 51"), "with whom the game's own sphere would have hit", t, r);
                        Must(r.felt == 1, "felt once", t, r);
                    }
}

// A list that does not know the machine, and nothing of it near the fist: the game's own hit is the only one left.
void Unlisted() {
    for (const float at : {-1.f, 1.f})
        for (const int rate : {30, 60}) {
            const Trial t{kContacts[1], at, .45f, .60f, rate, 40, false};
            const auto r = Punch(t);
            Must(r.pushes.size() == 1 && r.first > 200, "the game's own hit still comes", t, r);
            Must(-at * r.pushes[0].x > .8f * kPush, "but from the side of the thing", t, r);
            Must(Says(r, "\"by_fist\": 0, \"by_game\": 1") && Says(r, "\"turned\": true"), "and the log says that it was turned", t, r);
        }
}

void Others() {
    for (const int rate : {30, 60}) {
        const Trial bare{kContacts[1], -1, .02f, .12f, rate, 40, true, false};
        const auto one = Punch(bare);
        Must(one.pushes.size() == 1 && one.first < 200 && Says(one, "\"by_fist\": 1, \"by_game\": 0") && !Says(one, "thing"), "a body that is met itself has it once too", bare, one);
        Trial button{kContacts[1], -1, .30f, .25f, rate, 40};
        button.thrown = false;
        const auto own = Punch(button);
        Must(!own.pushes.empty() && own.first > 200 && std::abs(own.pushes[0].x) < .01f && own.line.empty(), "the button alone gives the game's own blow", button, own);
        Trial small{kContacts[1], -1, .02f, .12f, rate, 40, true, false};
        small.few = 4;
        const auto few = Punch(small);
        Must(few.pushes.size() <= 1 && !Says(few, "thing"), "an enemy of the list is no thing, however few parts he has", small, few);
    }
}

}  // namespace

int main() {
    Things();
    Unlisted();
    Others();
}
