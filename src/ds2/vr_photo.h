// A photo of what one eye sees, into the player's Pictures. The picture in the headset does not wait for it: the memory and the file
// belong to another thread, and the headset's own frame only carries one more copy.
#pragma once

#include <d3d12.h>
#include <openxr/openxr.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/snapshot.h"

namespace ds2 {

// The part of an eye's image that a photo shows: four by three about the way that the eye looks, as wide as that eye sees to both
// sides alike. Nothing for a view that holds no such part.
// `picture`: how many pixels the eye's picture has. It stands in the middle of `image`, which can be larger: the rest is a border that
// is black, or drawn only as far as the headset needs it.
struct PhotoSize {
    UINT width = 0, height = 0;
};
std::optional<render::Snapshot::Part> PhotoPart(const XrFovf& fov, PhotoSize picture, PhotoSize image);
// Four by three in square pixels, without giving any away: those of the eye's picture need not be square.
PhotoSize SizeOf(const render::Snapshot::Part& part);
// Which Pictures: `his`, or those of a trial's own profile. A headset session has a private profile too, but he looks for his photos
// in his own. `profile` is the USERPROFILE of the process and `own` the player's real one.
std::filesystem::path PicturesFor(bool headset, const std::filesystem::path& profile, const std::filesystem::path& own, const std::filesystem::path& his);
// "Death Stranding 2 VR" in there. Makes nothing.
std::filesystem::path PhotoFolder();

class VrPhoto {
public:
    static constexpr std::uint64_t kWaitsMs = 1500;  // a photo that no picture of the world came for is not taken later
    static constexpr std::uint64_t kSoonMs = 3000;  // from the wheel: time to lower the arm that it hangs on, and to look. Counted down by the second
    static constexpr UINT kSmallWidth = 512, kSmallHeight = 384;  // the picture for the wrist, its border with it

    explicit VrPhoto(std::function<std::filesystem::path()> folder = PhotoFolder) : folder_(std::move(folder)) {}

    // On the session's thread.
    void Ask(std::uint64_t now);
    // In kSoonMs. A photo that is asked for meanwhile takes its place.
    void AskSoon(std::uint64_t now);
    // The whole seconds that are left until then, 3 at first and 1 at last. 0 when none is on its way.
    unsigned left(std::uint64_t now) const;
    // While a list is recorded that ends in a picture of the world. `image` is a render target before and after. `picture` as above.
    void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const XrFovf& fov, PhotoSize picture);
    // After that list was sent, or was not. `number`: what the queue calls it.
    void Submitted(bool ran, UINT64 number);
    // Once per frame. `finished`: whether the card is done with a list. Gives a line for the log when something ended.
    std::string Follow(std::uint64_t now, const std::function<bool(UINT64)>& finished);
    // True once for each photo, as the picture was copied.
    bool TakeShutter() { return std::exchange(shutter_, false); }
    // True once for each number of the count.
    bool TakeCount() { return std::exchange(counted_, false); }
    // The picture that was just saved, once: kSmallWidth by kSmallHeight with a light border, in the order of bytes of the image it came from.
    std::vector<std::uint32_t> TakeSmall() { return std::exchange(small_, {}); }
    // Once the card has finished everything. Waits for a file that is being written.
    void Close();
    unsigned saved() const { return saved_; }  // from any thread

private:
    enum class Step : std::uint8_t { Rests, Later, Wanted, Prepares, Copied, Sent, Writes };
    std::function<std::filesystem::path()> folder_;
    Step step_ = Step::Rests;
    std::uint64_t asked_at_ = 0;
    UINT64 number_ = 0;
    bool shutter_ = false, counted_ = false;
    unsigned said_ = 0;  // the last number of the count
    D3D12_RESOURCE_DESC shape_{};
    render::Snapshot::Part part_{};
    std::future<std::pair<std::shared_ptr<render::Snapshot>, std::string>> prepared_;
    std::shared_ptr<render::Snapshot> snapshot_;
    struct Written {
        std::string line;  // for the log
        std::vector<std::uint32_t> thumb;
    };
    static Written Write(const render::Snapshot& snapshot, PhotoSize size, const std::filesystem::path& folder, std::atomic<unsigned>& saved);
    std::future<Written> written_;
    std::vector<std::uint32_t> small_;
    std::atomic<unsigned> saved_ = 0;
};

}  // namespace ds2
