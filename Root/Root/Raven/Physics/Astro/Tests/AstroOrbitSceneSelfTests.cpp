#include "Raven/Physics/Astro/Tests/AstroOrbitSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Astro/AstroWorld.h"
#include "Raven/Physics/Astro/Debug/AstroOrbitScene.h"
#include "Raven/Physics/Astro/OrbitalDiagnostics.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int OrbitSteps = 36000; // 1/60秒で600秒。
constexpr double MaximumEnergyError = 0.01;

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}

struct OrbitResult
{
    double m_EnergyError = 0.0;          // 初期値に対する相対差の最大値。
    double m_AngularMomentumError = 0.0; // 初期値との差の大きさの最大値。
    double m_InitialAngularMomentum = 0.0;
    double m_MinimumMoonDistance = 0.0;
    double m_MaximumMoonDistance = 0.0;
    double m_MaximumOriginDistance = 0.0;
    double m_MaximumTravel = 0.0; // 初期位置から最も離れた距離。動いたことの確認に使う。
    bool m_IsFinite = true;
};
}

struct AstroOrbitSceneTests
{
    using BodyStates = std::vector<AstroBodyState>;

    static BodyStates Capture(AstroOrbitScene& scene)
    {
        BodyStates states;
        for (Entity entity : scene.m_Bodies)
        {
            const auto& body = entity.GetComponent<RigidBodyComponent>();
            AstroBodyState state{};
            state.Position = AstroVector3(entity.GetComponent<TransformComponent>().Position);
            state.Velocity = AstroVector3(body.LinearVelocity);
            state.Mass = body.Mass;
            states.push_back(state);
        }
        return states;
    }

    static bool IsSame(const BodyStates& a, const BodyStates& b)
    {
        for (std::size_t index = 0u; index < a.size(); ++index)
        {
            if ((a[index].Position - b[index].Position).Length() != 0.0
                || (a[index].Velocity - b[index].Velocity).Length() != 0.0 || a[index].Mass != b[index].Mass)
            {
                return false;
            }
        }
        return a.size() == b.size();
    }

    static OrbitalDiagnostics Diagnose(AstroOrbitScene& scene)
    {
        const auto& astro = scene.GetPhysicsSimulationWorld().GetAstroWorld();
        return OrbitalDiagnosticsCalculator::Compute(Capture(scene), astro.GetGravitySolverSettings());
    }

