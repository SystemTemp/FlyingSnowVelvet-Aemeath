#include "Aemeath/Application/PetStage.h"

#include "Aemeath/Application/SystemIntegration.h"
#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Dx/DrawCanvas.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
using Aemeath::Dx::DrawCanvas;

bool PetStage::Initialize(
    std::shared_ptr<DxEngine> engine,
    const std::filesystem::path& gifDir,
    const std::filesystem::path& seanimaDir,
    float startX, float startY, double scale, bool topMost, bool clickThrough, double opacity) {
    engine_ = std::move(engine);
    gifDir_ = gifDir;
    seanimaDir_ = seanimaDir;
    scale_ = scale;
    topMost_ = topMost;
    clickThrough_ = clickThrough;
    opacity_ = opacity;

    const int petSize = static_cast<int>(150 * scale_);
    DxWindowDesc desc;
    desc.name = "MainPet";
    desc.width = petSize; desc.height = petSize;
    desc.x = static_cast<int>(startX); desc.y = static_cast<int>(startY);
    desc.topMost = topMost_; desc.toolWindow = true; desc.noActivate = true; desc.clickThrough = clickThrough_;
    desc.layer = LayerMainPet;
    window_ = engine_->CreateDxWindow(desc);
    if (!window_) return false;

    sm_.SetCallbacks(
        [this](const Aemeath::Core::Pet::ActionSpec& next, const Aemeath::Core::Pet::ActionSpec* prev) {
            OnStateEntered(next, prev);
        },
        [this](const std::string& pid) {
            if (onParticleHint) onParticleHint(pid, CenterX(), CenterY() - 40.0f);
        });

    director_.getPosition = [this] {
        const auto pos = Position();
        return Aemeath::Core::Pet::Point2D { static_cast<double>(pos.first), static_cast<double>(pos.second) };
    };
    director_.startMove = [this](Aemeath::Core::Pet::Point2D target, double radius) {
        StartMoveTo(target.x, target.y, radius);
    };
    director_.isMoving = [this] { return movement_.IsMoving(); };
    director_.requestAction = [this](const std::string& id, bool byEvent) { RequestAction(id, byEvent); };
    director_.virtualScreenRect = [] {
        const auto r = VirtualScreenRect();
        return Aemeath::Core::Pet::RectArea { static_cast<double>(r.x), static_cast<double>(r.y), static_cast<double>(r.w), static_cast<double>(r.h) };
    };

    sm_.Request("happy", true); // Wake action group
    if (sm_.CurrentId() == "idle") sm_.Request("idle", true);
    Render();
    return true;
}

void PetStage::Shutdown() {
    window_.reset();
}

void PetStage::RequestAction(const std::string& id, bool byEvent) {
    sm_.Request(id, byEvent);
}

void PetStage::ToggleClickThrough() { SetClickThrough(!clickThrough_); }

void PetStage::SetClickThrough(bool on) {
    clickThrough_ = on;
    if (window_) {
        window_->SetClickThrough(on);
        // Keep passive overlays disabled so clicks truly pass through to desktop/apps.
        HWND hwnd = reinterpret_cast<HWND>(window_->Hwnd());
        if (hwnd) EnableWindow(hwnd, !on);
    }
}

void PetStage::SetTopMost(bool on) {
    topMost_ = on;
    if (window_) window_->SetTopMost(on);
    if (engine_) engine_->EnforceZOrder();
}

void PetStage::SetScale(double scale) {
    scale_ = std::clamp(scale, 0.5, 3.0);
    if (window_) {
        const auto pos = window_->Position();
        const int size = static_cast<int>(150 * scale_);
        window_->SetGeometry(pos.first, pos.second, size, size);
    }
    frameIndex_ = 0;
    Render();
}

void PetStage::StartMoveTo(double x, double y, double radius) {
    const auto pos = Position();
    if (!movement_.IsMoving()) {
        movement_.Start({ x, y }, radius, { static_cast<double>(pos.first), static_cast<double>(pos.second) });
    } else {
        movement_.UpdateTarget({ x, y }, radius);
    }
    if (sm_.CurrentId() != "moving") {
        sm_.Request("moving", true);
    }
}

void PetStage::Teleport(int x, int y) {
    movement_.Stop({ static_cast<double>(x), static_cast<double>(y) });
    if (window_) window_->SetGeometry(x, y, window_->Width(), window_->Height());
    if (sm_.CurrentId() == "moving") sm_.Request("idle", true);
}

std::pair<int, int> PetStage::Position() const {
    return window_ ? window_->Position() : std::make_pair(0, 0);
}

float PetStage::CenterX() const {
    const auto p = Position();
    return static_cast<float>(p.first) + (window_ ? window_->Width() * 0.5f : 75.0f);
}

float PetStage::CenterY() const {
    const auto p = Position();
    return static_cast<float>(p.second) + (window_ ? window_->Height() * 0.5f : 75.0f);
}

void PetStage::OnStateEntered(const Aemeath::Core::Pet::ActionSpec& next, const Aemeath::Core::Pet::ActionSpec* prev) {
    (void)prev;
    frameIndex_ = 0;
    frameAccumMs_ = 0.0;
    if (next.layer == Aemeath::Core::Pet::ActionLayer::Base) {
        director_.OnEnterBase(next.id);
    } else {
        director_.OnLeaveBase();
        if (onActionStarted) onActionStarted(next.id);
    }
    Render();
}

