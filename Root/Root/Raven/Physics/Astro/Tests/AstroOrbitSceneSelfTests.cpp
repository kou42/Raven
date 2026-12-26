#include "Raven/Physics/Astro/Tests/AstroOrbitSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Astro/AstroWorld.h"
#include "Raven/Physics/Astro/Debug/AstroOrbitScene.h"
#include "Raven/Physics/Astro/OrbitalDiagnostics.h"
#include "Raven/Scene/Components.h"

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

    static bool Run()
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
    return AstroOrbitSceneTests::Run();
}
}
