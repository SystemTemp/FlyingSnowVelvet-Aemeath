#pragma once

#include "Aemeath/Core/Physics/PhysicsWorld.h"
#include "Aemeath/Dx/DxEngine.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
enum class WorldObjectType { SnowLeopard, SnowPile, Sofa, Mortor, Clock, Speaker, Snowball };

class WorldObjectManager final {
public:
    std::shared_ptr<DxEngine> engine;
    std::filesystem::path rescRoot;
    std::function<void(const std::string& trigger, const std::string& detail)> onEvent; // sound/action/notify

    void Initialize(std::shared_ptr<DxEngine> enginePtr, const std::filesystem::path& resc);
    void Shutdown();

    // kind: "雪豹" / "雪堆" / "沙发" / "摩托" / "闹钟" / "音响" / "雪球"
    int Spawn(const std::string& kindName, int count = 1, const std::vector<int>& args = {}, int targetType = -1);
    void ClearAll();
    int CleanupByKind(const std::string& kindName);
    void ToggleGravity(const std::string& kindName);

    // Handles FSDX events for world-object windows. Returns true if consumed.
    bool HandleDxEvent(const fsdx_event& ev);
    void Tick(double dtSec);
    void HandleKeyState(bool leftDown, bool rightDown, bool upDown);

    [[nodiscard]] std::vector<std::pair<int, int>> PositionsOf(const std::string& kindName) const;
    [[nodiscard]] std::size_t Count() const noexcept { return objects_.size(); }

private:
    struct Obj {
        int id { 0 };
        WorldObjectType type { WorldObjectType::Snowball };
        std::shared_ptr<DxWindow> window;
        int physId { 0 };
        int w { 80 }, h { 80 };
        bool flipped { false };
        double opacity { 1.0 };
        double lifeSec { -1.0 };
        double fadeTimer { 0.0 };
        bool fading { false };
        double countdownSec { 30.0 };
        bool clockAlarm { false };
        double batchTimer { 0.0 };
        int motorVyDir { 0 };
        double motorSpeed { 0.0 };
        double jumpCharges { 2.0 };
        double jumpRecharge { 0.0 };
        std::uint64_t lastFlipMs { 0 };

        bool dragging { false };
        int dragOffsetX { 0 }, dragOffsetY { 0 };
        struct Sample { std::uint64_t t; double x, y; };
        std::vector<Sample> trail;
    };

    void SpawnOne(WorldObjectType type, int spawnX = -1, int spawnY = -1, double countdown = 30.0);
    void DestroyObject(int id, bool fadeout);
    void RenderObject(Obj& o);
    void StartDrag(Obj& o, int localX, int localY);
    void UpdateDrag(Obj& o, int screenX, int screenY);
    void EndDrag(Obj& o);
    WorldObjectType KindFromName(const std::string& kindName) const;
    static std::string TypeToKind(WorldObjectType t);

    std::filesystem::path root_;
    std::vector<std::shared_ptr<Obj>> objects_;
    Aemeath::Core::Physics::PhysicsWorld physics_;
    std::map<int, std::shared_ptr<Obj>> byPhysId_;
    int nextObjId_ { 1 };
    bool gravityOverrides_[7] {};
    std::uint64_t lastSnowpileSpawnMs_ { 0 };
};

} // namespace Aemeath::Application
