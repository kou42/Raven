// 剛体計算のCPU公開ヘッダーだけをincludeする。SceneのComponentとPhysicsWorldは使わない。
#include "Raven/Physics/Field/GravityField.h"
#include "Raven/Physics/RigidBody/ContactConstraintSolver.h"
#include "Raven/Physics/RigidBody/ContactPersistence.h"
#include "Raven/Physics/RigidBody/JointConstraintSolver.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"
#include "Raven/Physics/RigidBody/RigidBodySleep.h"
#include "Raven/Physics/RigidBodyMassProperties.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace Physics = Raven::ph;
using MathVec3 = Raven::math::Vec3;
using MathQuat = Raven::math::Quat;
using BodyType = Raven::BodyType;
using ColliderType = Raven::ColliderType;
using RigidBodyView = Physics::RigidBodyView;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool IsNear(const MathVec3& a, const MathVec3& b, float tolerance)
{
    return (a - b).Length() <= tolerance;
}

// 参照をまとめて持つ、試験用の剛体。Viewは自身のメンバーを指すため複製しない。
struct TestBody
{
    TestBody() = default;
    TestBody(const TestBody&) = delete;
    TestBody& operator=(const TestBody&) = delete;

    MathVec3 Position{};
    MathVec3 Rotation{};
    Physics::RigidBodyState State{};
    Physics::RigidBodyShape Shape{};
    Physics::CenterOfMassMode CenterMode = Physics::CenterOfMassMode::LegacyOrigin;

    RigidBodyView View()
    {
        return { &Position, &Rotation, &State, &Shape, CenterMode };
    }
};

void RemoveDamping(Physics::RigidBodyState& state)
{
    state.LinearDamping = 0.0f;
    state.AngularDamping = 0.0f;
}

MathVec3 ComputeAngularMomentum(TestBody& body)
{
    const auto inverse = Physics::ComputeLocalInverseInertia(&body.State, &body.Shape);
    const auto rotation = body.State.Orientation.Normalized().ToMat3();
    const MathVec3 local = rotation.Transposed() * body.State.AngularVelocity;
    return rotation * MathVec3{ local.x / inverse[0][0], local.y / inverse[1][1], local.z / inverse[2][2] };
}

void TestConstantForceAndTorque()
{
    const Physics::UniformGravityField gravity({ 0.0f, -10.0f, 0.0f });
    TestBody body;
    body.State.SetMass(2.0f);
    RemoveDamping(body.State);
    body.Shape.Type = ColliderType::Sphere;
    body.Shape.Radius = 0.5f;
    constexpr float dt = 1.0f / 128.0f;
    for (int step = 0; step < 128; ++step)
    {
        body.State.Force = { 4.0f, 0.0f, 0.0f };
        body.State.Torque = { 0.0f, 0.4f, 0.0f };
        Physics::ApplyRigidBodyForces(body.View(), gravity, dt);
        Physics::ApplyRigidBodyDamping(body.State, dt);
        Physics::IntegrateRigidBodyPose(body.View(), dt);
        Physics::ClearRigidBodyForces(body.State);
    }
    // 半陰的Eulerの厳密な離散解: v = a * t, x = a * t * (t + dt) / 2。慣性 2/5 * 2 * 0.25 = 0.2。
    Check(IsNear(body.State.LinearVelocity, { 2.0f, -10.0f, 0.0f }, 1e-4f), "constant force velocity");
    Check(IsNear(body.Position, { 1.0f + dt, -5.0f * (1.0f + dt), 0.0f }, 1e-4f), "constant force position");
    Check(IsNear(body.State.AngularVelocity, { 0.0f, 2.0f, 0.0f }, 1e-4f), "constant torque");
    Check(body.State.Force == MathVec3{} && body.State.Torque == MathVec3{}, "clear forces");

    // 力を受けない種別とSleep中の剛体は変わらない。
    for (const BodyType type : { BodyType::Static, BodyType::Kinematic })
    {
        TestBody fixed;
        fixed.State.SetBodyType(type);
        fixed.State.Force = { 1.0f, 1.0f, 1.0f };
        Physics::ApplyRigidBodyForces(fixed.View(), gravity, dt);
        Check(fixed.State.LinearVelocity == MathVec3{}, "force on non-dynamic");
    }
    body.State.IsSleeping = true;
    const MathVec3 velocity = body.State.LinearVelocity;
    Physics::ApplyRigidBodyForces(body.View(), gravity, dt);
    Check(body.State.LinearVelocity == velocity, "force on sleeping body");
}

