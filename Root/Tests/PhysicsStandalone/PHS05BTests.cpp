// 独立した剛体WorldのCPU公開ヘッダーだけをincludeする。Scene、Entity、PhysicsWorldは使わない。
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>

namespace Physics = Raven::ph;
using MathVec3 = Raven::math::Vec3;
using BodyType = Raven::BodyType;
using ColliderType = Raven::ColliderType;
using RigidBodyDescription = Physics::RigidBodyDescription;
using RigidBodyId = Physics::RigidBodyId;
using RigidBodyState = Physics::RigidBodyState;
using RigidBodyWorld = Physics::RigidBodyWorld;
using StepResult = Physics::RigidBodyStepResult;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float TimeStep = 1.0f / 60.0f;

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

RigidBodyDescription DescribeSphere(const MathVec3& position, float radius = 0.5f)
{
    RigidBodyDescription description{};
    description.Shape.Type = ColliderType::Sphere;
    description.Shape.Radius = radius;
    description.Pose.Position = position;
    return description;
}

RigidBodyDescription DescribeBox(const MathVec3& position, const MathVec3& halfExtents, BodyType type = BodyType::Dynamic)
{
    RigidBodyDescription description{};
    description.Shape.HalfExtents = halfExtents;
    description.Pose.Position = position;
    description.Type = type;
    return description;
}

RigidBodyDescription DescribeFloor(float height = 0.0f)
{
    RigidBodyDescription description{};
    description.Shape.Type = ColliderType::Plane;
    description.PlaneNormal = { 0.0f, 2.0f, 0.0f };
    description.PlaneOffset = height;
    description.Type = BodyType::Static;
    return description;
}

MathVec3 GetPosition(const RigidBodyWorld& world, RigidBodyId id)
{
    Physics::ShapePose pose{};
    Check(world.TryGetPose(id, pose), "pose of a living body");
    return pose.Position;
}

RigidBodyState GetState(const RigidBodyWorld& world, RigidBodyId id)
{
    RigidBodyState state{};
    Check(world.TryGetState(id, state), "state of a living body");
    return state;
}

void StepMany(RigidBodyWorld& world, int count, float dt = TimeStep)
{
    for (int step = 0; step < count; ++step)
    {
        Check(world.Step(dt) == StepResult::Completed, "step");
    }
}

void TestLifetime()
{
    RigidBodyWorld world;
    RigidBodyWorld other;
    Check(world.Step(TimeStep) == StepResult::Completed && world.GetStepCount() == 1, "empty world");
    Check(world.IsAlive(RigidBodyId{}) == false && world.DestroyBody({}) == false, "default id");

    RigidBodyDescription description = DescribeSphere({});
    description.UserValue = 42;
    const RigidBodyId a = world.CreateBody(description);
    const RigidBodyId foreign = other.CreateBody(description);
    std::uint64_t userValue = 0;
    Check(a.IsValid() && world.TryGetUserValue(a, userValue) && userValue == 42, "create");

    // 番号と世代が同じでも、別のWorldのIDは使えない。
    Check(foreign.Index == a.Index && foreign.Generation == a.Generation && (foreign == a) == false, "world id");
    Check(world.IsAlive(foreign) == false && world.DestroyBody(foreign) == false
        && world.AddForce(foreign, {}) == false && world.AddIgnorePair(a, foreign) == false, "foreign id");

    Check(world.DestroyBody(a) && world.DestroyBody(a) == false && world.GetBodyCount() == 0, "destroy once");
    const RigidBodyId b = world.CreateBody(description);
    Check(b.Index == a.Index && b.Generation != a.Generation, "slot reuse");
    RigidBodyState state{};
    Physics::ShapePose pose{};
    Check(world.TryGetState(a, state) == false && world.TryGetPose(a, pose) == false
        && world.SetVelocity(a, {}, {}) == false && world.WakeUp(a) == false, "stale id");

    Check(world.Clear() && world.GetBodyCount() == 0 && world.GetStepCount() == 0
        && world.GetSimulatedTime() == 0.0 && world.IsAlive(b) == false, "clear");
    Check(world.CreateBody(description).IsValid() && world.IsAlive(b) == false, "reuse after clear");
    Check(other.IsAlive(foreign), "clear does not affect other worlds");
}

