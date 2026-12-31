#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Aemeath::Core::Pet {

struct Point2D {
    double x { 0 };
    double y { 0 };
};

struct RectArea {
    double x { 0 };
    double y { 0 };
    double w { 0 };
    double h { 0 };

    bool Contains(double px, double py) const noexcept {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
    bool Intersects(const RectArea& o) const noexcept {
        return !(x + w <= o.x || o.x + o.w <= x || y + h <= o.y || o.y + o.h <= y);
    }
};

struct MovementSettings {
    double minSpeed { 2.5 };
    double acceleration { 0.25 };
    double maxSpeed { 5.0 };
    double decelDistance { 100.0 };
};

class MovementController final {
public:
    explicit MovementController(MovementSettings settings = {}) : settings_(settings) {}

    void Start(Point2D target, double arrivalRadius = 1.0, Point2D current = {});
    void UpdateTarget(Point2D target, double arrivalRadius = -1.0);
    void Stop(Point2D current = {});
    void SyncPosition(Point2D pos) noexcept;
    bool UpdateTick();
    Point2D InterpolatedPosition(double alpha) const noexcept;

    [[nodiscard]] bool IsMoving() const noexcept { return moving_; }
    [[nodiscard]] bool Flipped() const noexcept { return flipped_; }
    void SetFlipped(bool value) noexcept { flipped_ = value; }
    [[nodiscard]] Point2D Target() const noexcept { return target_; }
    [[nodiscard]] double CurrentSpeed() const noexcept { return speed_; }

private:
    MovementSettings settings_;
    bool moving_ { false };
    bool flipped_ { false };
    Point2D target_ {};
    double arrivalRadius_ { 1.0 };
    double speed_ { 2.5 };
    Point2D prev_ {};
    Point2D current_ {};
    Point2D render_ {};
};

struct WanderObstacle { RectArea area; };

class BehaviorDirector final {
public:
    std::function<Point2D()> getPosition;
    std::function<void(Point2D, double)> startMove;
    std::function<bool()> isMoving;
    std::function<void(const std::string&, bool)> requestAction;
    std::function<RectArea()> virtualScreenRect;
    std::function<bool()> gameModeActive;

    void ResetTimers(std::uint64_t nowMs);
    void Tick(std::uint64_t nowMs, bool dragging);
    void OnMouseClickLeft();
    void OnEnterBase(const std::string& actionId) { (void)actionId; }
    void OnLeaveBase() {}

    std::vector<Point2D> leopardPositions;
    std::vector<Point2D> sofaPositions;
    std::vector<Point2D> speakerPositions;
    std::vector<WanderObstacle> blockedRects;

    void SetPausedBySofa(bool paused) noexcept { pausedBySofa_ = paused; }
    [[nodiscard]] bool PausedBySofa() const noexcept { return pausedBySofa_; }

private:
    bool IsTargetBlocked(Point2D p) const;
    Point2D PickRandomWanderPoint() ;
    double NextUnit();
    int RandInt(int lo, int hi);

    std::uint64_t rngState_ { 0x51A7E00011ULL };
    std::uint64_t nextBehaviorMs_ { 0 };
    std::uint64_t nextWanderMs_ { 0 };
    bool trackingLeopard_ { false };
    bool pausedBySofa_ { false };
    std::uint64_t leopardDeadlineMs_ { 0 };
};

} // namespace Aemeath::Core::Pet
