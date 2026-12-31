#include "TestSupport.h"

#include "Aemeath/Core/Physics/PhysicsWorld.h"
#include "Aemeath/Core/Pet/ActionStateMachine.h"
#include "Aemeath/Core/Pet/MovementAndWander.h"

using namespace Aemeath::Core::Pet;
using namespace Aemeath::Core::Physics;

AE_TEST(ActionTable_AllSpecsValid) {
    const auto& all = ActionCatalog::All();
    AE_EXPECT_EQ(all.size(), static_cast<std::size_t>(11));
    for (const auto& s : all) {
        AE_EXPECT(ActionCatalog::Find(s.id) != nullptr);
        if (s.layer == ActionLayer::Base && s.id != "idle") AE_EXPECT_EQ(s.loops, -1);
    }
}

AE_TEST(ActionStateMachine_TransitionMatrixAndLoops) {
    ActionStateMachine sm;
    AE_EXPECT_EQ(sm.CurrentId(), std::string("idle"));
    AE_EXPECT(sm.Request("wave", false));
    AE_EXPECT_EQ(sm.CurrentId(), std::string("wave"));
    AE_EXPECT(!sm.Request("jumping", false));
    AE_EXPECT(sm.Request("moving", false));
    AE_EXPECT_EQ(sm.CurrentId(), std::string("moving"));
    AE_EXPECT(!sm.Request("play", false));
    AE_EXPECT(sm.Request("play", true));
    AE_EXPECT_EQ(sm.CurrentId(), std::string("play"));
    AE_EXPECT(sm.Request("wave", false));
    sm.NotifyLoopCompleted();
    AE_EXPECT_EQ(sm.CurrentId(), std::string("wave"));
    sm.NotifyLoopCompleted();
    const auto* back = ActionCatalog::Find(sm.CurrentId());
    AE_EXPECT(back != nullptr && back->InGroup("idle"));
}

AE_TEST(ActionStateMachine_IdlePoolSkipsSingingWithoutMusic) {
    std::uint64_t seed = 42;
    ActionCatalog cat;
    for (int i = 0; i < 500; ++i) {
        const auto pick = cat.PickIdle(false, false, seed);
        const auto* spec = ActionCatalog::Find(pick);
        AE_EXPECT(spec != nullptr && !spec->InGroup("singing"));
    }
}

AE_TEST(MovementController_AcceleratesAndArrives) {
    MovementController mc;
    mc.SyncPosition({ 0, 0 });
    mc.Start({ 200, 0 }, 2.0);
    AE_EXPECT(mc.IsMoving());
    double prevSpeed = mc.CurrentSpeed();
    int ticks = 0;
    while (mc.IsMoving() && ticks < 500) {
        mc.UpdateTick();
        if (mc.CurrentSpeed() + 1e-9 < prevSpeed && ticks < 4) AE_EXPECT(false);
        prevSpeed = mc.CurrentSpeed();
        ++ticks;
    }
    AE_EXPECT(!mc.IsMoving());
}

AE_TEST(PhysicsWorld_BouncesAndSettles) {
    PhysicsWorld world;
    PhysicsBody b;
    b.x = 100; b.y = 0; b.vx = 10; b.vy = 0; b.groundY = 500; b.width = 50; b.height = 50; b.maxBounces = 4;
    world.Add(b);
    int steps = 0;
    bool anyBounce = false;
    while (steps++ < 2000) {
        world.Step(1.0, 0, 0, 1280, 720);
        for (const auto& body : world.Bodies()) if (body.bounceCount > 0) anyBounce = true;
        if (!world.Bodies().empty() && !world.Bodies().front().active) break;
    }
    AE_EXPECT(anyBounce);
    AE_EXPECT(!world.Bodies().front().active);
}
