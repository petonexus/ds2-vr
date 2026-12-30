// A player can reach FSR only on the hardware that presents the game. The driver must also be able to retire
// a dispatch on that same list. Nothing from fit.json selects a vendor or relaxes these checks.
#include "ds2/eye_fsr.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <bit>

#include "decima/fsr_api.h"
#include "ds2/eyes.h"
#include "ds2/fsr_completion.h"
#include "ds2/memory_watch.h"
#include "ds2/picture_form.h"

namespace ds2::fsr {
namespace {
using decima::fsr::selection;

decima::fsr::Support CardOf(ID3D12Device* device) noexcept {
    using Microsoft::WRL::ComPtr;
    if (!device) return {};
    const LUID card = device->GetAdapterLuid();
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(card, IID_PPV_ARGS(&adapter))) || FAILED(adapter->GetDesc1(&desc)) ||
        desc.AdapterLuid.HighPart != card.HighPart || desc.AdapterLuid.LowPart != card.LowPart) return {};
    decima::fsr::Support support{};
    support.vendor = desc.VendorId;
    support.adapter = std::bit_cast<std::uint64_t>(card);
    support.hardware = !(desc.Flags & (DXGI_ADAPTER_FLAG_SOFTWARE | DXGI_ADAPTER_FLAG_REMOTE));
    return support;
}

decima::fsr::Support Inspect(ID3D12Device* device, LUID headset) {
    auto support = CardOf(device);
    support.headset = std::bit_cast<std::uint64_t>(headset);
    if (support.vendor != 0x1002 || !support.hardware) return support;
    support.game = decima::dlss::RadeonReady(GetModuleHandleW(nullptr));
    const auto api = decima::fsr::LoadedApi();
    support.functions = api.create && api.destroy && api.submit;
    support.marker = Completion::Supported(device);
    support.room = Room(CardMemoryReader(std::bit_cast<LUID>(support.adapter))(), 1200);
    return support;
}

}  // namespace

void PlayerGraphicsReady(bool protected_settings) noexcept { selection.PlayerGraphicsReady(protected_settings); }

bool BeginPlayer(ID3D12Device* device, LUID headset, std::string& error) {
    if (PlayerFailure() || !selection.Begin(Inspect(device, headset))) {
        const auto* failure = PlayerFailure();
        error = failure ? failure : "the headset is connected to another graphics card";
        return false;
    }
    if (Player()) {
        ChoosePictureForm(PictureForm::Sharp);  // regular stereo, without the extra DLSS pass for the middle
        HoldEyeScale(.8f);
    }
    return true;
}

bool Player() noexcept { return selection.route() == decima::fsr::Route::Radeon; }

void CheckPresentDevice(ID3D12Device* device) noexcept {
    if (Player()) selection.CheckPresent(device ? std::bit_cast<std::uint64_t>(device->GetAdapterLuid()) : 0);
}

bool PairReady(std::uint64_t draw) noexcept { return selection.PairReady(draw); }

const char* PlayerFailure() noexcept { return selection.Failure(); }

void RefusePlayer(const char* reason) noexcept {
    if (Player()) selection.Refuse(reason);
}

bool Room(const std::optional<core::CardMemory>& sample, std::uint64_t reserve) noexcept {
    // MiB, with a margin below 15.6 decimal GB. No estimate without a local DXGI budget.
    return sample && sample->used && sample->used < 14800 && sample->used + reserve < 14800 && sample->used + reserve < sample->budget;
}

}  // namespace ds2::fsr