void TestImpulse()
{
    TestBody body;
    body.State.SetMass(2.0f);
    body.State.IsSleeping = true;
    body.Shape.Type = ColliderType::Sphere;
    body.Shape.Radius = 0.5f;
    Physics::ApplyRigidBodyImpulseAtPoint(body.View(), { 0.0f, 2.0f, 0.0f }, { 0.5f, 0.0f, 0.0f });
    Check(body.State.IsSleeping == false, "impulse wakes");
    Check(IsNear(body.State.LinearVelocity, { 0.0f, 1.0f, 0.0f }, 1e-6f), "linear impulse");
    Check(IsNear(body.State.AngularVelocity, { 0.0f, 0.0f, 5.0f }, 1e-5f), "angular part of impulse");
    Physics::ApplyRigidBodyAngularImpulse(body.View(), { 0.0f, 0.0f, -1.0f });
    Check(IsNear(body.State.AngularVelocity, {}, 1e-5f), "angular impulse");
}

void TestOrientation()
{
    // 主慣性が異なる箱を自由回転させ、角運動量と姿勢の長さを保つことを確認する。
    TestBody body;
    body.Shape.HalfExtents = { 0.2f, 0.5f, 1.0f };
    body.State.SetMass(3.0f);
    RemoveDamping(body.State);
    body.State.AngularVelocity = { 0.3f, 4.0f, 0.2f };
    body.Rotation = { 0.3f, -0.4f, 1.1f };
    Physics::EnsurePhysicsOrientation(body.Rotation, body.State);
    const MathVec3 momentum = ComputeAngularMomentum(body);
    for (int step = 0; step < 2000; ++step)
    {
        Physics::IntegrateRigidBodyPose(body.View(), 1.0f / 240.0f);
    }
    Check(std::abs(body.State.Orientation.LengthSq() - 1.0f) < 1e-5f, "orientation is normalized");
    Check(IsNear(ComputeAngularMomentum(body), momentum, 1e-3f * momentum.Length()), "angular momentum");
    // Euler角は姿勢の写しなので、戻すと同じ回転になる。
    const MathQuat restored = Physics::PhysicsOrientationFromEuler(body.Rotation);
    const MathVec3 probe{ 0.3f, -0.7f, 0.2f };
    Check(IsNear(restored.Rotate(probe), body.State.Orientation.Rotate(probe), 1e-5f), "euler mirror");
}

void TestCenterOfMass()
{
    // ShapeCenterは形状の中心が等速で動き、LegacyOriginは姿勢の原点が等速で動く。
    for (const auto mode : { Physics::CenterOfMassMode::LegacyOrigin, Physics::CenterOfMassMode::ShapeCenter })
    {
        TestBody body;
        body.CenterMode = mode;
        body.Shape.Offset = { 0.5f, 0.0f, 0.0f };
        RemoveDamping(body.State);
        body.State.LinearVelocity = { 0.0f, 1.0f, 0.0f };
        body.State.AngularVelocity = { 0.0f, 0.0f, 2.0f };
        const MathVec3 center = Physics::GetWorldCenterOfMass(body.View());
        for (int step = 0; step < 64; ++step)
        {
            Physics::IntegrateRigidBodyPose(body.View(), 1.0f / 64.0f);
        }
        Check(IsNear(Physics::GetWorldCenterOfMass(body.View()), center + MathVec3{ 0.0f, 1.0f, 0.0f }, 1e-4f), "center path");
        Check((body.CenterMode == Physics::CenterOfMassMode::ShapeCenter) == (body.Position.x > 0.1f), "origin path");
    }

    // 形状のないShapeCenterの剛体は中心を求められないため動かさない。
    TestBody body;
    body.State.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    RigidBodyView view = body.View();
    view.CenterMode = Physics::CenterOfMassMode::ShapeCenter;
    view.pShape = nullptr;
    Physics::IntegrateRigidBodyPose(view, 0.1f);
    Check(body.Position == MathVec3{}, "shape center without shape");
}

