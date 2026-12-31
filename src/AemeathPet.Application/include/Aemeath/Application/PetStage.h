#pragma once

#include <windows.h>

#include "Aemeath/Core/Pet/ActionStateMachine.h"
#include "Aemeath/Core/Pet/MovementAndWander.h"
#include "Aemeath/Dx/DxEngine.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
// Main pet stage: owns the main DX window, action state machine, movement & SEanima intro/outro.
class PetStage final {
public:
    std::function<void(const std::string& actionId)> onActionStarted;
    std::function<void(const std::string& particleId, float x, float y)> onParticleHint;

    bool Initialize(
        std::shared_ptr<DxEngine> engine,
        const std::filesystem::path& gifDir,
        const std::filesystem::path& seanimaDir,
        float startX, float startY, double scale, bool topMost, bool clickThrough, double opacity);

    void Shutdown();
    void RequestAction(const std::string& id, bool byEvent = true);
    void ToggleClickThrough();
    void SetClickThrough(bool on);
    void SetTopMost(bool on);
    void SetScale(double scale);

    void StartMoveTo(double x, double y, double radius = 12.0);
    void Teleport(int x, int y);
    [[nodiscard]] std::pair<int, int> Position() const;
    [[nodiscard]] float CenterX() const;
    [[nodiscard]] float CenterY() const;
    [[nodiscard]] std::shared_ptr<DxWindow> Window() const noexcept { return window_; }
    [[nodiscard]] std::string CurrentAction() const { return sm_.CurrentId(); }
    [[nodiscard]] bool IsClickThrough() const noexcept { return clickThrough_; }
    [[nodiscard]] bool IsTopMost() const noexcept { return topMost_; }

    bool HandleEvent(const fsdx_event& ev, bool& outDoubleClick);
    void Tick(double dtSec);
    void RenderSeSequence(const std::vector<std::filesystem::path>& files, float targetWidth, bool flippingToDesktop = false);

private:
    void OnStateEntered(const Aemeath::Core::Pet::ActionSpec& next, const Aemeath::Core::Pet::ActionSpec* prev);
    void AdvanceFrame();
    void Render();

    std::shared_ptr<DxEngine> engine_;
    std::shared_ptr<DxWindow> window_;
    std::filesystem::path gifDir_, seanimaDir_;

    Aemeath::Core::Pet::ActionStateMachine sm_;
    Aemeath::Core::Pet::MovementController movement_;
    Aemeath::Core::Pet::BehaviorDirector director_;

    double scale_ { 1.0 };
    double opacity_ { 1.0 };
    bool topMost_ { true };
    bool clickThrough_ { false };
    bool flipped_ { false };
    bool dragging_ { false };
    int dragOffsetX_ { 0 }, dragOffsetY_ { 0 };
    int dragStartX_ { 0 }, dragStartY_ { 0 };

    std::size_t frameIndex_ { 0 };
    double frameAccumMs_ { 0.0 };
    std::uint64_t moveTickAccumMs_ { 0 };

    struct DragTrail {
        ULONGLONG t;
        int x, y;
    };
    std::vector<DragTrail> dragTrail_;
    bool petActionTransitionFromMoving_ { false };
};

} // namespace Aemeath::Application
