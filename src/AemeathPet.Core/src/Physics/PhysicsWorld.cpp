#include "Aemeath/Core/Physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace Aemeath::Core::Physics {

int PhysicsWorld::Add(PhysicsBody body) {
    body.id = nextId_++;
    bodies_.push_back(std::move(body));
    return bodies_.back().id;
}

bool PhysicsWorld::Remove(int id) {
    const auto oldSize = bodies_.size();
    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(), [id](const PhysicsBody& b) { return b.id == id; }), bodies_.end());
    return bodies_.size() != oldSize;
}

PhysicsBody* PhysicsWorld::Find(int id) noexcept {
    for (auto& b : bodies_) if (b.id == id) return &b;
    return nullptr;
}

void PhysicsWorld::Clear() { bodies_.clear(); }

void PhysicsWorld::ApplyThrow(int id, double vx, double vy) {
    auto* b = Find(id);
    if (!b) return;
    b->vx = vx; b->vy = vy; b->active = true; b->bounceCount = 0; b->gravityEnabled = true;
}

void PhysicsWorld::Step(double scale, int screenLeft, int screenTop, int screenRight, int screenBottom) {
    scale = std::clamp(scale, 0.05, 4.0);
    const int substeps = std::max(1, config_.substeps);
    for (auto& body : bodies_) {
        if (!body.active) continue;
        if (body.lifeRemainingSec >= 0.0) {
            body.lifeRemainingSec -= (16.6667 * scale) / 1000.0;
            if (body.lifeRemainingSec <= 0.0) {
                body.active = false;
                if (body.onStep) body.onStep(body, true);
                continue;
            }
        }
        const double leftLimit = screenLeft;
        const double rightLimit = static_cast<double>(screenRight) - body.width;
        const double topLimit = screenTop;
        const double bottomLimit = static_cast<double>(screenBottom) - body.height;
        const double vxRetain = body.bounceVxRetain >= 0.0 ? body.bounceVxRetain : config_.bounceVxRetain;
        bool stopped = false;
        bool anyWallHit = false;
        std::string wallSide;

        for (int s = 0; s < substeps && body.active; ++s) {
            const double stepScale = scale / substeps;
            if (body.gravityEnabled) {
                body.vy += config_.gravity * stepScale * 2.0;
            } else {
                const double air = body.airResistance >= 0.0 ? body.airResistance : config_.airResistance;
                const double f = std::pow(air, stepScale);
                body.vx *= f; body.vy *= f;
            }
            body.x += body.vx * stepScale;
            body.y += body.vy * stepScale;

            if (body.x <= leftLimit) { body.x = leftLimit; body.vx = std::abs(body.vx); anyWallHit = true; wallSide = "left"; }
            else if (body.x >= rightLimit) { body.x = rightLimit; body.vx = -std::abs(body.vx); anyWallHit = true; wallSide = "right"; }

            if (body.gravityEnabled && body.y >= body.groundY) {
                body.y = body.groundY;
                body.vy = -std::abs(body.vy) * config_.bounceVyRetain;
                body.vx *= vxRetain;
                ++body.bounceCount;
                if (std::abs(body.vy) < config_.minBounceVy || body.bounceCount >= body.maxBounces) {
                    body.vy = 0.0; body.vx = 0.0; body.active = false; stopped = true;
                }
            }
            if (!body.gravityEnabled) {
                if (body.y <= topLimit) { body.y = topLimit; body.vy = std::abs(body.vy); anyWallHit = true; wallSide = "top"; }
                else if (body.y >= bottomLimit) { body.y = bottomLimit; body.vy = -std::abs(body.vy); anyWallHit = true; wallSide = "bottom"; }
                if (std::abs(body.vx) < config_.minVelocity && std::abs(body.vy) < config_.minVelocity) {
                    body.vx = body.vy = 0.0; body.active = false; stopped = true;
                }
            }
        }
        if (anyWallHit && body.onWallHit) body.onWallHit(wallSide);
        if (body.onStep) body.onStep(body, stopped);
    }
}

} // namespace Aemeath::Core::Physics
