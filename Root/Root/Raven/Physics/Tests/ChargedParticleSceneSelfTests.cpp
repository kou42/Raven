#include "Raven/Physics/Tests/ChargedParticleSceneSelfTests.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Physics/Electromagnetism/Debug/ChargedParticleScene.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int SimulationSteps = 3600; // 1/60秒で60秒。

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}

// 旋回半径を無視したとき、粒子が折り返す緯度(度)です。
// 磁場の強さが赤道の 1 / sin^2(初速と磁場の角度) 倍になる緯度を二分法で求めます。
double GetMirrorLatitude(double pitchDegrees)
{
    const double sine = std::sin(pitchDegrees * std::numbers::pi / 180.0);
    double lower = 0.0;
    double upper = 1.5;
    for (int iteration = 0; iteration < 60; ++iteration)
    {
        const double latitude = 0.5 * (lower + upper);
        const double ratio = std::sqrt(1.0 + 3.0 * std::pow(std::sin(latitude), 2.0))
            / std::pow(std::cos(latitude), 6.0);
        (ratio < 1.0 / (sine * sine) ? lower : upper) = latitude;
    }
    return lower * 180.0 / std::numbers::pi;
}
}

struct ChargedParticleSceneTests
{
    static constexpr std::size_t s_Count = ChargedParticleScene::s_ParticleCount;

