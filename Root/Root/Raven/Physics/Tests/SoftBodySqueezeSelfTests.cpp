#include "Raven/Physics/Tests/SoftBodySqueezeSelfTests.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

#include "Raven/Physics/SoftBody/Debug/SoftBodySqueezeScene.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Physics/SoftBody/SoftBodyJelly.h"
#include "Raven/Physics/SoftBody/SoftBodyJellySurface.h"
#include "Raven/Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.h"
#include "Raven/Physics/SoftBody/SoftBodySelfCollision.h"
#include "Raven/Renderer/Mesh/Deformation/SoftBodyJellyMeshDeformer.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph::tests
{
namespace
{

constexpr float StepTime = 1.0f / 60.0f;

bool IsNear(const math::Vec3& a, const math::Vec3& b)
{
    return (a - b).Length() < 1.0e-5f;
}

math::Vec3 ResolveAgainstCapsule(
    const math::Vec3& position,
    const math::Vec3& segmentA,
    const math::Vec3& segmentB)
{
    SoftBodySolver solver;
    solver.SetGravity({});
    SoftBodySolverSettings settings{};
    settings.CollisionThickness = 0.0f;
    solver.SetSettings(settings);
    solver.AddParticle(position, 0.25f);
    solver.AddCapsuleCollider(segmentA, segmentB, 0.5f);
    solver.Step(StepTime);
    return solver.GetParticles()[0].Position;
}

void TestCapsuleShape()
{
    const math::Vec3 a{ 0.0f, 0.0f, 0.0f };
    const math::Vec3 b{ 0.0f, 2.0f, 0.0f };

    // 側面、上下の半球、範囲外の順に確認します。
    assert(IsNear(ResolveAgainstCapsule({ 0.2f, 1.0f, 0.0f }, a, b), { 0.5f, 1.0f, 0.0f }));
    assert(IsNear(ResolveAgainstCapsule({ 0.0f, 2.1f, 0.0f }, a, b), { 0.0f, 2.5f, 0.0f }));
    assert(IsNear(ResolveAgainstCapsule({ 0.0f, -0.1f, 0.0f }, a, b), { 0.0f, -0.5f, 0.0f }));
    assert(IsNear(ResolveAgainstCapsule({ 0.6f, 1.0f, 0.0f }, a, b), { 0.6f, 1.0f, 0.0f }));

    // 軸上では軸と垂直に押し出し、端が一致する場合はSphereとして扱います。
    const math::Vec3 fromAxis = ResolveAgainstCapsule({ 0.0f, 1.0f, 0.0f }, a, b);
    assert(std::abs(fromAxis.y - 1.0f) < 1.0e-5f);
    assert(std::abs(std::hypot(fromAxis.x, fromAxis.z) - 0.5f) < 1.0e-5f);
    assert(IsNear(ResolveAgainstCapsule({ 0.2f, 0.0f, 0.0f }, a, a), { 0.5f, 0.0f, 0.0f }));
    assert(IsNear(ResolveAgainstCapsule({ 0.0f, 0.0f, 0.0f }, a, a), { 0.0f, 0.5f, 0.0f }));
}

void TestColliderManagement()
{
    SoftBodySolver solver;
    solver.SetGravity({});
    solver.AddParticle({});
    solver.SetExternalAcceleration({ 6.0f, 0.0f, 0.0f });
    solver.AddCapsuleCollider({ 5.0f, 0.0f, 0.0f }, { 5.0f, 1.0f, 0.0f }, -1.0f);
    assert(solver.GetCapsuleColliders()[0].m_Radius == 0.0f);
    solver.SetCapsuleCollider(0u, { 5.0f, 0.0f, 0.0f }, { 5.0f, 1.0f, 0.0f }, 0.5f);
    solver.SetCapsuleCollider(1u, {}, {}, 1.0f);
    assert(solver.GetCapsuleColliders().size() == 1u && solver.GetCapsuleColliders()[0].m_Radius == 0.5f);

    // コピー先も同じ外力と形状で進み、外力を0に戻すと加速が止まります。
    SoftBodySolver copied(solver);
    SoftBodySolver assigned;
    assigned = solver;
    solver.Step(StepTime);
    copied.Step(StepTime);
    assigned.Step(StepTime);
    assert(std::abs(solver.GetParticles()[0].Velocity.x - 0.1f) < 1.0e-5f);
    assert(copied.GetParticles()[0].Position == solver.GetParticles()[0].Position);
    assert(assigned.GetParticles()[0].Position == solver.GetParticles()[0].Position);
    assert(copied.GetCapsuleColliders().size() == 1u && assigned.GetCapsuleColliders().size() == 1u);
    solver.SetExternalAcceleration({});
    solver.Step(StepTime);
    assert(std::abs(solver.GetParticles()[0].Velocity.x - 0.1f) < 1.0e-5f);

    solver.Clear();
    assert(solver.GetCapsuleColliders().empty());

    // Clothの自己衝突付きStepでも、同じCapsuleへ接触します。
    SoftBodySolver clothSolver;
    clothSolver.SetGravity({});
    SoftBodyCloth cloth{};
    clothSolver.AddParticle({ 0.2f, 0.5f, 0.0f });
    clothSolver.AddCapsuleCollider({}, { 0.0f, 1.0f, 0.0f }, 0.5f);
    clothSolver.StepWithSelfCollisions(StepTime, cloth, {}, {});
    assert(clothSolver.GetParticles()[0].Position.x >= 0.5f);
}

void TestEllipsoid()
{
    for (uint32_t cells = 1u; cells <= 8u; ++cells)
    {
        SoftBodySolver solver;
        SoftBodyJellySettings settings{};
        settings.CellsX = cells;
        settings.CellsY = cells;
        settings.CellsZ = cells;
        settings.Width = 1.0f;
        settings.Height = 2.0f;
        settings.Depth = 3.0f;
        settings.m_Shape = SoftBodyJellyShape::Ellipsoid;
        const SoftBodyJelly jelly = SoftBodyJellyBuilder::Build(solver, settings);
        for (const XPBDVolumeConstraint& constraint : jelly.VolumeConstraints)
        {
            assert(constraint.RestVolume > 0.0f);
        }

        const SoftBodyJellySurface surface = SoftBodyJellySurfaceBuilder::Build(jelly);
        for (const uint32_t index : surface.SurfaceParticleIndices)
        {
            const math::Vec3& position = solver.GetParticles()[index].Position;
            const math::Vec3 normalized{ position.x / 0.5f, position.y, position.z / 1.5f };
            assert(std::abs(normalized.Length() - 1.0f) < 1.0e-4f);
        }
    }
}

// デモと同じ初期値です。柱の中心線はZ = +-0.68にあり、隙間は0.36です。
struct SqueezeSetup
{
    SoftBodySolver m_Solver;
    SoftBodyJelly m_Jelly;
    SoftBodyJellySurface m_Surface;
    float m_RestVolume = 0.0f;

    SqueezeSetup()
    {
        SoftBodySolverSettings solverSettings{};
        solverSettings.SolverIterations = 12u;
        solverSettings.CollisionThickness = 0.03f;
        m_Solver.SetSettings(solverSettings);

        SoftBodyJellySettings settings{};
        settings.CellsX = 5u;
        settings.CellsY = 5u;
        settings.CellsZ = 5u;
        settings.DistanceCompliance = 1.0e-3f;
        settings.VolumeCompliance = 1.0e-9f;
        settings.m_Shape = SoftBodyJellyShape::Ellipsoid;
        m_Jelly = SoftBodyJellyBuilder::Build(m_Solver, settings);
        m_Surface = SoftBodyJellySurfaceBuilder::Build(m_Jelly);
        m_RestVolume = ComputeSoftBodyJellyVolume(m_Solver, m_Jelly);
        for (SoftBodyParticle& particle : m_Solver.GetParticles())
        {
            particle.Position += math::Vec3{ -1.3f, 0.51f, 0.0f };
        }

        m_Solver.AddPlaneCollider({ 0.0f, 1.0f, 0.0f }, 0.0f);
        m_Solver.AddCapsuleCollider({ 0.0f, -1.0f, 0.68f }, { 0.0f, 2.0f, 0.68f }, 0.5f);
        m_Solver.AddCapsuleCollider({ 0.0f, -1.0f, -0.68f }, { 0.0f, 2.0f, -0.68f }, 0.5f);
    }

    void GetRangeX(float& minimum, float& maximum) const
    {
        minimum = m_Solver.GetParticles()[0].Position.x;
        maximum = minimum;
        for (const SoftBodyParticle& particle : m_Solver.GetParticles())
        {
            assert(std::isfinite(particle.Position.LengthSq()));
            minimum = std::min(minimum, particle.Position.x);
            maximum = std::max(maximum, particle.Position.x);
        }
    }
};

void TestRepeatedSqueeze()
{
    SqueezeSetup setup;
    float direction = 1.0f;
    float minimumVolume = 1.0f;
    float maximumPenetration = 0.0f;
    int passes = 0;
    int steps = 0;
    while (passes < 10 && steps < 600)
    {
        setup.m_Solver.SetExternalAcceleration({ 30.0f * direction, 0.0f, 0.0f });
        StepSoftBodyJelly(setup.m_Solver, setup.m_Jelly, StepTime);
        ++steps;

        minimumVolume = std::min(minimumVolume,
            ComputeSoftBodyJellyVolume(setup.m_Solver, setup.m_Jelly) / setup.m_RestVolume);
        maximumPenetration = std::max(maximumPenetration,
            ComputeSoftBodySurfacePenetration(setup.m_Solver, setup.m_Surface));

        // 球全体が柱の反対側へ出たときだけ、1回の通過と数えて向きを反転します。
        float minimum = 0.0f;
        float maximum = 0.0f;
        setup.GetRangeX(minimum, maximum);
        const bool hasPassed = direction > 0.0f ? minimum > 0.6f : maximum < -0.6f;
        if (hasPassed == true)
        {
            ++passes;
            direction = -direction;
        }
    }

    int invertedCount = 0;
    for (const SoftBodyTetrahedron& tetrahedron : setup.m_Jelly.Tetrahedra)
    {
        const std::vector<SoftBodyParticle>& particles = setup.m_Solver.GetParticles();
        if (ComputeSignedTetrahedronVolume(
                particles[tetrahedron.Particle0].Position,
                particles[tetrahedron.Particle1].Position,
                particles[tetrahedron.Particle2].Position,
                particles[tetrahedron.Particle3].Position) <= 0.0f)
        {
            ++invertedCount;
        }
    }

    std::cout << "SoftBody squeeze: passes=" << passes << " steps=" << steps
        << " minimumVolume=" << minimumVolume << " maximumPenetration=" << maximumPenetration
        << " inverted=" << invertedCount << "\n";
    assert(passes == 10);
    assert(minimumVolume >= 0.9f);
    assert(maximumPenetration <= 0.03f);
    assert(invertedCount == 0);
}

void TestWithoutPush()
{
    SqueezeSetup setup;
    for (int step = 0; step < 600; ++step)
    {
        StepSoftBodyJelly(setup.m_Solver, setup.m_Jelly, StepTime);
    }
    float minimum = 0.0f;
    float maximum = 0.0f;
    setup.GetRangeX(minimum, maximum);
    assert(maximum < 0.0f);
}

} // namespace

struct SoftBodySqueezeSceneTests
{
    static void Run()
    {
        // 描画Resourceを作らず、Sceneの更新順でデモの操作と復元を確認します。
        SoftBodySqueezeScene scene;
        scene.CreateRoom({}, {});
        scene.CreateBall({});
        const SoftBodySolver& solver = scene.m_pBallDeformer->GetSolver();
        const auto advance = [&](const math::Vec3& push, int steps)
        {
            for (int step = 0; step < steps; ++step)
            {
                scene.m_PushDirection = push;
                scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
            }
        };

        scene.m_Measurement = SoftBodySqueezeScene::Measurement{};
        int steps = 0;
        for (int pass = 1; pass <= 10; ++pass)
        {
            const float direction = pass % 2 == 1 ? -1.0f : 1.0f;
            while (scene.m_PassCount < pass && steps < 1800)
            {
                advance({ 0.0f, 0.0f, direction }, 1);
                ++steps;
            }
        }
        std::cout << "SoftBody squeeze scene: passes=" << scene.m_PassCount << " steps=" << steps
            << " minimumVolume=" << scene.m_Measurement->m_MinimumVolume
            << " maximumPenetration=" << scene.m_Measurement->m_MaximumPenetration << "\n";
        assert(scene.m_PassCount == 10);
        assert(scene.m_Measurement->m_MinimumVolume >= 0.9f);
        assert(scene.m_Measurement->m_MaximumPenetration <= 0.03f);

        // 手を離すと止まり、縦横の比が球に近い状態へ戻ります。
        advance({}, 300);
        assert(scene.ComputeAverageVelocity().Length() < 0.05f);
        math::Vec3 minimum = solver.GetParticles()[0].Position;
        math::Vec3 maximum = minimum;
        for (const SoftBodyParticle& particle : solver.GetParticles())
        {
            const math::Vec3& position = particle.Position;
            minimum = { std::min(minimum.x, position.x), std::min(minimum.y, position.y), std::min(minimum.z, position.z) };
            maximum = { std::max(maximum.x, position.x), std::max(maximum.y, position.y), std::max(maximum.z, position.z) };
        }
        const math::Vec3 size = maximum - minimum;
        std::cout << "SoftBody squeeze scene: restored size=" << size.x << ", " << size.y << ", " << size.z << "\n";
        assert(std::abs(size.x / size.z - 1.0f) < 0.1f);

        // 壁へ押し続けても部屋の外へ出ず、柱の外側を回る移動は通過に数えません。
        scene.ResetBall();
        advance({ 1.0f, 0.0f, 0.0f }, 120);
        advance({ 0.0f, 0.0f, -1.0f }, 180);
        assert(scene.m_Side == -1 && scene.m_PassCount == 0);
        for (const SoftBodyParticle& particle : solver.GetParticles())
        {
            assert(std::abs(particle.Position.x) < 3.0f && std::abs(particle.Position.z) < 3.0f);
            assert(particle.Position.y > 0.0f);
        }

        // 復元を繰り返しても、位置、速度、その後の動きが毎回一致します。
        std::vector<SoftBodyParticle> expected;
        for (int repeat = 0; repeat < 3; ++repeat)
        {
            scene.ResetBall();
            for (std::size_t index = 0u; index < scene.m_InitialParticles.size(); ++index)
            {
                assert(solver.GetParticles()[index].Position == scene.m_InitialParticles[index].Position);
                assert(solver.GetParticles()[index].Velocity == math::Vec3{});
            }
            advance({ 0.0f, 0.0f, -1.0f }, 60);
            if (repeat == 0)
            {
                expected = solver.GetParticles();
            }
            for (std::size_t index = 0u; index < expected.size(); ++index)
            {
                assert(solver.GetParticles()[index].Position == expected[index].Position);
            }
        }

        assert(scene.m_IsTopView == false);
        scene.ToggleView();
        assert(scene.m_IsTopView == true);
    }
};

void RunSoftBodySqueezeSelfTests()
{
    TestCapsuleShape();
    TestColliderManagement();
    TestEllipsoid();
    TestRepeatedSqueeze();
    TestWithoutPush();
    SoftBodySqueezeSceneTests::Run();
}

} // namespace Raven::ph::tests