void TestSleep()
{
    Physics::RigidBodyState state{};
    state.SleepTimeThreshold = 0.2f;
    Physics::UpdateRigidBodySleep(state, 0.1f);
    Check(state.IsSleeping == false, "not yet asleep");
    Physics::UpdateRigidBodySleep(state, 0.1f);
    Check(state.IsSleeping, "asleep");
    state.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    Physics::UpdateRigidBodySleep(state, 0.1f);
    Check(state.IsSleeping && state.LinearVelocity == MathVec3{}, "sleep keeps zero velocity");
    Physics::WakeRigidBody(state);
    Check(state.IsSleeping == false && state.SleepTimer == 0.0f, "wake");
    state.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    Physics::UpdateRigidBodySleep(state, 10.0f);
    Check(state.IsSleeping == false && state.SleepTimer == 0.0f, "moving body stays awake");
    state.LinearVelocity = {};
    state.AllowSleep = false;
    Physics::UpdateRigidBodySleep(state, 10.0f);
    Check(state.IsSleeping == false, "sleep disabled");
}

void TestValidation()
{
    Physics::RigidBodyState state{};
    Check(Physics::IsValidRigidBodyState(state), "valid state");
    state.Mass = 2.0f;
    Check(Physics::IsValidRigidBodyState(state) == false, "mass and inverse mass disagree");
    state.SetMass(NaN);
    Check(Physics::IsValidRigidBodyState(state) == false, "nan mass");
    state.SetMass(1.0f);
    state.LinearVelocity.y = NaN;
    Check(Physics::IsValidRigidBodyState(state) == false, "nan velocity");
    state.LinearVelocity = {};
    state.LinearDamping = -1.0f;
    Check(Physics::IsValidRigidBodyState(state) == false, "negative damping");
    state.LinearDamping = 0.0f;
    state.OrientationInitialized = true;
    state.Orientation = { 0.0f, 0.0f, 0.0f, 0.0f };
    Check(Physics::IsValidRigidBodyState(state) == false, "zero orientation");

    Physics::RigidBodyShape shape{};
    Check(Physics::IsValidRigidBodyShape(shape) && Physics::HasValidInertia({}, shape), "valid shape");
    shape.HalfExtents.x = 0.0f;
    Check(Physics::IsValidRigidBodyShape(shape) == false, "zero extent");
    shape.Type = ColliderType::Plane;
    Check(Physics::IsValidRigidBodyShape(shape) == false && Physics::HasValidInertia({}, shape) == false, "plane has no inertia");

    shape = {};
    const auto properties = Physics::ComputeRigidBodyMassProperties(&state, &shape);
    Check(properties.m_Value.has_value() && std::abs(properties.m_Value->m_InertiaAtCenter.m_XX - 1.0 / 6.0) < 1e-6, "mass properties");
    Check(Physics::ComputeRigidBodyMassProperties(nullptr, &shape).m_Value.has_value() == false, "mass properties without state");
}

// 床（動かない剛体）の上に置いた球の接触を作る。法線は球から床へ向く。
Physics::ContactConstraintData MakeFloorContact(const TestBody& sphere, float penetration)
{
    Physics::ContactGeometry geometry{};
    geometry.Normal = { 0.0f, -1.0f, 0.0f };
    Physics::ContactGeometryPoint point{};
    point.Position = { sphere.Position.x, sphere.Position.y - sphere.Shape.Radius, sphere.Position.z };
    point.Penetration = penetration;
    point.Feature = { Physics::ContactFeatureType::Face, Physics::ContactFeatureType::Face, 0, 0 };
    geometry.AddPoint(point);
    Physics::ContactConstraintData contact{};
    contact.SetGeometry(geometry);
    return contact;
}

