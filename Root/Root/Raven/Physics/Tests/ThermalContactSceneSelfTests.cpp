#include "Raven/Physics/Tests/ThermalContactSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Physics/Thermal/Debug/ThermalContactScene.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int SimulationSteps = 7200; // 1/60秒で120秒。

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}
}

struct ThermalContactSceneTests
{
    static void Press(ThermalContactScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(ThermalContactScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static std::vector<float> Capture(const ThermalContactScene& scene)
    {
        std::vector<float> state;
        for (std::size_t index = 0u; index < ThermalContactScene::s_BodyCount; ++index)
        {
            state.push_back(scene.GetThermalBody(index).Temperature);
            state.push_back(scene.GetThermalBody(index).MeltFraction);
        }
        return state;
    }

    // PhysicsSubsystemIntegrationResults.mdの物体の熱の許容値です。温度がfloatであることによる丸めを許します。
    static double GetHeatTolerance(ThermalContactScene& scene)
    {
        double scale = 0.0;
        for (std::size_t index = 0u; index < ThermalContactScene::s_BodyCount; ++index)
        {
            const ThermalBody& body = scene.GetThermalBody(index);
            scale += static_cast<double>(body.GetHeatCapacity()) * body.Temperature + body.GetLatentHeatCapacity();
        }
        const auto substeps = scene.GetPhysicsSimulationWorld().GetThermalWorld().GetLastSubstepCount();
        return 2.4e-7 * scale * static_cast<double>(std::max<std::size_t>(1u, substeps));
    }

    static bool RunHeat()
    {
        ThermalContactScene scene;
        scene.CreateBodies({}, {});
        const std::vector<float> initialState = Capture(scene);
        const ThermalBody hotInitial = scene.GetThermalBody(ThermalContactScene::s_HotBox);
        const ThermalBody coldInitial = scene.GetThermalBody(ThermalContactScene::s_ColdBox);
        const double equilibrium = (static_cast<double>(hotInitial.GetHeatCapacity()) * hotInitial.Temperature
            + static_cast<double>(coldInitial.GetHeatCapacity()) * coldInitial.Temperature)
            / (static_cast<double>(hotInitial.GetHeatCapacity()) + coldInitial.GetHeatCapacity());

        const double initialHeat = scene.ComputeTotalHeat();
        double previousHeat = initialHeat;
        double maximumStepRatio = 0.0;
        double maximumHeatChange = 0.0;
        bool isMonotonic = true;
        bool isBounded = true;
        bool isMeltingAtPoint = true;
        int meltingSteps = 0;
        std::size_t minimumContacts = 2u;
        std::size_t maximumContacts = 0u;
        for (int step = 0; step < SimulationSteps; ++step)
        {
            const std::vector<float> before = Capture(scene);
            Advance(scene, 1);
            const double heat = scene.ComputeTotalHeat();
            maximumStepRatio = std::max(maximumStepRatio, std::abs(heat - previousHeat) / GetHeatTolerance(scene));
            maximumHeatChange = std::max(maximumHeatChange, std::abs(heat - initialHeat));
            previousHeat = heat;

            const ThermalBody& hot = scene.GetThermalBody(ThermalContactScene::s_HotBox);
            const ThermalBody& cold = scene.GetThermalBody(ThermalContactScene::s_ColdBox);
            isMonotonic = isMonotonic && hot.Temperature <= before[ThermalContactScene::s_HotBox * 2u]
                && cold.Temperature >= before[ThermalContactScene::s_ColdBox * 2u];
            // 平衡温度を越えて入れ替わらないことを、floatの丸めの分だけ余裕を取って確認します。
            isBounded = isBounded && hot.Temperature >= equilibrium - 0.01 && cold.Temperature <= equilibrium + 0.01;

            const ThermalBody& ice = scene.GetThermalBody(ThermalContactScene::s_Ice);
            if (ice.MeltFraction > 0.0f && ice.MeltFraction < 1.0f)
            {
                ++meltingSteps;
                isMeltingAtPoint = isMeltingAtPoint && ice.Temperature == ice.PhaseChangeTemperature;
            }
            const std::size_t contacts = scene.GetPhysicsSimulationWorld().GetThermalWorld().GetContactCount();
            minimumContacts = std::min(minimumContacts, contacts);
            maximumContacts = std::max(maximumContacts, contacts);
        }
        const ThermalBody& hot = scene.GetThermalBody(ThermalContactScene::s_HotBox);
        const ThermalBody& cold = scene.GetThermalBody(ThermalContactScene::s_ColdBox);
        const ThermalBody& ice = scene.GetThermalBody(ThermalContactScene::s_Ice);
        std::cout << "thermal_contact: equilibrium=" << equilibrium << " hot=" << hot.Temperature
            << " cold=" << cold.Temperature << " meltingSeconds=" << meltingSteps / 60.0
            << " ice=" << ice.Temperature << " plate="
            << scene.GetThermalBody(ThermalContactScene::s_Plate).Temperature
            << " maximumHeatChangeJ=" << maximumHeatChange << " totalHeatJ=" << initialHeat
            << " maximumStepToleranceRatio=" << maximumStepRatio
            << " contacts=" << minimumContacts << ".." << maximumContacts << '\n';

        bool success = Check(minimumContacts == 2u && maximumContacts == 2u,
            "Resting bodies keep one thermal contact per pair");
        success = Check(maximumStepRatio <= 1.0, "Total heat is conserved in every step") && success;
        success = Check(isMonotonic && isBounded, "Box temperatures approach each other monotonically") && success;
        success = Check(std::abs(hot.Temperature - equilibrium) < 0.5 && std::abs(cold.Temperature - equilibrium) < 0.5,
            "Box temperatures reach the heat-capacity weighted average") && success;
        success = Check(meltingSteps > 60 && isMeltingAtPoint, "Melting ice stays at its melting point") && success;
        success = Check(ice.MeltFraction == 1.0f && ice.Temperature > ice.PhaseChangeTemperature,
            "Melted ice warms up as liquid") && success;

        Press(scene, Key::R);
        return Check(Capture(scene) == initialState && scene.ComputeTotalHeat() == initialHeat,
            "Reset restores temperatures and phase") && success;
    }

    static bool RunLift()
    {
        ThermalContactScene scene;
        scene.CreateBodies({}, {});
        const std::vector<float> initialState = Capture(scene);
        Advance(scene, 300);
        const std::vector<float> contactState = Capture(scene);
        Press(scene, Key::L);
        Advance(scene, 120);
        const auto& world = scene.GetPhysicsSimulationWorld().GetThermalWorld();
        bool success = Check(Capture(scene) == contactState && world.GetContactCount() == 0u,
            "Lifting stops conduction from the next step");
        Press(scene, Key::L);
        Advance(scene, 60);
        const std::vector<float> loweredState = Capture(scene);
        success = Check(world.GetContactCount() == 2u && loweredState[0] < contactState[0],
            "Lowering resumes conduction") && success;

        Press(scene, Key::Space);
        const std::vector<std::string> lines = scene.BuildStatusLines();
        Advance(scene, 120);
        success = Check(Capture(scene) == loweredState && scene.BuildStatusLines() == lines,
            "Pause keeps temperatures, time and total heat") && success;

        // 持ち上げたままリセットしても、接触した初期状態へ戻ることを確認します。
        Press(scene, Key::Space);
        Press(scene, Key::L);
        Press(scene, Key::R);
        success = Check(Capture(scene) == initialState && scene.m_IsLifted == false,
            "Reset while lifted restores the initial state") && success;
        // 熱接触の面積は接触点の数に比例し、点の数は剛体Solverが前のステップから引き継ぐ値で変わります。
        // その後の温度は完全には一致しないため、差が小さいことだけを確認します。
        Advance(scene, 300);
        const std::vector<float> repeatedState = Capture(scene);
        float maximumDifference = 0.0f;
        for (std::size_t index = 0u; index < repeatedState.size(); ++index)
        {
            maximumDifference = std::max(maximumDifference, std::abs(repeatedState[index] - contactState[index]));
        }
        std::cout << "thermal_reset: maximumDifference=" << maximumDifference << '\n';
        return Check(maximumDifference < 0.5f, "Reset while lifted resumes conduction") && success;
    }

    static bool RunRewind()
    {
        ThermalContactScene scene;
        scene.CreateBodies({}, {});
        const auto read = [&scene]()
        {
            std::vector<float> values = Capture(scene);
            values.insert(values.end(), { static_cast<float>(scene.m_StepCount), scene.m_IsLifted == true ? 1.0f : 0.0f });
            return values;
        };
        // 熱接触が切れる前後のどちらへも戻るよう、途中で持ち上げます。
        const auto press = [&scene](std::size_t frame)
        {
            if (frame == 80u)
            {
                Press(scene, Key::L);
            }
        };
        const bool success = Check(Raven::tests::IsReproducedAfterRewind(scene, press, read),
            "Thermal contact is reproduced after a rewind");
        Raven::tests::PrintSnapshotCost(scene, "thermal_contact");
        return success;
    }

    static bool RunText()
    {
        ThermalContactScene scene;
        scene.CreateBodies({}, {});
        Advance(scene, SimulationSteps);
        constexpr std::size_t maximumLength = 25u;
        const auto unknownGlyph = detail::GetPhysicsDebugGlyph('?');
        bool isReadable = true;
        for (const std::string& line : scene.BuildStatusLines())
        {
            std::cout << "  " << line << '\n';
            isReadable = isReadable && line.size() <= maximumLength;
            for (char character : line)
            {
                isReadable = isReadable && detail::GetPhysicsDebugGlyph(character) != unknownGlyph;
            }
        }
        return Check(isReadable, "Status text fits and uses only available glyphs");
    }
};

bool RunThermalContactSceneSelfTests()
{
    bool success = ThermalContactSceneTests::RunHeat();
    success = ThermalContactSceneTests::RunLift() && success;
    success = ThermalContactSceneTests::RunRewind() && success;
    return ThermalContactSceneTests::RunText() && success;
}
}
