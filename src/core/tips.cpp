#include "core/tips.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <numbers>
#include <string>
#include <utility>

#include "core/eyes.h"
#include "core/json.h"
#include "core/json_read.h"

namespace core {
namespace {

using enum Taken;
using When = Lesson::When;

constexpr Lesson kLessons[] = {
    {Map, When::Always, "MapBoth", "CLOSE BOTH HANDS", "Move, turn and zoom", "FECHE AS DUAS MÃOS", "Mover, girar e zoom"},
    {Map, When::Always, "MapDrag", "CLOSE ONE HAND", "Drag the map", "FECHE UMA MÃO", "Arrastar o mapa"},

    {Gun, When::Always, "RightGrip", "HOLD THE RIGHT GRIP", "Aim. The trigger fires", "SEGURE O GRIP DIREITO", "Mira. O gatilho atira"},
    {Gun, When::ByHand, "Magazine", "LEFT HAND AT THE HIP", "Take the magazine", "MÃO ESQUERDA NO QUADRIL", "Pegar o pente"},
    {Gun, When::ByButton, "BMagazine", "RIGHT B", "Reload", "B DIREITO", "Recarregar"},
    {Gun, When::Always, "HoldGun", "LEFT HAND ON THE GUN", "Hold it steady", "MÃO ESQUERDA NA ARMA", "Firmar a mira"},
    {Gun, When::Always, "GunAway", "AT THE HIP, GRIP ONCE", "Put the gun away", "NO QUADRIL, GRIP UMA VEZ", "Guardar a arma"},

    {LadderTool, When::Always, "LadderLeft", "LEFT HAND ON THE LADDER", "Aim. Open to lay it", "MÃO ESQUERDA NA ESCADA", "Mire. Abra para pôr"},
    {LadderTool, When::Always, "LadderApart", "PART BOTH CLOSED HANDS", "The long ladder", "AFASTE AS MÃOS FECHADAS", "Escada comprida"},
    {LadderTool, When::Always, "Plant", "LEFT TRIGGER, STRIKE DOWN", "Plant it there", "GATILHO ESQUERDO E GOLPE", "Fincar no lugar"},

    {Grenade, When::ByHand, "Grenade", "GRIP, SWING, OPEN", "Throw the grenade", "GRIP, BALANCE E ABRA", "Jogar a granada"},
    {Grenade, When::ByButton, "RightGrip", "GRIP, THEN TRIGGER", "Aim and throw", "GRIP, DEPOIS GATILHO", "Mirar e jogar"},

    {Board, When::Always, "Turbo", "CROUCH AS YOU SPEED UP", "Turbo", "AGACHE ACELERANDO", "Turbo"},
    {Board, When::Always, "BoardJump", "RAISE BOTH ARMS", "Jump from bent knees", "LEVANTE OS DOIS BRAÇOS", "Pular. Dobre o joelho"},
    {Board, When::Always, "A", "RIGHT A BY A CASE", "Take it on the way", "A DIREITO JUNTO À CARGA", "Pegar sem descer"},

    {Motorcycle, When::Always, "Handlebar", "HANDS ON THE BAR", "Close them and steer", "MÃOS NO GUIDÃO", "Feche e vire"},
    {Motorcycle, When::Always, "RightTrigger", "RIGHT TRIGGER", "Go. The left one brakes", "GATILHO DIREITO", "Acelera. O outro freia"},

    {Truck, When::Always, "Lever", "RIGHT HAND ON THE LEVER", "Move it to steer", "MÃO DIREITA NA ALAVANCA", "Mova para virar"},
    {Truck, When::Always, "RightTrigger", "RIGHT TRIGGER", "Go. The left one brakes", "GATILHO DIREITO", "Acelera. O outro freia"},

    {Climb, When::Always, "LadderTop", "CLOSE HIGHER, PULL DOWN", "Climb the ladder", "FECHE ACIMA E PUXE", "Subir a escada"},

    {Rope, When::Always, "RopeUp", "CLOSE HIGHER, PULL DOWN", "Climb the rope", "FECHE ACIMA E PUXE", "Subir pela corda"},
    {Rope, When::Always, "RopeDown", "CLOSE LOWER, PUSH UP", "Go down the rope", "FECHE ABAIXO E EMPURRE", "Descer pela corda"},

    {Cargo, When::Always, "Stow", "STOW BEHIND SHOULDER", "Open when it buzzes", "GUARDE ATRÁS DO OMBRO", "Abra a mão ao vibrar"},
    {Cargo, When::Always, "BoxFace", "HOLD IT NEAR THE FACE", "Weight and condition", "SEGURE PERTO DO ROSTO", "Peso e estado"},
    {Cargo, When::Always, "ThrowBox", "OPEN IN A FAST SWING", "Throw it", "ABRA NUM GOLPE RÁPIDO", "Arremessar"},

    {Spray, When::Always, "Spray", "HOLD GRIP, PULL TRIGGER", "Over your load", "SEGURE GRIP, GATILHO", "Passe pela carga"},
};
static_assert(std::size(kLessons) <= TipMemory::kRoom, "one bit of a word for each");

constexpr std::string_view kNames[] = {"Map", "Gun", "LadderTool", "Grenade", "Board", "Motorcycle", "Truck", "Climb", "Rope", "Cargo", "Spray"};
static_assert(std::size(kNames) == static_cast<std::size_t>(Count), "his file has a name for each thing");

constexpr std::size_t Index(Taken what) { return static_cast<std::size_t>(what); }
std::size_t PlaceOf(const Lesson& lesson) { return static_cast<std::size_t>(&lesson - kLessons); }
std::string NameOf(const Lesson& lesson) { return std::string(kNames[Index(lesson.taken)]) + " " + std::string(lesson.art); }

}  // namespace

unsigned Today() {
    return static_cast<unsigned>(std::chrono::duration_cast<std::chrono::days>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::span<const Lesson> Lessons() { return kLessons; }

std::span<const Lesson> LessonsOf(Taken what) {
    const auto own = std::ranges::equal_range(kLessons, what, {}, &Lesson::taken);
    return {own.begin(), own.end()};
}

std::uint32_t LessonBit(Taken what, std::string_view art) {
    for (const auto& lesson : LessonsOf(what))
        if (lesson.art == art) return 1u << PlaceOf(lesson);
    return 0;
}

std::string TipMemory::Json() const {
    core::Json out;
    for (std::size_t i = 0; i < std::size(kLessons); ++i)
        if (uses[i].times) out.Raw(NameOf(kLessons[i]), "[" + std::to_string(uses[i].times) + ", " + std::to_string(uses[i].day) + "]");
    return out.Text();
}

TipMemory TipMemory::FromJson(const JsonValue& kept) {
    TipMemory memory;
    for (std::size_t i = 0; i < std::size(kLessons); ++i) {
        const auto* found = kept.Find(NameOf(kLessons[i]));
        if (!found || found->items.size() != 2 || !found->items[0].IsNumber() || !found->items[1].IsNumber()) continue;
        const double times = found->items[0].number, day = found->items[1].number;
        if (!(times >= 1) || !(day >= 0) || !(day <= 65535)) continue;
        memory.uses[i] = {static_cast<std::uint8_t>(std::min(times, double{kLearned})), static_cast<std::uint16_t>(day)};
    }
    return memory;
}

std::uint32_t TipLearning::Follow(const Deeds& deeds, std::uint64_t now) {
    const auto active = deeds.doing | deeds.did;
    std::uint32_t worked = 0;
    for (std::size_t i = 0; i < signs_.size(); ++i) {
        const auto bit = 1u << i;
        if (!(active & bit)) continue;
        auto& sign = signs_[i];
        if (!sign.last || now < *sign.last || now - *sign.last >= kAgainMs) sign.over = false;
        if (!(before_ & bit) || now < sign.since) sign.since = now;
        sign.last = now;
        if (sign.over || (!(deeds.did & bit) && now - sign.since < kHoldMs)) continue;
        sign.over = true;
        worked |= bit;
    }
    before_ = active;
    return worked;
}

const Lesson* Tutorial::Next(Taking has, TipsWhen when, const TipMemory& memory, unsigned day) {
    const auto own = LessonsOf(has.what);
    auto& turn = turn_[Index(has.what)];
    while (left_ && !own.empty()) {
        --left_;
        const auto& lesson = own[turn++ % own.size()];
        turn %= own.size();
        if (lesson.when != When::Always && (lesson.when == When::ByHand) != has.by_hand) continue;
        if (when == TipsWhen::Always || !memory.Knows(PlaceOf(lesson), day)) return &lesson;
    }
    return nullptr;
}

const Lesson* Tutorial::Follow(std::optional<Taking> has, bool room, std::uint32_t worked, TipsWhen when, const TipMemory& memory, unsigned day, std::uint64_t now) {
    // Only what was on view counts, and a stop of the headset is no time to read.
    const auto passed = on_view_ && now > last_ ? std::min(now - last_, std::uint64_t{100}) : 0;
    last_ = now;
    on_view_ = false;
    const auto tried = memory.Tried();
    const bool again = std::exchange(tried_, tried) && !tried;  // he has just started the tutorial again, perhaps with the thing in his hand
    if (when == TipsWhen::Never || again) taking_.reset(), had_ = {};
    if (when == TipsWhen::Never || !has) return nullptr;

    auto& had = had_[Index(has->what)];
    const bool fresh = !had || now < had || now - had >= kAwayMs;
    had = now;
    if (fresh || taking_ != has->what) {
        taking_.reset();
        if (!fresh) return nullptr;
        taking_ = has->what;
        left_ = LessonsOf(has->what).size();
        tip_ = nullptr;
        due_ = true;
        shown_ = 0;
    } else {
        shown_ += passed;
        if (tip_ && worked >> PlaceOf(*tip_) & 1) shown_ = std::max(shown_, kShowMs - kDoneMs);
        if (tip_ && shown_ >= kShowMs) tip_ = nullptr, due_ = true, shown_ = 0;
    }
    if (room && std::exchange(due_, false)) tip_ = Next(*has, when, memory, day);
    on_view_ = room && tip_;
    return on_view_ ? tip_ : nullptr;
}

PanelPlane TipOn(const PanelPlane& screen, bool compact, float aspect) {
    // Shares of the screen's width. The map has its signs at the left edge down to 80 % of the height, and its line of buttons at the
    // foot begins at 44 % of the width (his recording of 25 December 2026, 56:12 and 59:57).
    constexpr float kLarge = .24f, kSmall = .15f, kEdge = .025f, kFoot = .006f;
    const float width = screen.width * (compact ? kSmall : kLarge), height = width / aspect;
    const Vec3 corner{-screen.width / 2 + screen.width * kEdge + width / 2, -screen.height / 2 + screen.width * kFoot + height / 2, 0};
    return {{screen.pose.orientation, screen.pose.position + Rotate(screen.pose.orientation, corner)}, width, height};
}

PanelPlane TipPlace::Follow(const EyePair& eyes, bool compact, float aspect, std::uint64_t now) {
    const auto at = place_.Follow(eyes, now);
    const auto head = HeadFromEyes(eyes).position;
    constexpr float half = kLeft * std::numbers::pi_v<float> / 360;
    const Quat aside{0, std::sin(half), 0, std::cos(half)};
    const float width = compact ? .36f : .5f;
    return {{Multiply(aside, at.orientation), head + Rotate(aside, at.position - head)}, width, width / aspect};
}

}  // namespace core
