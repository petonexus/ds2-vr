// The part of the panel that compares the forms of the picture (ds2/picture_form.h): the group of the settings, and the strip low in the
// view that takes the place of the whole panel while he looks at one place of the world. The render scale has the same strip.
#include <algorithm>
#include <string>
#include <utility>

#include "ds2/panel.h"
#include "ds2/panel_copy.h"
#include "ds2/player_fit.h"

namespace ds2 {
namespace {

constexpr std::size_t kGroup = 4;  // after those of the fit

std::string DevRates(unsigned pairs, unsigned hz, core::UiLanguage language) {
    return (pairs ? std::to_string(pairs) : "--") +
           core::UiText(language, " real pairs/s  ·  OpenXR ", " pares reais/s  ·  OpenXR ") +
           (hz ? std::to_string(hz) : "--") + " Hz";
}

bool Same(const PictureNow& a, const PictureNow& b) {
    return a.offered == b.offered && a.changing == b.changing && a.both == b.both && a.full == b.full && a.room == b.room && a.pairs == b.pairs && a.card == b.card && a.drawn == b.drawn &&
           a.ofxr_loaded == b.ofxr_loaded && a.pico_limit == b.pico_limit &&
           a.drawn_px == b.drawn_px && a.measured_px == b.measured_px && a.measured_single == b.measured_single &&
           a.dlss_px == b.dlss_px && a.headset_px == b.headset_px;
}

// Why larger eyes are not to be had, and what he can do about it. The number shows how far off they are.
struct Reason {
    std::string why, helps;  // without help it comes by itself
    std::string All(core::UiLanguage language) const { return why + (helps.empty() ? "" : std::string(core::UiText(language, ". To help, ", ". Para ajudar, ")) + helps); }
};
Reason WhyNot(const WholeNeeds& room, core::UiLanguage language) {
    const auto tr = [language](const char* en, const char* pt) { return std::string(core::UiText(language, en, pt)); };
    if (room.build_failed) return {EyeBuildWarning(language), tr("switch profiles and back", "troque de perfil e volte")};
    if (room.refused) return {tr("the card refused it", "a placa recusou"), tr("open the game again", "abra o jogo de novo")};
    if (room.free >= room.needs) return {tr("there is room again, it comes back soon", "já cabe de novo, volta logo"), {}};
    return {tr("", "faltam ") + std::to_string(room.needs - room.free) + tr(" MB short on the card", " MB na placa"), tr("close other programs", "feche outros programas")};
}
bool Off(const PictureNow& now) { return now.room.build_failed || (now.full && !now.changing); }
std::string NotOn(const Reason& reason, core::UiLanguage language) { return std::string(core::UiText(language, "Not on: ", "Não ligou: ")) + reason.All(language); }

std::string InputSize(const PictureNow& now, core::UiLanguage language) {
    auto size = RenderSize(now, language);
    if (size.empty() || now.measured_single[0]) return size;
    return std::string(core::UiText(language, "Each eye: ", "Cada olho: ")) + size;
}

// The group and what the strip says, in `view`. Without anything to compare the view is what it is without them.
void Offer(render::PanelView& view, const PictureNow& now, PictureForm form, core::UiLanguage language) {
    if (view.groups.size() > kGroup) view.groups.resize(kGroup);
    view.compare = {};
    if (!now.offered) return;
    const auto tr = [language](const char* en, const char* pt) { return std::string(core::UiText(language, en, pt)); };
    auto& compare = view.compare;
    compare.group = view.groups.size();
    view.groups.push_back({tr("Compare picture", "Comparar imagem"), render::PanelSign::Compare});
    const bool off = Off(now);  // the form that he chose is not to be had
    const auto reason = WhyNot(now.room, language);
    for (const auto each : kPictureForms) {
        if (each == form) compare.now = compare.forms.size();
        const auto words = FormWords(each, language);
        compare.forms.push_back({std::string(words.label), off && each == form ? NotOn(reason, language) : std::string(words.hint)});
    }
    if (now.room.build_failed) {
        compare.facts = {reason.why};
    } else if (off) {
        compare.facts = {tr("Balanced for now", "Balanced por enquanto"), reason.why};
    } else {
        compare.facts.push_back(std::to_string(now.pairs) + tr(" real pairs/s", " pares reais/s"));
        if (now.card >= 0) compare.facts.push_back(tr("card ", "placa ") + std::to_string(now.card) + " %");
        if (now.drawn > 0) compare.facts.push_back(tr("drawn at ", "desenho ") + std::to_string(now.drawn) + " %");
    }
    if (now.changing && !off) compare.state = tr("changing", "trocando");
    else if (off) compare.state = reason.helps;
    else if (now.both) compare.state = tr("two eyes now", "dois olhos agora");
    const auto pixels = [&](const std::array<unsigned, 2>& size, const std::string& before, const std::string& after) {
        if (!size[0]) return;
        compare.pixels.push_back((compare.pixels.empty() ? tr("Each eye: ", "Cada olho: ") : "") + before + std::to_string(size[0]) + " x " + std::to_string(size[1]) + after);
    };
    if (auto size = InputSize(now, language); !size.empty()) compare.pixels.push_back(std::move(size));
    pixels(now.dlss_px, "", tr(" after DLSS", " com o DLSS"));
    pixels(now.headset_px, "", tr(" in the headset", " no headset"));
}

render::PanelSetting IdeaSetting(core::Idea idea, std::size_t group, core::UiLanguage language) {
    const auto words = IdeaWords(idea, language);
    const std::string off = core::UiText(language, "Off", "Desligado"), on = core::UiText(language, "On", "Ligado");
    const bool holds = core::Ideas::On(idea);
    return {std::string(words.label), std::string(words.hint), holds ? on : off, holds, !holds, group, -1, off, on};
}

// The strip changes the setting `row`, and says of the picture what it changes in it. A scale waits for nothing.
void OfferSetting(render::PanelView& view, const PictureNow& now, std::size_t row, core::UiLanguage language) {
    const auto tr = [language](const char* en, const char* pt) { return std::string(core::UiText(language, en, pt)); };
    auto& compare = view.compare;
    compare.alone = row;
    compare.state.clear();
    compare.facts = {std::to_string(now.pairs) + tr(" real pairs/s", " pares reais/s")};
    if (now.card >= 0) compare.facts.push_back(tr("card ", "placa ") + std::to_string(now.card) + " %");
    if (auto size = InputSize(now, language); !size.empty()) compare.facts.push_back(std::move(size));
}

}  // namespace

void Panel::RefreshPicture() {
    if (!player_) view_.dev_rates = DevRates(picture_.pairs, HeadsetHz(period_ns_), fit_.language());
    Offer(view_, picture_, form_, fit_.language());
    if (alone_) OfferSetting(view_, picture_, *alone_, fit_.language());
    view_.compare.strip = comparing_;
    view_.compare.saved = saved_;
    view_.groups.push_back({"Experimental", render::PanelSign::Flask});
}

// What is new and still to be judged, each with Off and On (core/ideas.h). As the others, a row shows what the mod does now.
void Panel::OfferIdeas() {
    ideas_.clear();
    for (std::size_t i = 0; i < core::kIdeas.size(); ++i) {
        if (!core::kIdeas[i].row) continue;
        ideas_.push_back(static_cast<core::Idea>(i));
        view_.settings.push_back(IdeaSetting(ideas_.back(), kGroup + (picture_.offered ? 1 : 0), fit_.language()));
    }
}

void Panel::TurnIdea(core::Idea idea, bool on) {
    if (core::Ideas::On(idea) == on) return;
    core::Ideas::Turn(idea, on);
    Say(std::string(core::kIdeas[static_cast<std::size_t>(idea)].name) + (on ? ": on" : ": off"));
    Refresh();
}

void Panel::SetPicture(const PictureNow& now, std::int64_t period_ns, unsigned views, bool larger) {
    const std::lock_guard lock(lock_);
    const auto previous_period = period_ns_;
    period_ns_ = period_ns;
    views_sent_ = views;
    larger_ = larger;
    const auto form = CurrentPictureForm();  // a trial changes it without the panel
    if (form == form_ && Same(now, picture_)) {
        if (!player_ && open_ && previous_period != period_ns && HeadsetHz(previous_period) != HeadsetHz(period_ns))
            view_.dev_rates = DevRates(now.pairs, HeadsetHz(period_ns), fit_.language());
        return;
    }
    const bool update_hint = open_ && player_ &&
        (form != form_ || now.offered != picture_.offered || now.changing != picture_.changing || now.both != picture_.both ||
         now.ofxr_loaded != picture_.ofxr_loaded || now.pico_limit != picture_.pico_limit ||
         now.full != picture_.full || now.room.refused != picture_.room.refused || now.drawn_px != picture_.drawn_px ||
         now.room.build_failed != picture_.room.build_failed ||
         now.measured_px != picture_.measured_px || now.measured_single != picture_.measured_single ||
         (now.drawn > 0) != (picture_.drawn > 0));
    if (form != form_) saved_ = false;
    form_ = form;
    picture_ = now;
    if (update_hint) UpdatePlayerImage();
    if (!open_ || player_) return;  // a player has a simple choice of picture, without the live comparison
    if (!now.offered && comparing_ && !alone_) Compare(false);
    Refresh();
}

std::string Panel::FormTold() const {
    if (open_ && player_) return PlayerImageTold();
    const auto& compare = view_.compare;
    std::string told;
    for (const auto& fact : compare.facts) told += fact + " | ";
    told += compare.state + (compare.now < compare.forms.size() ? " | " + compare.forms[compare.now].hint : "");
    return told;
}

std::optional<PictureForm> Panel::TakeBest() {
    const std::lock_guard lock(lock_);
    return std::exchange(best_, std::nullopt);
}

bool Panel::comparing() const {
    const std::lock_guard lock(lock_);
    return open_ && comparing_;
}

// The strip in the place of the panel, or the panel again where it was. The plane goes there in the next frame, with the layout. What is
// down now is no press on the other one.
void Panel::Compare(bool strip, std::optional<std::size_t> alone) {
    comparing_ = strip;
    alone_ = alone;
    ui_.Show(ui_.Place());
    if (!strip) ui_.Appear();
    RefreshPicture();
}

void Panel::Choose(PictureForm form) {
    if (form == form_) return;
    form_ = form;
    saved_ = false;
    ChoosePictureForm(form_);
    Say("picture: " + std::string(PictureFormKey(form_)));
    Refresh();
}

// Every letter of the group and of the strip, in both languages: the letters of the other one would else be learned in a frame of the
// headset after he changes it.
void Panel::LayPicture() {
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui_.SetLanguage(language);
        for (const int state : {0, 1, 2, 3, 4, 5}) {
            auto view = view_;
            view.dev_rates = DevRates(1234567890, 120, language);
            Offer(view, {.offered = true, .changing = state == 0, .both = state == 1, .full = state >= 2, .room = {state == 4 ? 1234567890 : 90, 1234567890, state == 3, state == 5}, .pairs = 1234567890, .card = 100, .drawn = 100,
                         .drawn_px = {1234, 5678}, .dlss_px = {90, 90}, .headset_px = {90, 90}}, kPictureForms.front(), language);
            ui_.Frame({}, view);  // the name of the group, beside the others
            view.groups.clear();
            view.settings.clear();
            ui_.Frame({}, view);
            view.compare.strip = true;
            view.compare.saved = state != 0;
            for (std::size_t form = 0; form < kPictureForms.size(); ++form) {
                view.compare.now = form;
                ui_.Frame({}, view);
            }
        }
    }
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui_.SetLanguage(language);
        auto row = view_;
        row.groups.clear();
        for (std::size_t first = 0; first < ideas_.size(); first += 4) {
            row.settings.clear();
            for (std::size_t i = first; i < std::min(first + 4, ideas_.size()); ++i) row.settings.push_back(IdeaSetting(ideas_[i], 0, language));
            ui_.Frame({}, row);
        }
        auto view = view_;
        view.settings = {{std::string(FitWords(RenderScaleKey(), language).label), {}, "0123456789 %", true, true, 0, .5f}};
        OfferSetting(view, {.pairs = 1234567890, .card = 100, .drawn_px = {1234, 5678}}, 0, language);
        view.compare.strip = true;
        ui_.Frame({}, view);
    }
    ui_.SetLanguage(fit_.language());
    ui_.Show(render::PanelTab::Settings);
}

}  // namespace ds2
