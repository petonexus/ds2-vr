#include "ds2/eye_fsr.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <atomic>
#include <bit>
#include <string>

#include "decima/fsr_api.h"
#include "decima/render_settings.h"
#include "ds2/eyes.h"
#include "ds2/feet_height.h"
#include "ds2/find.h"
#include "ds2/fsr_completion.h"
#include "ds2/fsr_textures.h"
#include "ds2/memory_watch.h"
#include "ds2/pair_guides.h"
#include "ds2/picture_form.h"
#include "ds2/qpc.h"

namespace ds2::fsr {
namespace {

bool auditing = false, observed_dlss = false, observed_features = false, observed_tags = false;
std::atomic<std::uint64_t> dlss_calls = 0, feature_calls = 0, tag_calls = 0;

bool Requested() { return Player() ? !PlayerFailure() : auditing && EyeScaleHeld(); }

std::int32_t CountTags(live::Original<decima::dlss::SetTags>& original, const void* frame, const void* viewport, void* tags,
                       std::uint32_t count, void* commands) {
    ++tag_calls;
    return original(frame, viewport, tags, count, commands);
}

// The counters belong to the simulator. A player never needs the observed libraries.
void CountDlss(live::Original<decima::dlss::Evaluate>& original, void* upscaler, const void* args, void* frame, std::uint32_t viewport) {
    ++dlss_calls;
    original(upscaler, args, frame, viewport);
}

std::int32_t CountFeature(live::Original<decima::dlss::EvaluateFeature>& original, std::uint32_t feature, const void* frame,
                          const void** inputs, std::uint32_t count, void* commands) {
    ++feature_calls;
    return original(feature, frame, inputs, count, commands);
}

std::string Describe(decima::dlss::Picture picture) {
    if (!picture.resource) return "absent";
    const auto d = static_cast<ID3D12Resource*>(picture.resource)->GetDesc();
    return std::to_string(d.Width) + "x" + std::to_string(d.Height) + "/" + std::to_string(d.Format) +
           "/" + std::to_string(picture.state) + "/" + std::to_string(d.Flags) + "/" + std::to_string(d.MipLevels);
}

}  // namespace

void Audit(const live::Host& host) {
    if (Player() || !decima::fsr::NativeTrial()) return;
    auditing = true;
    void* const dlss = Find(host, decima::dlss::kSignatures[0]);
    const auto streamline = GetModuleHandleW(L"sl.interposer.dll");
    void* const feature = streamline ? reinterpret_cast<void*>(GetProcAddress(streamline, "slEvaluateFeature")) : nullptr;
    observed_dlss = dlss && live::Hook<CountDlss>::Set(host, dlss);
    observed_features = feature && live::Hook<CountFeature>::Set(host, feature);
    void* const tags = streamline ? reinterpret_cast<void*>(GetProcAddress(streamline, "slSetTagForFrame")) : nullptr;
    observed_tags = tags && live::Hook<CountTags>::Set(host, tags);
}

void Observe(const live::Host& host, const void* upscaler, const decima::dlss::Arguments& arguments, decima::dlss::Size drawn) {
    // One sample in the development simulator. No graphics settings change and no pointer values in the log.
    if (!auditing) return;
    const auto entry = decima::fsr::LoadedApi();
    const bool api = entry.create && entry.submit && entry.destroy;
    const auto input = decima::fsr::Decode(arguments);
    const auto size = [](decima::dlss::Size s) { return std::to_string(s.width) + "x" + std::to_string(s.height); };
    const auto xy = [](const auto& v) { return std::to_string(v[0]) + "," + std::to_string(v[1]); };
    std::string flags;
    for (const auto flag : input.flags) flags += std::to_string(flag);
    host.log(("FSR probe: available=" + std::to_string(decima::fsr::Available(upscaler)) + " api=" + std::to_string(api) +
              " camera=" + size(drawn) + " input=" + size(input.drawn) + " output=" + size(arguments.shown()) +
              " jitter=" + xy(input.jitter) + " scale=" + xy(input.motion) + " flags=" + flags).c_str());
    host.log(("FSR probe: size/format/state/flags/mips colour=" + Describe(arguments.colour()) + " depth=" + Describe(arguments.depth()) +
              " motion=" + Describe(arguments.motion()) + " output=" + Describe(arguments.output()) +
              " exposure=" + Describe(input.exposure) + " reactive=" + Describe(arguments.hint()) +
              " composition=" + Describe(input.composition)).c_str());
    host.log(("FSR probe: seconds=" + std::to_string(input.seconds) + " planes=" + xy(input.planes) +
              " fov=" + std::to_string(input.fov) + " metres=" + std::to_string(input.metres) +
              " sharpness=" + std::to_string(input.sharpness)).c_str());
}

namespace {
using namespace decima::fsr;
using Microsoft::WRL::ComPtr;

struct Reading {
    std::uint64_t id;
    decima::sky::Stereo camera;
    decima::dlss::Constants constants;
    bool reset;
};
std::array<Reading, 5> prepared{};  // keyed by the draw number, independent of Streamline's reused token addresses

struct Session {
    std::uint64_t dlss_at_start = dlss_calls.load(), features_at_start = feature_calls.load();
    std::uint64_t tags_at_start = tag_calls.load();
    Pair pair;
    Contexts contexts;
    Completion completion;
    ComPtr<ID3D12Device> device;
    MemoryWatch::Read memory;
    const void* allocator = nullptr;
    decima::dlss::Size drawn{}, shown{};
    std::uint32_t flags = 0;
    std::uint64_t completed = 0, guides = 0;
    ID3D12Resource* vectors = nullptr;
    bool failed = false;

