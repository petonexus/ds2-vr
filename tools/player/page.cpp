#include "app.h"

#include <windows.h>

#include <stdexcept>

#include "core/art_shapes.h"
#include "core/gesture_art.h"
#include "core/json.h"
#include "ds2/panel_copy.h"

namespace player {
namespace {

void Replace(std::string& page, std::string_view what, std::string_view with) {
    const auto at = page.find(what);
    if (at == page.npos) throw std::runtime_error("missing page section");
    page.replace(at, what.size(), with);
}

std::string Drawing(std::string_view name) {
    std::string shapes = "[";
    for (const auto& shape : core::ReadArt(core::ArtNamed(name))) {
        if (shapes.size() > 1) shapes += ",";
        std::string coords = "[";
        for (const auto& p : shape.at) {
            if (coords.size() > 1) coords += ",";
            coords += "[" + std::to_string(p.x) + "," + std::to_string(p.y) + "]";
        }
        shapes += core::Json().Add("type", static_cast<int>(shape.kind)).Add("ink", static_cast<int>(shape.ink))
            .Add("size", shape.size).Add("thick", shape.thick).Add("from", shape.from).Add("to", shape.to)
            .Add("wider", shape.wider).Raw("at", coords + "]").Text();
    }
    return shapes + "]";
}

}  // namespace

std::string_view Asset(int id) {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (!resource) throw std::runtime_error("resource");
    auto* data = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    const auto size = SizeofResource(nullptr, resource);
    if (!data || !size) throw std::runtime_error("resource");
    return {data, size};
}

std::string Page(std::string_view key, core::UiLanguage language) {
    // The same masthead, vector lettering, type and CSS as the development launcher. Its controls and script stay out.
    std::string html(Asset(102));
    Replace(html, "DS2 VR Developer Launcher</title>", "DS2 VR Player</title><link rel=\"icon\" href=\"visor.ico\">");
    Replace(html, "Death Stranding 2 VR</div>", "Death Stranding 2 VR · Player</div>");
    Replace(html, "{{TOKEN}}", key);
    Replace(html, "{{LANGUAGE}}", core::LanguageCode(language));
    Replace(html, "/*FONTS*/", R"(@font-face{font-family:'Barlow Condensed';src:url('light.ttf');font-weight:300}
@font-face{font-family:'Barlow Condensed';src:url('regular.ttf');font-weight:400}
@font-face{font-family:'Barlow Condensed';src:url('medium.ttf');font-weight:500})");
    Replace(html, "/*LOOK*/", std::string(Asset(103)) + "\n" + std::string(Asset(105)));
    html += Asset(104);
    html += "<script>";
    html += Asset(106);
    return html + "</script></body></html>";
}

std::string Controls(const core::Fit& fit) {
    std::string list = "[";
    for (const auto& original : core::VrControls()) {
        const auto row = ds2::ControlWords(original, fit.language(), fit.MenuBinding());
        std::string art = "[";
        for (const auto& name : ds2::ControlPictures(original.control, fit.MenuBinding())) {
            if (art.size() > 1) art += ",";
            art += Drawing(name);
        }
        if (list.size() > 1) list += ",";
        list += core::Json().Add("title", row.control).Add("text", original.world == core::kSituation ? "" : row.world)
            .Add("menu", original.menu == "Nothing" ? "" : row.menu).Raw("art", art + "]").Text();
    }
    return core::Json().Add("ok", true).Raw("controls", list + "]").Text();
}

}  // namespace player