void TestContactSolver()
{
    TestBody sphere;
    TestBody floor;
    sphere.Shape.Type = ColliderType::Sphere;
    sphere.Position = { 0.0f, 0.5f, 0.0f };
    sphere.State.LinearVelocity = { 0.0f, -4.0f, 0.0f };
    floor.State.SetBodyType(BodyType::Static);
    Physics::ContactConstraintData contact = MakeFloorContact(sphere, 0.0f);
    std::array<Physics::ContactConstraint, 1> constraints{ { { &contact, sphere.View(), floor.View() } } };

    // dtが0以下、Trigger、接触点なしでは何も変えない。
    Physics::SolveContactConstraints(constraints, 0.0f);
    contact.IsTrigger = true;
    Physics::SolveContactConstraints(constraints, 0.01f);
    Check(sphere.State.LinearVelocity.y == -4.0f, "ignored contacts");
    contact.IsTrigger = false;

    // 反発の大きさは反復回数によらない。前のStepの力積を引き継いでいても変わらない。
    contact.Restitution = 0.5f;
    for (const std::uint32_t iterations : { 1u, 2u, 8u })
    {
        for (const float cachedImpulse : { 0.0f, 3.0f })
        {
            Physics::ContactSolverSettings settings{};
            settings.VelocityIterations = iterations;
            sphere.State.LinearVelocity = { 0.0f, -4.0f, 0.0f };
            contact.Points[0].AccumulatedNormalImpulse = cachedImpulse;
            Physics::SolveContactConstraints(constraints, 0.01f, settings);
            Check(std::abs(sphere.State.LinearVelocity.y - 2.0f) < 1e-4f, "restitution");
        }
    }
    const float impulse = contact.Points[0].AccumulatedNormalImpulse;
    // 関節と一緒に解き直しても、反発の速さを保つ。
    Physics::SolveContactConstraintVelocities(constraints, 4u, []() { return true; });
    Check(std::abs(sphere.State.LinearVelocity.y - 2.0f) < 1e-4f, "restitution with joints");
    // 遅い衝突と、すでに離れている接触は反発しない。
    sphere.State.LinearVelocity = { 0.0f, -0.4f, 0.0f };
    contact.Points[0].AccumulatedNormalImpulse = 0.0f;
    Physics::SolveContactConstraints(constraints, 0.01f);
    Check(std::abs(sphere.State.LinearVelocity.y) < 1e-4f, "slow contact does not bounce");
    sphere.State.LinearVelocity = { 0.0f, 3.0f, 0.0f };
    Physics::SolveContactConstraints(constraints, 0.01f);
    Check(std::abs(sphere.State.LinearVelocity.y - 3.0f) < 1e-4f, "separating contact is unchanged");
    contact.Points[0].AccumulatedNormalImpulse = impulse;
    // Sleep中の剛体へは、引き継いだ力積も加えない。
    Physics::PutRigidBodyToSleep(sphere.State);
    Physics::SolveContactConstraints(constraints, 0.01f);
    Check(sphere.State.IsSleeping && sphere.State.LinearVelocity == MathVec3{}, "sleeping contact is skipped");
    Physics::WakeRigidBody(sphere.State);
    Check(floor.State.LinearVelocity == MathVec3{} && floor.Position == MathVec3{}, "static body does not move");
    Check(std::abs(contact.Points[0].AccumulatedNormalImpulse - 6.0f) < 1e-4f, "accumulated impulse");

    // 摩擦は静止摩擦の範囲で滑りを止め、超えると動摩擦の大きさだけ減速する。
    for (const float friction : { 10.0f, 0.1f })
    {
        TestBody slider;
        slider.Shape.Type = ColliderType::Box;
        slider.State.LinearVelocity = { 2.0f, -1.0f, 0.0f };
        // 作用点を中心に置き、回転を含まない式で確かめる。
        slider.Shape.Radius = 0.0f;
        Physics::ContactConstraintData slide = MakeFloorContact(slider, 0.0f);
        slide.StaticFriction = friction;
        slide.DynamicFriction = friction;
        constraints = { { { &slide, slider.View(), floor.View() } } };
        Physics::SolveContactConstraints(constraints, 0.01f);
        const float expected = friction > 1.0f ? 0.0f : 2.0f - friction;
        Check(IsNear(slider.State.LinearVelocity, { expected, 0.0f, 0.0f }, 1e-4f), "friction");
    }
}