    static void Press(ChargedParticleScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(ChargedParticleScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static std::array<math::Vec3, 2u * s_Count> GetState(const ChargedParticleScene& scene)
    {
        std::array<math::Vec3, 2u * s_Count> state;
        for (std::size_t index = 0u; index < s_Count; ++index)
        {
            state[index] = scene.m_Particles[index].GetComponent<TransformComponent>().Position;
            state[s_Count + index] = scene.m_Particles[index].GetComponent<RigidBodyComponent>().LinearVelocity;
        }
        return state;
    }

    static bool HasSameState(const ChargedParticleScene& scene, const std::array<math::Vec3, 2u * s_Count>& expected)
    {
        return std::ranges::equal(GetState(scene), expected, [](const math::Vec3& a, const math::Vec3& b)
        {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        });
    }

    static bool RunMotion()
    {
        ChargedParticleScene scene;
        scene.CreateParticles(nullptr, {});
        const auto initial = GetState(scene);
        std::array<double, s_Count> latitude{};
        for (int step = 0; step < SimulationSteps; ++step)
        {
            Advance(scene, 1);
            for (std::size_t index = 0u; index < s_Count; ++index)
            {
                const math::Vec3& position = scene.m_Particles[index].GetComponent<TransformComponent>().Position;
                latitude[index] = std::max(latitude[index],
                    std::abs(std::asin(static_cast<double>(position.y / position.Length()))) * 180.0 / std::numbers::pi);
            }
        }
        const std::array<double, s_Count> pitch{ 35.0, 60.0, 50.0 };
        bool isCrossing = true;
        bool isMirroring = true;
        for (std::size_t index = 0u; index < s_Count; ++index)
        {
            const double expected = GetMirrorLatitude(pitch[index]);
            std::cout << "charged_particle: index=" << index << " crossings=" << scene.m_States[index].m_Crossings
                << " maximumLatitude=" << latitude[index] << " mirrorLatitude=" << expected << " driftDegrees="
                << scene.m_States[index].m_Drift * 180.0 / std::numbers::pi << '\n';
            isCrossing = isCrossing && scene.m_States[index].m_Crossings >= 2u;
            // 粒子は磁力線から旋回半径(0.25)だけ離れるため、線上の折り返し位置とは数度の差が出ます。
            isMirroring = isMirroring && std::abs(latitude[index] - expected) < 3.0;
        }
        std::cout << "charged_speed: seconds=60 maximumRelativeDifference=" << scene.m_MaximumSpeedChange << '\n';
        bool success = Check(scene.m_MaximumSpeedChange <= 1.0e-3, "Speed is kept for 60 seconds");
        success = Check(isCrossing, "Particles bounce across the magnetic equator") && success;
        success = Check(isMirroring, "Particles turn back near the mirror latitude") && success;
        success = Check(scene.m_States[0].m_Drift * scene.m_States[1].m_Drift > 0.0
            && scene.m_States[0].m_Drift * scene.m_States[2].m_Drift < 0.0,
            "Opposite charges drift in opposite directions") && success;

        Press(scene, Key::Space);
        const auto paused = GetState(scene);
        const auto pausedLines = scene.BuildStatusLines();
        Advance(scene, 60);
        success = Check(HasSameState(scene, paused) && scene.BuildStatusLines().at(2) == pausedLines.at(2),
            "Pause keeps the particles and the time") && success;
        Press(scene, Key::Space);
        Press(scene, Key::R);
        return Check(HasSameState(scene, initial) && scene.m_StepCount == 0u && scene.m_Trail.GetCount() == 0u
            && scene.m_States[0].m_Crossings == 0u && scene.m_MaximumSpeedChange == 0.0,
            "Reset restores the initial state") && success;
    }

    static bool RunMethod()
    {
        ChargedParticleScene scene;
        scene.CreateParticles(nullptr, {});
        const auto initial = GetState(scene);
        Press(scene, Key::M);
        const bool isSwitched = scene.GetPhysicsSimulationWorld().GetElectromagneticSystem().GetMagneticForceMode()
            == MagneticForceMode::StepStartVelocity && HasSameState(scene, initial);
        Advance(scene, 600);
        std::cout << "charged_step_start: seconds=10 maximumRelativeDifference=" << scene.m_MaximumSpeedChange << '\n';
        const bool isGrowing = scene.m_MaximumSpeedChange > 0.1;
        Press(scene, Key::M);
        return Check(isSwitched && isGrowing && scene.m_Mode == MagneticForceMode::Boris && HasSameState(scene, initial),
            "Method switching restarts from the same state");
    }

    static bool RunRewind()
    {
        ChargedParticleScene scene;
        scene.CreateParticles({}, {});
        const auto read = [&scene]()
        {
            std::vector<double> values;
            for (const math::Vec3& vector : GetState(scene))
            {
                values.insert(values.end(), { vector.x, vector.y, vector.z });
            }
            for (const auto& state : scene.m_States)
            {
                values.insert(values.end(), { static_cast<double>(state.m_Crossings), state.m_Drift, state.m_LastAngle,
                    state.m_LastHeight });
            }
            for (std::size_t age = 0u; age < scene.m_Trail.GetCount(); ++age)
            {
                const math::Vec3& point = scene.m_Trail.GetPoint(0u, age);
                values.insert(values.end(), { point.x, point.y, point.z });
            }
            values.insert(values.end(), { static_cast<double>(scene.m_StepCount), scene.m_MaximumSpeedChange });
            return values;
        };
        bool success = Check(Raven::tests::IsReproducedAfterRewind(scene, [](std::size_t) {}, read),
            "Particle motion is reproduced after a rewind");
        Raven::tests::PrintSnapshotCost(scene, "charged_particle");

        SceneSnapshot snapshot;
        success = Check(snapshot.Capture(scene).IsSucceeded() == true, "Particles are saved") && success;
        Press(scene, Key::M);
        return Check(snapshot.Restore(scene).Result == SceneSnapshotResult::ParticipantRejected,
            "Rewind across a method change is rejected") && success;
    }

    static bool RunDisplay()
    {
        ChargedParticleScene scene;
        scene.CreateParticles(nullptr, {});
        Advance(scene, 1000);
        const auto position = scene.GetPositions();
        // 1000は3の倍数ではないため、最新の点は999ステップ目の位置です。
        bool success = Check(scene.m_Trail.GetCount() == ChargedParticleScene::s_TrailCapacity
            && (scene.m_Trail.GetPoint(1u, 0u) - position[1]).Length() < 0.05f, "Trail keeps the latest points");

        const Ref<MeshGeometry> lines = scene.CreateFieldLineGeometry();
        const auto& vertices = lines->GetVertices();
        bool isOnFieldLine = vertices.empty() == false && std::ranges::all_of(lines->GetIndices(),
            [&](std::uint32_t index) { return index < vertices.size(); });
        for (const MeshVertex& vertex : vertices)
        {
            // 磁力線上では r^3 = L * (軸からの距離)^2 です。
            const float radius = vertex.Position.Length();
            const float axisSq = vertex.Position.x * vertex.Position.x + vertex.Position.z * vertex.Position.z;
            isOnFieldLine = isOnFieldLine && std::abs(4.0f * axisSq / (radius * radius * radius) - 1.0f) < 0.05f;
        }
        success = Check(isOnFieldLine, "Field lines follow the dipole field") && success;

        constexpr std::size_t maximumLength = 25u;
        const auto unknownGlyph = detail::GetPhysicsDebugGlyph('?');
        bool isReadable = true;
        for (int mode = 0; mode < 2; ++mode)
        {
            for (const std::string& line : scene.BuildStatusLines())
            {
                std::cout << "  " << line << '\n';
                isReadable = isReadable && line.size() <= maximumLength;
                for (char character : line)
                {
                    isReadable = isReadable && detail::GetPhysicsDebugGlyph(character) != unknownGlyph;
                }
            }
            Press(scene, Key::M);
            Advance(scene, SimulationSteps);
        }
        return Check(isReadable, "Status text fits and uses only available glyphs") && success;
    }
};

bool RunChargedParticleSceneSelfTests()
{
    bool success = ChargedParticleSceneTests::RunMotion();
    success = ChargedParticleSceneTests::RunMethod() && success;
    success = ChargedParticleSceneTests::RunRewind() && success;
    return ChargedParticleSceneTests::RunDisplay() && success;
}
}