void TestInvalidInput()
{
    RigidBodyWorld world;
    const auto isRejected = [&](const RigidBodyDescription& description)
    {
        return RigidBodyWorld::IsValidDescription(description) == false
            && world.CreateBody(description).IsValid() == false;
    };
    RigidBodyDescription description = DescribeSphere({ NaN, 0.0f, 0.0f });
    Check(isRejected(description), "nan position");
    description = DescribeSphere({}, 0.0f);
    Check(isRejected(description), "zero radius");
    for (const float mass : { 0.0f, -1.0f, NaN, std::numeric_limits<float>::infinity() })
    {
        description = DescribeSphere({});
        description.Mass = mass;
        Check(isRejected(description), "invalid mass");
    }
    description = DescribeSphere({});
    description.Material.StaticFriction = -0.1f;
    Check(isRejected(description), "negative friction");
    description = DescribeSphere({});
    description.LinearDamping = NaN;
    Check(isRejected(description), "nan damping");
    description = DescribeSphere({ 3.0e38f, 0.0f, 0.0f }, 3.0e38f);
    Check(isRejected(description), "overflowing bounds");
    description = DescribeSphere({});
    description.Type = BodyType::Static;
    description.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    Check(isRejected(description), "moving static body");
    description = DescribeFloor();
    description.Type = BodyType::Dynamic;
    Check(isRejected(description), "dynamic plane");
    description = DescribeFloor();
    description.PlaneNormal = {};
    Check(isRejected(description), "zero plane normal");
    description = {};
    description.Type = BodyType::Static;
    description.Shape.Type = ColliderType::StaticMesh;
    Check(isRejected(description), "mesh without geometry");
    Check(world.GetBodyCount() == 0, "rejected bodies are not registered");

    const RigidBodyId body = world.CreateBody(DescribeSphere({ 0.0f, 5.0f, 0.0f }));
    for (const float dt : { 0.0f, -TimeStep, NaN, std::numeric_limits<float>::infinity() })
    {
        Check(world.Step(dt) == StepResult::InvalidTimeStep, "invalid dt");
    }
    Check(world.GetStepCount() == 0 && GetPosition(world, body).y == 5.0f, "invalid dt changes nothing");
    Check(world.AddForce(body, { NaN, 0.0f, 0.0f }) == false && world.AddTorque(body, { NaN, 0.0f, 0.0f }) == false
        && world.AddImpulse(body, { NaN, 0.0f, 0.0f }) == false
        && world.AddImpulseAtPoint(body, { 1.0f, 0.0f, 0.0f }, { 0.0f, NaN, 0.0f }) == false
        && world.AddAngularImpulse(body, { NaN, 0.0f, 0.0f }) == false
        && world.SetVelocity(body, { NaN, 0.0f, 0.0f }, {}) == false
        && world.SetPose(body, { NaN, 0.0f, 0.0f }, {}) == false
        && world.SetGravity({ NaN, 0.0f, 0.0f }) == false && world.SetGravityField(nullptr) == false, "non-finite input");
    Physics::RigidBodyWorldSettings settings{};
    settings.ContactSolver.PenetrationSlop = NaN;
    Check(world.SetSettings(settings) == false, "non-finite settings");
    StepMany(world, 1);
    Check(std::isfinite(GetPosition(world, body).y), "state stays finite");
}