void PetStage::AdvanceFrame() {
    const auto& spec = sm_.CurrentSpec();
    const auto gifPath = gifDir_ / Aemeath::Core::Platform::Utf8Path(spec.gifFile);
    const std::size_t frameCount = engine_->DecodedFrameCount(gifPath);
    if (frameCount == 0) return;
    const int delayMs = std::max(30, engine_->FrameDelayMs(gifPath, frameIndex_));
    frameAccumMs_ += delayMs;
    frameIndex_ += 1;
    if (frameIndex_ >= frameCount) {
        frameIndex_ = 0;
        sm_.NotifyLoopCompleted();
    }
}

void PetStage::Render() {
    if (!window_) return;
    const auto& spec = sm_.CurrentSpec();
    const auto gifPath = gifDir_ / Aemeath::Core::Platform::Utf8Path(spec.gifFile);
    DrawCanvas c(window_->Width(), window_->Height());
    auto sprite = engine_->ResourceFromFile(gifPath, frameIndex_);
    if (sprite.has_value()) {
        c.Sprite(*sprite, 0, 0, static_cast<float>(window_->Width()), static_cast<float>(window_->Height()), static_cast<float>(opacity_), flipped_, LayerMainPet);
    }
    window_->Render(c);
}

bool PetStage::HandleEvent(const fsdx_event& ev, bool& outDoubleClick) {
    outDoubleClick = false;
    if (!window_ || ev.window != window_->Handle()) return false;

    switch (ev.type) {
    case FSDX_EVENT_POINTER_PRESS: {
        if (ev.button == 2) return false; // bubble up to app context menu handler
        // Left press: begin drag candidate.
        dragging_ = true;
        dragOffsetX_ = ev.x; dragOffsetY_ = ev.y;
        dragStartX_ = ev.screen_x; dragStartY_ = ev.screen_y;
        dragTrail_.clear();
        movement_.Stop({ static_cast<double>(ev.screen_x - dragOffsetX_), static_cast<double>(ev.screen_y - dragOffsetY_) });
        return true;
    }
    case FSDX_EVENT_POINTER_MOVE:
        if (dragging_) {
            const int nx = ev.screen_x - dragOffsetX_;
            const int ny = ev.screen_y - dragOffsetY_;
            if (std::abs(ev.screen_x - dragStartX_) + std::abs(ev.screen_y - dragStartY_) > 5) {
                const auto& cur = sm_.CurrentId();
                if (cur != "drag") sm_.Request("moving", true);
                petActionTransitionFromMoving_ = true;
            }
            window_->SetGeometry(nx, ny, window_->Width(), window_->Height());
            const auto now = GetTickCount64();
            dragTrail_.push_back({ now, ev.screen_x, ev.screen_y });
            while (!dragTrail_.empty() && now - dragTrail_.front().t > 160) dragTrail_.erase(dragTrail_.begin());
        }
        return true;
    case FSDX_EVENT_POINTER_RELEASE:
        if (dragging_) {
            const bool moved = std::abs(ev.screen_x - dragStartX_) + std::abs(ev.screen_y - dragStartY_) > 8;
            dragging_ = false;
            if (petActionTransitionFromMoving_) {
                petActionTransitionFromMoving_ = false;
                sm_.Request("idle", false);
            } else if (!moved) {
                director_.OnMouseClickLeft();
            }
        }
        return true;
    case FSDX_EVENT_CLOSE:
        return true;
    default:
        return false;
    }
}

void PetStage::Tick(double dtSec) {
    if (!window_) return;
    const std::uint64_t nowMs = GetTickCount64();

    // 50ms movement ticks (original TIMING tick interval)
    moveTickAccumMs_ += static_cast<std::uint64_t>(std::max(0.0, dtSec * 1000.0));
    bool moved = false;
    while (moveTickAccumMs_ >= 50) {
        moveTickAccumMs_ -= 50;
        if (movement_.IsMoving() && !dragging_) {
            if (movement_.UpdateTick()) {
                const auto target = movement_.Target();
                const int px = static_cast<int>(target.x), py = static_cast<int>(target.y);
                window_->SetGeometry(px, py, window_->Width(), window_->Height());
                flipped_ = false;
                sm_.Request("idle", false);
                director_.leopardPositions.clear(); // force next wander recalc fresh
                director_.Tick(nowMs, dragging_);
                Render();
                return;
            } else {
                flipped_ = movement_.Flipped();
                const auto ip = movement_.InterpolatedPosition(0.5);
                window_->SetGeometry(static_cast<int>(ip.x), static_cast<int>(ip.y), window_->Width(), window_->Height());
                moved = true;
            }
        }
    }

    director_.Tick(nowMs, dragging_);
    const bool wanderingMoving = movement_.IsMoving();
    const bool animTick = wanderingMoving || moved;

    frameAccumMs_ += dtSec * 1000.0;
    const auto& spec = sm_.CurrentSpec();
    const auto gifPath = gifDir_ / Aemeath::Core::Platform::Utf8Path(spec.gifFile);
    const std::size_t frameCount = engine_->DecodedFrameCount(gifPath);
    bool frameChanged = false;
    if (frameCount > 0) {
        const int delayMs = std::max(30, engine_->FrameDelayMs(gifPath, frameIndex_));
        if (frameAccumMs_ >= delayMs) {
            frameAccumMs_ -= delayMs;
            ++frameIndex_;
            if (frameIndex_ >= frameCount) {
                frameIndex_ = 0;
                sm_.NotifyLoopCompleted();
            }
            frameChanged = true;
        }
    }
    if (frameChanged || animTick) Render();
}

void PetStage::RenderSeSequence(const std::vector<std::filesystem::path>& files, float targetWidth, bool flippingToDesktop) {
    (void)files; (void)targetWidth; (void)flippingToDesktop;
}

} // namespace Aemeath::Application
