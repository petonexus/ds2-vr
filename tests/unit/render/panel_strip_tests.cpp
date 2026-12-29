// The strip that compares the forms of the picture, as it is drawn: one bar at the foot, nothing above it, every word whole.
#include "panel_ui_bench.h"

namespace {

constexpr float kTop = 666;

void Offer(render::PanelView& view, bool portuguese, std::size_t forms = 2) {
    view.groups = {{"First", render::PanelSign::View}, {portuguese ? "Comparar imagem" : "Compare picture", render::PanelSign::Compare}};
    auto& compare = view.compare;
    compare = {};
    compare.group = 1;
    for (std::size_t i = 0; i < forms; ++i)
        compare.forms.push_back(portuguese ? render::PanelCompare::Form{"Um olho (teste)", "Um olho desenhado por vez, mais leve para a placa. O mato pisca mais ao girar"}
                                           : render::PanelCompare::Form{"One eye (test)", "One eye drawn at a time, lighter for the card. Grass flickers more as you turn"});
    if (portuguese) compare.facts = {"30 imagens reais/s", "placa 100 %", "desenho 100 %"}, compare.state = "dois olhos agora";
    else compare.facts = {"30 real pictures/s", "card 100 %", "drawn at 100 %"}, compare.state = "two eyes now";
}

Box Reach(const render::PanelUi& ui) {
    Box box{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) box = {std::min(box[0], v.pos.x), std::min(box[1], v.pos.y), std::max(box[2], v.pos.x), std::max(box[3], v.pos.y)};
    return box;
}

void OnlyTheFoot() {
    Bench b;
    Offer(b.view, false);
    b.Settle();
    Check(Reach(b.ui)[1] < 2, "the whole panel fills the picture");
    b.view.compare.strip = true;
    b.ui.Appear();  // a strip that begins while the panel still unfolds
    b.Frame();
    const auto box = Reach(b.ui);
    Check(box[1] >= kTop - 1 && box[3] <= 801 && box[3] - box[1] < 800 / 5.f, "the strip draws a sixth of it, at the foot");
    PanelInput input;
    input.pointer = Point{640, 300};
    b.Frame(input);
    Check(Reach(b.ui)[1] >= kTop - 1, "and no pointer in the view above it");
    input.pointer = Point{640, 740};
    b.Frame(input);
    Check(Seen(b.ui, kCyan, {640, 740}, 20, true) > 0, "but one on the bar");
}

std::size_t Count(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](unsigned char c) { return c != ' ' && (c & 0xC0) != 0x80; }));
}

// Every letter is drawn, none is cut off with dots, and the figures end before the state begins.
void Whole() {
    for (const bool portuguese : {false, true}) {
        Bench b;
        b.ui.SetLanguage(portuguese ? core::UiLanguage::Portuguese : core::UiLanguage::English);
        Offer(b.view, portuguese, 4);
        const auto& compare = b.view.compare;
        b.view.compare.now = 3;
        b.view.compare.strip = true;
        b.Settle();
        const Box line{0, kTop, 1280, kTop + 54};
        const auto words = Letters(b.ui, kText, line), state = Letters(b.ui, kCyan, line);
        std::size_t wanted = Count(compare.forms[3].name);
        for (const auto& fact : compare.facts) wanted += Count(fact);
        Check(words.size() == wanted && state.size() == Count(compare.state), "the name, the figures and the state are whole");
        Check(!words.empty() && !state.empty() && words.back()[2] + 12 < state.front()[0] && state.back()[2] < 1270, "and stand apart on their line");
        // An arrow is two strokes, "< >" as good as any two letters.
        const std::pair<const char*, const char*> buttons[] = {{"compare.previous", portuguese ? "< > Anterior" : "< > Previous"}, {"compare.next", portuguese ? "Próxima < >" : "Next < >"},
            {"compare.best", portuguese ? "Esta é a melhor" : "This one is best"}, {"compare.back", portuguese ? "Voltar ao painel" : "Back to the panel"}};
        for (const auto& [button, does] : buttons) {
            const auto rect = b.ui.Rect(button);
            Check(rect && b.ui.FullyVisible(button) && (*rect)[1] > kTop + 50 && (*rect)[3] >= 56, button);
            if (rect) Check(Letters(b.ui, kText, {(*rect)[0], (*rect)[1], (*rect)[0] + (*rect)[2], (*rect)[1] + (*rect)[3]}).size() == Count(does), "says all that it does");
        }
    }
}

// Both input widths must fit beside the next launch ceiling and in the scale strip.
void SplitWidths() {
    for (const bool pt : {false, true}) {
        Bench b;
        b.ui.SetLanguage(pt ? core::UiLanguage::Portuguese : core::UiLanguage::English);
        b.view.groups = {{"Picture", render::PanelSign::Picture}};
        const std::string next = pt ? "Ao reabrir até 2048 x 2304" : "Next launch up to 2048 x 2304";
        const std::string measured = pt ? "Medição E 1520 / D 1512 x 1712" : "Measured L 1520 / R 1512 x 1712";
        const std::string label = pt ? "Escala de renderização" : "Render scale";
        b.view.settings = {{pt ? "Limite de saída por olho" : "Output limit per eye", next + "\n" + measured,
                            pt ? "Máxima" : "Maximum", true, false}};
        b.Settle();
        const auto less = b.ui.Rect("setting.0.less");
        Check(less.has_value(), "the output limit has a control");
        if (!less) continue;
        const float mid = (*less)[1] + (*less)[3] / 2;
        Check(Letters(b.ui, kTextDim, {328, mid - 57, (*less)[0] - 1, mid + 57}).size() == Count(next) + Count(measured),
              "the next ceiling and both measured widths are fully visible");
        b.view.settings = {{label, "", "85 %", true, true}};
        auto& bar = b.view.compare;
        bar.strip = true;
        bar.alone = 0;
        bar.facts = {pt ? "120 pares reais/s" : "120 real pairs/s", pt ? "placa 100 %" : "card 100 %",
                     (pt ? "Cada olho: " : "Each eye: ") + measured};
        b.Settle();
        std::size_t expected = Count(label);
        for (const auto& fact : bar.facts) expected += Count(fact);
        Check(Letters(b.ui, kText, {0, kTop, 1270, kTop + 54}).size() == expected,
              "the scale strip shows every character including the second eye and height");
    }
}