void TestForcesAndKinematics()
{
    RigidBodyWorld world;
    Check(world.SetGravity({}), "zero gravity");
    RigidBodyDescription description = DescribeSphere({});
    description.Mass = 2.0f;
    description.LinearDamping = 0.0f;
    description.AngularDamping = 0.0f;
    const RigidBodyId body = world.CreateBody(description);
    Check(world.AddForce(body, { 6.0f, 0.0f, 0.0f }) && world.AddForce(body, { 2.0f, 0.0f, 0.0f })
        && world.AddTorque(body, { 0.0f, 0.2f, 0.0f }), "add force");
    StepMany(world, 2, 0.5f);
    // 力は最初のStepだけに働く。慣性は 2/5 * 2 * 0.25 = 0.2。
    RigidBodyState state = GetState(world, body);
    Check(std::abs(state.LinearVelocity.x - 2.0f) < 1e-6f && std::abs(state.AngularVelocity.y - 0.5f) < 1e-5f, "force once");
    Check(std::abs(GetPosition(world, body).x - 2.0f) < 1e-6f && std::abs(world.GetSimulatedTime() - 1.0) < 1e-12, "position and time");
    Check(world.AddImpulse(body, { -4.0f, 0.0f, 0.0f }) && world.AddAngularImpulse(body, { 0.0f, -0.1f, 0.0f }), "impulse");
    state = GetState(world, body);
    Check(state.LinearVelocity.Length() < 1e-5f && state.AngularVelocity.Length() < 1e-5f, "impulse is immediate");

    description = DescribeBox({ 0.0f, 5.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }, BodyType::Kinematic);
    const RigidBodyId kinematic = world.CreateBody(description);
    Check(world.AddForce(kinematic, {}) == false && world.AddImpulse(kinematic, {}) == false
        && world.WakeUp(kinematic) == false, "kinematic ignores forces");
    Check(world.SetVelocity(kinematic, { 0.0f, 1.0f, 0.0f }, {}), "kinematic velocity");
    StepMany(world, 4, 0.25f);
    Check(std::abs(GetPosition(world, kinematic).y - 6.0f) < 1e-5f, "kinematic moves");
    Check(world.SetPose(kinematic, { 0.0f, 9.0f, 0.0f }, { 0.0f, 0.5f, 0.0f })
        && GetPosition(world, kinematic).y == 9.0f, "set pose");

    const RigidBodyId fixed = world.CreateBody(DescribeBox({ 0.0f, -9.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, BodyType::Static));
    Check(world.SetVelocity(fixed, {}, {}) == false && world.AddForce(fixed, {}) == false, "static ignores motion");

    // 質量中心をOffsetへ置いた剛体は、その中心が速度どおりに動く。
    description = DescribeBox({ 20.0f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.5f });
    description.Shape.Offset = { 0.4f, 0.0f, 0.0f };
    description.CenterMode = Physics::CenterOfMassMode::ShapeCenter;
    description.AngularVelocity = { 0.0f, 0.0f, 3.0f };
    const RigidBodyId offset = world.CreateBody(description);
    StepMany(world, 30);
    MathVec3 center{};
    Check(world.TryGetCenterOfMass(offset, center) && (center - MathVec3{ 20.4f, 0.0f, 0.0f }).Length() < 1e-4f
        && (GetPosition(world, offset) - MathVec3{ 20.0f, 0.0f, 0.0f }).Length() > 0.1f, "offset center of mass");
}

void TestContactAndSleep()
{
    RigidBodyWorld world;
    world.CreateBody(DescribeFloor(1.0f));
    std::vector<RigidBodyId> stack;
    for (int index = 0; index < 2; ++index)
    {
        stack.push_back(world.CreateBody(DescribeBox({ 0.0f, 1.5f + static_cast<float>(index), 0.0f }, { 0.5f, 0.5f, 0.5f })));
    }
    const RigidBodyId ball = world.CreateBody(DescribeSphere({ 5.0f, 3.0f, 0.0f }));
    StepMany(world, 600);
    for (std::size_t index = 0; index < stack.size(); ++index)
    {
        const MathVec3 position = GetPosition(world, stack[index]);
        Check((position - MathVec3{ 0.0f, 1.5f + static_cast<float>(index), 0.0f }).Length() < 0.02f, "stack stays");
    }
    Check(std::abs(GetPosition(world, ball).y - 1.5f) < 0.01f, "ball rests on the plane");
    Check(world.GetContacts().size() == 3, "contacts");

    // 静止した剛体は接触があってもSleepを続け、位置も変わらない。
    const MathVec3 resting = GetPosition(world, stack[1]);
    for (int step = 0; step < 120; ++step)
    {
        StepMany(world, 1);
        Check(GetState(world, stack[0]).IsSleeping && GetState(world, stack[1]).IsSleeping
            && GetState(world, ball).IsSleeping, "resting bodies stay asleep");
    }
    Check(GetPosition(world, stack[1]) == resting && world.GetContacts().size() == 3, "sleeping body does not move");

    // 支えを取り除いたとき起こさなければ、接触を失った箱は空中でSleepしたままになる。
    Check(world.DestroyBody(stack[0]), "remove support");
    Check(GetState(world, stack[1]).IsSleeping == false, "neighbor wakes");
    for (const Physics::RigidBodyContact& contact : world.GetContacts())
    {
        Check(world.IsAlive(contact.A) && world.IsAlive(contact.B), "no contact with destroyed body");
    }
    StepMany(world, 300);
    Check(std::abs(GetPosition(world, stack[1]).y - 1.5f) < 0.02f, "stack falls");

    // 落ちてきた剛体は、触れた積み重ねを全部起こす。離れた球は起こさない。
    StepMany(world, 300);
    const RigidBodyId top = world.CreateBody(DescribeBox({ 0.0f, 2.5f, 0.0f }, { 0.5f, 0.5f, 0.5f }));
    StepMany(world, 300);
    Check(GetState(world, stack[1]).IsSleeping && GetState(world, top).IsSleeping, "new stack sleeps");
    world.CreateBody(DescribeSphere({ 0.0f, 3.52f, 0.0f }));
    StepMany(world, 6);
    Check(GetState(world, stack[1]).IsSleeping == false && GetState(world, top).IsSleeping == false
        && GetState(world, ball).IsSleeping, "touched stack wakes together");
    // 重力を変えると、静止していた剛体も動き出す。
    Check(world.SetGravity({ 0.0f, 5.0f, 0.0f }), "reverse gravity");
    StepMany(world, 30);
    Check(GetPosition(world, ball).y > 1.9f, "gravity change wakes");

    // 力も接触もない剛体はSleepし、力積で起きる。
    RigidBodyWorld space;
    Check(space.SetGravity({}), "zero gravity");
    const RigidBodyId idle = space.CreateBody(DescribeSphere({}));
    StepMany(space, 60);
    Check(GetState(space, idle).IsSleeping && space.AddImpulse(idle, { 1.0f, 0.0f, 0.0f })
        && GetState(space, idle).IsSleeping == false, "sleep and wake");

    // Kinematicの床を動かすと、上の箱が押し上げられる。
    RigidBodyWorld lift;
    const RigidBodyId platform = lift.CreateBody(DescribeBox({}, { 2.0f, 0.5f, 2.0f }, BodyType::Kinematic));
    const RigidBodyId cargo = lift.CreateBody(DescribeBox({ 0.0f, 1.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }));
    StepMany(lift, 60);
    Check(lift.SetVelocity(platform, { 0.0f, 1.0f, 0.0f }, {}), "raise platform");
    StepMany(lift, 60);
    Check(std::abs(GetPosition(lift, cargo).y - 2.0f) < 0.05f && std::abs(GetPosition(lift, platform).y - 1.0f) < 1e-4f, "lift");
}

void TestRestitution()
{
    for (const std::uint32_t iterations : { 1u, 2u, 8u })
    {
        RigidBodyWorld world;
        Physics::RigidBodyWorldSettings settings{};
        settings.ContactSolver.VelocityIterations = iterations;
        Check(world.SetSettings(settings), "iterations");
        RigidBodyDescription description = DescribeFloor();
        description.Material.Restitution = 1.0f;
        world.CreateBody(description);
        // 1点で触れる球と、4点で触れる箱を、速さ4で床へ当てる。
        std::vector<RigidBodyId> bodies;
        description = DescribeSphere({ 0.0f, 0.52f, 0.0f });
        description.Material.Restitution = 0.5f;
        description.LinearDamping = 0.0f;
        description.LinearVelocity = { 0.0f, -4.0f, 0.0f };
        bodies.push_back(world.CreateBody(description));
        description.Shape.Type = ColliderType::Box;
        description.Pose.Position.x = 5.0f;
        bodies.push_back(world.CreateBody(description));
        std::array<float, 2> speeds{};
        for (int step = 0; step < 5; ++step)
        {
            StepMany(world, 1);
            for (std::size_t index = 0; index < bodies.size(); ++index)
            {
                speeds[index] = std::max(speeds[index], GetState(world, bodies[index]).LinearVelocity.y);
            }
        }
        // 床に触れる前の重力の加速を含め、近づく速さの半分で離れる。
        Check(std::abs(speeds[0] - 2.1f) < 0.12f, "sphere bounces");
        Check(iterations < 8u || std::abs(speeds[1] - 2.1f) < 0.12f, "box bounces");

        // 跳ね返りは小さくなり、最後は静止してSleepする。
        StepMany(world, 900);
        Check(GetState(world, bodies[0]).IsSleeping && std::abs(GetPosition(world, bodies[0]).y - 0.5f) < 0.01f, "bounce settles");
    }
}

void TestFilterAndTrigger()
{
    RigidBodyWorld world;
    const RigidBodyId floor = world.CreateBody(DescribeFloor());
    RigidBodyDescription description = DescribeSphere({ 0.0f, 0.5f, 0.0f });
    const RigidBodyId normal = world.CreateBody(description);
    description.Pose.Position.x = 3.0f;
    description.Filter.Mask = 2u;
    const RigidBodyId filtered = world.CreateBody(description);
    description.Filter = {};
    description.Pose.Position.x = 6.0f;
    const RigidBodyId ignored = world.CreateBody(description);
    description.Pose.Position.x = 9.0f;
    description.IsTrigger = true;
    const RigidBodyId trigger = world.CreateBody(description);
    Check(world.AddIgnorePair(ignored, floor) && world.IsPairIgnored(floor, ignored)
        && world.AddIgnorePair(ignored, ignored) == false, "ignore pair");
    StepMany(world, 1);
    bool hasTriggerContact = false;
    for (const Physics::RigidBodyContact& contact : world.GetContacts())
    {
        Check((contact.A == filtered || contact.A == ignored) == false, "excluded pair has no contact");
        hasTriggerContact = hasTriggerContact || (contact.A == trigger && contact.IsTrigger);
    }
    Check(hasTriggerContact, "trigger reports contact");
    StepMany(world, 30);
    Check(GetPosition(world, normal).y > 0.49f && GetPosition(world, filtered).y < 0.0f
        && GetPosition(world, ignored).y < 0.0f && GetPosition(world, trigger).y < 0.0f, "only the normal body is supported");
    Check(world.RemoveIgnorePair(floor, ignored) && world.RemoveIgnorePair(floor, ignored) == false, "remove ignore pair");

    // 除外は世代を含むため、番号を再利用した剛体へ引き継がない。
    Check(world.AddIgnorePair(normal, floor) && world.DestroyBody(normal), "destroy ignored body");
    const RigidBodyId reused = world.CreateBody(DescribeSphere({ 0.0f, 0.5f, 0.0f }));
    Check(reused.Index == normal.Index && world.IsPairIgnored(reused, floor) == false, "ignore pair is not inherited");
}

void TestJoint()
{
    RigidBodyWorld world;
    const RigidBodyId anchor = world.CreateBody(DescribeBox({}, { 0.1f, 0.1f, 0.1f }, BodyType::Static));
    std::vector<RigidBodyId> chain{ anchor };
    std::vector<Physics::RigidBodyJointId> joints;
    Physics::RigidBodyJointDescription description{};
    description.Frame.SwingLimitRadians = 3.0f;
    description.Frame.TwistMinRadians = -3.0f;
    description.Frame.TwistMaxRadians = 3.0f;
    for (int index = 0; index < 4; ++index)
    {
        RigidBodyDescription link = DescribeBox({ 0.5f + static_cast<float>(index), 0.0f, 0.0f }, { 0.5f, 0.1f, 0.1f });
        link.AllowSleep = false;
        chain.push_back(world.CreateBody(link));
        description.Parent = chain[index];
        description.Child = chain[index + 1];
        description.Frame.ParentLocalAnchor = { index == 0 ? 0.0f : 0.5f, 0.0f, 0.0f };
        description.Frame.ChildLocalAnchor = { -0.5f, 0.0f, 0.0f };
        joints.push_back(world.CreateJoint(description));
        Check(joints.back().IsValid(), "create joint");
    }
    float worst = 0.0f;
    for (int step = 0; step < 600; ++step)
    {
        StepMany(world, 1);
        for (std::size_t index = 1; index < chain.size(); ++index)
        {
            const RigidBodyState parent = GetState(world, chain[index - 1]);
            const RigidBodyState child = GetState(world, chain[index]);
            const float side = index == 1 ? 0.0f : 0.5f;
            const MathVec3 a = GetPosition(world, chain[index - 1]) + parent.Orientation.Rotate({ side, 0.0f, 0.0f });
            const MathVec3 b = GetPosition(world, chain[index]) + child.Orientation.Rotate({ -0.5f, 0.0f, 0.0f });
            worst = std::max(worst, (a - b).Length());
        }
    }
    Check(worst < 0.02f, "joint anchors stay together");
    Check(GetPosition(world, chain[1]).y < 0.0f, "chain hangs");

    description.Child = description.Parent;
    Check(world.CreateJoint(description).IsValid() == false, "joint with itself");
    description.Child = anchor;
    description.Parent = world.CreateBody(DescribeBox({ 50.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, BodyType::Static));
    Check(world.CreateJoint(description).IsValid() == false, "joint without dynamic body");
    description.Parent = chain[1];
    description.Frame.TwistMinRadians = 4.0f;
    Check(world.CreateJoint(description).IsValid() == false, "reversed twist limits");
    description.Frame.TwistMinRadians = -3.0f;
    description.Frame.TwistAxisLocal = {};
    Check(world.CreateJoint(description).IsValid() == false, "zero twist axis");

    Check(world.DestroyJoint(joints[3]) && world.DestroyJoint(joints[3]) == false && world.GetJointCount() == 3, "destroy joint");
    Check(world.DestroyBody(chain[1]) && world.GetJointCount() == 1
        && world.IsAlive(joints[0]) == false && world.IsAlive(joints[2]), "destroying a body removes its joints");
    StepMany(world, 10);

    // つないだ2つの剛体は既定では衝突しない。関節を外すと再び衝突する。
    RigidBodyWorld pair;
    Check(pair.SetGravity({}), "zero gravity");
    const RigidBodyId a = pair.CreateBody(DescribeSphere({}));
    const RigidBodyId b = pair.CreateBody(DescribeSphere({ 0.5f, 0.0f, 0.0f }));
    Physics::RigidBodyJointDescription overlap{ a, b };
    overlap.Frame.ChildLocalAnchor = { -0.5f, 0.0f, 0.0f };
    const Physics::RigidBodyJointId first = pair.CreateJoint(overlap);
    const Physics::RigidBodyJointId second = pair.CreateJoint(overlap);
    StepMany(pair, 1);
    Check(pair.GetContacts().empty(), "connected bodies do not collide");
    Check(pair.DestroyJoint(first), "destroy first joint");
    StepMany(pair, 1);
    Check(pair.GetContacts().empty(), "remaining joint keeps the pair excluded");
    Check(pair.DestroyJoint(second), "destroy second joint");
    StepMany(pair, 1);
    Check(pair.GetContacts().size() == 1, "pair collides again");
}

std::shared_ptr<const Physics::RigidBodyMesh> MakeGroundMesh()
{
    const std::array<MathVec3, 4> positions{ {
        { -4.0f, 0.0f, -4.0f }, { 4.0f, 0.0f, -4.0f }, { 4.0f, 0.0f, 4.0f }, { -4.0f, 0.0f, 4.0f } } };
    const std::array<std::uint32_t, 6> indices{ { 0, 2, 1, 0, 3, 2 } };
    return Physics::RigidBodyMesh::Create(positions, indices);
}

void TestMeshAndQueries()
{
    const std::array<MathVec3, 3> broken{ { { NaN, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
    const std::array<std::uint32_t, 3> outside{ { 0, 1, 9 } };
    Check(Physics::RigidBodyMesh::Create({}) == nullptr && Physics::RigidBodyMesh::Create(broken) == nullptr
        && Physics::RigidBodyMesh::Create(std::span(broken).subspan(1), outside) == nullptr, "invalid mesh");

    RigidBodyWorld world;
    RigidBodyDescription ground{};
    ground.Shape.Type = ColliderType::StaticMesh;
    ground.Type = BodyType::Static;
    ground.pMesh = MakeGroundMesh();
    ground.Pose.Position = { 0.0f, 1.0f, 0.0f };
    Check(ground.pMesh != nullptr, "ground mesh");
    const RigidBodyId mesh = world.CreateBody(ground);
    // Worldが共有するため、利用側の参照を手放してもMeshは残る。
    ground.pMesh.reset();
    RigidBodyDescription capsule{};
    capsule.Shape.Type = ColliderType::Capsule;
    capsule.Shape.Radius = 0.3f;
    capsule.Shape.HalfLength = 0.5f;
    capsule.Pose.Position = { 0.0f, 3.0f, 0.0f };
    const RigidBodyId walker = world.CreateBody(capsule);
    StepMany(world, 240);
    Check(std::abs(GetPosition(world, walker).y - 1.8f) < 0.05f, "capsule rests on mesh");

    const RigidBodyId plane = world.CreateBody(DescribeFloor(-2.0f));
    RigidBodyDescription trigger = DescribeSphere({ 2.0f, 4.0f, 0.0f });
    trigger.IsTrigger = true;
    trigger.Type = BodyType::Static;
    trigger.Filter.Layer = 4u;
    const RigidBodyId sphere = world.CreateBody(trigger);
    const MathVec3 origin{ 2.0f, 10.0f, 0.0f };
    const MathVec3 down{ 0.0f, -2.0f, 0.0f };
    Physics::RigidBodyRayHit hit{};
    Check(world.RayCast(origin, down, 10.0f, {}, hit) && hit.Body == sphere
        && std::abs(hit.Point.y - 4.5f) < 1e-4f && std::abs(hit.Fraction - 2.75f) < 1e-4f && hit.Normal.y > 0.99f, "nearest hit");
    Physics::RigidBodyQueryFilter filter{};
    filter.IncludeTriggers = false;
    Check(world.RayCast(origin, down, 10.0f, filter, hit) && hit.Body == mesh && std::abs(hit.Point.y - 1.0f) < 1e-4f, "filtered hit");
    filter.IncludeStatic = false;
    Check(world.RayCast(origin, down, 10.0f, filter, hit) == false && hit.Body == mesh, "miss keeps the result");
    filter = {};
    filter.LayerMask = 4u;
    Check(world.RayCast(origin, down, 10.0f, filter, hit) && hit.Body == sphere, "layer mask");
    Check(world.RayCast({ 10.0f, 10.0f, 0.0f }, down, 10.0f, {}, hit) && hit.Body == plane
        && std::abs(hit.Point.y + 2.0f) < 1e-4f, "plane hit");
    filter = {};
    filter.IncludePlanes = false;
    Check(world.RayCast({ 10.0f, 10.0f, 0.0f }, down, 10.0f, filter, hit) == false, "planes excluded");
    Check(world.RayCast(origin, {}, 10.0f, {}, hit) == false && world.RayCast(origin, down, -1.0f, {}, hit) == false
        && world.RayCast({ NaN, 0.0f, 0.0f }, down, 10.0f, {}, hit) == false, "invalid ray");

    std::vector<RigidBodyId> bodies{ plane };
    world.QueryAABB({ { 1.5f, 3.0f, -1.0f }, { 2.5f, 5.0f, 1.0f } }, {}, bodies);
    Check(bodies.size() == 1 && bodies[0] == sphere, "aabb query");
    world.QueryAABB({ { 1.0f, 1.0f, 1.0f }, { -1.0f, -1.0f, -1.0f } }, {}, bodies);
    Check(bodies.empty(), "invalid aabb");

    // 置き直した剛体は、次のStepを待たずにQueryへ反映する。
    Check(world.SetPose(walker, { -3.0f, 8.0f, 0.0f }, {}), "teleport");
    world.QueryAABB({ { -3.1f, 7.9f, -0.1f }, { -2.9f, 8.1f, 0.1f } }, {}, bodies);
    Check(bodies.size() == 1 && bodies[0] == walker, "query after teleport");
}

// 評価中にWorldを変更しようとする重力場。
class ReentrantGravity final : public Physics::GravityField
{
public:
    enum class Failure
    {
        None,
        NonFinite,
        Exception
    };

    MathVec3 Evaluate(const MathVec3&) const override
    {
        ++m_CallCount;
        if (m_CallCount == 1)
        {
            Check(m_pWorld->Step(TimeStep) == StepResult::Reentrant, "reentrant step");
            Check(m_pWorld->CreateBody(DescribeSphere({})).IsValid() == false && m_pWorld->DestroyBody(m_Body) == false
                && m_pWorld->Clear() == false && m_pWorld->AddForce(m_Body, { 1.0f, 0.0f, 0.0f }) == false
                && m_pWorld->SetPose(m_Body, {}, {}) == false && m_pWorld->SetGravity({}) == false
                && m_pWorld->SetSettings({}) == false, "changes during a step");
            RigidBodyState state{};
            Check(m_pWorld->TryGetState(m_Body, state), "reading during a step");
        }
        // 2つ目の剛体で失敗させ、先に計算した剛体も戻ることを確認する。
        if (m_CallCount % 2 == 0 && m_Failure == Failure::Exception)
        {
            throw std::runtime_error("gravity");
        }
        return { 0.0f, m_CallCount % 2 == 0 && m_Failure == Failure::NonFinite ? NaN : -10.0f, 0.0f };
    }

    RigidBodyWorld* m_pWorld = nullptr;
    RigidBodyId m_Body{};
    Failure m_Failure = Failure::None;
    mutable int m_CallCount = 0;
};

void TestReentrancyAndFailure()
{
    RigidBodyWorld world;
    world.CreateBody(DescribeFloor());
    const RigidBodyId a = world.CreateBody(DescribeSphere({ 0.0f, 0.5f, 0.0f }));
    const RigidBodyId b = world.CreateBody(DescribeSphere({ 3.0f, 0.5f, 0.0f }));
    const auto pField = std::make_shared<ReentrantGravity>();
    pField->m_pWorld = &world;
    pField->m_Body = a;
    Check(world.SetGravityField(pField), "gravity field");
    StepMany(world, 5);
    Check(pField->m_CallCount == 10, "one evaluation per body");

    for (const auto failure : { ReentrantGravity::Failure::NonFinite, ReentrantGravity::Failure::Exception })
    {
        pField->m_Failure = failure;
        Check(world.AddForce(a, { 5.0f, 0.0f, 0.0f }), "pending force");
        const RigidBodyState stateA = GetState(world, a);
        const MathVec3 positionA = GetPosition(world, a);
        const MathVec3 positionB = GetPosition(world, b);
        const std::size_t contactCount = world.GetContacts().size();
        const float impulse = world.GetContacts()[0].Points[0].AccumulatedNormalImpulse;
        bool hasThrown = false;
        StepResult result = StepResult::Completed;
        try
        {
            result = world.Step(TimeStep);
        }
        catch (const std::runtime_error&)
        {
            hasThrown = true;
        }
        Check(failure == ReentrantGravity::Failure::Exception ? hasThrown : result == StepResult::NonFiniteState, "step fails");
        const RigidBodyState restored = GetState(world, a);
        Check(restored.LinearVelocity == stateA.LinearVelocity && restored.Force == stateA.Force
            && GetPosition(world, a) == positionA && GetPosition(world, b) == positionB, "failed step restores bodies");
        Check(world.GetStepCount() == 5 && world.GetContacts().size() == contactCount
            && world.GetContacts()[0].Points[0].AccumulatedNormalImpulse == impulse, "failed step keeps contacts and time");
    }
    pField->m_Failure = ReentrantGravity::Failure::None;
    StepMany(world, 1);
    Check(GetState(world, a).LinearVelocity.x > 0.0f, "pending force is applied after recovery");
}

// 混在した剛体を積み、最後の状態を1つの列にして返す。
std::vector<float> RunMixedWorld(int bodyCount, int stepCount, double* pMilliseconds = nullptr)
{
    RigidBodyWorld world;
    world.CreateBody(DescribeFloor());
    std::mt19937 random(11);
    const auto next = [&]()
    {
        return static_cast<float>(random() % 1000u) / 1000.0f - 0.5f;
    };
    std::vector<RigidBodyId> ids;
    for (int index = 0; index < bodyCount; ++index)
    {
        RigidBodyDescription description = DescribeBox({ static_cast<float>(index % 8) * 1.1f,
            0.6f + static_cast<float>(index / 64) * 1.2f, static_cast<float>(index / 8 % 8) * 1.1f }, { 0.4f, 0.5f, 0.3f });
        description.Shape.Type = index % 3 == 0 ? ColliderType::Box : index % 3 == 1 ? ColliderType::Sphere : ColliderType::Capsule;
        description.Shape.Radius = 0.4f;
        description.Shape.HalfLength = 0.2f;
        description.Pose.Rotation = { next(), next(), next() };
        description.LinearVelocity = { next(), next(), next() };
        ids.push_back(world.CreateBody(description));
        Check(ids.back().IsValid(), "create mixed body");
    }
    const auto start = std::chrono::steady_clock::now();
    StepMany(world, stepCount);
    if (pMilliseconds != nullptr)
    {
        *pMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / stepCount;
        std::printf("RigidBodyWorld %d bodies: %.3f ms/step, %zu contacts, %zu bytes\n",
            bodyCount, *pMilliseconds, world.GetContacts().size(), world.GetAllocatedBytes());
    }
    std::vector<float> values;
    for (const RigidBodyId id : ids)
    {
        const MathVec3 position = GetPosition(world, id);
        const RigidBodyState state = GetState(world, id);
        Check(position.y > 0.1f && position.y < 12.0f, "bodies stay above the floor");
        for (const MathVec3& value : { position, state.LinearVelocity, state.AngularVelocity })
        {
            values.insert(values.end(), { value.x, value.y, value.z });
        }
    }
    return values;
}

void TestDeterminismAndThreads()
{
    // 同じ手順の別々のWorldは、別々のThreadで同時に進めても同じ結果になる。
    const std::vector<float> expected = RunMixedWorld(96, 120);
    std::array<std::vector<float>, 3> results;
    std::vector<std::thread> threads;
    for (std::vector<float>& result : results)
    {
        threads.emplace_back([&result]() { result = RunMixedWorld(96, 120); });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    for (const std::vector<float>& result : results)
    {
        Check(result.size() == expected.size()
            && std::memcmp(result.data(), expected.data(), expected.size() * sizeof(float)) == 0, "independent worlds agree");
    }
    // 計測値は記録だけに使い、合否の条件にはしない。
    double milliseconds = 0.0;
    RunMixedWorld(256, 60, &milliseconds);
}

void TestRandomLifetime()
{
    RigidBodyWorld world;
    world.CreateBody(DescribeFloor());
    std::mt19937 random(5);
    std::vector<RigidBodyId> alive;
    std::vector<RigidBodyId> destroyed;
    for (int step = 0; step < 400; ++step)
    {
        for (int count = 0; count < 2; ++count)
        {
            const float x = static_cast<float>(random() % 600u) / 100.0f;
            const float z = static_cast<float>(random() % 600u) / 100.0f;
            const RigidBodyId id = world.CreateBody(random() % 2u == 0u ? DescribeSphere({ x, 3.0f, z }, 0.3f)
                : DescribeBox({ x, 3.0f, z }, { 0.3f, 0.3f, 0.3f }));
            if (alive.empty() == false && random() % 3u == 0u)
            {
                Physics::RigidBodyJointDescription joint{ alive[random() % alive.size()], id };
                joint.Frame.SwingLimitRadians = 1.0f;
                joint.Frame.ChildLocalAnchor = { 0.0f, 0.6f, 0.0f };
                Check(world.CreateJoint(joint).IsValid(), "random joint");
            }
            alive.push_back(id);
        }
        while (alive.size() > 40u)
        {
            const std::size_t index = random() % alive.size();
            Check(world.DestroyBody(alive[index]), "random destroy");
            destroyed.push_back(alive[index]);
            alive[index] = alive.back();
            alive.pop_back();
        }
        StepMany(world, 1);
    }
    Check(world.GetBodyCount() == alive.size() + 1u, "body count");
    Check(std::all_of(alive.begin(), alive.end(), [&](RigidBodyId id) { return world.IsAlive(id); })
        && std::none_of(destroyed.begin(), destroyed.end(), [&](RigidBodyId id) { return world.IsAlive(id); }), "liveness");
}

} // namespace

int main()
{
    TestLifetime();
    TestInvalidInput();
    TestForcesAndKinematics();
    TestContactAndSleep();
    TestRestitution();
    TestFilterAndTrigger();
    TestJoint();
    TestMeshAndQueries();
    TestReentrancyAndFailure();
    TestDeterminismAndThreads();
    TestRandomLifetime();
    std::puts("PHS05B rigid body world PASS");
    return EXIT_SUCCESS;
}
