#include "core/gesture_art.h"

#include <algorithm>
#include <iterator>

#include "core/control_art.h"

namespace core {
namespace {

constexpr GestureArt kGestures[] = {
    {"Punch", "use side 1 -16 2; y line 11 36:50 58:46; over fist .36 26 -4; y line 4 82:28 90:22; y line 4 85:42 92:42; "
              "y line 4 82:56 90:62"},
    {"ThrowBox", "use palm .62 -20 14; use crate .4 26 -20; y line 5 40:46 52:38; y line 5 34:30 46:22; y line 5 52:62 64:52"},
    {"BackList", "use behind 1 -4 0; d box 32 40 56 58 4; y line 10 62:44 78:60; y line 10 78:60 64:72; over palm .32 6 28"},
    {"ShoveLoad", "use side 1 14 0; w box 10 30 40 62 5; d line 4 10:46 40:46; over palm .34 -23 32; use up .3 -38 26"},
    {"BoxFace", "use side 1 -18 4; d line 4 44:23 54:23; use crate .42 26 -20; y line 10 30:54 56:62; y line 10 56:62 68:46; "
                "over fist .28 24 4"},
    {"WristDown", "use arm .8 -2 -14; use down .56 22 26"},
    {"SlapGun", "use gun .92 0 16; over palm .5 4 -14; y line 5 28:16 34:24; y line 5 72:16 66:24"},
    {"LadderApart", "w line 7 20:42 76:42; w line 7 20:70 76:70; w line 6 36:42 36:70; w line 6 48:42 48:70; w line 6 60:42 60:70; "
                    "over fist .34 -29 8; over fist .34 29 8; use ahead .4 26 -30; flip ahead .4 -26 -30"},
    {"LadderTop", "use steps .82 -12 6; over fist .38 -12 -26; use down .56 30 0"},
    {"FarMark", "w ring 48 48 38 7; y poly 3 48:22 62:40 48:60 34:40; d disc 48 40 6; w line 5 30:70 66:70"},
    {"TwoPushes", "use side .9 -27 4; over palm .34 -2 -16; over palm .34 2 10; use ahead .34 28 -16; use ahead .34 32 10"},
    {"LowHand", "use front .92 -10 -8; y line 10 54:40 72:58; over palm .3 26 18; use gem .32 -2 36; use gem .26 38 36"},
    {"MapBoth", "use sheet .8 0 6; over fist .32 -20 6; over fist .32 20 6; use ahead .28 36 -32; flip ahead .28 -36 -32; "
                "y arc 48 40 30 5 -118 -62"},
    {"MapDrag", "use sheet .8 0 6; over fist .4 -8 8; use ahead .42 26 8"},
    {"BoardJump", "use front .72 0 8; y line 10 34:48 20:22; y line 10 62:48 76:22; over palm .26 -29 -32; over palm .26 29 -32; "
                  "w box 14 82 82 92 5; use up .3 -38 24; use up .3 38 24"},
    {"HeadTurn", "w disc 48 52 25; d box 22 42 74 62 6; w box 27 46 69 58 4; y arc 48 40 34 7 -150 -30; y poly 2 8:22 30:14 24:34; "
                 "y poly 2 88:22 66:14 72:34"},
    {"Panel", "w box 8 10 74 60 6; d line 5 18:24 50:24; d line 5 18:36 62:36; d box 18 44 38 52 2; d box 44 44 64 52 2; "
              "y line 4 62:74 40:50; over fist .36 24 30"},
    {"Notice", "w ring 48 48 40 6; w poly 2 26:62 40:38 50:54 58:44 70:62; y box 54 14 88 34 4; d line 4 61:21 81:21; "
               "d line 4 61:28 74:28"},
    {"Around", "w disc 48 48 12; d box 39 37 57 44 2; y ring 48 48 34 5; over front .34 0 -30; over front .34 -31 12; "
               "over front .34 31 12"},
    {"Door", "w poly 3 40:10 82:10 82:88 40:88; d box 48 18 74 88 2; use ahead .62 -14 4"},
    {"ToBody", "use front .84 18 2; use ahead .5 -26 0"},
    {"Fight", "use fist .5 -18 2; use fist .5 20 8; y line 5 10:20 18:28; y line 5 30:10 32:20; y line 5 84:22 76:30"},
    {"Magazine", "use gun .88 -2 -20; use magazine .4 -13 13; over fist .34 -14 28; y line 8 68:88 68:64; y poly 2 56:68 80:68 68:52"},
    {"HoldGun", "use gun .96 0 -20; over fist .42 12 0; y line 6 84:58 84:76; y poly 2 76:62 92:62 84:50; y poly 2 76:72 92:72 84:84"},
    {"GunAway", "use front .9 -20 0; use gun .46 20 8; over fist .32 7 12; y line 9 72:14 72:28; y poly 2 58:26 86:26 72:42"},
    {"Grenade", "use palm .62 -20 14; w disc 68 32 13; w box 62 12 74 22 2; y line 5 42:44 50:38; y line 5 38:30 48:24; "
                "y line 5 50:62 60:54"},
    {"LadderLeft", "w line 7 14:44 80:44; w line 7 14:68 80:68; w line 6 28:44 28:68; w line 6 46:44 46:68; w line 6 64:44 64:68; "
                   "over fist .4 -22 10; use ahead .5 20 -28"},
    {"Handlebar", "w line 8 12:62 30:48 66:48 84:62; w line 9 48:48 48:86; w disc 48 48 9; over fist .34 -34 12; over fist .34 34 12; "
                  "y arc 48 56 40 5 -128 -52; y poly 2 74:16 84:32 66:30"},
    {"Lever", "w box 26 78 70 90 5; w line 9 48:80 48:46; w disc 48 42 11; over fist .44 0 -8; y line 6 24:40 14:40; "
              "y poly 2 18:30 18:50 4:40; y line 6 72:40 82:40; y poly 2 78:30 78:50 92:40"},
    {"Turbo", "use side .74 -4 -10; w box 16 70 82 81 5; use down .5 28 -14; y line 5 6:74 9:74; y line 5 6:90 30:90; "
              "y line 5 42:90 60:90"},
    {"RopeUp", "w line 7 38:5 38:91; over fist .42 -10 -22; over fist .36 -10 22; use down .6 26 -2"},
    {"RopeDown", "w line 7 38:5 38:91; over fist .42 -10 22; use up .6 26 -4"},
    {"Edge", "w poly 4 8:52 52:52 52:88 8:88; over fist .5 2 -14; use down .6 32 8"},
    {"Stow", "use behind .92 -10 6; use crate .5 -10 14; over palm .4 24 -20; use down .4 22 24"},
    {"Spray", "w box 54 40 76 88 6; w box 59 28 71 40 2; over fist .42 18 18; y box 59 16 71 27 2; w disc 47 20 4; w disc 35 13 4; "
              "w disc 35 25 4; w disc 22 7 4; w disc 22 19 4; w disc 22 31 4; w disc 10 13 4; w disc 10 25 4"},
    {"OpenArms", "use front .92 0 2; y line 10 32:44 14:42; y line 10 64:44 82:42; over palm .24 -35 -10; over palm .24 35 -10"},
    {"Shake", "use fist .56 0 2; y arc 48 50 34 6 150 210; y arc 48 50 44 5 158 202; y arc 48 50 34 6 -30 30; y arc 48 50 44 5 -22 22"},
    {"Backpack", "use front .92 0 2; d line 5 40:42 40:62; d line 5 56:42 56:62; over fist .24 -9 0; over fist .24 9 0; "
                 "y line 6 26:48 16:48; y poly 2 20:38 20:58 4:48; y line 6 70:48 80:48; y poly 2 76:38 76:58 92:48"},
    {"Drink", "w disc 32 34 19; w poly 6 8:86 14:76 24:69 40:69 50:76 56:86; w box 60 34 80 60 5; w box 52 42 61 52 2; "
              "over fist .34 24 14; y line 8 80:88 80:78; y poly 2 70:80 90:80 80:68"},
    {"Camera", "w box 8 28 88 82 9; w box 32 18 62 34 4; d disc 48 56 21; w disc 48 56 14; d disc 48 56 7; y box 68 18 82 28 3; "
               "y arc 48 56 24 4 -60 20"},
    {"Pod", "use front 1 0 0; y poly 9 42:50 54:50 54:62 42:62; d disc 48 56 6; over fist .28 -19 12; over fist .28 19 12"},
    {"Guard", "w disc 48 26 19; w poly 6 14:86 24:76 36:69 60:69 72:76 82:86; d box 35 18 61 28 4; over fist .42 -14 4; "
              "over fist .42 14 4"},
    {"Dodge", "w disc 38 34 20; w poly 6 9:86 16:76 26:69 50:69 60:76 67:86; d box 26 26 54 36 4; use ahead .5 28 -14; "
              "y line 5 12:20 6:34; y line 5 6:42 12:56"},
    {"ArmsUp", "use front .82 0 11; y line 10 36:52 26:28; y line 10 60:52 70:28; over palm .28 -23 -31; over palm .28 23 -31; "
               "use up .34 -37 24; use up .34 37 24"},
    {"EarGrip", "w disc 58 36 21; w poly 6 34:86 40:76 50:69 66:69 76:76 82:86; over fist .46 -22 -8; y line 6 16:78 16:62; "
                "y poly 2 6:64 26:64 16:50"},
    {"Plant", "w line 7 34:18 34:74; w line 7 58:18 58:74; w line 6 34:32 58:32; w line 6 34:52 58:52; w line 8 8:84 88:84; "
              "over fist .38 -2 -28; use down .56 32 -8"},
    {"Catch", "use crate .5 -14 -20; w line 5 6:12 6:24; w line 5 6:32 6:44; over palm .66 16 14"},
};

}  // namespace

std::span<const GestureArt> Gestures() { return kGestures; }

std::string_view ArtNamed(std::string_view name) {
    const auto at = std::ranges::find(kGestures, name, &GestureArt::name);
    if (at != std::end(kGestures)) return at->text;
    const auto control = ControlNamed(name);
    return control == ControlArt::None ? std::string_view{} : ControlText(control);
}

}  // namespace core