void Rounds() {
    Bench b;
    Offer(b.view, false, 4);
    b.view.compare.strip = true;
    b.Settle();
    Check(Is(b.Click("compare.previous"), Kind::Form, 3) && Is(b.Click("compare.next"), Kind::Form, 1), "from the first of four, back is the last");
    b.view.compare.now = 3;
    Check(Is(b.Click("compare.next"), Kind::Form, 0) && Is(b.Walk(1, 0), Kind::Form, 0) && Is(b.Walk(-1, 0), Kind::Form, 2), "after the last comes the first");
    Check(Is(b.Accept(), Kind::Best, 3) && Is(b.Click("compare.best"), Kind::Best, 3), "A and the laser mark the one in use");
    PanelInput input;
    input.pointer = b.Centre("compare.next");
    Check(Is(b.Accept(input), Kind::Best, 3), "A does so wherever the hand points");
    b.view.compare.saved = true;
    Check(b.Accept().empty() && b.Click("compare.best").empty(), "and once is enough");
    input = {};
    input.tab_step = 1;
    b.Frame(input);
    Check(b.ui.tab() == PanelTab::Settings, "a grip changes no tab under the strip");
    input = {};
    input.back = true;
    Check(Is(b.Frame(input), Kind::Whole, 0), "B asks for the panel");
}

// The pixels of one eye stand under the forms, whole: on one line, or on two when the plane is too narrow for them.
void Pixels() {
    Bench b;
    Offer(b.view, false);
    b.Settle();
    b.Click("group.1");
    const Box under{328, 484, 1240, 720};
    const auto count = [&] { return Letters(b.ui, kTextDim, under); };
    Check(count().empty(), "nothing stands there while no size is known");
    b.view.compare.pixels = {"Each eye: drawn 1432 x 1616", "1792 x 2016 after DLSS", "2688 x 2880 in the headset"};
    b.Settle();
    const auto all = count();
    Check(all.size() == 63, "every letter of the three sizes is drawn");
    const auto sizes = b.view.compare.pixels;
    Offer(b.view, false, 4);
    b.view.compare.pixels = sizes;
    b.Settle();
    Check(Letters(b.ui, kTextDim, {328, 710, 1240, 741}).size() == all.size() && b.ui.FullyVisible("compare.form.3"), "under four forms too, with no scrolling");
    Offer(b.view, false);
    b.view.compare.pixels = sizes;
    for (auto& part : b.view.compare.pixels) part += " 1234 x 5678 1234 x 5678";
    b.Settle();
    const auto long_ones = count();
    Check(long_ones.size() == all.size() + 3 * 18, "and of longer ones");
    float low = 0, high = 1e9f, right = 0;
    for (const auto& box : long_ones) low = std::max(low, box[3]), high = std::min(high, box[1]), right = std::max(right, box[2]);
    Check(low - high > 34 && right < 1230, "which take a second line, in letters of the same size");
}

// By the stick alone: from the first setting to the groups, down to the last, and there A, and A again.
void ByStick() {
    Bench b;
    Offer(b.view, false);
    b.Settle();
    b.Walk(-1, 0);
    b.Walk(0, -1);
    Check(b.Accept().empty() && b.ui.Rect("compare.start"), "A on the group shows the forms");
    Check(Is(b.Accept(), Kind::Compare, 0), "and the next A begins the strip");
}

void Group() {
    for (const bool portuguese : {false, true}) {
        Bench b;
        b.ui.SetLanguage(portuguese ? core::UiLanguage::Portuguese : core::UiLanguage::English);
        Offer(b.view, portuguese, 4);
        b.Settle();
        Check(!b.ui.Rect("compare.start"), "the forms stand in their own group");
        const auto rail = b.ui.Rect("group.1");
        Check(rail && !EndsInDots(Letters(b.ui, kTextDim, {(*rail)[0] + 70, (*rail)[1], (*rail)[0] + (*rail)[2], (*rail)[1] + (*rail)[3]}), 292, 60), "whose name is whole");
        b.Click("group.1");
        Check(b.ui.FullyVisible("compare.start") && b.ui.FullyVisible("compare.form.3"), "four forms and the strip fit without scrolling");
        Check(b.Click("compare.form.0").empty() && Is(b.Click("compare.form.2"), Kind::Form, 2), "only another form can be chosen");
        Check(Is(b.Click("compare.start"), Kind::Compare, 0), "and the strip begins there");
        b.Walk(0, -1);
        Check(Is(b.Accept(), Kind::Form, 1), "the stick walks the rows, and passes the one in use by");
    }
}

}  // namespace

int main() {
    OnlyTheFoot();
    Whole();
    SplitWidths();
    Rounds();
    Group();
    ByStick();
    Pixels();
    std::printf(g_failures ? "panel strip: %d checks failed\n" : "panel strip: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
