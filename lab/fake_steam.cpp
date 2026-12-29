// The one function of steam_api64.dll that the mod looks for. The stand-in game calls it once a frame, like the game.
extern "C" __declspec(dllexport) __declspec(noinline) void SteamAPI_RunCallbacks() {
    static volatile int calls = 0;
    calls = calls + 1;
}