    static void Press(AstroOrbitScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(AstroOrbitScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static OrbitResult Simulate(AstroOrbitScene& scene)
    {
        const BodyStates initialStates = Capture(scene);
        const OrbitalDiagnostics initial = Diagnose(scene);
        OrbitResult result{};
        result.m_InitialAngularMomentum = initial.TotalAngularMomentum.Length();
        result.m_MinimumMoonDistance = (initialStates[2].Position - initialStates[1].Position).Length();
        for (int step = 0; step < OrbitSteps; ++step)
        {
            Advance(scene, 1);
            const BodyStates states = Capture(scene);
            const OrbitalDiagnostics current = Diagnose(scene);
            for (std::size_t index = 0u; index < states.size(); ++index)
            {
                const double distance = states[index].Position.Length();
                result.m_IsFinite = result.m_IsFinite && std::isfinite(distance)
                    && std::isfinite(states[index].Velocity.Length());
                result.m_MaximumOriginDistance = std::max(result.m_MaximumOriginDistance, distance);
                result.m_MaximumTravel = std::max(result.m_MaximumTravel,
                    (states[index].Position - initialStates[index].Position).Length());
            }
            const double moonDistance = (states[2].Position - states[1].Position).Length();
            result.m_MinimumMoonDistance = std::min(result.m_MinimumMoonDistance, moonDistance);
            result.m_MaximumMoonDistance = std::max(result.m_MaximumMoonDistance, moonDistance);
            result.m_EnergyError = std::max(result.m_EnergyError,
                std::abs(current.TotalEnergy / initial.TotalEnergy - 1.0));
            result.m_AngularMomentumError = std::max(result.m_AngularMomentumError,
                (current.TotalAngularMomentum - initial.TotalAngularMomentum).Length());
        }
        return result;
    }

    static void Print(const char* pName, const OrbitResult& result)
    {
        std::cout << pName << ": energyError=" << result.m_EnergyError
            << " angularMomentumError=" << result.m_AngularMomentumError
            << " initialAngularMomentum=" << result.m_InitialAngularMomentum
            << " moonDistance=" << result.m_MinimumMoonDistance << ".." << result.m_MaximumMoonDistance
            << " originDistance=" << result.m_MaximumOriginDistance << '\n';
    }

    // 最新の点が現在位置と一致し、隣り合う点の間隔が離れていなければ、書き込み順のまま読めています。
    static bool IsTrailContinuous(AstroOrbitScene& scene)
    {
        const BodyStates states = Capture(scene);
        // 惑星の速さは約5.8、点の間隔は1/15秒です。衛星の速さを加えても1未満に収まります。
        constexpr float maximumSpacing = 1.0f;
        for (std::size_t body = 0u; body < states.size(); ++body)
        {
            if ((AstroVector3(scene.m_Trail.GetPoint(body, 0u)) - states[body].Position).Length() != 0.0)
            {
                return false;
            }
            for (std::size_t age = 1u; age < scene.m_Trail.GetCount(); ++age)
            {
                const auto offset = scene.m_Trail.GetPoint(body, age) - scene.m_Trail.GetPoint(body, age - 1u);
                if (offset.Length() > maximumSpacing)
                {
                    return false;
                }
            }
        }
        return true;
    }

    static bool RunTrail()
    {
        constexpr int interval = static_cast<int>(AstroOrbitScene::s_TrailIntervalSteps);
        constexpr std::size_t capacity = AstroOrbitScene::s_TrailCapacity;
        AstroOrbitScene scene;
        scene.CreateBodies({}, {});
        bool success = Check(scene.m_Trail.GetCount() == 0u, "Trail starts empty");
        Advance(scene, interval * 10);
        success = Check(scene.m_Trail.GetCount() == 10u && IsTrailContinuous(scene), "Trail records at its interval")
            && success;
        // 上限の2.5倍まで進め、リングバッファの途中で折り返した状態を確認します。
        Advance(scene, interval * static_cast<int>(capacity * 5u / 2u - 10u));
        success = Check(scene.m_Trail.GetCount() == capacity
            && IsTrailContinuous(scene), "Trail keeps the newest points within its capacity") && success;

        Press(scene, Key::R);
        success = Check(scene.m_Trail.GetCount() == 0u, "Reset clears the trail") && success;
        Advance(scene, interval * 3);
        success = Check(scene.m_Trail.GetCount() == 3u && IsTrailContinuous(scene), "Trail restarts after reset") && success;
        Press(scene, Key::Tab);
        success = Check(scene.m_Trail.GetCount() == 0u, "Switching clears the trail") && success;

        Press(scene, Key::T);
        Advance(scene, interval * 2);
        success = Check(scene.m_IsTrailVisible == false && scene.m_Trail.GetCount() == 2u,
            "Hidden trail keeps recording") && success;
        Press(scene, Key::T);
        return Check(scene.m_IsTrailVisible == true, "Trail is shown again") && success;
    }

    static bool RunPause()
    {
        AstroOrbitScene scene;
        scene.CreateBodies({}, {});
        const std::vector<std::string> initialLines = scene.BuildStatusLines();
        Advance(scene, 90);
        const BodyStates states = Capture(scene);
        const std::vector<std::string> lines = scene.BuildStatusLines();
        const std::size_t trailCount = scene.m_Trail.GetCount();
        bool success = Check(lines[1] == "TIME: 1.50 S", "Elapsed time follows the fixed steps");

        // 診断値は直前のステップの開始時点なので、1ステップ戻した状態から計算した値と比べます。
        AstroOrbitScene previous;
        previous.CreateBodies({}, {});
        Advance(previous, 89);
        const OrbitalDiagnostics expected = Diagnose(previous);
        const OrbitalDiagnostics& shown = scene.GetPhysicsSimulationWorld().GetAstroWorld().GetLastDiagnostics();
        success = Check(shown.TotalEnergy == expected.TotalEnergy
            && (shown.TotalAngularMomentum - expected.TotalAngularMomentum).Length() == 0.0,
            "Shown diagnostics are one step behind") && success;

        Press(scene, Key::Space);
        const std::vector<std::string> pausedLines = scene.BuildStatusLines();
        Advance(scene, 120);
        success = Check(IsSame(Capture(scene), states) && scene.m_Trail.GetCount() == trailCount
            && scene.BuildStatusLines() == pausedLines && std::equal(lines.begin(), lines.end() - 1, pausedLines.begin()),
            "Pause keeps the orbit, trail, time and conserved quantities") && success;

        // 停止中のリセットでは次のステップが来ないため、前の軌道の値が残らないことを確認します。
        Press(scene, Key::R);
        const std::vector<std::string> resetLines = scene.BuildStatusLines();
        success = Check(std::equal(initialLines.begin(), initialLines.end() - 1, resetLines.begin()),
            "Reset while paused clears the shown values") && success;

        Press(scene, Key::Space);
        Advance(scene, 90);
        return Check(IsSame(Capture(scene), states) && scene.BuildStatusLines() == lines,
            "Resume continues from the paused state") && success;
    }

    static bool RunRewind()
    {
        AstroOrbitScene scene;
        scene.CreateBodies({}, {});
        const auto read = [&scene]()
        {
            std::vector<double> values;
            for (const AstroBodyState& state : Capture(scene))
            {
                for (const AstroVector3& vector : { state.Position, state.Velocity })
                {
                    values.insert(values.end(), { vector.x, vector.y, vector.z });
                }
            }
            values.push_back(static_cast<double>(scene.m_StepCount));
            for (std::size_t age = 0u; age < scene.m_Trail.GetCount(); ++age)
            {
                const math::Vec3& point = scene.m_Trail.GetPoint(1u, age);
                values.insert(values.end(), { point.x, point.y, point.z });
            }
            values.push_back(scene.GetPhysicsSimulationWorld().GetAstroWorld().GetLastDiagnostics().TotalEnergy);
            return values;
        };
        bool success = Check(Raven::tests::IsReproducedAfterRewind(scene, [](std::size_t) {}, read),
            "Orbit is reproduced after a rewind");
        Raven::tests::PrintSnapshotCost(scene, "astro_orbit");

        SceneSnapshot snapshot;
        success = Check(snapshot.Capture(scene).IsSucceeded() == true, "Orbit is saved") && success;
        Press(scene, Key::Tab);
        return Check(snapshot.Restore(scene).Result == SceneSnapshotResult::ParticipantRejected,
            "Rewind across an orbit change is rejected") && success;
    }

    static bool RunText()
    {
        AstroOrbitScene scene;
        scene.CreateBodies({}, {});
        bool success = true;
        const auto unknownGlyph = detail::GetPhysicsDebugGlyph('?');
        for (int preset = 0; preset < 2; ++preset)
        {
            // 600秒後の桁数で、最小幅のウィンドウに収まることを確認します。
            Advance(scene, OrbitSteps);
            const std::vector<std::string> lines = scene.BuildStatusLines();
            bool hasGlyphs = true;
            for (const std::string& line : lines)
            {
                std::cout << "  " << line << '\n';
                for (char character : line)
                {
                    hasGlyphs = hasGlyphs && detail::GetPhysicsDebugGlyph(character) != unknownGlyph;
                }
            }
            success = Check(hasGlyphs, "Status text uses only available glyphs") && success;

            constexpr uint32_t narrowWidth = 320u;
            constexpr uint32_t narrowHeight = 240u;
            constexpr uint32_t wideWidth = 1920u;
            constexpr uint32_t wideHeight = 1080u;
            std::vector<DebugTextOverlay::Vertex> narrow;
            std::vector<DebugTextOverlay::Vertex> wide;
            std::vector<uint32_t> narrowIndices;
            std::vector<uint32_t> wideIndices;
            DebugTextOverlay::Build(lines, narrowWidth, narrowHeight, narrow, narrowIndices);
            DebugTextOverlay::Build(lines, wideWidth, wideHeight, wide, wideIndices);
            bool hasSamePixels = narrow.empty() == false && narrow.size() == wide.size();
            for (std::size_t index = 0u; hasSamePixels == true && index < narrow.size(); ++index)
            {
                const auto& a = narrow[index].Position;
                const auto& b = wide[index].Position;
                const float offsetX = (a.x + 1.0f) * narrowWidth - (b.x + 1.0f) * wideWidth;
                const float offsetY = (1.0f - a.y) * narrowHeight - (1.0f - b.y) * wideHeight;
                hasSamePixels = std::abs(a.x) <= 1.0f && std::abs(a.y) <= 1.0f
                    && std::abs(offsetX) < 0.01f && std::abs(offsetY) < 0.01f;
            }
            success = Check(hasSamePixels, "Status text keeps its pixel size and fits the smallest window") && success;
            Press(scene, Key::Tab);
        }
        return success;
    }

    static bool RunConservation()
    {
        AstroOrbitScene scene;
        scene.CreateBodies({}, {});
        const BodyStates initialPlanet = Capture(scene);
        const OrbitResult planet = Simulate(scene);
        Print("star_planet_moon", planet);
        bool success = Check(planet.m_IsFinite, "Star / planet / moon state stays finite");
        success = Check(planet.m_MaximumTravel > 12.0, "Planet orbits the star") && success;
        success = Check(planet.m_EnergyError <= MaximumEnergyError, "Star / planet / moon energy") && success;
        success = Check(planet.m_AngularMomentumError <= 1.0e-4 * planet.m_InitialAngularMomentum,
            "Star / planet / moon angular momentum") && success;
        success = Check(planet.m_MinimumMoonDistance >= 0.5 && planet.m_MaximumMoonDistance <= 0.7,
            "Moon stays bound to the planet") && success;

        Press(scene, Key::R);
        success = Check(IsSame(Capture(scene), initialPlanet), "Reset restores the planet orbit") && success;

        // 切り替え後も8の字解の初期値から始まり、前の軌道の状態を引き継がないことを確認します。
        Advance(scene, 30);
        Press(scene, Key::Tab);
        const BodyStates initialEight = Capture(scene);
        const OrbitalDiagnostics initialDiagnostics = Diagnose(scene);
        success = Check(initialDiagnostics.TotalLinearMomentum.Length() < 1.0e-5,
            "Figure-eight starts at rest as a whole") && success;
        const OrbitResult eight = Simulate(scene);
        Print("figure_eight", eight);
        success = Check(eight.m_IsFinite, "Figure-eight state stays finite") && success;
        success = Check(eight.m_MaximumTravel > 5.0, "Figure-eight bodies move") && success;
        success = Check(eight.m_EnergyError <= MaximumEnergyError, "Figure-eight energy") && success;
        success = Check(eight.m_AngularMomentumError <= 1.0e-3, "Figure-eight angular momentum") && success;
        success = Check(eight.m_MaximumOriginDistance <= 6.0, "Figure-eight stays bounded") && success;

        Press(scene, Key::R);
        const OrbitalDiagnostics resetDiagnostics = Diagnose(scene);
        success = Check(IsSame(Capture(scene), initialEight)
            && resetDiagnostics.TotalEnergy == initialDiagnostics.TotalEnergy
            && (resetDiagnostics.TotalAngularMomentum - initialDiagnostics.TotalAngularMomentum).Length() == 0.0,
            "Reset restores the figure-eight and its conserved quantities") && success;
        Press(scene, Key::Tab);
        return Check(IsSame(Capture(scene), initialPlanet), "Switching back restores the planet orbit") && success;
    }
};

bool RunAstroOrbitSceneSelfTests()
{
    bool success = AstroOrbitSceneTests::RunConservation();
    success = AstroOrbitSceneTests::RunTrail() && success;
    success = AstroOrbitSceneTests::RunPause() && success;
    success = AstroOrbitSceneTests::RunRewind() && success;
    return AstroOrbitSceneTests::RunText() && success;
}
}
