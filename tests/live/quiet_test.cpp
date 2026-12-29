// Plays a faint tone through the real audio engine, marks this process quiet, and reads the engine's own meter for this
// session: loud before, silent after, while no volume and no mute anywhere has moved. With no audio device the case is
// skipped (77), as it is when the meter cannot hear the tone at all.
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "loader/live/quiet.h"

namespace {

using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;

constexpr int kSkip = 77;
constexpr float kTone = 0.02F;  // faint: -34 dB

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "quiet: %s\n", why);
    std::exit(1);
}

[[noreturn]] void Skip(const char* why) {
    std::fprintf(stderr, "quiet: skipped: %s\n", why);
    std::exit(kSkip);
}

struct Stream {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    ComPtr<IAudioMeterInformation> meter;
    ComPtr<ISimpleAudioVolume> volume;
    WAVEFORMATEX* format = nullptr;
    UINT32 frames = 0;
    double phase = 0;

    explicit Stream(IMMDevice& device) {
        Check(SUCCEEDED(device.Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(client.GetAddressOf()))),
              "no audio client");
        Check(SUCCEEDED(client->GetMixFormat(&format)), "no mix format");
        if (format->wBitsPerSample != 32) Skip("the mix format is not 32-bit float");
        Check(SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1'000'000, 0, format, nullptr)), "no stream");
        Check(SUCCEEDED(client->GetBufferSize(&frames)), "no buffer size");
        Check(SUCCEEDED(client->GetService(IID_PPV_ARGS(&render))), "no render client");
        ComPtr<IAudioSessionControl> session;
        Check(SUCCEEDED(client->GetService(IID_PPV_ARGS(&session))), "no session");
        Check(SUCCEEDED(session.As(&meter)), "no meter");
        Check(SUCCEEDED(client->GetService(IID_PPV_ARGS(&volume))), "no session volume");
        Check(SUCCEEDED(client->Start()), "does not start");
    }

    // The loudest the session's meter read while the tone played for `time`.
    float Play(std::chrono::milliseconds time) {
        float loudest = 0;
        const auto end = std::chrono::steady_clock::now() + time;
        const double step = 2 * 3.14159265358979 * 440 / format->nSamplesPerSec;
        while (std::chrono::steady_clock::now() < end) {
            UINT32 padding = 0;
            client->GetCurrentPadding(&padding);
            if (const UINT32 room = frames - padding) {
                BYTE* data = nullptr;
                Check(SUCCEEDED(render->GetBuffer(room, &data)), "no buffer");
                auto* samples = reinterpret_cast<float*>(data);
                for (UINT32 frame = 0; frame < room; ++frame, phase += step) {
                    for (UINT32 channel = 0; channel < format->nChannels; ++channel) {
                        samples[frame * format->nChannels + channel] = kTone * static_cast<float>(std::sin(phase));
                    }
                }
                Check(SUCCEEDED(render->ReleaseBuffer(room, 0)), "buffer not released");
            }
            float peak = 0;
            meter->GetPeakValue(&peak);
            loudest = std::max(loudest, peak);
            std::this_thread::sleep_for(5ms);
        }
        return loudest;
    }
};

}  // namespace

int main() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM does not start");
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
        Skip("no audio device");
    }
    ComPtr<IAudioEndpointVolume> endpoint;
    Check(SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                     reinterpret_cast<void**>(endpoint.GetAddressOf()))),
          "no endpoint volume");
    float level_before = 0;
    BOOL muted_before = FALSE;
    endpoint->GetMasterVolumeLevelScalar(&level_before);
    endpoint->GetMute(&muted_before);

    Stream stream(*device.Get());
    const float loud = stream.Play(400ms);
    std::printf("quiet: meter before %.4f\n", loud);
    if (loud < kTone / 4) Skip("the meter does not hear the tone");

    std::string why;
    Check(ds2vr::Silence(why), why.c_str());
    stream.Play(300ms);  // what was queued before (100 ms at most) must drain first
    const float quiet = stream.Play(400ms);
    std::printf("quiet: meter after %.4f\n", quiet);
    Check(quiet < kTone / 100, "the tone is still heard after Silence");
    Check(ds2vr::Silence(why), "a second Silence must do nothing and succeed");

    // Nothing was muted or turned down: not this session, not the device.
    BOOL muted = TRUE;
    float master = 0, level = 0;
    BOOL device_muted = FALSE;
    Check(SUCCEEDED(stream.volume->GetMute(&muted)) && !muted, "the session was muted");
    Check(SUCCEEDED(stream.volume->GetMasterVolume(&master)) && master == 1.0F, "the session volume moved");
    endpoint->GetMasterVolumeLevelScalar(&level);
    endpoint->GetMute(&device_muted);
    Check(level == level_before && device_muted == muted_before, "the device volume or mute moved");
    return 0;
}
