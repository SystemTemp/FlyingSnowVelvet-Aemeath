#include "Aemeath/Core/Pet/MovementAndWander.h"
#include "Aemeath/Core/Pet/ActionCatalog.h"

#include <algorithm>
#include <cmath>

namespace Aemeath::Core::Pet {

void MovementController::Start(Point2D target, double arrivalRadius, Point2D current) {
    SyncPosition(current);
    target_ = target;
    moving_ = true;
    speed_ = settings_.minSpeed;
    arrivalRadius_ = std::max(1.0, arrivalRadius);
}

void MovementController::UpdateTarget(Point2D target, double arrivalRadius) {
    if (!moving_) return;
    target_ = target;
    if (arrivalRadius > 0.0) arrivalRadius_ = std::max(1.0, arrivalRadius);
}

void MovementController::Stop(Point2D current) {
    moving_ = false;
    flipped_ = false;
    speed_ = settings_.minSpeed;
    arrivalRadius_ = 1.0;
    SyncPosition(current);
}

void MovementController::SyncPosition(Point2D pos) noexcept {
    prev_ = current_ = render_ = pos;
}

bool MovementController::UpdateTick() {
    if (!moving_) return false;
    const double dx = target_.x - current_.x;
    const double dy = target_.y - current_.y;
    const double dist = std::sqrt(dx * dx + dy * dy);
    prev_ = current_;
    if (dist <= arrivalRadius_ || dist < 1e-6) {
        moving_ = false;
        flipped_ = false;
        speed_ = settings_.minSpeed;
        return true;
    }
    flipped_ = dx < 0.0;
    if (dist > settings_.decelDistance && settings_.decelDistance > 0.0) {
        speed_ = std::min(settings_.maxSpeed, speed_ + settings_.acceleration);
    } else {
        const double ratio = std::max(0.0, dist) / std::max(1.0, settings_.decelDistance);
        speed_ = std::max(settings_.minSpeed, settings_.minSpeed + (settings_.maxSpeed - settings_.minSpeed) * ratio * 0.5);
    }
    const double step = std::min(std::max(speed_, settings_.minSpeed), dist);
    current_.x += dx / dist * step;
    current_.y += dy / dist * step;
    return false;
}

Point2D MovementController::InterpolatedPosition(double alpha) const noexcept {
    const double a = std::clamp(alpha, 0.0, 1.0);
    return Point2D { prev_.x + (current_.x - prev_.x) * a, prev_.y + (current_.y - prev_.y) * a };
}

double BehaviorDirector::NextUnit() {
    rngState_ ^= rngState_ >> 12;
    rngState_ ^= rngState_ << 25;
    rngState_ ^= rngState_ >> 27;
    return static_cast<double>((rngState_ * 0x2545F4914F6CDD1DULL) >> 11) * (1.0 / 9007199254740992.0);
}

int BehaviorDirector::RandInt(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(NextUnit() * (hi - lo + 1)) % (hi - lo + 1);
}

void BehaviorDirector::ResetTimers(std::uint64_t nowMs) {
    nextBehaviorMs_ = nowMs + static_cast<std::uint64_t>(RandInt(10000, 20000));
    nextWanderMs_ = nowMs + static_cast<std::uint64_t>(RandInt(5000, 20000));
}

bool BehaviorDirector::IsTargetBlocked(Point2D p) const {
    if (gameModeActive && gameModeActive()) return true;
    for (const auto& obs : blockedRects) if (obs.area.Contains(p.x, p.y)) return true;
    return false;
}

Point2D BehaviorDirector::PickRandomWanderPoint() {
    RectArea screen { 0, 0, 1920, 1080 };
    if (virtualScreenRect) screen = virtualScreenRect();
    for (int attempt = 0; attempt < 16; ++attempt) {
        Point2D p {
            static_cast<double>(RandInt(static_cast<int>(screen.x + 100), static_cast<int>(screen.x + std::max(120.0, screen.w - 200)))),
            static_cast<double>(RandInt(static_cast<int>(screen.y + 100), static_cast<int>(screen.y + std::max(120.0, screen.h - 200)))),
        };
        if (!IsTargetBlocked(p)) return p;
    }
    return Point2D { screen.x + screen.w * 0.5, screen.y + screen.h * 0.5 };
}

void BehaviorDirector::Tick(std::uint64_t nowMs, bool dragging) {
    if (dragging || (gameModeActive && gameModeActive())) return;

    if (getPosition && !sofaPositions.empty()) {
        const auto pos = getPosition();
        bool near = false;
        for (const auto& s : sofaPositions) {
            const double dx = s.x - pos.x;
            const double dy = s.y - pos.y;
            if (dx * dx + dy * dy < 60.0 * 60.0) { near = true; break; }
        }
        pausedBySofa_ = near;
    }

    if (trackingLeopard_) {
        if (isMoving && !isMoving()) {
            trackingLeopard_ = false;
        } else if (!leopardPositions.empty() && getPosition && startMove) {
            Point2D nearest = leopardPositions.front();
            double best = 1e18;
            const auto pos = getPosition();
            for (const auto& l : leopardPositions) {
                const double d = (l.x - pos.x) * (l.x - pos.x) + (l.y - pos.y) * (l.y - pos.y);
                if (d < best) { best = d; nearest = l; }
            }
            if (nowMs < leopardDeadlineMs_) startMove(nearest, 24.0);
            else trackingLeopard_ = false;
        } else {
            trackingLeopard_ = false;
        }
        return;
    }

    if (nowMs >= nextWanderMs_) {
        nextWanderMs_ = nowMs + static_cast<std::uint64_t>(RandInt(5000, 20000));
        const bool moving = isMoving && isMoving();
        if (!pausedBySofa_ && !moving && startMove) {
            const Point2D pos = getPosition ? getPosition() : Point2D{0, 0};
            auto findNearest = [](const std::vector<Point2D>& pts, Point2D from) -> Point2D {
                Point2D bestPt = pts.empty() ? Point2D{} : pts.front();
                double best = 1e18;
                for (const auto& p : pts) {
                    const double d = (p.x - from.x) * (p.x - from.x) + (p.y - from.y) * (p.y - from.y);
                    if (d < best) { best = d; bestPt = p; }
                }
                return bestPt;
            };
            if (!leopardPositions.empty()) {
                trackingLeopard_ = true;
                leopardDeadlineMs_ = nowMs + 5000;
                startMove(findNearest(leopardPositions, pos), 24.0);
            } else if (!sofaPositions.empty()) {
                startMove(findNearest(sofaPositions, pos), 40.0);
            } else if (!speakerPositions.empty() && NextUnit() < 0.6) {
                const auto sp = findNearest(speakerPositions, pos);
                const double ang = NextUnit() * 6.28318;
                startMove(Point2D { sp.x + std::cos(ang) * 120.0, sp.y + std::sin(ang) * 120.0 }, 16.0);
            } else {
                startMove(PickRandomWanderPoint(), 12.0);
            }
        }
    }

    if (nowMs >= nextBehaviorMs_) {
        nextBehaviorMs_ = nowMs + static_cast<std::uint64_t>(RandInt(10000, 20000));
        if (!(isMoving && isMoving()) && requestAction) requestAction("idle", false);
    }
}

void BehaviorDirector::OnMouseClickLeft() {
    if (isMoving && isMoving()) return;
    const auto choices = ActionCatalog::GroupIds("click");
    if (!choices.empty() && requestAction) {
        requestAction(choices[static_cast<std::size_t>(RandInt(0, static_cast<int>(choices.size()) - 1))], true);
    }
}

} // namespace Aemeath::Core::Pet
