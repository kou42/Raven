#include "Raven/Physics/Tests/YeeWaveSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Physics/Electromagnetism/Debug/YeeWaveScene.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int SimulationSteps = 1200; // 1/60秒で20秒。
// 既存のVerifyYeeConservationと同じ許容値です。
constexpr double EnergyTolerance = 1.0e-11;

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}
}

struct YeeWaveSceneTests
{
    static constexpr std::size_t s_Side = YeeWaveScene::s_CellCount + 1u;

    static void Press(YeeWaveScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(YeeWaveScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static double GetSquaredSum(const YeeWaveScene& scene)
    {
        double sum = 0.0;
        for (const double value : scene.m_Field->GetElectric()[1])
        {
            sum += value * value;
        }
        return sum;
    }

    // 波源から+X方向へ離れた2点で山が最大になる時刻の差から、波の速さを求めます。
    static double MeasureWaveSpeed()
    {
        YeeWaveScene scene;
        scene.ResetField(YeeBoundary::Periodic);
        constexpr std::size_t row = 18u * s_Side;
        constexpr std::size_t nearColumn = 24u;
        constexpr std::size_t farColumn = 34u;
        double nearPeak = 0.0;
        double farPeak = 0.0;
        double nearTime = 0.0;
        double farTime = 0.0;
        while (scene.m_Field->GetTime() < 1.8)
        {
            Advance(scene, 1);
            const auto& electric = scene.m_Field->GetElectric()[1];
            if (electric[row + nearColumn] > nearPeak)
            {
                nearPeak = electric[row + nearColumn];
                nearTime = scene.m_Field->GetTime();
            }
            if (electric[row + farColumn] > farPeak)
            {
                farPeak = electric[row + farColumn];
                farTime = scene.m_Field->GetTime();
            }
        }
        return 0.1 * static_cast<double>(farColumn - nearColumn) / (farTime - nearTime);
    }

    static bool RunPeriodic()
    {
        YeeWaveScene scene;
        scene.ResetField(YeeBoundary::Periodic);
        bool success = Check(scene.m_Field.has_value()
            && scene.GetFieldTimeStep() <= scene.m_Field->GetMaximumTimeStep(), "Time step is within the stable limit");
        if (success == false)
        {
            return false;
        }
        const YeeField initial = scene.m_Field->GetElectric();
        Advance(scene, static_cast<int>(YeeWaveScene::s_StepInterval));
        const double initialEnergy = scene.m_Diagnostics.has_value() ? scene.m_Diagnostics->m_Energy : 0.0;
        double energyError = 0.0;
        double divergence = 0.0;
        for (int step = 0; step < SimulationSteps; ++step)
        {
            Advance(scene, 1);
            energyError = std::max(energyError, std::abs(scene.m_Diagnostics->m_Energy / initialEnergy - 1.0));
            divergence = std::max({ divergence, scene.m_Diagnostics->m_MaxElectricDivergence,
                scene.m_Diagnostics->m_MaxMagneticDivergence });
        }
        const double waveSpeed = MeasureWaveSpeed();
        std::cout << "yee_wave: timeStep=" << scene.GetFieldTimeStep()
            << " maximumTimeStep=" << scene.m_Field->GetMaximumTimeStep() << " time=" << scene.m_Field->GetTime()
            << " energyError=" << energyError << " divergence=" << divergence << " waveSpeed=" << waveSpeed << '\n';
        success = Check(std::abs(scene.m_Field->GetTime() - (SimulationSteps + 2) / 60.0) < 1.0e-5,
            "Field advances with the scene time") && success;
        success = Check(initialEnergy > 0.0 && energyError < EnergyTolerance, "Periodic energy is conserved") && success;
        success = Check(divergence < EnergyTolerance, "Fields stay divergence free") && success;
        success = Check(std::abs(waveSpeed - 1.5) < 0.1, "Wave travels at the medium speed") && success;

        Press(scene, Key::Space);
        const YeeField paused = scene.m_Field->GetElectric();
        const std::vector<std::string> pausedLines = scene.BuildStatusLines();
        Advance(scene, 60);
        success = Check(scene.m_Field->GetElectric() == paused && scene.BuildStatusLines() == pausedLines,
            "Pause keeps the field, time and energy") && success;
        Press(scene, Key::Space);
        Press(scene, Key::R);
        return Check(scene.m_Field->GetElectric() == initial && scene.m_Field->GetTime() == 0.0
            && scene.m_Diagnostics.has_value() == false, "Reset restores the initial field") && success;
    }

    static bool RunBoundaries()
    {
        YeeWaveScene scene;
        scene.ResetField(YeeBoundary::Periodic);
        Press(scene, Key::Tab);
        Advance(scene, SimulationSteps);
        const auto& reflected = scene.m_Field->GetElectric()[1];
        double edge = 0.0;
        for (std::size_t index = 0u; index < s_Side; ++index)
        {
            edge = std::max({ edge, std::abs(reflected[index]), std::abs(reflected[(s_Side - 1u) * s_Side + index]),
                std::abs(reflected[index * s_Side]), std::abs(reflected[index * s_Side + s_Side - 1u]) });
        }
        const double conductorSum = GetSquaredSum(scene);
        bool success = Check(scene.m_Boundary == YeeBoundary::PerfectConductor && edge == 0.0 && conductorSum > 1.0
            && scene.m_Diagnostics.has_value() == false, "Conductor boundary keeps the wave inside");

        Press(scene, Key::Tab);
        const double initialSum = GetSquaredSum(scene);
        Advance(scene, SimulationSteps);
        const double absorbingSum = GetSquaredSum(scene);
        std::cout << "yee_boundary: initialSum=" << initialSum << " conductorSum=" << conductorSum
            << " absorbingSum=" << absorbingSum << '\n';
        success = Check(scene.m_Boundary == YeeBoundary::Absorbing && absorbingSum < 0.01 * conductorSum,
            "Absorbing boundary removes the wave") && success;
        Press(scene, Key::Tab);
        return Check(scene.m_Boundary == YeeBoundary::Periodic && scene.m_Field->GetTime() == 0.0,
            "Boundary switching returns to periodic") && success;
    }

    static bool RunRewind()
    {
        YeeWaveScene scene;
        scene.ResetField(YeeBoundary::Absorbing);
        const auto read = [&scene]()
        {
            std::vector<double> values{ static_cast<double>(scene.m_StepCount), static_cast<double>(scene.m_Boundary),
                scene.m_Field->GetTime(), scene.m_Diagnostics.has_value() == true ? scene.m_Diagnostics->m_Energy : -1.0 };
            for (const YeeField* pField : { &scene.m_Field->GetElectric(), &scene.m_Field->GetMagnetic() })
            {
                for (const std::vector<double>& axis : *pField)
                {
                    values.insert(values.end(), axis.begin(), axis.end());
                }
            }
            return values;
        };
        // 境界を切り替える前へも戻せることを確認するため、途中で切り替えます。
        const auto press = [&scene](std::size_t frame)
        {
            if (frame == 80u)
            {
                Press(scene, Key::Tab);
            }
        };
        bool success = Check(Raven::tests::IsReproducedAfterRewind(scene, press, read),
            "Electromagnetic wave is reproduced after a rewind");
        Raven::tests::PrintSnapshotCost(scene, "yee_wave");

        scene.m_Geometry = scene.CreateGeometry();
        scene.UpdateGeometry();
        SceneSnapshot snapshot;
        success = Check(snapshot.Capture(scene).IsSucceeded() == true, "Wave is saved") && success;
        const auto vertices = scene.m_Geometry->GetVertices();
        Advance(scene, 30);
        scene.UpdateGeometry();
        const bool isRestored = snapshot.Restore(scene).IsSucceeded();
        scene.UpdateGeometry();
        bool isSameSurface = isRestored == true;
        for (std::size_t index = 0u; index < vertices.size(); ++index)
        {
            isSameSurface = isSameSurface && vertices[index].Position == scene.m_Geometry->GetVertices()[index].Position;
        }
        return Check(isSameSurface, "Surface follows the restored wave") && success;
    }

    static bool RunDisplay()
    {
        YeeWaveScene scene;
        scene.m_Geometry = scene.CreateGeometry();
        scene.ResetField(YeeBoundary::Periodic);
        Advance(scene, 60);
        scene.UpdateGeometry();
        const auto& vertices = scene.m_Geometry->GetVertices();
        const auto& electric = scene.m_Field->GetElectric()[1];
        bool isMatching = vertices.size() == electric.size();
        for (std::size_t index = 0u; isMatching == true && index < vertices.size(); ++index)
        {
            isMatching = std::abs(vertices[index].Position.y - 1.5f * static_cast<float>(electric[index])) < 1.0e-6f;
        }
        for (const std::uint32_t index : scene.m_Geometry->GetIndices())
        {
            isMatching = isMatching && index < vertices.size();
        }
        bool success = Check(isMatching, "Surface height follows the electric field");

        constexpr std::size_t maximumLength = 25u;
        const auto unknownGlyph = detail::GetPhysicsDebugGlyph('?');
        bool isReadable = true;
        for (int boundary = 0; boundary < 3; ++boundary)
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
            Press(scene, Key::Tab);
            Advance(scene, 60);
        }
        return Check(isReadable, "Status text fits and uses only available glyphs") && success;
    }
};

bool RunYeeWaveSceneSelfTests()
{
    bool success = YeeWaveSceneTests::RunPeriodic();
    success = YeeWaveSceneTests::RunBoundaries() && success;
    success = YeeWaveSceneTests::RunRewind() && success;
    return YeeWaveSceneTests::RunDisplay() && success;
}
}
