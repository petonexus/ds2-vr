// The signatures the mod uses. Positions are found in the running executable, never assumed.
//
// All of them must match or VR stays off, so add one only with the code that needs it. Every row needs a row with the
// same name and pattern in the hook map of each build, called `in file` or `verified` there; a `lead` stays out.
// `python tools/vrdev.py check` enforces that, and requires exactly one match in `.text` of the real executable.
#pragma once

#include <string_view>

namespace decima {

struct Signature {
    std::string_view name;     // As written in the hook map, without the code quotes
    std::string_view pattern;  // Two-digit hex bytes separated by single spaces; ?? is any byte (see scan.h)
};

// tools/signatures.py reads this table as text: keep it a plain list of {"name", "pattern"} rows.
inline constexpr Signature kSignatures[] = {
    {"StreamingManager constructor",
     "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 33 ED 48 8D 05"},
    {"gStreamingManager store",
     "48 89 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 D2 41 B8 F8 0A 00 00 48 8B C8 48 8B D8 E8"},
    {"DSCameraService SetEnableForceSubjectiveCameraMode, implementation",
     "48 89 5C 24 08 57 48 83 EC 30 48 8B 3D ?? ?? ?? ?? C5 F8 29 74 24 20 C5 F8 28 F2"},
    {"DSCameraService IsForceSubjectiveCamera, implementation",
     "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 3D ?? ?? ?? ?? 48 8B F1 48 8D 9F 50 03 00 00"},
    {"DSUISplashScreenMenuFunction update",
     "48 89 5C 24 08 57 48 83 EC 30 48 8B 05 ?? ?? ?? ?? 48 8D 54 24 48 48 8B D9 C6 44 24 48 26 C5 F8 29 74 24 20 C5 F8 28 F1"},
    {"DSUISplashScreenMenuFunction OnFinishSIELogo",
     "48 89 5C 24 08 57 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8D 54 24 38 48 8B D9 C6 44 24 38 26 48 8B 38 48 8D 8F C0 19 00 00 E8 ?? ?? ?? ?? 83 F8 FF 74 13 48 98 48 8D 0C 40 48 8B 87 C0 19 00 00 48 8B 14 C8 EB 02 33 D2 80 7A 78 00 74 14 B2 04"},
    {"DSUISplashScreenMenuFunction OnFinishDecimaLogo",
     "C7 81 24 01 00 00 00 00 00 00 E9 ?? ?? ?? ?? CC"},
    {"DSUISplashScreenMenuFunction title UI load",
     "48 8B 0D ?? ?? ?? ?? 48 8D 54 24 30 41 B1 01 C6 44 24 28 00 45 0F B6 C1 C6 44 24 30 25 C7 44 24 38 01 00 00 00 48 8B 09 C6 44 24 20 00 E8"},
    {"DSUIRootMenuController update",
     "48 8B C4 53 56 48 81 EC 98 00 00 00 48 89 78 18 48 8B F1 48 63 49 50 4C 89 60 E8 C5 F8 29 70 C8 C5 F8 28 F1 83 F9 02"},
};

}  // namespace decima
