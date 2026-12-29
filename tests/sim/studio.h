// Everything a test needs to look around the lab scene: session, controllers, scene, and pictures from both sources.
#pragma once

#include "harness.h"
#include "render/snapshot.h"
#include "scene.h"
#include "xr/touch_input.h"

namespace sim {

struct Pictures {
    std::pair<Picture, Picture> headset;  // left and right, as the headset would show them
    std::pair<Picture, Picture> mod;      // left and right, as the mod drew them
};

class Studio {
public:
    explicit Studio(const char* name) {
        Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
        std::string error;
        runtime_ = xr::Runtime::Open(name, error);
        if (!runtime_) Fail(error);
        gpu_ = std::make_unique<Gpu>(runtime_->adapter(), runtime_->feature_level());
        session_ = xr::Session::Open(*runtime_, gpu_->device.Get(), gpu_->queue.Get(), error);
        if (!session_) Fail(error);
        touch_ = xr::TouchInput::Open(xr::LoaderInputApi(), runtime_->instance(), session_->handle(), session_->space(),
                                      error);
        if (!touch_) Fail(error);
        scene_ = lab::Scene::Create(gpu_->device.Get(), session_->plan(), error);
        if (!scene_) Fail(error);
        player_ = std::make_unique<Player>(*session_, [this](const xr::StereoFrame& frame) { return Draw(frame); });
        player_->ShowUntil("no frames", [this] { return player_->drawn() >= 5; });
    }

    // What stands in the scene, and what is added to it each frame, such as things held in the hands.
    std::vector<lab::Box> boxes;
    std::function<void(const xr::ControllerFrame&, std::vector<lab::Box>&)> add;

    // Places both render eyes in the world once per frame and can add world-space geometry.
    std::function<core::EyePair(const xr::StereoFrame&, const xr::ControllerFrame&, std::vector<lab::Box>&)> camera;

    Player& player() { return *player_; }
    const xr::ControllerFrame& controllers() const { return controllers_; }

    Pictures Look(const std::string& name) {
        save_as_ = name;
        auto headset = player_->Look(name, 1032, 1104);
        return {std::move(headset), {Picture(Own(name, 0)), Picture(Own(name, 1))}};
    }

    // The touch input must go before the session, and the session before the runtime.
    void Leave() {
        player_->Leave();
        touch_.reset();
    }

private:
    static fs::path Own(const std::string& name, UINT eye) {
        return RunFolder() / (name + (eye == 0 ? "_mod_left.png" : "_mod_right.png"));
    }

    bool Draw(const xr::StereoFrame& frame) {
        std::string error;
        if (!touch_->Update(frame.display_time, controllers_, error)) Fail(error);
        std::vector<lab::Box> all = boxes;
        if (add) add(controllers_, all);
        const core::EyePair world_eyes = camera ? camera(frame, controllers_, all) : xr::ToEyes(frame.views);

        std::unique_ptr<render::Snapshot> shots[2];
        gpu_->Run([&](ID3D12GraphicsCommandList* list) {
            scene_->Draw(list, frame, all, world_eyes);
            for (UINT eye = 0; eye < 2 && !save_as_.empty(); ++eye) {
                shots[eye] = render::Snapshot::Record(gpu_->device.Get(), list, frame.image, eye,
                                                      D3D12_RESOURCE_STATE_RENDER_TARGET, error);
                if (!shots[eye]) Fail(error);
            }
        });
        for (UINT eye = 0; eye < 2 && !save_as_.empty(); ++eye) {
            if (!shots[eye]->Save(Own(save_as_, eye), error)) Fail(error);
        }
        save_as_.clear();
        return true;
    }

    std::unique_ptr<xr::Runtime> runtime_;
    std::unique_ptr<Gpu> gpu_;
    std::unique_ptr<xr::Session> session_;
    std::unique_ptr<xr::TouchInput> touch_;
    std::unique_ptr<lab::Scene> scene_;
    std::unique_ptr<Player> player_;
    xr::ControllerFrame controllers_;
    std::string save_as_;  // set to have the mod save the next frame
};

}  // namespace sim