    bool Refuse(const live::Host& host, const std::string& why) {
        failed = true;
        pair.Forget();
        host.log(("FSR refused: " + why).c_str());
        RefusePlayer("VR stopped. AMD FSR could not complete both eyes. Check ds2vr.log for the reason.");
        return false;
    }

    bool Ready(const live::Host& host, ID3D12Device* card, const void* upscaler, const Inputs& input, const Dispatch& job) {
        const Backend backend{2, nullptr, card};
        const auto settings = Settings(input, job.left, backend);
        if (!settings) return false;
        if (contexts.ready())
            return device.Get() == card && allocator == Allocator(upscaler) && settings->maximum == drawn &&
                   settings->shown == shown && flags == settings->flags &&
                   (completed % 30 != 0 || Room(memory(), Player() ? 500 : 180));
        drawn = settings->maximum;
        shown = settings->shown;
        flags = settings->flags;
        if (shown.width > 1792 || shown.height > 2016) return false;
        device = card;
        allocator = Allocator(upscaler);
        memory = CardMemoryReader(card->GetAdapterLuid());
        const auto before = memory();
        const auto api = LoadedApi();
        if (!allocator || !Room(before, 1200) || !contexts.Open(0, api, allocator, *settings)) return false;
        const auto middle = memory();
        if (!Room(middle, 800) || !contexts.Open(1, api, allocator, *settings)) return false;
        const auto after = memory();
        if (!Room(after, Player() ? 500 : 320)) return false;
        host.log(("FSR contexts: distinct=2 MiB before=" + std::to_string(before->used) +
                  " left=" + std::to_string(middle->used) + " right=" + std::to_string(after->used)).c_str());
        return true;
    }

