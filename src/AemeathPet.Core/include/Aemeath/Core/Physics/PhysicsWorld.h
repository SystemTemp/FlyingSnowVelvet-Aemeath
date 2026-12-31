#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Aemeath::Core::Physics {

struct PhysicsBody {
    int id { 0 };
    double x { 0 };
    double y { 0 };
    double vx { 0 };
    double vy { 0 };
    double groundY { 0 };
    int width { 50 };
    int height { 50 };
    int maxBounces { 5 };
    int bounceCount { 0 };
    bool gravityEnabled { true };
    bool active { true };
    double bounceVxRetain { -1.0 };
    double airResistance { -1.0 };
    double lifeRemainingSec { -1.0 };

    std::function<void(const PhysicsBody&, bool stopped)> onStep;
    std::function<void(const std::string& side)> onWallHit;
};

struct PhysicsWorldConfig {
    double gravity { 0.55 };
    double bounceVyRetain { 0.62 };
    double bounceVxRetain { 0.86 };
    double minBounceVy { 1.6 };
    double minVelocity { 0.5 };
    double airResistance { 0.985 };
    int substeps { 2 };
};

class PhysicsWorld final {
public:
    void Configure(const PhysicsWorldConfig& cfg) noexcept { config_ = cfg; }
    [[nodiscard]] const PhysicsWorldConfig& Config() const noexcept { return config_; }

    int Add(PhysicsBody body);
    bool Remove(int id);
    PhysicsBody* Find(int id) noexcept;
    void Clear();
    void Step(double scale, int screenLeft, int screenTop, int screenRight, int screenBottom);
    void ApplyThrow(int id, double vx, double vy);

    [[nodiscard]] const std::vector<PhysicsBody>& Bodies() const noexcept { return bodies_; }

private:
    PhysicsWorldConfig config_ {};
    std::vector<PhysicsBody> bodies_;
    int nextId_ { 1 };
};

} // namespace Aemeath::Core::Physics
