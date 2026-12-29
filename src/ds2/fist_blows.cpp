#include "ds2/fist_blows.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "core/json.h"

namespace ds2 {
namespace {

FistBlows::Place InWorld(const decima::BodyFrame& body, core::Vec3 p) {
    const auto v = body.right * p.x + body.forward * p.y + body.up * p.z;
    return {body.position[0] + v.x, body.position[1] + v.y, body.position[2] + v.z};
}

core::Vec3 From(const FistBlows::Place& a, const FistBlows::Place& b) {
    return {static_cast<float>(b[0] - a[0]), static_cast<float>(b[1] - a[1]), static_cast<float>(b[2] - a[2])};
}

float Level(const FistBlows::Place& a, const FistBlows::Place& b) {
    const auto to = From(a, b);
    return std::hypot(to.x, to.y);
}

}  // namespace

using Window = decima::FistWindow;

// The newest point is always where the fist is now. A fist that rests, or trembles, stays one point.
void FistBlows::Way::Add(const Step& step) {
    constexpr float kApart = .05f, kLeap = 1.0f;
    if (count) {
        const auto& last = steps[count - 1];
        const float moved = core::Length(From(last.place, step.place));
        if (step.at < last.at || step.at - last.at > kFreshMs || !(moved <= kLeap)) count = 0;  // lost, or somewhere else
        else if (count > 1 && core::Length(From(steps[count - 2].place, step.place)) < kApart) --count;
    }
    if (count == steps.size()) {
        std::move(steps.begin() + 1, steps.end(), steps.begin());
        --count;
    }
    steps[count++] = step;
}

// Where the fist went from that point, or how it came there. A hand that has only begun to move, or no longer does, says
// little in two points: it takes some 15 cm to tell.
core::Vec3 FistBlows::Way::Heading(std::size_t from) const {
    core::Vec3 best{};
    for (std::size_t i = from; i < count && core::Length(best) < kSteadyM; ++i) best = From(steps[from].place, steps[i].place);
    for (std::size_t i = from; i-- > 0 && core::Length(best) < kSteadyM;) {
        const auto came = From(steps[i].place, steps[from].place);
        if (core::Length(came) > core::Length(best)) best = came;
    }
    return best;
}

bool FistBlows::Way::GoesOut(std::uint64_t since) const {
    if (count < 2) return false;
    const auto &a = steps[count - 2], &b = steps[count - 1];
    const auto gone = From(a.place, b.place);
    if (core::Length(gone) < kGoesOut * static_cast<float>(b.at - a.at)) return false;
    std::size_t then = count - 2;
    while (then && steps[then].at > since) --then;
    return core::Dot(gone, From(steps[then].place, b.place)) > 0;
}

// Back from the throw to where the fist began to go out, then on until it has gone far enough. Measured from the player's body:
// one who runs takes a fist at rest along.
std::uint64_t FistBlows::Way::Leaves(std::uint64_t thrown) const {
    if (!count) return thrown;
    std::size_t end = count - 1;
    while (end && steps[end].at > thrown) --end;
    std::size_t first = end;
    while (first && steps[end].at - steps[first - 1].at <= kStrokeMs) {
        const auto& a = steps[first - 1];
        const auto& b = steps[first];
        const auto gone = b.own - a.own;
        if (core::Length(gone) < kGoesOut * static_cast<float>(b.at - a.at)) break;
        if (first < end && core::Dot(gone, steps[first + 1].own - b.own) <= 0) break;  // it drew back until here
        --first;
    }
    std::size_t left = first;
    while (left + 1 < count && core::Length(steps[left].own - steps[first].own) < kLeavesM) ++left;
    return steps[left].at;
}

core::Vec3 FistBlows::Way::Stroke(std::uint64_t thrown) const {
    const auto left = Leaves(thrown);
    const Step* from = nullptr;
    core::Vec3 best{};
    for (std::size_t i = 0; i < count; ++i) {
        if (steps[i].at < left) continue;
        if (!from) from = &steps[i];
        const auto gone = steps[i].own - from->own;
        if (std::hypot(gone.x, gone.y) > std::hypot(best.x, best.y)) best = gone;
    }
    return best;
}

void FistBlows::Stand(const Hands& hands) {
    constexpr std::uint64_t kApartMs = 12;
    constexpr float kLeap = 1.0f;
    if (stands_) {
        const auto& last = stood_[stands_ - 1];
        if (hands.at < last.at || hands.at - last.at > kFreshMs || !(core::Length(From(last.player, hands.body.position)) <= kLeap)) stands_ = 0;
        else if (hands.at - last.at < kApartMs) return;
    }
    if (stands_ == stood_.size()) {
        std::move(stood_.begin() + 1, stood_.end(), stood_.begin());
        --stands_;
    }
    stood_[stands_++] = {hands.at, hands.body.position, hands.enemies};
}

// Until the nearest in time of the enemies is at this fist, as the player and he have gone in the last tenth of a second.
std::optional<unsigned> FistBlows::Meets(std::size_t side, std::uint64_t now) const {
    constexpr std::uint64_t kLeastMs = 40, kMostMs = 120;
    constexpr float kFloor = 1.6f, kFast = 15;  // metres: another floor; metres a second: no run
    const auto& way = ways_[side];
    std::size_t first = 0;
    while (first < stands_ && hands_.at - stood_[first].at > kMostMs) ++first;
    if (!way.count || first == stands_ || hands_.at - stood_[first].at < kLeastMs) return {};
    const auto& then = stood_[first];
    const float seconds = static_cast<float>(hands_.at - then.at) / 1000;
    const auto went = From(then.player, hands_.body.position);
    std::optional<unsigned> soonest;
    for (std::size_t i = 0; i < hands_.enemies.count; ++i) {
        const auto& at = hands_.enemies.at[i];
        if (!(std::abs(at[2] - hands_.body.position[2]) <= kFloor)) continue;
        core::Vec3 his{};  // one whom the list has only just named is taken to stand
        for (std::size_t k = 0; k < then.enemies.count; ++k)
            if (then.enemies.who[k] == hands_.enemies.who[i]) his = From(then.enemies.at[k], at);
        const auto comes = (his - went) * (1 / seconds);
        if (!(core::Length(comes) <= kFast)) continue;
        const auto meets = core::MeetsIn(From(way.steps[way.count - 1].place, at), comes);
        if (meets && (!soonest || *meets < *soonest)) soonest = meets;
    }
    const auto old = static_cast<unsigned>(now - hands_.at);
    return soonest ? std::optional(*soonest - std::min(*soonest, old)) : std::nullopt;
}

void FistBlows::Feel(const Hands& hands) {
    const std::lock_guard lock(lock_);
    if (hands.player != hands_.player) ways_ = {}, stands_ = 0;
    hands_ = hands;
    if (const auto most = hands.hurt ? HitWait() : 0) {
        if (told_ && !last_.crate && thrown_.Hurt(hands.at, most)) last_.hurt = true;  // for a crate B does not wait
        if (next_ && hands.at <= std::max(next_->until, next_->at + core::ThrownFist::kRowMs))
            next_->until = core::ThrownFist::Waits(next_->at, hands.at, most), next_->outcome.hurt = true;
    } else if (!hands.in_reach) {
        thrown_.Alone();
        if (next_) next_->until = 0;
    }
    Stand(hands);
    for (std::size_t side = 0; side < ways_.size(); ++side) {
        if (!hands.knuckles[side]) {
            ways_[side].count = 0;
            continue;
        }
        Step step{hands.at, InWorld(hands.body, *hands.knuckles[side])};
        step.own = *hands.knuckles[side];
        if (const auto i = Beside(step.place, kTouchM)) step.who = hands.enemies.who[*i], step.him = hands.enemies.at[*i];
        ways_[side].Add(step);
    }
}

std::optional<std::size_t> FistBlows::Beside(const Place& at, float within) const {
    std::optional<std::size_t> nearest;
    for (std::size_t i = 0; i < hands_.enemies.count; ++i) {
        const auto to = From(at, hands_.enemies.at[i]);
        const float away = std::hypot(to.x, to.y);
        if (away <= within) within = away, nearest = i;
    }
    return nearest;
}

// The point, gone along with the enemy it was at.
FistBlows::Step FistBlows::WithHim(Step step) const {
    for (std::size_t i = 0; step.who && i < hands_.enemies.count; ++i) {
        if (hands_.enemies.who[i] != step.who) continue;
        const auto ran = From(step.him, hands_.enemies.at[i]);
        if (core::Length(ran) <= kRanM) step.place = {step.place[0] + ran.x, step.place[1] + ran.y, step.place[2] + ran.z};
        break;
    }
    return step;
}

core::FistReport FistBlows::Answer(std::uint64_t now, std::optional<std::size_t> striking, std::string& line, bool crate) {
    constexpr std::uint64_t kOverMs = 1000;  // nothing more can come of a punch
    if (crate && !Crates()) striking.reset();
    const std::lock_guard lock(lock_);
    core::FistReport report;
    if (now - hands_.at <= kFreshMs) {
        report.reachable = watch_.Near(hands_.listed, hands_.in_reach);
        report.gaps = hands_.gaps;
        for (std::size_t side = 0; side < report.meets.size(); ++side) report.meets[side] = Meets(side, now);
    }
    report.fighting = fighting_ && now - *fighting_ <= kFreshMs;
    report.hurt = hands_.hurt && now - hands_.at <= kFreshMs ? HitWait() : 0;
    const bool over = told_ && !thrown_.Side(now) && now - thrown_.at() >= (third_ ? 2 * kOverMs : kOverMs);
    if (next_ && (over || (striking && !thrown_.Side(now)))) TakeNext();
    else if (over) Close();
    if (striking) {
        const bool waits = report.hurt && !crate;
        Punch punch{now, *striking, waits ? core::ThrownFist::Waits(now, now, report.hurt) : 0, {}};
        punch.outcome.hurt = waits;
        punch.outcome.crate = crate;
        ++all_.thrown;
        punch.outcome.gap = report.gaps[*striking];
        punch.outcome.meets = report.meets[*striking];
        if (crate) row_.Forget();
        else if (row_.Throw(now, *striking)) {
            punch.third = ForSomebody() && !waits;
            if (!punch.third) row_.Wait();
        }
        // The game takes one after the other. Of two that wait the newer one would have the place of the other.
        constexpr const char* kReplaced = "another punch took its place";
        if (next_) next_->outcome.missed = kReplaced, Tell(*std::exchange(next_, std::nullopt));
        // One that a hit has made wait keeps its turn: the game may have begun its blow a moment ago, and not have said so yet. So does
        // every one that waits for its blow, where each punch has one.
        if (!crate && ((Single() && !last_.crate) || report.fighting || report.hurt || last_.hurt) && told_ && thrown_.Side(now) && !on_) next_ = punch;
        else {
            if (told_ && thrown_.Side(now) && !on_) last_.missed = kReplaced;
            Take(punch, report.fighting && !crate);
            report.again = !crate && report.fighting && Afresh();
        }
    }
    if (told_ && !last_.crate) {
        const bool waits = next_ || (thrown_.Side(now) && !thrown_.agreed()), lends = Lendable(now) || MayYet(now);
        if (!lends) GiveUp(now);  // before B goes down for it, or it could have two blows
        if (Single() || lends || lent_ == thrown_.at()) report.given = !waits;
        if (Single()) report.again = waits && report.fighting && Afresh();
        report.again |= waits && lends;
    }
    line.clear();
    if (!lines_.empty()) line = lines_.front(), lines_.erase(lines_.begin());
    report.touches = touches_;
    report.blows = blows_;
    return report;
}

bool FistBlows::Kicks(std::uint64_t now) const {
    const std::lock_guard lock(lock_);
    return Combo() > 0 && third_ && third_ == thrown_.at() && told_ && thrown_.Side(now) && !thrown_.agreed() && !hands_.hurt;
}

// What the game's own row has to do with the present punch, see HearCombo. True while that is the kick: then no fist hits, but the foot of the
// game's animation.
bool FistBlows::RowGoesOn(std::uint64_t now, const void* state, std::uintptr_t player, const decima::MeleeTables& tables, const decima::Blow& blow) {
    constexpr std::uint64_t kOpensMs = 300;  // how long the present animation may keep the next one waiting, and how long a fist is out
    // How long one that was asked for may take to come on. In the simulator on 26 December 2026 the kick was not there after 0.6 s.
    constexpr std::uint64_t kComesMs = core::ThrownFist::kLongestMs;
    constexpr float kKicksFor = .8f;         // seconds: after that the kick has hit, or nobody
    constexpr float kOver = 5;               // seconds: the game has not left yet
    const auto ask = [&](std::uint8_t step) {
        decima::RowTo(state, player, tables, step);
        blow_ = decima::ReadBlow(state, player, tables);
    };
    const auto have = [&](std::uint8_t step, bool quiet) {
        ask(step);
        asked_ = Asked{now, thrown_.at(), step, quiet};
        last_.row = step;
        ++row_asked_[step >= decima::kKickStep];
    };
    if (third_ && third_ == thrown_.at() && told_ && blow.glove && !thrown_.agreed() && (cut_ != third_ || blow.age >= kOver)) {
        // The row of the power glove has no kick. It ends here, and the button begins that of the bare hands, see Kicks.
        cut_ = third_;
        if (asked_) ask(blow.step), asked_.reset();
        decima::SetBlowAge(state, player, tables, decima::kBlowOver);
        fighting_.reset();
        lost_ = 0, ended_ = false;
        return true;
    }
    const auto kick = std::max(decima::kKickStep, static_cast<std::uint8_t>(blow.step + 1));  // the later ones are kicks too
    if (!blow.step && !blow.wanted) quiet_ = false;
    if (asked_ && blow.wanted != asked_->to && blow.step != asked_->to) asked_.reset();  // the game has begun another row, and not gone on from it
    if (third_ != thrown_.at() || !told_ || last_.crate || blow.glove || (kicked_ != third_ && blow.last < kick)) third_ = 0;
    if (asked_ && blow.step == asked_->to) {  // a new blow, with an age of its own
        if (asked_->fist == thrown_.at() && last_.row) last_.row_ms = now - asked_->at;
        ++row_came_[asked_->to >= decima::kKickStep];
        quiet_ = asked_->quiet;
        lost_ = 0, ended_ = false;
        asked_.reset();
    } else if (asked_ && (now - asked_->at > kComesMs || (!third_ && thrown_.Side(now) && !thrown_.agreed()))) {
        // It does not come, or another fist is there, which need not wait for it.
        ask(blow.step);
        asked_.reset();
    }
    if (third_ && kicked_ != third_) {
        if (asked_ || !blow.waits || thrown_.agreed()) {  // the last: the game has begun its row for this very punch
            kicked_ = third_;
            if (!thrown_.agreed()) ++blows_;  // else the game has begun its row for this punch, and that counts
            have(kick, false);
            thrown_.Agree(now);
        } else if (now - thrown_.at() > kOpensMs) third_ = 0;  // it is a fist like any other
    } else if (third_ && !asked_ && blow.step < decima::kKickStep) third_ = 0;
    else if (third_ && !asked_ && blow.age > kKicksFor) thrown_.Land(now);
    if (!third_ && !asked_ && !next_ && told_ && !last_.crate && last_.again && !last_.lent && stepped_ != thrown_.at() && ForSomebody() &&
        (!thrown_.Side(now) || now - thrown_.at() > kOpensMs) && !blow.step && !blow.wanted && blow.last && !blow.waits) {
        stepped_ = thrown_.at();
        have(1, last_.by_fist > 0);
        thrown_.Land(now);  // from here on it is the limb of the animation
    }
    return third_ != 0;
}

bool FistBlows::Afresh() const {
    return blow_ && !blow_->crate && blow_->step == blow_->wanted && (Single() ? in_vain_ != thrown_.at() : blow_->waits);
}

bool FistBlows::Lendable(std::uint64_t now) const {
    const auto* how = lend_.load();
    const double when = how ? how->load() : 0;
    if (!told_ || last_.crate || !(when > 0) || !thrown_.Side(now) || now - hands_.at > kFreshMs || !hands_.knuckles[*told_]) return false;
    constexpr std::uint64_t kLooksMs = 100;  // one that has come late still looks along its way
    if (lent_ == thrown_.at()) return now - thrown_.at() <= core::ThrownFist::kLastsMs + kLooksMs;
    if (refused_ == thrown_.at() && !hands_.hurt) return false;
    return !thrown_.agreed() && in_vain_ != thrown_.at() && now - thrown_.at() <= core::ThrownFist::kLastsMs && (hands_.hurt || when >= 2);
}

bool FistBlows::Lends(std::uint64_t now) {
    const std::lock_guard lock(lock_);
    if (next_ && lent_ == thrown_.at() && !thrown_.Side(now)) TakeNext();
    return Lendable(now);
}

bool FistBlows::MayYet(std::uint64_t now) const {
    const auto* how = lend_.load();
    return told_ && !last_.crate && how && how->load() >= 2 && thrown_.Side(now) && !thrown_.agreed() && lent_ != thrown_.at() && refused_ != thrown_.at() &&
           in_vain_ != thrown_.at() && now - std::min(now, thrown_.at()) < kTriesMs;
}

void FistBlows::GiveUp(std::uint64_t now) {
    if (told_ && !hands_.hurt && lent_ != thrown_.at() && now - std::min(now, thrown_.at()) >= kTriesMs) refused_ = thrown_.at();
}

void FistBlows::Refuse(std::uint64_t now) {
    const std::lock_guard lock(lock_);
    GiveUp(now);
}

void FistBlows::Update(std::uint64_t now, void* state, std::uintptr_t player, const decima::MeleeTables& tables,
                       const std::function<void()>& update, bool lent) {
    const auto before = decima::ReadBlow(state, player, tables);
    if (lent && (!before || before->crate || before->step != 0 || before->wanted != 0)) return;
    if (!before || (before->crate && !Crates())) return update();  // somebody else's, or not as this build has it, or left to the game
    std::optional<Window> window;
    std::optional<decima::BlowAgain> again;
    std::size_t side = 0;
    {
        const std::lock_guard lock(lock_);
        if (!lent) fighting_ = now;
        const bool single = (Single() || lent) && !before->crate;
        // One more when the game agrees to the next blow, and when a new row begins at the same step. The age that goes back
        // as the animation of the next blow comes on is still that blow.
        const bool same = blow_ && blow_->wanted == before->wanted;
        const auto pressed = [&] { return std::max(std::min(now, thrown_.at()), now - std::min(now, kButtonMs)); };
        // Whom the last blow has hit cannot be hit again before this one, so the way that was looked along in vain counts anew.
        if (lent) {
            // The game has agreed to nothing. A fist that could not have it before the hand is posed there waits for the game.
            if (lent_ != thrown_.at() && !(thrown_.Side(now) && hands_.knuckles[*told_] && decima::FistWindow::Posed(player, *told_, *hands_.knuckles[*told_]))) return;
        } else if (!same || (blow_->step == blow_->wanted && before->age < blow_->age)) {
            if (!same && blow_ && before->wanted > blow_->wanted && told_ && thrown_.agreed() && !next_) {
                for (auto* outcome : {&all_, &last_}) ++outcome->unasked;
                last_.unasked_ms = now - thrown_.at(), last_.button = before->button;
            }
            ++blows_;
            lost_ = 0, ended_ = false;
            if (next_ && (on_ || !thrown_.Side(pressed()))) TakeNext();
            // It is for the punch whose button it read, also when that one has just ended since. The game has one for a fist and another for
            // a crate.
            if (last_.crate == before->crate) thrown_.Agree(pressed());
            if (told_ && thrown_.agreed()) decima::SpendPress(state, player, tables);  // the button that the headset's side holds a little longer is not for one more
            on_ = false;
            followed_.fill(thrown_.at() - std::min(thrown_.at(), kStrokeMs));
        } else if (next_ && (single || before->waits) && !thrown_.Side(now)) TakeNext();  // it need not wait for the row
        blow_ = before;
        if (lent) lost_ = 0;
        ended_ |= lost_ > 0 && before->ends;
        // The game empties the list as the animation of another blow comes on, and not when it agrees to that blow.
        if (met_ && std::ranges::find(before->hits, met_->who) == before->hits.end()) met_.reset();
        following_ = {};
        following_.state = state, following_.player = player, following_.tables = &tables, following_.now = now;
        following_.before = before->hits, following_.lent = lent;
        if (met_) following_.met = met_, following_.plugin = met_->plugin;
        const bool kick = !lent && !before->crate && Combo() > 0 && RowGoesOn(now, state, player, tables, *before);
        const auto thrown = last_.crate == before->crate && !kick ? thrown_.Side(now) : std::nullopt;
        side = thrown.value_or(0);
        if (lent && before->glove && thrown && hands_.player == player) following_.glove_hand = *thrown;
        if (thrown && !before->crate && !thrown_.agreed() && in_vain_ != thrown_.at() && hands_.player == player) again = decima::BlowAgain::Begin(state, player, tables, single);
        // The button that this punch may still hold down asks for no other blow.
        if (single && told_ && now - std::min(now, thrown_.at()) <= core::ThrownFist::kLastsMs) decima::SpendPress(state, player, tables);
        // The fist has had its time. Until then the next one finds the game still in its row, and hits at once.
        if (lost_ > 0 && !again && !next_ && !asked_ &&
            now - std::min(now, thrown_.at()) > core::ThrownFist::kLastsMs) {
            blow_->age = ended_ ? decima::kBlowOver : before->age + lost_;
            decima::SetBlowAge(state, player, tables, blow_->age);
            if (ended_) fighting_.reset();  // the next one needs the button
            lost_ = 0, ended_ = false;
        }
        if (thrown && !again && hands_.player == player && now - hands_.at <= kFreshMs && hands_.knuckles[side]) {
            auto why = Window::Refusal::None;
            window = Window::Open(state, player, side, *hands_.knuckles[side], tables, why);
            for (auto* outcome : {&all_, &last_}) ++(window ? outcome->sweeps : outcome->refused[static_cast<std::size_t>(why)]);
            if (window) {
                on_ = thrown_.agreed();
                const auto& way = ways_[side];
                following_.plugin = window->plugin(), following_.from = followed_, following_.crate = before->crate;
                following_.ended = now - thrown_.at() > kOutMs || !way.GoesOut(thrown_.at());
                following_.from[0] = std::max(followed_[0], way.Leaves(thrown_.at()));
                following_.out = From(InWorld(hands_.body, {}), InWorld(hands_.body, way.Stroke(thrown_.at())));
                const auto oldest = std::min(followed_[0], followed_[1]);
                for (std::size_t i = 0; i < way.count; ++i)
                    // From the last point already seen, so that no gap is left, and where the fist is now even at rest.
                    if (i + 1 == way.count || way.steps[i + 1].at > oldest) {
                        auto& step = following_.steps[following_.count++] = WithHim(way.steps[i]);
                        step.at = std::max(step.at, oldest);  // he may have rested there for long
                        step.way = way.Heading(i);
                    }
            }
        } else if (quiet_ && !again) following_.plugin = before->plugin, following_.quiet = true;
    }
    update();
    const auto after = decima::ReadBlow(state, player, tables);
    if (window) window->Close();
    const auto followed = std::exchange(following_, {});

    const std::lock_guard lock(lock_);
    if (lent) blow_.reset();  // the next row of the game is a new one
    if (again && again->End() && after) {
        ++blows_;
        if (!lent) lost_ += before->age;
        else lent_ = thrown_.at(), ++all_.lent, ++last_.lent;
        thrown_.Agree(now);
        on_ = true;
        for (auto* outcome : {&all_, &last_}) ++outcome->again;
        quiet_ = false;
        followed_.fill(thrown_.at() - std::min(thrown_.at(), kStrokeMs));
        met_.reset();
        if (!lent) blow_ = decima::ReadBlow(state, player, tables);
        return;
    }
    if (again) in_vain_ = thrown_.at();
    if (followed.count && followed.looks) followed_ = {followed.now, followed.ended ? followed.now : followed_[1]};
    for (auto* outcome : {&all_, &last_}) outcome->looks += followed.looks;
    met_ = followed.met;
    // Its fist is home and has touched nobody. The other one may still use this blow.
    if (next_ && on_ && followed.ended && !followed.met) TakeNext();
    if (followed.spared && !last_.spared) last_.spared = followed.spared;
    if (followed.denied) all_.denied = last_.denied = followed.denied;
    if (followed.thing) {
        last_.thing = followed.thing;
        ++touches_[side];
    }
    if (followed.met && !followed.met->body) {
        // Nobody has it, and the fist is home again. The rest of the blow is the game's own, and needs the limb of its animation.
        if (followed.ended) thrown_.Land(now);
        return;
    }
    if (!after || !decima::NewHits(before->hits, after->hits)) return;
    const bool by_fist = window && !(followed.turned && !followed.count);
    for (auto* outcome : {&all_, &last_}) ++(by_fist ? outcome->by_fist : outcome->by_game);
    if (followed.landed) last_.touch = followed.touch, last_.behind = followed.behind, last_.on = followed.on, last_.turned = followed.turned;
    if (by_fist) {
        all_.after_ms = last_.after_ms = thrown_.Land(now);
        last_.past_ms = followed.past;
        last_.size = followed.size;
        if (followed.past) last_.at = hands_.body.Point(followed.hit);
        if (!followed.thing) ++touches_[side];  // the limb is still that of the animation when the first look of a blow hits
    } else if (after->hand && !followed.turned) ++touches_[*after->hand];
    else if (third_ && third_ == thrown_.at()) all_.after_ms = last_.after_ms = thrown_.Land(now);  // the kick
}

// Hits whoever is there. True once that is a body: what somebody carries is hit as well, but the punch is not over with it.
bool FistBlows::Strikes(Following& f, Glance glance, const Step& step, const Look& look) const {
    const auto spare = f.before;
    glance.aim.spare = spare;
    if (f.met) glance.aim.met = WithHim(f.met->at).place;
    const auto touch = look(glance);
    ++f.looks;
    const auto after = decima::ReadBlow(f.state, f.player, *f.tables);
    if (!after || !decima::NewHits(spare, after->hits)) {
        if (touch && touch->denied) f.denied = touch;
        return false;
    }
    f.before = after->hits;
    const auto fresh = std::ranges::find_if(after->hits, [&](std::uint64_t who) { return std::ranges::find(spare, who) == spare.end(); });
    const auto listed = hands_.enemies.who.begin() + static_cast<std::ptrdiff_t>(hands_.enemies.count);
    if (touch && touch->Thing() && std::find(hands_.enemies.who.begin(), listed, touch->who) == listed) {
        if (f.met) return false;
        f.thing = touch;
        f.met = Met{f.plugin, touch->who, false, step};
        const auto his = Beside(step.place, kCarriesM);
        f.met->at.who = his ? hands_.enemies.who[*his] : 0;
        if (his) f.met->at.him = hands_.enemies.at[*his];
        return false;
    }
    f.landed = true;
    f.past = f.now - std::min(f.now, step.at);
    f.size = glance.size, f.hit = step.place, f.touch = touch;
    f.met = Met{f.plugin, touch && std::ranges::find(after->hits, touch->who) != after->hits.end() ? touch->who : *fresh, true, step};
    return true;
}

// From the thing that the fist met, or from where the stroke came nearest to him since, on to the middle of whoever carries it.
bool FistBlows::LookBehind(Following& f, const Look& look) const {
    const auto him = static_cast<std::size_t>(std::ranges::find(hands_.enemies.who, f.met->at.who) - hands_.enemies.who.begin());
    if (!f.met->at.who || him >= hands_.enemies.count) return false;
    auto step = WithHim(f.met->at);
    const auto& his = hands_.enemies.at[him];
    for (std::size_t i = 0; i < f.count; ++i)
        if (f.steps[i].at > step.at && Level(f.steps[i].place, his) < Level(step.place, his)) step = f.steps[i];
    f.behind = LookTo(f, step, him, look);
    return f.behind.has_value();
}

std::optional<float> FistBlows::LookTo(Following& f, Step step, std::size_t him, const Look& look) const {
    constexpr float kApart = .12f;
    const auto from = step.place;
    const auto to = From(from, hands_.enemies.at[him]);
    const float whole = std::hypot(to.x, to.y);
    const int parts = std::max(1, static_cast<int>(std::ceil(whole / kApart)));
    for (int part = 0; part <= parts; ++part) {
        const float share = static_cast<float>(part) / static_cast<float>(parts);
        step.place = {from[0] + to.x * share, from[1] + to.y * share, from[2]};
        if (Strikes(f, {step.place, step.way, 1, {{}, hands_.enemies.who[him]}}, step, look)) return whole * share;
    }
    return {};
}

// In place of the step that a blow of the game takes up to its target: from where the fist came nearest to an enemy, on to him. Only for
// one who is ahead of the player's body and on the way that the stroke went: who stands nearer beside it is not whom he strikes at. A
// stroke too short on the level to tell, as from below, has the body's word alone. Never through a wall, which the game itself looks for.
bool FistBlows::LookOn(Following& f, const Look& look) const {
    constexpr float kFloor = 1.6f, kTells = .1f;  // metres: another floor, and the shortest stroke that says where it went
    const auto ahead = [](core::Vec3 a, core::Vec3 b) { return a.x * b.x + a.y * b.y >= .5f * std::hypot(a.x, a.y) * std::hypot(b.x, b.y); };  // 60 degrees
    const bool tells = std::hypot(f.out.x, f.out.y) >= kTells;
    const auto* cm = reach_.load();
    float within = cm ? static_cast<float>(cm->load()) / 100 : 0;
    const auto& body = hands_.body.position;
    std::optional<std::pair<std::size_t, std::size_t>> best;
    for (std::size_t him = 0; within > 0 && him < hands_.enemies.count; ++him) {
        const auto& his = hands_.enemies.at[him];
        const auto to = From(body, his);
        if (!(std::abs(to.z) <= kFloor)) continue;
        for (std::size_t i = 0; i < f.count; ++i) {
            const auto& fist = f.steps[i].place;
            const float away = Level(fist, his);
            if (away <= within && ahead(to, From(body, fist)) && (!tells || ahead(From(fist, his), f.out))) within = away, best = std::pair{i, him};
        }
    }
    if (best) f.on = LookTo(f, f.steps[best->first], best->second, look);
    return f.on.has_value();
}

// With one size, along the way since `from`, oldest first. True when somebody was hit.
bool FistBlows::LookAlong(Following& f, std::uint64_t from, const Size& size, const Look& look) const {
    const auto touches = [&](const Step& step) {
        const bool met = f.met.has_value();
        return Strikes(f, {step.place, step.way, size.share}, step, look) || (!met && f.met && LookBehind(f, look));
    };
    if (f.count == 1) return touches(f.steps[0]);
    bool first = true;
    for (std::size_t i = 0; i + 1 < f.count; ++i) {
        const auto& a = f.steps[i];
        const auto& b = f.steps[i + 1];
        if (i + 2 < f.count && b.at <= from) continue;
        const auto apart = From(a.place, b.place);
        const int parts = std::max(1, static_cast<int>(std::ceil(core::Length(apart) / size.step)));
        for (int part = std::exchange(first, false) ? 0 : 1; part <= parts; ++part) {
            const float at = static_cast<float>(part) / static_cast<float>(parts);
            Step step{a.at + static_cast<std::uint64_t>(at * static_cast<float>(b.at - a.at)), a.place};
            step.place[0] += apart.x * at, step.place[1] += apart.y * at, step.place[2] += apart.z * at;
            step.way = a.way;
            if (touches(step)) return true;
        }
    }
    return false;
}

bool FistBlows::Follow(const void* asker, const Place& own, float radius, const Look& look) {
    auto& f = following_;
    if (!f.plugin || !asker || reinterpret_cast<std::uintptr_t>(asker) != f.plugin) return false;
    if (f.quiet) return true;
    if (f.met && f.met->body) {  // he has had this blow
        if (!f.count && !f.spared) f.spared = look({own, {}, 1, {}, false});
        return true;
    }
    if (f.count) {
        if (f.looks) return false;  // once for each update
        for (std::size_t i = 0; i < (f.crate ? kCrateSizes.size() : kSizes.size()); ++i) {
            if (i && !f.ended) return true;  // the fist may still meet him: the game's wide sphere would name another part
            const auto size = f.crate ? Size{kCrateSizes[i].share / radius, kCrateSizes[i].step} : kSizes[i];
            if (LookAlong(f, f.from[i ? 1 : 0], size, look)) return true;
        }
        if (f.met && LookBehind(f, look)) return true;
        if (!f.met && f.lent && LookOn(f, look)) return true;
    }
    if (!f.met) return false;
    f.turned = Strikes(f, {own}, {f.now, own}, look);  // the game finds him where it always would, but he was met at the thing
    return true;
}

void FistBlows::Began(std::uint64_t at, std::uint8_t move) {
    const std::lock_guard lock(lock_);
    if (told_ && at >= thrown_.at() && (at - thrown_.at() <= core::ThrownFist::kLastsMs || thrown_.Side(at)) && !last_.move) last_.move = move;
}

bool FistBlows::Thrown(std::uint64_t now) const {
    const std::lock_guard lock(lock_);
    return thrown_.Side(now).has_value();
}

void FistBlows::Leans(float lean) {
    const std::lock_guard lock(lock_);
    if (told_) last_.lean = std::max(last_.lean, std::abs(lean));
}

void FistBlows::Forget() {
    const std::lock_guard lock(lock_);
    hands_ = {};
    thrown_ = {};
    next_.reset();
    ways_ = {};
    stands_ = 0;
    fighting_.reset();
    met_.reset();
    lost_ = 0, ended_ = false;
    lent_ = refused_ = third_ = cut_ = 0;
    row_.Forget();
    asked_.reset();
    quiet_ = false;
}

std::string FistBlows::Outcome::Text() const {
    constexpr std::array kReasons{"none", "state", "step", "joint", "away"};
    core::Json text, why;
    if (missed) text.Add("missed", missed);
    if (crate) text.Add("crate", true);
    text.Add("sweeps", sweeps).Add("by_fist", by_fist).Add("by_game", by_game);
    if (after_ms) text.Add("after_ms", *after_ms);
    text.Add("looks", looks);
    if (past_ms) text.Add("past_ms", *past_ms).Add("size", size);
    if (at) text.Add("right_cm", std::lround(at->x * 100)).Add("ahead_cm", std::lround(at->y * 100)).Add("up_cm", std::lround(at->z * 100));
    if (thing) text.Add("thing", thing->Kind()).Add("thing_parts", thing->body->parts);
    if (again) text.Add("again", again);
    if (lent) text.Add("lent", lent);
    if (row) text.Add("row", *row);
    if (row_ms) text.Add("row_ms", *row_ms);
    if (unasked) text.Add("unasked", unasked);
    if (unasked_ms) text.Add("unasked_ms", unasked_ms);
    if (button) text.Add("button_ms", std::lround(*button * 1000));
    if (hurt) text.Add("hurt", true);
    if (behind) text.Add("behind_cm", std::lround(*behind * 100));
    if (on) text.Add("on_cm", std::lround(*on * 100));
    if (turned) text.Add("turned", true);
    if (spared) text.Add("own_kind", spared->Kind()).Add("own_part", spared->part);
    if (denied) text.Add("denied_kind", denied->Kind());
    if (touch) {
        text.Add("kind", touch->Kind()).Add("part", touch->part);
        if (touch->beside) text.Add("beside_cm", std::lround(*touch->beside * 100));
        if (touch->below) text.Add("below_cm", std::lround(*touch->below * 100));
        if (touch->angle) text.Add("angle", std::lround(*touch->angle));
        if (touch->body) text.Add("parts", touch->body->parts).Add("near", touch->body->around).Add("tall_cm", std::lround(touch->body->tall * 100));
    }
    if (move) text.Add("move", *move);
    if (gap) text.Add("gap_cm", std::lround(*gap * 100));
    if (meets) text.Add("meets_ms", *meets);
    if (lean >= .005f) text.Add("lean_pct", std::lround(lean * 100));
    for (std::size_t i = 1; i < kReasons.size(); ++i)
        if (refused[i]) why.Add(kReasons[i], refused[i]);
    return text.Raw("refused", why.Text()).Text();
}

void FistBlows::TakeNext() {
    // It waited its turn, as in any row. But if the one before had no blow there is no row: it waited for the end of the hit alone.
    const bool row = !next_->outcome.hurt || on_ || thrown_.agreed();
    Take(*std::exchange(next_, std::nullopt), row);
}

void FistBlows::Take(const Punch& punch, bool row) {
    Close();
    thrown_.Throw(punch.at, punch.side, row, punch.until);
    followed_.fill(punch.at - std::min(punch.at, kStrokeMs));
    last_ = punch.outcome;
    told_ = punch.side;
    third_ = punch.third ? punch.at : 0;
    on_ = false;
}

// A headset session is read from the log afterwards: one line for each punch, once nothing more can come of it.
void FistBlows::Close() {
    if (!told_) return;
    if (!last_.missed) last_.missed = Missed();
    Tell({thrown_.at(), *std::exchange(told_, std::nullopt), 0, last_});
}

const char* FistBlows::Missed() const {
    using Refusal = decima::FistWindow::Refusal;
    const auto refused = [&](Refusal why) { return last_.refused[static_cast<std::size_t>(why)] > 0; };
    if (last_.by_fist || (last_.by_game && last_.row >= decima::kKickStep && last_.row_ms)) return nullptr;
    if (last_.by_game) return "only the game's own arm hit";
    constexpr unsigned kCombo = 1, kCrate = 2, kGloveCombo = 10;
    if (last_.move && (last_.crate ? *last_.move != kCrate : *last_.move != kCombo && *last_.move != kGloveCombo)) return "the game began another move";
    if (on_ || last_.looks) return "the fist touched nobody";
    if (refused(Refusal::Joint) || refused(Refusal::Away)) return "the drawn hand was elsewhere";
    if (thrown_.agreed() || refused(Refusal::Step)) return "the blow before it had not ended";
    return "the game began no blow";
}

void FistBlows::Tell(const Punch& punch) {
    if (all_.thrown <= 300) lines_.push_back(std::string("fists: ") + (punch.side ? "right " : "left ") + punch.outcome.Text());
}

std::string FistBlows::Status(std::uint64_t now) const {
    const std::lock_guard lock(lock_);
    core::Json reply;
    reply.Add("ok", true).Add("thrown", all_.thrown).Raw("all", all_.Text());
    // How often the row was to go on to its second blow and to the kick, and how often that came on.
    reply.Add("steps_asked", row_asked_[0]).Add("steps_came", row_came_[0]).Add("kicks_asked", row_asked_[1]).Add("kicks_came", row_came_[1]);
    if (hands_.listed && now - hands_.at <= kFreshMs) {
        reply.Add("enemies", *hands_.listed).Add("in_reach", hands_.in_reach).Add("hurt", hands_.hurt);
        constexpr float kAnywhere = 1000;  // metres
        if (const auto i = Beside(hands_.body.position, kAnywhere)) {
            const auto& at = hands_.enemies.at[*i];
            char text[96];
            std::snprintf(text, sizeof text, "[%.2f, %.2f, %.2f]", at[0], at[1], at[2]);
            reply.Raw("nearest", text);  // in the world, for a trial that goes up to him
        }
    }
    return reply.Text();
}

}  // namespace ds2