void TestSleepIslands()
{
    // 0-1-2はつながり、3は離れている。4は動いているKinematicで、5はその上に載る。
    std::array<Physics::RigidBodyState, 6> states{};
    states[4].SetBodyType(BodyType::Kinematic);
    states[4].LinearVelocity = { 1.0f, 0.0f, 0.0f };
    Physics::RigidBodySleepIslands islands;
    const auto build = [&]()
    {
        islands.Reset(states.size());
        for (std::uint32_t index = 0; index < states.size(); ++index)
        {
            islands.SetBody(index, states[index]);
        }
        islands.Connect(2, 1);
        islands.Connect(0, 1);
        islands.Connect(4, 5);
        islands.Connect(3, Physics::RigidBodySleepIslands::NoBody);
    };
    build();
    states[2].LinearVelocity = { 1.0f, 0.0f, 0.0f };
    islands.UpdateSleep(1.0f);
    Check(states[3].IsSleeping && states[0].IsSleeping == false && states[1].IsSleeping == false
        && states[5].IsSleeping == false, "moving member keeps the island awake");
    states[2].LinearVelocity = {};
    islands.UpdateSleep(1.0f);
    Check(states[0].IsSleeping && states[1].IsSleeping && states[2].IsSleeping && states[5].IsSleeping == false, "island sleeps together");
    build();
    islands.WakeDisturbedIslands();
    Check(states[0].IsSleeping && states[3].IsSleeping && islands.HasSleepingBody(), "undisturbed island stays asleep");
    islands.Disturb(2);
    islands.Disturb(Physics::RigidBodySleepIslands::NoBody);
    islands.WakeDisturbedIslands();
    Check(states[0].IsSleeping == false && states[1].IsSleeping == false && states[2].IsSleeping == false
        && states[3].IsSleeping, "disturbance wakes only its island");
}

// SceneのEntityの代わりに、整数で剛体を指す接触。
struct IndexedContact : Physics::ContactConstraintData
{
    int A = 0;
    int B = 0;
};

void TestContactPersistence()
{
    TestBody sphere;
    TestBody floor;
    sphere.Shape.Type = ColliderType::Sphere;
    sphere.Position = { 0.0f, 0.5f, 0.0f };
    floor.State.SetBodyType(BodyType::Static);
    const auto getView = [&](int index)
    {
        return index == 0 ? sphere.View() : floor.View();
    };

    IndexedContact previous{};
    static_cast<Physics::ContactConstraintData&>(previous) = MakeFloorContact(sphere, 0.0f);
    previous.B = 1;
    previous.Points[0].AccumulatedNormalImpulse = 3.0f;
    std::vector<IndexedContact> current(1, previous);
    current[0].Points[0].AccumulatedNormalImpulse = 0.0f;
    auto statistics = Physics::RestoreContactImpulses(current, std::vector<IndexedContact>{ previous }, getView);
    Check(statistics.PointCount == 1 && current[0].Points[0].AccumulatedNormalImpulse == 3.0f, "warm start impulse");

    // 別の剛体の組と、向きが大きく変わった法線には引き継がない。
    current[0].Points[0].AccumulatedNormalImpulse = 0.0f;
    current[0].B = 2;
    statistics = Physics::RestoreContactImpulses(current, std::vector<IndexedContact>{ previous }, getView);
    Check(statistics.ManifoldCount == 0 && current[0].Points[0].AccumulatedNormalImpulse == 0.0f, "other pair");
    current[0].B = 1;
    current[0].Normal = { 1.0f, 0.0f, 0.0f };
    statistics = Physics::RestoreContactImpulses(current, std::vector<IndexedContact>{ previous }, getView);
    Check(statistics.ManifoldCount == 0, "different normal");
}