    bool Run(const live::Host& host, const void* upscaler, const decima::dlss::Arguments& args, const Frame& frame,
               const Inputs& input, NativeEvaluation& trace) {
        auto* const list = static_cast<ID3D12GraphicsCommandList*>(args.commands());
        ComPtr<ID3D12Device> card;
        const auto job = pair.Begin(frame);
        if (!job || !list || FAILED(list->GetDevice(IID_PPV_ARGS(&card)))) return Refuse(host, "unmatched camera or device");
        if (Player() && !selection.Matches(std::bit_cast<std::uint64_t>(card->GetAdapterLuid())))
            return Refuse(host, "the presentation and upscaling adapters differ");
        const auto end = completion.Prepare(list, card.Get());
        if (!end) return Refuse(host, "no completion marker on the command list");
        if (!Ready(host, card.Get(), upscaler, input, *job)) return Refuse(host, "memory or context settings");

        Textures textures;
        std::string why;
        if (!textures.Prepare(args, input, *job, why)) return Refuse(host, why);
        auto& keeper = GamePairGuides();
        const render::PairMotion* kept = nullptr;
        ID3D12Resource* sky = nullptr;
        if (const auto& path = job->guides) {
            if (keeper.wanted()) kept = keeper.Place(textures.motion.whole, textures.right, frame.draw);
            const render::EyeWarp warp{path->rows, decima::sky::Closer(*path), path->serial};
            sky = render::SkyMotion(list, textures.right, textures.motion, textures.depth.whole, textures.depth.state,
                                    warp, vectors == textures.motion.whole, why, kept);
            if (!sky) return Refuse(host, "vectors " + why);
        }
        vectors = sky ? textures.motion.whole : nullptr;
        const auto describe = [&](std::size_t side, const Eye& eye) {
            return decima::fsr::Describe(input, eye, job->reset, list, textures.For(side, sky, input.exposure));
        };
        const auto left = describe(0, job->left), right = describe(1, job->right);
        if (!left || !right) return Refuse(host, "dispatch arguments");
        textures.Read(list, 0, sky != nullptr);
        const auto a = contexts.Submit(0, *left);
        trace.left = QpcTicks();
        std::uint32_t b = UINT32_MAX;
        if (!a) {
            textures.Read(list, 1, sky != nullptr);
            b = contexts.Submit(1, *right);
            trace.right = QpcTicks();
        }
        const bool made = pair.Complete(frame.draw, !a, !b);
        if (made) textures.Publish(list);
        completion.Sent(end.Get());
        if (!made) return Refuse(host, "dispatch codes " + std::to_string(a) + "/" + std::to_string(b));
        if (kept && job->guides) {
            keeper.Keep(*job->guides, frame.draw, {}, FeetHeight::Of(GetTickCount64()));
            ++guides;
        }
        trace.input_left = trace.input_right = drawn.width;
        trace.input_height = drawn.height;
        trace.output_left = trace.output_right = shown.width;
        trace.output_height = shown.height;
        selection.Paired(frame.draw);
        ++completed;
        if (completed == 1 || (auditing && completed % 30 == 0)) {
            host.log(("FSR paired: count=" + std::to_string(completed) + " guides=" + std::to_string(guides) +
                      " draw=" + std::to_string(frame.draw) + " input=" + std::to_string(drawn.width) + "x" +
                      std::to_string(drawn.height) + " output=" + std::to_string(shown.width) + "x" +
                      std::to_string(shown.height) + " codes=0/0").c_str());
        }
        return true;
    }
};

std::optional<Session> session;
bool retiring = false;
std::uint64_t generation = 0;

void Retire(const live::Host& host, bool stopping) {
    if (!session) return;
    auto& state = *session;
    if (!state.completion.Finished() && !stopping) return;
    if (stopping) {
        const auto until = GetTickCount64() + 500;
        while (!state.completion.Finished() && GetTickCount64() < until) Sleep(1);
    }
    const auto done = state.completion.Finished();
    if (done && state.contexts.Close()) {
        if (auditing) {
            const auto dlss = observed_dlss ? std::to_string(dlss_calls.load() - state.dlss_at_start) : "unknown";
            const auto sl = observed_features ? std::to_string(feature_calls.load() - state.features_at_start) : "unknown";
            const auto tags = observed_tags ? std::to_string(tag_calls.load() - state.tags_at_start) : "unknown";
            host.log(("FSR native audit: dlss=" + dlss + " sl=" + sl + " tags=" + tags).c_str());
        }
        const auto sample = state.memory ? state.memory() : std::nullopt;
        host.log(("FSR retired: count=" + std::to_string(state.completed) + " guides=" + std::to_string(state.guides) +
                  " MiB after=" + std::to_string(sample ? sample->used : 0)).c_str());
    } else {
        // Leave unconfirmed handles alive until process exit. Reuse could race outstanding commands.
        RefusePlayer("VR stopped. AMD FSR context teardown was not confirmed.");
        host.log("FSR refused: context teardown unconfirmed");
    }
    state.completion.Clear();
    session.reset();
    retiring = false;
}

}  // namespace

void Rest(const live::Host& host, bool leaving) {
    if (!session || (!leaving && !retiring && Requested())) return;
    if (leaving) for (auto& reading : prepared) reading.id = 0;
    retiring = true;
    Retire(host, false);
}

void Remember(std::uint64_t id, const decima::sky::Stereo& camera, const decima::dlss::Constants& constants, bool reset) {
    if (id && Requested() && !retiring) prepared[id % prepared.size()] = {id, camera, constants, reset};
}

bool Try(const live::Host& host, const void* upscaler, const decima::dlss::Arguments& args, decima::dlss::Size drawn,
         NativeEvaluation& trace) {
    if (!Requested() || retiring || (session && session->failed)) return false;
    auto& sample = prepared[trace.draw.id % prepared.size()];
    if (!trace.draw.id || sample.id != trace.draw.id) {
        // A simulator can request the trial between the constants and evaluation. Begin at the next complete pair.
        if (!session && auditing) return false;
        RefusePlayer("VR stopped. AMD FSR did not receive the camera for this pair.");
        return session ? session->Refuse(host, "missing camera for this draw") : false;
    }
    sample.id = 0;
    if (!session) {
        session.emplace();
        ++generation;
    }
    const auto input = decima::fsr::Decode(args);
    if (!decima::dlss::FsrOnly(GetModuleHandleW(nullptr))) return session->Refuse(host, "the native profile changed");
    if (CurrentPictureForm() != PictureForm::Sharp) return session->Refuse(host, "only the regular pair is supported");
    const auto shown = args.shown();
    if (shown.width < 128 || shown.width > 3584 || shown.height < 16 || shown.height > 2016)
        return session->Refuse(host, "the display extent is unsupported");
    const float scale = decima::SnapEyeScale(.8f, shown.width, shown.height);
    if (drawn != decima::dlss::Size{decima::DrawnLength(shown.width, scale), decima::DrawnLength(shown.height, scale)})
        return session->Refuse(host, "the render scale is not 80 percent");
    const auto frame = decima::fsr::LocalFrame(input, sample.constants, drawn, shown, sample.camera,
                                                trace.draw.id, generation, sample.reset);
    if (!frame) return session->Refuse(host, "unrecognised scale, jitter or flags");
    return session->Run(host, upscaler, args, *frame, input, trace);
}

void Forget(const live::Host& host) {
    Retire(host, true);
    prepared = {};
    auditing = observed_dlss = observed_features = observed_tags = false;
}

}  // namespace ds2::fsr
