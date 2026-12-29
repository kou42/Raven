#include "Raven/Physics/Tests/JouleHeatingSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Thermal/Debug/JouleHeatingScene.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int HeatingSteps = 1800; // 1/60秒で30秒。
// PhysicsSubsystemIntegrationResults.mdの格子の熱の許容値です。
constexpr double AbsoluteTolerance = 1.0e-12;
constexpr double RelativeTolerance = 1.0e-12;

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}
}

struct JouleHeatingSceneTests
{
    using Vertices = std::vector<PhysicsDebugRenderer::DebugVertex>;

    static void Press(JouleHeatingScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(JouleHeatingScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static std::vector<double> Capture(const JouleHeatingScene& scene)
    {
        const auto temperatures = scene.m_Thermal->GetField().GetTemperatures();
        return { temperatures.begin(), temperatures.end() };
    }

    static Vertices BuildSlice(const JouleHeatingScene& scene)
    {
        Vertices vertices;
        std::vector<uint32_t> indices;
        scene.m_DebugRenderer.AddTemperatureFieldDebug(vertices, indices);
        return vertices;
    }

    static bool RunHeating()
    {
        JouleHeatingScene scene;
        bool success = Check(scene.InitializeSimulation(), "Electric potential converges");
        if (success == false)
        {
            return false;
        }
        const std::vector<double> initial = Capture(scene);
        double maximumStepRatio = 0.0;
        bool hasAdvanced = true;
        for (int step = 0; step < HeatingSteps; ++step)
        {
            const double before = scene.m_Thermal->GetField().GetTotalEnergy();
            Advance(scene, 1);
            const double after = scene.m_Thermal->GetField().GetTotalEnergy();
            const double supplied = scene.m_Power * static_cast<double>(scene.GetFixedPhysicsDeltaTime());
            maximumStepRatio = std::max(maximumStepRatio,
                std::abs(after - before - supplied) / (AbsoluteTolerance + RelativeTolerance * after));
            hasAdvanced = hasAdvanced && scene.m_Thermal->GetLastStatus() == GridThermalStepStatus::Advanced;
        }
        const std::vector<double> heated = Capture(scene);
        const auto hottest = std::max_element(heated.begin(), heated.end());
        const auto coldest = std::min_element(heated.begin(), heated.end());
        const double storedDifference = std::abs(scene.GetStoredHeat() - scene.m_SuppliedHeat);
        // 端子の電流×電圧です。セル中心の電流密度から求める発熱とは離散化の分だけ異なるため、記録だけします。
        double terminalCurrent = 0.0;
        for (std::size_t cell = 0u; cell < heated.size(); cell += 24u)
        {
            terminalCurrent += scene.m_Electrical->NetOutwardFlux[cell];
        }
        std::cout << "joule_heating: powerW=" << scene.m_Power
            << " terminalPowerW=" << terminalCurrent * scene.m_Electrical->Potential[0]
            << " suppliedJ=" << scene.m_SuppliedHeat << " storedJ=" << scene.GetStoredHeat()
            << " maximumStepToleranceRatio=" << maximumStepRatio
            << " maximumK=" << *hottest << " minimumK=" << *coldest << '\n';
        success = Check(hasAdvanced, "Grid temperature advances in every step") && success;
        success = Check(maximumStepRatio <= 1.0, "Stored heat matches the supplied Joule heat in every step") && success;
        success = Check(storedDifference <= 1.0e-9 * scene.m_SuppliedHeat, "Displayed heat totals agree") && success;
        const std::size_t hottestColumn = static_cast<std::size_t>(hottest - heated.begin()) % 24u;
        success = Check(hottestColumn >= 9u && hottestColumn < 15u && *hottest > *coldest + 50.0,
            "The narrow part becomes the hottest") && success;

        // 電流を切ると供給が止まり、熱は断熱された格子の中で広がるだけになります。
        Press(scene, Key::E);
        const double energy = scene.m_Thermal->GetField().GetTotalEnergy();
        const double supplied = scene.m_SuppliedHeat;
        Advance(scene, 600);
        const std::vector<double> spread = Capture(scene);
        success = Check(std::abs(scene.m_Thermal->GetField().GetTotalEnergy() - energy) <= 1.0e-10 * energy
            && scene.m_SuppliedHeat == supplied
            && *std::max_element(spread.begin(), spread.end()) < *hottest
            && *std::min_element(spread.begin(), spread.end()) > *coldest,
            "Heat only spreads after the current is cut") && success;

        Press(scene, Key::Space);
        const std::vector<std::string> pausedLines = scene.BuildStatusLines();
        Advance(scene, 60);
        success = Check(Capture(scene) == spread && scene.BuildStatusLines() == pausedLines,
            "Pause keeps temperatures, time and heat totals") && success;
        Press(scene, Key::Space);

        Press(scene, Key::R);
        success = Check(Capture(scene) == initial && scene.m_IsCurrentEnabled == true && scene.GetStoredHeat() == 0.0
            && scene.m_SuppliedHeat == 0.0, "Reset restores the initial temperature and current") && success;
        Advance(scene, HeatingSteps);
        success = Check(Capture(scene) == heated, "Reset repeats the same result") && success;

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
        return Check(isReadable, "Status text fits and uses only available glyphs") && success;
    }

    static bool RunRewind()
    {
        JouleHeatingScene scene;
        if (Check(scene.InitializeSimulation(), "Rewind scene is solved") == false)
        {
            return false;
        }
        const auto read = [&scene]()
        {
            std::vector<double> values = Capture(scene);
            values.insert(values.end(), { scene.m_SuppliedHeat, static_cast<double>(scene.m_StepCount),
                scene.m_IsCurrentEnabled == true ? 1.0 : 0.0 });
            return values;
        };
        // 電流を切る前へ戻した時に、発熱も戻ることを確認します。
        const auto press = [&scene](std::size_t frame)
        {
            if (frame == 80u)
            {
                Press(scene, Key::E);
            }
        };
        bool success = Check(Raven::tests::IsReproducedAfterRewind(scene, press, read),
            "Joule heating is reproduced after a rewind");
        Raven::tests::PrintSnapshotCost(scene, "joule_heating");

        SceneSnapshot snapshot;
        success = Check(snapshot.Capture(scene).IsSucceeded() == true, "Joule heating is saved") && success;
        Press(scene, Key::R);
        return Check(snapshot.Restore(scene).Result == SceneSnapshotResult::PhysicsRegistrationChanged,
            "Rewind across a rebuilt temperature grid is rejected") && success;
    }

    static bool RunSlice()
    {
        JouleHeatingScene scene;
        if (scene.InitializeSimulation() == false)
        {
            return false;
        }
        Advance(scene, HeatingSteps);
        bool success = Check(BuildSlice(scene).empty(), "Grid slice is hidden by default");

        Press(scene, Key::G);
        auto& settings = scene.m_DebugRenderer.GetSettings();
        settings.ShowTemperatureBounds = false;
        const Vertices slice = BuildSlice(scene);
        // 1つのセルを3本の線分、つまり6頂点の印で表します。
        constexpr std::size_t verticesPerCell = 6u;
        const std::vector<double> temperatures = Capture(scene);
        bool isMatching = settings.HasVisibleTemperatureField() == true
            && slice.size() == temperatures.size() * verticesPerCell;
        for (std::size_t cell = 0u; isMatching == true && cell < temperatures.size(); ++cell)
        {
            const auto& first = slice[cell * verticesPerCell];
            const auto& second = slice[cell * verticesPerCell + 1u];
            const auto center = scene.m_Thermal->GetField().GetGrid().GetCellCenter(
                static_cast<std::uint32_t>(cell % 24u), 0u, static_cast<std::uint32_t>(cell / 24u));
            const float ratio = std::clamp((static_cast<float>(temperatures[cell]) - settings.TemperatureMinimum)
                / (settings.TemperatureMaximum - settings.TemperatureMinimum), 0.0f, 1.0f);
            // 低温色から高温色への赤成分は0.15から1.0まで単調に増えます。
            isMatching = ((first.Position + second.Position) * 0.5f - center).Length() < 1.0e-6f
                && std::abs(first.Color.x - (0.15f + 0.85f * ratio)) < 1.0e-5f;
        }
        success = Check(isMatching, "Grid slice shows every cell with its temperature") && success;

        settings.TemperatureSliceCoordinate = 1.0f;
        success = Check(BuildSlice(scene).empty(), "Slice outside the grid draws nothing") && success;
        settings.TemperatureSliceCoordinate = 0.005f;
        settings.TemperatureSlicePlane = PhysicsFieldSlicePlane::YZ;
        success = Check(BuildSlice(scene).size() == 14u * verticesPerCell, "Slice plane can be changed") && success;
        settings.TemperatureSlicePlane = PhysicsFieldSlicePlane::XZ;

        // 解析的な場を同時に登録しても、その表示に格子の設定が影響しないことを確認します。
        BoxTemperatureRegionField box({}, { 1.0f, 1.0f, 1.0f }, 300.0f);
        auto& registry = scene.GetPhysicsSimulationWorld().GetThermalWorld().GetTemperatureFieldRegistry();
        registry.RegisterField(box);
        settings.ShowBoxTemperatureField = true;
        const Vertices both = BuildSlice(scene);
        settings.ShowGridTemperatureField = false;
        const Vertices boxOnly = BuildSlice(scene);
        registry.UnregisterField(box);
        return Check(boxOnly.empty() == false && both.size() == slice.size() + boxOnly.size(),
            "Analytic field display is independent of the grid display") && success;
    }
};

bool RunJouleHeatingSceneSelfTests()
{
    bool success = JouleHeatingSceneTests::RunHeating();
    success = JouleHeatingSceneTests::RunRewind() && success;
    return JouleHeatingSceneTests::RunSlice() && success;
}
}