void TestJoint()
{
    // 固定点から吊るした球を振り、アンカーが離れないことを確認する。
    const Physics::UniformGravityField gravity({ 0.0f, -10.0f, 0.0f });
    TestBody anchor;
    TestBody ball;
    anchor.State.SetBodyType(BodyType::Static);
    ball.Shape.Type = ColliderType::Sphere;
    ball.Shape.Radius = 0.2f;
    ball.Position = { 1.0f, 0.0f, 0.0f };
    RemoveDamping(ball.State);
    Physics::JointConstraintFrame frame{};
    frame.ChildLocalAnchor = { -1.0f, 0.0f, 0.0f };
    frame.SwingLimitRadians = 4.0f;
    frame.TwistMinRadians = -4.0f;
    frame.TwistMaxRadians = 4.0f;
    const std::array<Physics::JointBody, 2> bodies{ { { anchor.View() }, { ball.View() } } };
    std::array<Physics::JointConstraint, 1> joints{ { { 0, 1, &frame } } };
    Physics::JointContactInput input{};
    input.IsIgnored = [](std::size_t, std::size_t) { return false; };
    constexpr float dt = 1.0f / 240.0f;
    float lowest = 0.0f;
    for (int step = 0; step < 480; ++step)
    {
        Physics::ApplyRigidBodyForces(ball.View(), gravity, dt);
        Physics::SolveJointConstraintVelocities(bodies, joints, input, dt);
        Physics::IntegrateRigidBodyPose(ball.View(), dt);
        Physics::CorrectJointAnchors(anchor.View(), ball.View(), frame);
        const MathVec3 end = ball.Position + ball.State.Orientation.Rotate(frame.ChildLocalAnchor);
        Check(end.Length() < 1e-3f, "joint anchor");
        lowest = std::min(lowest, ball.Position.y);
    }
    Check(lowest < -0.99f && anchor.Position == MathVec3{}, "pendulum swings");

    // 可動域の端を越える回転を止める。
    ball.Position = { 1.0f, 0.0f, 0.0f };
    ball.Rotation = {};
    ball.State.Orientation = MathQuat::Identity();
    ball.State.LinearVelocity = {};
    ball.State.AngularVelocity = { 0.0f, 5.0f, 0.0f };
    frame.ChildLocalAnchor = {};
    frame.ParentLocalAnchor = { 1.0f, 0.0f, 0.0f };
    frame.TwistMaxRadians = 0.0f;
    Physics::SolveJointConstraintVelocities(bodies, joints, input, dt);
    Check(std::abs(ball.State.AngularVelocity.y) < 1e-4f, "twist limit");

    // 無効な関節とdtでは何も変えない。
    ball.State.AngularVelocity = { 0.0f, 5.0f, 0.0f };
    Physics::SolveJointConstraintVelocities(bodies, joints, input, 0.0f);
    joints = { { { 0, 7, &frame } } };
    Physics::SolveJointConstraintVelocities(bodies, joints, input, dt);
    joints = { { { 1, 1, &frame } } };
    Physics::SolveJointConstraintVelocities(bodies, joints, input, dt);
    Check(ball.State.AngularVelocity.y == 5.0f, "invalid joints");
}

} // namespace

int main()
{
    TestConstantForceAndTorque();
    TestImpulse();
    TestOrientation();
    TestCenterOfMass();
    TestSleep();
    TestValidation();
    TestContactSolver();
    TestSleepIslands();
    TestContactPersistence();
    TestJoint();
    std::puts("PHS05A rigid body kernel PASS");
    return EXIT_SUCCESS;
}
