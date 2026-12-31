#pragma once

#include "loader/identify.h"

namespace player {

// Only verified Manual/version.dll files from earlier Player packages. The label identifies the
// confirmation, never the file. Two R45 packages shipped the same bytes.
inline constexpr ds2vr::Build kPreviousPlayers[] = {
    {"R43 (47ee603ed)", 11513856, "dd47e723c1b468aabae6a232e3f4882ccfbcc924be5ad7a3bd60c63ff62051bf"},
    {"R44 (dcb376729)", 11520000, "26bc74476ebe7f1e2370555bf445faa030902968e5ef307628cd049fcd75bf7c"},
    {"R45 (47ef2cf79 / c599d334e)", 11525120, "3450aee7525d89113927e937f29b22093bfffff66b6a946d60e126442dc05ad5"},
    {"R45 (283e568d5)", 11549184, "acb41cf150fe961dad38ee97b9964be94fcce0e6f75b0aa8eebff844c2e2ec1a"},
    {"R45 (bc8a91c78)", 11551232, "99589f41e92abbb8955cc2a7d494ab17c225bdbbd8f1fbcacb6b23cd034f20ad"},
    {"R45 (6280264c0)", 11610112, "0fe2bf1594886b2683ff897dca2601490d15c2dbdd9fa99fba0de1e7be982ae4"},
    {"R46 (e01f505fc)", 11726848, "925c837f1b0f749643c47e8a807373596e442fd457a108f97001dbb71792cede"},
    {"R47 (aa9eb66)", 11733504, "48ab666ffdf0e6be41b8299aecd0dd8ae22ed916f3a794ac9ca76cadc3069fa3"},
    {"R47 Alpha 1 (a3d1e38)", 11735552, "6fb8302a1dd63f5193eb3c29e7886e2da51a3262be2dc80d000ad9284c63fbdf"},
    {"R47 (0a8155a)", 11763200, "b6222b2d0b2a5d2dabb84e80d23a3cdb827dcb9c86761e0f756b8fd4dafc32ff"},
    {"R47 (28fa465)", 11763200, "6ad0080ba2dd8116cca1ce49a30da185e0c43da797b907dd09e916f13805007d"},
    {"R47 Alpha 2 (60adcf0 / c9efc51)", 11763200, "a485282717b86a7550367cc8a976c18f95ebaa9dc93016cebc67b4e9d7df466c"},
    {"R47 Alpha 2 (40c0276)", 11763200, "517f5d8e6d6dae7ccaea72ac3a77536678a5cd0ed68d87514c7006463e43de49"},
    {"R47 Alpha 2 (dbcf53d)", 11770368, "c0b7eff0f43944bb1967be4d6a278cb51dbd8abb6d48a4687482c2a362f5daac"},
    {"R47 Alpha 2.1 (cc4c1e4)", 11770368, "17b8971124b7826a100ee9c1fe76ce9d0428f921696c7e5df4b6e803727ea280"},
    {"R47 Alpha 2.1 controller test (c6149c7)", 11774464, "3e87f153b9a975537bd44e7131134a7a1a9ffbc588abed2fae78abef804f81d4"},
    {"R47 Alpha 2.2 (28da782)", 11783168, "f69d2e91d1754a632380e08b847788fe93c3b2b34283b87817ddeac0a72a4341"},
    {"R47 Alpha 2.3 (ee74ae8)", 11787776, "c11446e6cea528c88ad63fd4759bfc0bca1f1c9a3c124ec4f1dc596633127b67"},
    {"R47 Alpha 2 preview (35e6e73)", 11846656, "1b42d4ed833970f4e7faafc4bbbb1f5c62dec95d224a73193f9c6d46f2f56773"},
    {"R47 Alpha 2.4 candidate (e9c15dd)", 11863552, "f434d179c70856bc6a26d8994a68e0f45b812981162a333b105a14c46773f1ef"},
    {"R47 Alpha 2.4 (4ba4ac5)", 11871744, "f304eaaac18efb18348bf1f68b89685b459201a5aa80d32a6206bbde3c07bf46"},
    {"R47 Alpha 2.5 (a565ff7)", 11875328, "1dbb41df438ea2039134f2d71069cffe29b91f8e4efbb12a7c0c53cad6ade30d"},
    {"R48 Alpha 3 candidate (d513745)", 11916800, "828f8f7f56c4b19d31a4568804539349cc9891e0cb0113afa88e2dc4078daa0f"},
    {"R48 Alpha 3 stereo test (4d1b8f7)", 11923968, "a4166113cc35ec850d8672e531cbc506c178afff40464e89c57b6981c22e6e0b"},
    {"R48 Alpha 3 PICO diagnosis (67583c4)", 11923968, "08c2a3a71deec4b3f0f84d71c419987edc60b28b857950f21208427a18afbc3e"},
    {"R48 Alpha 3 PICO recovery (1cfdf72)", 11928064, "37e5cab0e8d61226eaed1cd60ee3b724beddae7b1b7330d334d9c598151834a6"},
    {"R48 Alpha 3 arm calibration (36355c6)", 11931648, "e6d64bec2b8dddc2088da445e59ab475293b272a280a1d2d67797f3e1539b283"},
    {"R47 controls preview (2a88867)", 12000768, "804eb09f56ca98d8da49fb26d6678e0ef0e06344b0405c0440c52ee1ce6005ea"},
    {"R47 Alpha 2.6 (9d2d83c)", 12000768, "496f2777f9d7849c8bafa3327b5058f7df3b5762d30c714c3852ad589d31c4a6"},
    {"R48 Alpha 3 (e7e9974)", 12004864, "dd383372ed2bd5950fa6db627f1b491e207a8e18d74eddcf96c00530d44fe7c8"},
    {"R48 Alpha 3.1 (1de5609)", 12133888, "deacd13e91c5cec46dd0c6ab2e43f50d268475fd82d87ce9643cea863d99708f"},
};

// A confirmation must name exactly one DLL, even when two builds are the same size.
static_assert([] {
    for (const auto& entry : kPreviousPlayers) {
        if (entry.version.empty() || !entry.size || entry.sha256.size() != 64 ||
            entry.sha256.find_first_not_of("0123456789abcdef") != std::string_view::npos) return false;
        for (const auto& other : kPreviousPlayers) {
            if (&entry != &other && (entry.version == other.version || entry.sha256 == other.sha256)) return false;
        }
    }
    return true;
}());

}  // namespace player
