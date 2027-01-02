#ifdef _WIN32
#include <Windows.h>
#endif

#include <algorithm>
#include <filesystem>
#include <array>
#include <string>
#include <string_view>
#include <iostream>
#include <cstdlib>
#include "Raven/Renderer/RHI/ClearBackendDemo.h"
#include "Raven/Physics/Fluid/Debug/RunGPUGridFluidDemo.h"
#include "Raven/Platform/Vulkan/RunVulkanSceneRuntimeDemo.h"
#include "Raven/Platform/DirectX12/RunDX12SceneRuntimeDemo.h"
#include "Raven/Platform/Vulkan/RunVulkanSceneTriangleDemo.h"
#include <utility>

#include "Raven/Character/Debug/CharacterControllerDemoLayer.h"
#include "Raven/Character/Debug/CharacterLocomotionDebugOverlayLayer.h"
#include "Raven/Character/Debug/CharacterPositionDebugOverlayLayer.h"
#include "Raven/Core/Application.h"
#include "Raven/Core/Base.h"
#include "Raven/Diagnostics/DiagnosticAPI.h"
#include "Raven/Diagnostics/RemoteDiagnostics.h"
#include <charconv>
#include "Raven/Diagnostics/Generated/MessageMetadata.generated.h"
#include "Raven/UI/Text/UIUtf8.h"
#include "Raven/Diagnostics/DiagnosticEventStore.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Diagnostics/BinaryTrace.h"
#include "Raven/Physics/Debug/DestructionWallScene.h"
#include "Raven/Scene/SceneGame.h"
#include "Raven/Scene/SceneTitle.h"
#include "Raven/Scene/Tests/SceneGraphSelfTests.h"
#include "Raven/Scene/Tests/SceneRewindHistorySelfTests.h"
#include "Raven/Scene/Tests/SceneGameRewindSelfTests.h"
#include "Raven/Scene/Tests/SceneRewindParticipantSelfTests.h"
#include "Raven/Scene/Tests/SceneRewindPhysicsSelfTests.h"
#include "Raven/Scene/Tests/SceneSnapshotSelfTests.h"
#include "Raven/Scene/Tests/SceneTransformSelfTests.h"
#include "Raven/Scene/Tests/SceneViewSelfTests.h"
#include "Raven/Scene/Tests/SceneRuntimeComparisonTests.h"
#include "Raven/Editor/Tests/EditorEntityCommandSelfTests.h"
#include "Raven/Editor/Tests/DataDocumentEditCommandTests.h"
#include "Raven/Scene/Debug/EditorBackendComparisonScene.h"
#include "Raven/Editor/EditorLayer.h"
#include "Raven/Lab/UI/LabLayer.h"
#include "Raven/Debug/BrowserDebugConfig.h"
#include "Raven/Debug/BrowserDebugServer.h"
#include "Raven/Debug/BrowserDebugViewer.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Fluid/Debug/FluidBuoyancyDebugOverlayLayer.h"
#include "Raven/Physics/Fluid/Debug/FluidSPHDemoLayer.h"
#include "Raven/Physics/Astro/Debug/AstroOrbitScene.h"
#include "Raven/Physics/Astro/Tests/AstroGravityBenchmark.h"
#include "Raven/Physics/Astro/Tests/AstroOrbitSceneSelfTests.h"
#include "Raven/Physics/Tests/ContinuumRuntimeSelfTests.h"
#include "Raven/Physics/Tests/PhysicsConservationMonitorSelfTests.h"
#include "Raven/Physics/Tests/CoulombBenchmark.h"
#include "Raven/Core/Containers/Benchmarks/ContainerBenchmark.h"
#include "Raven/Core/Containers/Benchmarks/FlatHashSetBenchmark.h"
#include "Raven/Core/Containers/Benchmarks/FlatHashMapBenchmark.h"
#include "Raven/Core/Containers/Benchmarks/NameBenchmark.h"
#include "Raven/Physics/SoftBody/Debug/SoftBodyClothDemoLayer.h"
#include "Raven/Physics/SoftBody/Debug/SoftBodyJellyDemoLayer.h"
#include "Raven/Physics/SoftBody/Debug/SoftBodySqueezeScene.h"

#include "Raven/Diagnostics/Tests/DiagnosticSelfTests.h"
#include "Raven/Physics/Tests/ElectromagnetismSelfTests.h"
#include "Raven/Physics/Tests/CenterOfMassIntegrationSelfTests.h"
#include "Raven/Physics/Tests/ConservationBudgetSelfTests.h"
#include "Raven/Physics/Tests/ConservationCoreSelfTests.h"
#include "Raven/Physics/Tests/ConservationLedgerSelfTests.h"
#include "Raven/Physics/Tests/ConservationSnapshotSelfTests.h"
#include "Raven/Physics/Tests/ConservationWorldSelfTests.h"
#include "Raven/Physics/Tests/MassPropertiesSelfTests.h"
#include "Raven/Physics/Tests/FluidConservationSelfTests.h"
#include "Raven/Physics/Tests/SoftBodyConservationSelfTests.h"
#include "Raven/Physics/Tests/ThermalConservationSelfTests.h"
#include "Raven/Physics/Tests/JouleHeatingSceneSelfTests.h"
#include "Raven/Physics/Tests/ThermalContactSceneSelfTests.h"
#include "Raven/Physics/Tests/YeeWaveSceneSelfTests.h"
#include "Raven/Physics/Tests/DamBreakSceneSelfTests.h"
#include "Raven/Physics/Tests/ChargedParticleSceneSelfTests.h"
#include "Raven/Physics/Electromagnetism/Debug/ChargedParticleScene.h"
#include "Raven/Physics/Electromagnetism/Debug/YeeWaveScene.h"
#include "Raven/Physics/Fluid/Debug/DamBreakScene.h"
#include "Raven/Physics/Thermal/Debug/JouleHeatingScene.h"
#include "Raven/Physics/Thermal/Debug/ThermalContactScene.h"
#include "Raven/Physics/Tests/ElectromagneticConservationSelfTests.h"
#include "Raven/Physics/Tests/AstroConservationSelfTests.h"
#include "Raven/Physics/Tests/FluidRigidBodyExchangeSelfTests.h"
#include "Raven/Physics/Tests/SoftRigidBodyExchangeSelfTests.h"
#include "Raven/Physics/Tests/ThermalExchangeSelfTests.h"
#include "Raven/Physics/Tests/RigidBodyConservationSelfTests.h"
#include "Raven/Physics/Tests/RigidBodyMassPropertiesSelfTests.h"
#include "Raven/Physics/Tests/PhysicsFieldSelfTests.h"
#include "Raven/Physics/Tests/ThermalWorldSelfTests.h"
#include "Raven/Character/Tests/CharacterVelocityControlSelfTests.h"
#include "Raven/Physics/Tests/RagdollJointMotorSelfTests.h"
#ifdef _DEBUG
#include "Raven/Core/Tests/ExplicitSceneFrameSelfTests.h"
#include "Raven/Core/Jobs/Tests/JobSystemSelfTests.h"
#include "Raven/Core/Memory/Tests/MemoryAllocatorSelfTests.h"
#include "Raven/Editor/Tests/EditorEntityCommandSelfTests.h"
#include "Raven/Editor/Tests/EditorViewportGeometrySelfTests.h"
#include "Raven/Editor/Tests/InspectorSnapshotSelfTests.h"
#include "Raven/Editor/Tests/RewindRavenPanelSelfTests.h"
#include "Raven/Scene/Tests/SceneLifecycleSelfTests.h"
#include "Raven/Animation/Tests/AnimationSystemSelfTests.h"
#include "Raven/Animation/Tests/BlendTreeRuntimeSelfTests.h"
#include "Raven/Animation/Tests/PoseInertializerSelfTests.h"
#include "Raven/Character/Tests/CharacterCeilingCollisionSelfTests.h"
#include "Raven/Character/Tests/CharacterSprintLocomotionSelfTests.h"
#include "Raven/Core/Containers/Tests/FlatHashSetSelfTests.h"
#include "Raven/Core/Containers/Tests/FlatHashMapSelfTests.h"
#include "Raven/Core/Containers/Tests/StringSelfTests.h"
#include "Raven/Core/Containers/Tests/NameSelfTests.h"
#include "Raven/Physics/Astro/Tests/AstroWorldSelfTests.h"
#include "Raven/Physics/Tests/FluidCouplingMeasurementSelfTests.h"
#include "Raven/Physics/Tests/FluidWorldSelfTests.h"
#include "Raven/Physics/Tests/PhysicsSimulationWorldSelfTests.h"
#include "Raven/Physics/Tests/SoftBodyIntegratedStepSelfTests.h"
#include "Raven/Physics/Tests/SoftBodySqueezeSelfTests.h"
#include "Raven/Physics/Tests/StaticMeshTriangleBVHSelfTests.h"
#include "Raven/UI/Svg/Debug/UISvgDemoLayer.h"
#include "Raven/UI/Text/Debug/UITextDemoLayer.h"
#endif

namespace Raven::ph::tests { void RunFluidSPHSelfTests(); }

namespace Raven::ph::tests
{
#ifdef _DEBUG
void RunRagdollAnimationVelocitySelfTests();
void RunFluidRigidBodyCouplingSelfTests();
#endif
int RunFluidSPHBenchmark(bool compareCache, bool compareDensity, bool compareCellSizes, bool compareVerlet, bool compareForce,
    bool compareSoA);
}

int main(int argc, char* argv[])
{
    Raven::RHIBackend applicationBackend = Raven::RHIBackend::OpenGL;
    bool uiMigrationTest = false;
    bool physicsFieldDebug = false;
    bool destructionWallDemo = false;
    bool softBodySqueezeDemo = false;
    bool astroOrbitDemo = false;
    bool thermalContactDemo = false;
    bool jouleHeatingDemo = false;
    bool yeeWaveDemo = false;
    bool damBreakDemo = false;
    bool chargedParticleDemo = false;
    bool physicsFieldDemo = false;
    bool editorBackendComparison = false;
    bool isLabMode = false;
    bool testSceneFluid = false;
    bool hasPassedSceneFluid = false;
    std::unique_ptr<Raven::Input> pSceneGameRewindInput;
    bool hasPassedSceneGameRewind = false;
    bool diagnosticMeasurements = false;
    std::uint16_t diagnosticRemotePort = 0;
    std::uint32_t disabledDiagnosticCategories = 0;
    std::filesystem::path diagnosticTracePath;
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    int remoteResult = 0;
    if (Raven::Diagnostics::TryRunRemoteDiagnostics(argc, argv, remoteResult) == true)
    {
        return remoteResult;
    }
#endif

    // Raven Labは通常のSceneやDemoを生成しません。黙って無視される引数を残さないよう、
    // 組み合わせられる引数以外は、テストやDemoを実行する前に拒否します。
    const bool hasLabArgument = std::any_of(argv + 1, argv + argc,
        [](const char* pArgument) { return std::string_view(pArgument) == "--lab"; });
    for (int argumentIndex = 1; hasLabArgument == true && argumentIndex < argc; ++argumentIndex)
    {
        const std::string_view argument = argv[argumentIndex];
        if (argument != "--lab" && argument != "--backend=opengl" && argument.starts_with("--diagnostics-") == false)
        {
            std::cerr << "--lab cannot be combined with " << argument << ".\n";
            return 1;
        }
    }

    // Backend指定を通常の起動引数へ追加します。Explicit Sceneはまだ独立Runtimeへ接続し、
    // 未対応のApplication/Editor描画をOpenGLへ暗黙fallbackさせません。
    // 従来の --scene-* / --clear-* 検証入口は移行中も維持します。
    for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex)
    {
        const std::string backendArgument = argv[argumentIndex];
        if (backendArgument == "--lab")
        {
            isLabMode = true;
            continue;
        }
        if (backendArgument == "--test-scene-fluid")
        {
            testSceneFluid = true;
            continue;
        }
        if (backendArgument == "--test-scene-game-rewind")
        {
            // 先に作られたInputが使われるため、Windowより前に生成します。
            pSceneGameRewindInput = Raven::tests::CreateSceneGameRewindInput();
            continue;
        }
        if (backendArgument == "--gpu-sph-demo" || backendArgument == "--test-gpu-sph-render")
        {
            return Raven::ph::RunGPUSPHRenderDemo(backendArgument == "--test-gpu-sph-render");
        }
        if (backendArgument == "--test-gpu-sph")
        {
            return Raven::ph::RunGPUSPHVerification();
        }
        if (backendArgument == "--gpu-sdf-fluid-demo" || backendArgument == "--test-gpu-sdf-fluid")
        {
            return Raven::ph::RunGPUGridFluidDemo(backendArgument == "--test-gpu-sdf-fluid");
        }
        if (backendArgument.starts_with("--diagnostics-disable="))
        {
            std::string_view names = std::string_view(backendArgument).substr(std::string_view("--diagnostics-disable=").size());
            const std::array<std::pair<std::string_view, Raven::Diagnostics::DiagnosticCategory>, 4> categories{{
                { "rhi", Raven::Diagnostics::DiagnosticCategory::RHI },
                { "physics", Raven::Diagnostics::DiagnosticCategory::Physics },
                { "softbody", Raven::Diagnostics::DiagnosticCategory::SoftBody },
                { "renderer", Raven::Diagnostics::DiagnosticCategory::Renderer } }};
            for (;;)
            {
                const auto separator = names.find(',');
                const auto name = names.substr(0, separator);
                bool found = false;
                for (const auto& category : categories)
                {
                    if (name == category.first)
                    {
                        disabledDiagnosticCategories |= 1u << static_cast<unsigned>(category.second);
                        found = true;
                        break;
                    }
                }
                if (found == false)
                {
                    std::cerr << "Unknown diagnostics subsystem: " << name << '\n';
                    return 1;
                }
                if (separator == std::string_view::npos)
                {
                    break;
                }
                names.remove_prefix(separator + 1);
            }
            continue;
        }
        if (backendArgument.starts_with("--diagnostics-connect="))
        {
            const auto port = std::string_view(backendArgument).substr(22);
            unsigned parsed = 0;
            const auto converted = std::from_chars(port.data(), port.data() + port.size(), parsed);
            if (converted.ec != std::errc{}
                || converted.ptr != port.data() + port.size()
                || parsed == 0
                || parsed > 65535
            ) {
                std::cerr << "Invalid diagnostics port.\n";
                return 1;
            }

            diagnosticRemotePort = static_cast<std::uint16_t>(parsed);
            continue;

        }
        if (backendArgument == "--diagnostics-measurements")
        {
            diagnosticMeasurements = true;
            continue;
        }
        if (backendArgument.starts_with("--diagnostics-trace="))
        {
            diagnosticTracePath = backendArgument.substr(std::string("--diagnostics-trace=").size());
            if (diagnosticTracePath.empty() == true)
            {
                std::cerr << "Diagnostics trace path is empty.\n";
                return 1;
            }
            diagnosticMeasurements = true;
            continue;
        }
        if (backendArgument == "--test-ragdoll-joint-motor")
        {
            const bool passed = Raven::ph::tests::RunRagdollJointMotorSelfTests();
            std::cout << (passed ? "Ragdoll joint motor self-tests passed.\n" : "Ragdoll joint motor self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-character-velocity-control")
        {
            const bool passed = Raven::tests::RunCharacterVelocityControlSelfTests();
            std::cout << (passed ? "Character velocity control self-tests passed.\n" : "Character velocity control self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-diagnostics")
        {
            try
            {
                Raven::tests::RunDiagnosticSelfTests();
                std::cout << "Diagnostics self-tests passed: suites=7 failures=0.\n";
                return 0;
            }
            catch (const std::exception& error)
            {
                std::cerr << "Diagnostics self-tests failed: " << error.what() << '\n';
                return 1;
            }
        }
        if (backendArgument == "--test-data-document-edit")
        {
            try { return Raven::tests::RunDataDocumentEditCommandTests(); }
            catch (const std::exception& error)
            {
                std::cerr << "Data Document edit tests failed: " << error.what() << '\n';
                return 1;
            }
        }
        if (backendArgument == "--test-editor-scene-lifetime")
        {
            try
            {
                Raven::tests::RunEditorSceneLifetimeSelfTests();
                std::cout << "Editor Scene lifetime self-tests passed.\n";
                return 0;
            }
            catch (const std::exception& error)
            {
                std::cerr << "Editor Scene lifetime self-tests failed: " << error.what() << '\n';
                return 1;
            }
        }
        if (backendArgument == "--destruction-wall-demo")
        {
            destructionWallDemo = true;
            continue;
        }
        if (backendArgument == "--softbody-squeeze-demo")
        {
            softBodySqueezeDemo = true;
            continue;
        }
        if (backendArgument == "--astro-demo")
        {
            astroOrbitDemo = true;
            continue;
        }
        if (backendArgument == "--test-astro-demo")
        {
            return Raven::ph::tests::RunAstroOrbitSceneSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--thermal-demo")
        {
            thermalContactDemo = true;
            continue;
        }
        if (backendArgument == "--test-thermal-demo")
        {
            return Raven::ph::tests::RunThermalContactSceneSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--joule-demo")
        {
            jouleHeatingDemo = true;
            continue;
        }
        if (backendArgument == "--test-joule-demo")
        {
            return Raven::ph::tests::RunJouleHeatingSceneSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--em-wave-demo")
        {
            yeeWaveDemo = true;
            continue;
        }
        if (backendArgument == "--test-em-wave-demo")
        {
            return Raven::ph::tests::RunYeeWaveSceneSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--dam-break-demo")
        {
            damBreakDemo = true;
            continue;
        }
        if (backendArgument == "--test-dam-break-demo")
        {
            return Raven::ph::tests::RunDamBreakSceneSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--particle-demo")
        {
            chargedParticleDemo = true;
            continue;
        }
        if (backendArgument == "--test-particle-demo")
        {
            return Raven::ph::tests::RunChargedParticleSceneSelfTests() ? 0 : 1;
        }
#ifdef _WIN32
        if (backendArgument == "--test-scene-simulation" || backendArgument == "--test-physics-collision" ||
            backendArgument == "--test-fluid-sph"
            || backendArgument == "--test-thermal-grid" || backendArgument == "--test-electromagnetism" || backendArgument == "--test-explicit-frame" || backendArgument == "--test-softbody-integrated"
            || backendArgument == "--test-softbody-squeeze"
            || backendArgument == "--test-rigid-body-mass-properties-regression" || backendArgument == "--test-center-of-mass-domain-regression"
            || backendArgument == "--test-scene-view" || backendArgument == "--measure-scene-view"
            || backendArgument == "--test-scene-runtime" || backendArgument == "--measure-scene-runtime")
        {
            // CPU回帰のassertを終了コードへ変換し、エラーダイアログ待ちでCIを停止させません。
            _set_error_mode(_OUT_TO_STDERR);
            _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
            SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        }
#endif
        if (backendArgument == "--test-center-of-mass-integration")
        {
            return Raven::ph::tests::RunCenterOfMassIntegrationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--benchmark-center-of-mass-integration"
            || backendArgument == "--benchmark-center-of-mass-offset")
        {
            return Raven::ph::tests::RunCenterOfMassIntegrationBenchmark(
                backendArgument == "--benchmark-center-of-mass-offset") ? 0 : 1;
        }
#ifdef _DEBUG
        if (backendArgument == "--test-center-of-mass-domain-regression")
        {
            Raven::ph::tests::RunAstroWorldSelfTests();
            Raven::ph::tests::RunPhysicsSimulationWorldSelfTests();
            std::cout << "Astro and PhysicsSimulationWorld self-tests passed.\n";
            return 0;
        }
#endif
        if (backendArgument == "--test-continuum-runtime")
        {
            return Raven::ph::tests::RunContinuumRuntimeSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-monitor")
        {
            const bool isPassed = Raven::ph::tests::RunPhysicsConservationMonitorSelfTests();
            return Raven::ph::tests::RunPhysicsConservationMonitorLongTests() && isPassed ? 0 : 1;
        }
        if (backendArgument == "--benchmark-conservation-monitor")
        {
            return Raven::ph::tests::RunPhysicsConservationMonitorBenchmark() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-world")
        {
            return Raven::ph::tests::RunConservationWorldSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-ledger")
        {
            return Raven::ph::tests::RunConservationLedgerSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-budget")
        {
            return Raven::ph::tests::RunConservationBudgetSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-snapshot")
        {
            return Raven::ph::tests::RunConservationSnapshotSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-conservation-core")
        {
            return Raven::ph::tests::RunConservationCoreSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-mass-properties")
        {
            return Raven::ph::tests::RunMassPropertiesSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-fluid-conservation")
        {
            return Raven::ph::tests::RunFluidConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-softbody-conservation")
        {
            return Raven::ph::tests::RunSoftBodyConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-thermal-conservation")
        {
            return Raven::ph::tests::RunThermalConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-electromagnetic-conservation")
        {
            return Raven::ph::tests::RunElectromagneticConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-astro-conservation")
        {
            return Raven::ph::tests::RunAstroConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-fluid-rigid-exchange")
        {
            return Raven::ph::tests::RunFluidRigidBodyExchangeSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-soft-rigid-exchange")
        {
            return Raven::ph::tests::RunSoftRigidBodyExchangeSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-thermal-exchange")
        {
            return Raven::ph::tests::RunThermalExchangeSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-rigid-body-conservation")
        {
            return Raven::ph::tests::RunRigidBodyConservationSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--test-rigid-body-mass-properties")
        {
            return Raven::ph::tests::RunRigidBodyMassPropertiesSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--benchmark-rigid-body-mass-properties")
        {
            return Raven::ph::tests::RunRigidBodyMassPropertiesBenchmark() ? 0 : 1;
        }
#ifdef _DEBUG
        if (backendArgument == "--test-rigid-body-mass-properties-regression")
        {
            Raven::ph::tests::RunRagdollAnimationVelocitySelfTests();
            Raven::ph::tests::RunFluidRigidBodyCouplingSelfTests();
            std::cout << "Ragdoll and Fluid rigid-body coupling self-tests passed.\n";
            return 0;
        }
#endif
        if (backendArgument == "--test-scene-runtime" || backendArgument == "--measure-scene-runtime")
        {
            if (backendArgument == "--measure-scene-runtime")
            {
                Raven::tests::RunSceneRuntimeMeasurements();
            }
            else
            {
                Raven::tests::RunSceneRuntimeComparisonTests();
                std::cout << "Scene Runtime comparison tests passed.\n";
            }
            return 0;
        }
        if (backendArgument == "--measure-scene-view")
        {
            Raven::tests::RunSceneViewMeasurements();
            return 0;
        }
        if (backendArgument == "--test-scene-view")
        {
            Raven::tests::RunSceneViewSelfTests();
            std::cout << "Scene View self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--measure-scene-graph")
        {
            Raven::tests::RunSceneGraphMeasurements();
            return 0;
        }
        if (backendArgument == "--test-thermal-grid")
        {
#ifdef _DEBUG
            Raven::ph::tests::RunThermalWorldSelfTests();
#endif
            if (Raven::ph::tests::RunGridThermalSelfTests() == false)
            {
                std::cerr << "Thermal grid self-tests failed.\n";
                return 1;
            }
            std::cout << "Thermal self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-adaptive-grid")
        {
            const bool passed = Raven::ph::tests::RunAdaptiveGridSelfTests();
            std::cout << (passed ? "Adaptive grid self-tests passed.\n" : "Adaptive grid self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--benchmark-amr-grid")
        {
            return Raven::ph::tests::RunAMRGridBenchmark();
        }
        if (backendArgument == "--benchmark-sparse-tiles")
        {
            return Raven::ph::tests::RunSparseTileBenchmark();
        }
        if (backendArgument == "--test-multigrid")
        {
            const bool passed = Raven::ph::tests::RunMultigridSelfTests();
            std::cout << (passed ? "Multigrid self-tests passed.\n" : "Multigrid self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-cpu-execution")
        {
            return Raven::ph::tests::RunCpuExecutionSelfTests() ? 0 : 1;
        }
        if (backendArgument == "--benchmark-cpu-execution")
        {
            return Raven::ph::tests::RunCpuExecutionBenchmark();
        }
        if (backendArgument == "--benchmark-linear-dispatch")
        {
            return Raven::ph::tests::RunLinearDispatchBenchmark();
        }
        if (backendArgument == "--benchmark-multigrid")
        {
            return Raven::ph::tests::RunMultigridBenchmark();
        }
        if (backendArgument == "--test-mac-fluid")
        {
            const bool passed = Raven::ph::tests::RunMacFluidSelfTests();
            std::cout << (passed ? "MAC fluid self-tests passed.\n" : "MAC fluid self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-linear-solver")
        {
            const bool passed = Raven::ph::tests::RunLinearSolverSelfTests();
            std::cout << (passed ? "Linear solver self-tests passed.\n" : "Linear solver self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--benchmark-grid-differential")
        {
            return Raven::ph::tests::RunGridDifferentialBenchmark();
        }
        if (backendArgument == "--test-grid-differential")
        {
            const bool passed = Raven::ph::tests::RunGridDifferentialSelfTests();
            std::cout << (passed ? "Grid differential self-tests passed.\n" : "Grid differential self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-numerical-grid")
        {
            if (Raven::ph::tests::RunNumericalGridSelfTests() == false)
            {
                std::cerr << "Numerical grid self-tests failed.\n";
                return 1;
            }
            std::cout << "Numerical grid self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-yee-fdtd")
        {
            const bool passed = Raven::ph::tests::RunYeeFDTDSelfTests();
            std::cout << (passed ? "Yee FDTD self-tests passed.\n" : "Yee FDTD self-tests failed.\n");
            return passed ? 0 : 1;
        }
        if (backendArgument == "--test-electromagnetism")
        {
#ifdef _DEBUG
            Raven::ph::tests::RunElectromagnetismSelfTests();
#endif
            if (Raven::ph::tests::RunElectromagneticGridSelfTests() == false)
            {
                std::cerr << "Electromagnetic grid self-tests failed.\n";
                return 1;
            }
            if (Raven::ph::tests::RunMagneticForceModeSelfTests() == false)
            {
                std::cerr << "Magnetic force mode self-tests failed.\n";
                return 1;
            }
            std::cout << "Electromagnetic self-tests passed.\n";
            return 0;
        }
        // GPU/WindowなしでFrame失敗時の後始末を確認する専用入口です。
#ifdef _DEBUG
        if (backendArgument == "--test-softbody-integrated")
        {
            Raven::ph::tests::RunSoftBodyIntegratedStepSelfTests();
            std::cout << "SoftBody integrated step self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-softbody-squeeze")
        {
            Raven::ph::tests::RunSoftBodyVolumeConstraintSelfTests();
            Raven::ph::tests::RunSoftBodyJellySelfTests();
            Raven::ph::tests::RunSoftBodyJellySurfaceSelfTests();
            Raven::ph::tests::RunSoftBodySqueezeSelfTests();
            std::cout << "SoftBody squeeze self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-explicit-frame")
        {
            Raven::tests::RunExplicitSceneFrameSelfTests();
            std::cout << "Explicit Scene Frame self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-transforms")
        {
            Raven::tests::RunSceneTransformSelfTests();
            std::cout << "Scene transform self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-simulation")
        {
            Raven::tests::RunSceneSimulationSelfTests(argumentIndex + 1 < argc ? argv[argumentIndex + 1] : nullptr);
            std::cout << "Scene simulation self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-physics-collision")
        {
            Raven::tests::RunScenePhysicsCollisionSelfTests();
            std::cout << "Physics collision self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-fluid-sph")
        {
            Raven::ph::tests::RunFluidSPHSelfTests();
            std::cout << "Fluid SPH self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-graph")
        {
            Raven::tests::RunSceneGraphSelfTests();
            std::cout << "Scene graph self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-rewind-history")
        {
            Raven::tests::RunSceneRewindHistorySelfTests();
            std::cout << "Scene rewind history self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-rewind-participants")
        {
            Raven::tests::RunSceneRewindParticipantSelfTests();
            std::cout << "Scene rewind participant self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-rewind-physics")
        {
            Raven::tests::RunSceneRewindPhysicsSelfTests();
            std::cout << "Scene rewind physics self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-snapshot")
        {
            Raven::tests::RunSceneSnapshotSelfTests();
            std::cout << "Scene snapshot self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-scene-lifecycle")
        {
            Raven::tests::RunSceneLifecycleSelfTests();
            std::cout << "Scene lifecycle self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-editor-entity-commands")
        {
            Raven::tests::RunEditorEntityCommandSelfTests();
            Raven::tests::RunInspectorSnapshotSelfTests();
            std::cout << "Editor entity command self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-rewind-panel")
        {
            Raven::tests::RunRewindRavenPanelSelfTests();
            std::cout << "Rewind panel self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-editor-viewport")
        {
            Raven::tests::RunEditorViewportGeometrySelfTests();
            std::cout << "Editor viewport geometry self-tests passed.\n";
            return 0;
        }
        if (backendArgument == "--test-flat-hash-map")
        {
            Raven::tests::RunFlatHashMapSelfTests();
            std::cout << "FlatHashMap self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-flat-hash-set")
        {
            Raven::tests::RunFlatHashSetSelfTests();
            std::cout << "FlatHashSet self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-memory-containers")
        {
            Raven::tests::RunMemoryAllocatorSelfTests();
            std::cout << "Memory and container self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-string")
        {
            Raven::tests::RunStringSelfTests();
            std::cout << "String and StringView self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-name")
        {
            Raven::tests::RunNameSelfTests();
            std::cout << "Name self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-animation-runtime")
        {
            Raven::tests::RunBlendTreeRuntimeSelfTests();
            Raven::tests::RunAnimationSystemSelfTests();
            std::cout << "Animation runtime self-tests passed: suites=2 failures=0.\n";
            return 0;
        }
        if (backendArgument == "--test-character-animation")
        {
            Raven::tests::RunCharacterSprintLocomotionSelfTests();
            std::cout << "Character animation self-tests passed: suites=1 failures=0.\n";
            return 0;
        }
#endif
        // 性能値を最適化構成でも比較できるよう、Astro benchmarkはDebug限定にしません。
        // ApplicationやGPUを初期化せず、決定的なCPU入力だけを測定して終了します。
        if (backendArgument == "--benchmark-fluid-sph"
            || backendArgument == "--benchmark-fluid-sph-cache"
            || backendArgument == "--benchmark-fluid-sph-density"
            || backendArgument == "--benchmark-fluid-sph-grid"
            || backendArgument == "--benchmark-fluid-sph-verlet"
            || backendArgument == "--benchmark-fluid-sph-force"
            || backendArgument == "--benchmark-fluid-sph-soa")
        {
            return Raven::ph::tests::RunFluidSPHBenchmark(backendArgument == "--benchmark-fluid-sph-cache",
                backendArgument == "--benchmark-fluid-sph-density",
                backendArgument == "--benchmark-fluid-sph-grid",
                backendArgument == "--benchmark-fluid-sph-verlet",
                backendArgument == "--benchmark-fluid-sph-force",
                backendArgument == "--benchmark-fluid-sph-soa");
        }
        if (backendArgument == "--benchmark-astro-gravity")
        {
            return Raven::ph::tests::RunAstroGravityBenchmark();
        }
        if (backendArgument == "--benchmark-flat-hash-map")
        {
            return Raven::benchmarks::RunFlatHashMapBenchmark();
        }
        if (backendArgument == "--benchmark-flat-hash-set")
        {
            return Raven::benchmarks::RunFlatHashSetBenchmark();
        }
        if (backendArgument == "--benchmark-containers")
        {
            return Raven::benchmarks::RunContainerBenchmark();
        }
        if (backendArgument == "--benchmark-name")
        {
            return Raven::benchmarks::RunNameBenchmark();
        }
        if (backendArgument == "--benchmark-coulomb")
        {
            return Raven::ph::tests::RunCoulombBenchmark();
        }
        if (backendArgument == "--benchmark-electrostatic-grid")
        {
            return Raven::ph::tests::RunElectrostaticGridBenchmark(
                argumentIndex + 1 < argc ? argv[argumentIndex + 1] : "");
        }
        if (backendArgument == "--physics-field-debug" || backendArgument == "--physics-field-demo")
        {
            physicsFieldDebug = true;
            physicsFieldDemo = physicsFieldDemo || backendArgument == "--physics-field-demo";
            continue;
        }
        // UI単体検証ではRaven UI Demoのみを起動し、Editor/Scene依存を隔離します。
        // 現段階ではOpenGLでのみ独立検証し、Explicit Backendは別途GPU検証します。
        if (backendArgument == "--ui-migration-test")
        {
            uiMigrationTest = true;
        }
        else if (backendArgument == "--editor-backend-comparison")
        {
            editorBackendComparison = true;
        }
        else if (backendArgument == "--backend=vulkan")
        {
            applicationBackend = Raven::RHIBackend::Vulkan;
        }
        else if (backendArgument == "--backend=dx12")
        {
            applicationBackend = Raven::RHIBackend::DirectX12;
        }
        else if (backendArgument == "--backend=opengl")
        {
            applicationBackend = Raven::RHIBackend::OpenGL;
        }
        else if (backendArgument == "--scene-vulkan")
        {
            return Raven::RunVulkanSceneRuntimeDemo();
        }
        else if (backendArgument == "--scene-dx12")
        {
            return Raven::RunDX12SceneRuntimeDemo();
        }
        else if (backendArgument == "--scene-triangle-vulkan")
        {
            return Raven::RunVulkanSceneTriangleDemo();
        }
        else if (backendArgument == "--clear-opengl")
        {
            return Raven::RunClearBackendDemo(Raven::RHIBackend::OpenGL);
        }
        else if (backendArgument == "--clear-vulkan")
        {
            return Raven::RunClearBackendDemo(Raven::RHIBackend::Vulkan);
        }
        else if (backendArgument == "--clear-dx12")
        {
            return Raven::RunClearBackendDemo(Raven::RHIBackend::DirectX12);
        }
        else if (backendArgument != "--backend=opengl")
        {
            std::cerr << "Unknown argument. Use --lab, --destruction-wall-demo, --astro-demo, --test-astro-demo, --thermal-demo, --test-thermal-demo, --joule-demo, --test-joule-demo, --em-wave-demo, --test-em-wave-demo, --dam-break-demo, --test-dam-break-demo, --particle-demo, --test-particle-demo, --backend=opengl, --backend=vulkan, --backend=dx12, "
                "--editor-backend-comparison, --test-editor-viewport, --test-data-document-edit, "
                "--test-flat-hash-map, --test-flat-hash-set, --test-memory-containers, --test-string, --test-name, "
                "--test-animation-runtime, "
                "--test-character-animation, "
                "--benchmark-containers, --benchmark-flat-hash-map, --benchmark-flat-hash-set, --benchmark-name, "
                "--scene-dx12, --scene-vulkan, --scene-triangle-vulkan, "
                "--clear-opengl, --clear-vulkan, --clear-dx12, --benchmark-fluid-sph, --benchmark-fluid-sph-cache, "
                "--benchmark-fluid-sph-density, --benchmark-fluid-sph-grid, --benchmark-fluid-sph-verlet, --benchmark-fluid-sph-force, --benchmark-fluid-sph-soa or --benchmark-astro-gravity.\\n";
            return 1;
        }
    }

    if (editorBackendComparison == true && uiMigrationTest == true)
    {
        std::cerr << "--editor-backend-comparison cannot use --ui-migration-test.\n";
        return 1;
    }

#ifdef _DEBUG
    // ========================================================================
    // Debug Startup Self Tests
    // ========================================================================
    // Character locomotionの速度選択とBlendTree/Animation Profileの回帰テストに加えて、
    // Motion Matching切替時のPose/速度連続性も実際のDebug起動時に必ず検証します。
    Raven::tests::RunExplicitSceneFrameSelfTests();
    Raven::tests::RunJobSystemSelfTests();
    Raven::tests::RunEditorEntityCommandSelfTests();
    Raven::tests::RunEditorViewportGeometrySelfTests();
    Raven::tests::RunInspectorSnapshotSelfTests();
    Raven::tests::RunSceneLifecycleSelfTests();
    Raven::tests::RunSceneGraphSelfTests();
    Raven::tests::RunSceneTransformSelfTests();
    Raven::tests::RunCharacterCeilingCollisionSelfTests();
    Raven::tests::RunCharacterSprintLocomotionSelfTests();
    Raven::tests::RunBlendTreeRuntimeSelfTests();
    Raven::tests::RunAnimationSystemSelfTests();
    Raven::tests::RunPoseInertializerSelfTests();
    Raven::ph::tests::RunPhysicsSimulationWorldSelfTests();
    Raven::ph::tests::RunAstroWorldSelfTests();
    Raven::ph::tests::RunElectromagnetismSelfTests();
    if (Raven::ph::tests::RunCenterOfMassIntegrationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunContinuumRuntimeSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunPhysicsConservationMonitorSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunConservationWorldSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunConservationLedgerSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunConservationBudgetSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunConservationSnapshotSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunConservationCoreSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunMassPropertiesSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunFluidConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunSoftBodyConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunThermalConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunElectromagneticConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunAstroConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunFluidRigidBodyExchangeSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunSoftRigidBodyExchangeSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunThermalExchangeSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunRigidBodyConservationSelfTests() == false)
    {
        return 1;
    }
    if (Raven::ph::tests::RunRigidBodyMassPropertiesSelfTests() == false)
    {
        return 1;
    }
    // ScalarField派生の回帰テストは集約入口から実行し、今後Field型が増えてもmain.cppを肥大化させません。
    Raven::ph::tests::RunPhysicsFieldSelfTests();
    Raven::ph::tests::RunFluidWorldSelfTests();
    Raven::ph::tests::RunFluidCouplingMeasurementSelfTests();
    Raven::ph::tests::RunSoftBodyIntegratedStepSelfTests();
    Raven::ph::tests::RunStaticMeshTriangleBVHSelfTests();
    Raven::ph::tests::RunThermalWorldSelfTests();
    Raven::tests::RunStringSelfTests();
    Raven::tests::RunNameSelfTests();

    // ========================================================================
    // Browser Debug Viewer
    // ========================================================================
    // ブラウザではSVGそのものではなくViewer.htmlを開きます。
    // Viewer.htmlはStartup.svg / CandidateRejects.svgを定期的に再読み込みするため、後続のPhysics Writerが
    // 同じSVGを上書きすればブラウザを再起動せず最新のデバッグ表示へ更新できます。
    //
    // Viewer.html / Startup.svg / CandidateRejects.svgはDebug生成物として従来どおりファイルへ書き出しますが、
    // ブラウザからはfile://で直接開かず、127.0.0.1限定のBrowserDebugServer経由で表示します。
    // これにより自動reloadだけでなく、BrowserのParticle / Triangle選択を/filter endpointから
    // Raven Processへ返し、次のCandidateRejects.svg生成条件へ反映できます。
    //
    // Browser Debugは診断時だけ必要で、SoftBody Snapshot再評価やSVG I/OはProfilerへ無視できない負荷を
    // 与える可能性があります。そのため起動処理とRuntime Snapshot処理はBrowserDebugConfig.hの
    // kEnableBrowserDebugViewerで一括してON/OFFします。
    if (Raven::kEnableBrowserDebugViewer == true)
    {
        const std::filesystem::path browserDebugDirectory =
            std::filesystem::path("Raven") / "Debug" / "Generated";
        const std::filesystem::path browserDebugSvgPath = browserDebugDirectory / "Startup.svg";
        const std::filesystem::path browserDebugHtmlPath = browserDebugDirectory / "Viewer.html";

        const bool svgWritten = Raven::BrowserDebugViewer::WriteStartupSvg(browserDebugSvgPath);
        const bool htmlWritten = Raven::BrowserDebugViewer::WriteAutoReloadHtml(
            browserDebugHtmlPath,
            browserDebugSvgPath,
            250u);

        Raven::BrowserDebugServer& browserDebugServer = Raven::BrowserDebugServer::Get();
        const bool serverStarted = browserDebugServer.Start(browserDebugDirectory, 18765u);

        if (svgWritten == true
            && htmlWritten == true
            && serverStarted == true)
        {
            Raven::BrowserDebugViewer::OpenUrl(browserDebugServer.GetViewerUrl());
        }
    }
#endif

    // Application/Scene/Rendererの破棄時にもログが発行されるため、Sessionを先に生成します。
    // appとそのWorkerが終了した後にSessionがCollectorを停止し、残存イベントをFlushします。
    std::vector<std::unique_ptr<Raven::Diagnostics::IDiagnosticSink>> diagnosticSinks;
    Raven::Diagnostics::DiagnosticFilter consoleFilter;
    // 計測はEditor Store/任意のBinaryへ集約します。UIからCaptureを有効にした際も、
    // 高頻度のConsole重複出力でCollectorを詰まらせないためLog/Validationだけを表示します。
    consoleFilter.IncludeMeasurements = false;
    diagnosticSinks.push_back(std::make_unique<Raven::Diagnostics::ConsoleSink>(std::cout, consoleFilter));
    if (diagnosticTracePath.empty() == false)
    {
        auto trace = std::make_unique<Raven::Diagnostics::BinaryTraceSink>(diagnosticTracePath);
        if (trace->IsOpen() == false)
        {
            std::cerr << "Could not open diagnostics trace file.\n";
            return 1;
        }
        diagnosticSinks.push_back(std::move(trace));
    }
    diagnosticSinks.push_back(std::make_unique<Raven::Diagnostics::DiagnosticStoreSink>(Raven::Diagnostics::GetEditorDiagnosticEventStore()));
#ifdef _WIN32
    if (diagnosticRemotePort != 0)
    {
        diagnosticSinks.push_back(std::make_unique<Raven::Diagnostics::NetworkDiagnosticSink>(
            Raven::Diagnostics::RemoteSinkOptions{diagnosticRemotePort}));
    }
#endif
    Raven::Diagnostics::DiagnosticSession diagnostics(std::move(diagnosticSinks));
    for (unsigned category = 0; category < Raven::Diagnostics::DiagnosticCategoryCount; ++category)
    {
        if ((disabledDiagnosticCategories & (1u << category)) != 0)
        {
            Raven::Diagnostics::SetDiagnosticCategoryEnabled(static_cast<Raven::Diagnostics::DiagnosticCategory>(category), false);
        }
    }
    if (diagnosticMeasurements == true && diagnostics.IsActive() == false)
    {
        std::cerr << "Could not start diagnostics capture.\n";
        return 1;
    }
    Raven::Diagnostics::SetMeasurementsEnabled(diagnosticMeasurements);
    Raven::ApplicationSpecification applicationSpecification{};
    applicationSpecification.EnablePhysicsDebugImmediatePanel = physicsFieldDebug;
    applicationSpecification.WindowProperties.Backend = applicationBackend;
    // 通常起動後にEditorからGPU流体を選べるようCompute対応Contextを優先します。
    applicationSpecification.WindowProperties.PreferOpenGLCompute = applicationBackend == Raven::RHIBackend::OpenGL;
    // Dictionaryの表示文に必要な文字だけをAtlasへ登録します。引数の任意文字列は対象外です。
    for (const auto& definition : Raven::Diagnostics::GetMessageDefinitions())
    {
        for (const auto text : {definition.English, definition.Japanese})
        {
            std::size_t offset = 0; std::uint32_t codepoint = 0;
            while (Raven::UIUtf8::DecodeNext(text, offset, codepoint) == true)
            { applicationSpecification.RuntimeUIFontAdditionalCodepoints.push_back(codepoint); }
        }
    }
#ifdef _WIN32
    // 通常Editor/Runtime共通Fontの選択は起動側の責務とし、CoreへWindowsの
    // 配置知識を持ち込みません。Atlas自体はGPU初期化後にApplicationが生成します。
    wchar_t windowsDirectory[MAX_PATH]{};
    const UINT windowsDirectoryLength = GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
    if (windowsDirectoryLength > 0u && windowsDirectoryLength < MAX_PATH)
    {
        const auto fonts = std::filesystem::path(windowsDirectory) / "Fonts";
        std::error_code fontError;
        const bool japaneseFontExists = std::filesystem::exists(fonts / "meiryo.ttc", fontError);
        if (japaneseFontExists == false) { std::cerr << "[Raven UI] Japanese font unavailable; Japanese glyphs may be missing.\n"; }
        const auto fontPathUtf8 = (fonts / (japaneseFontExists ? "meiryo.ttc" : "segoeui.ttf")).u8string();
        // C++20以降のchar8_tもUTF-8のバイト列として渡し、Windowsのローカル文字コードへの変換を避けます。
        applicationSpecification.RuntimeUIFontPath.assign(
            reinterpret_cast<const char*>(fontPathUtf8.data()), fontPathUtf8.size());
    }
    else
    {
        std::cerr << "[Raven UI] Windows font directory could not be resolved.\n";
    }
#endif
    // 通常ApplicationのExplicit Backendも、独立Runtime Demoと同じShader/Pipeline契約を使用します。
    // Backend選択だけで別Demoへ分岐せず、Scene/Layer/Raven UIを含む本流を検証できる入口にします。
    if (applicationBackend == Raven::RHIBackend::Vulkan)
    {
        applicationSpecification.ExplicitScene.VertexShader.VulkanPath =
            "Raven/Assets/Shaders/Vulkan/SceneTriangle.vert.spv";
        applicationSpecification.ExplicitScene.FragmentShader.VulkanPath =
            "Raven/Assets/Shaders/Vulkan/SceneTriangle.frag.spv";
    }
    else if (applicationBackend == Raven::RHIBackend::DirectX12)
    {
        applicationSpecification.ExplicitScene.VertexShader.DirectX12Path =
            "Raven/Assets/Shaders/DirectX12/SceneMesh.vs.dxil";
        applicationSpecification.ExplicitScene.FragmentShader.DirectX12Path =
            "Raven/Assets/Shaders/DirectX12/SceneMesh.ps.dxil";
    }

    Raven::PipelineSpecification& applicationPipeline =
        applicationSpecification.ExplicitScene.Pipeline;
    applicationPipeline.Topology = Raven::PrimitiveTopology::Triangles;
    applicationPipeline.Cull = Raven::CullMode::None;
    applicationPipeline.DepthTest = true;
    applicationPipeline.DepthWrite = true;
    applicationPipeline.Blend = false;
    applicationPipeline.DebugName = "Raven Application Scene";
    if (editorBackendComparison == true)
    {
        applicationPipeline = Raven::EditorBackendComparisonScene::GetPipelineSpecification();
    }

    if (destructionWallDemo == true || softBodySqueezeDemo == true || astroOrbitDemo == true
        || thermalContactDemo == true || jouleHeatingDemo == true || yeeWaveDemo == true || damBreakDemo == true || chargedParticleDemo == true)
    {
        applicationSpecification.EnableRavenUI = false;
    }

    Raven::Application app(applicationSpecification);

    if (isLabMode == true)
    {
        // Sceneを登録せず、LabのLayerだけでApplicationのFrame処理を利用します。
        // EditorLayerを生成しないため、Editorの配置ファイルは読み書きしません。
        app.PushLayer(Raven::CreateScope<Raven::lab::LabLayer>(app));
        app.Run();
        return 0;
    }

    if (destructionWallDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::DestructionWallScene>(app));
        app.Run();
        return 0;
    }
    if (softBodySqueezeDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::SoftBodySqueezeScene>(app));
        app.Run();
        return 0;
    }
    if (astroOrbitDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::AstroOrbitScene>(app));
        app.Run();
        return 0;
    }
    if (thermalContactDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::ThermalContactScene>(app));
        app.Run();
        return 0;
    }
    if (jouleHeatingDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::JouleHeatingScene>(app));
        app.Run();
        return 0;
    }
    if (yeeWaveDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::YeeWaveScene>(app));
        app.Run();
        return 0;
    }
    if (damBreakDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::DamBreakScene>(app));
        app.Run();
        return 0;
    }
    if (chargedParticleDemo == true)
    {
        app.SetScene(Raven::CreateScope<Raven::ChargedParticleScene>(app));
        app.Run();
        return 0;
    }

#ifdef _DEBUG
    if (uiMigrationTest == true)
    {
        // ApplicationのUIContext/Frame Lifecycleを共有し、検証用の別Loopは作りません。
        // EditorLayerとScene-owned Layerは登録しないため、通常Editorから独立してWidgetを確認できます。
        app.PushLayer(Raven::CreateScope<Raven::UITextDemoLayer>(app));
        app.PushLayer(Raven::CreateScope<Raven::UISvgDemoLayer>(app));
        app.Run();
        return 0;
    }
#else
    if (uiMigrationTest == true)
    {
        std::cerr << "--ui-migration-test requires a Debug build.\n";
        return 1;
    }
#endif

    if (editorBackendComparison == true)
    {
        // 固定Sceneだけを生成し、通常GameのAsset読込やDemo Layerの負荷を比較へ混ぜません。
        // Application/Editor/Viewport/補助WindowのLifecycleは通常起動と同じ経路を使用します。
        auto comparison = Raven::CreateScope<Raven::EditorBackendComparisonScene>();
        // SetScene後の所有者はApplicationです。初期化結果とManifestの確認中だけ借用します。
        Raven::EditorBackendComparisonScene* comparisonScene = comparison.get();
        app.SetScene(std::move(comparison));
        if (comparisonScene->IsReady() == false)
        {
            std::cerr << "Failed to initialize Editor Backend Comparison scene.\n";
            return 1;
        }
        comparisonScene->WriteManifest(std::cout);
        app.PushLayer(Raven::CreateScope<Raven::EditorLayer>(app));
        app.Run();
        return 0;
    }

    // Runtime SceneはScene ID Registryへ登録し、起動時も同じFactory経路から生成します。
    // これにより今後Title / Stage等が増えても呼び出し側が具体Scene型を知る必要がありません。
    // Character ControllerはPhysics Query後のTransformを同じFrameのScene Renderへ反映したいため、
    // Application LayerではなくScene-owned Layerとして登録します。
    // Cloth / Jelly / Fluid LayerはApplicationからActive Sceneを借用するため、すべてSetScene()後に登録します。
    const bool gameSceneRegistered = app.RegisterScene(
        "Game",
        [&app, physicsFieldDemo]()
        {
            return Raven::CreateScope<Raven::SceneGame>(&app, nullptr, physicsFieldDemo);
        });
    const bool titleSceneRegistered = app.RegisterScene(
        "Title",
        [&app]()
        {
            return Raven::CreateScope<Raven::SceneTitle>(app);
        });

    if (gameSceneRegistered == false || titleSceneRegistered == false)
    {
        std::cerr << "Failed to register runtime scenes.\n";
        return 1;
    }

    // main()はまだApplication::Run()開始前なので、起動Sceneだけは即時activateします。
    // Runtime中の切り替えはRequestSceneChange / RequestSceneTransitionを使いFrame境界へ遅延します。
    Raven::Scope<Raven::Scene> startupScene = app.GetSceneFactory().Create("Game");
    if (startupScene == nullptr)
    {
        std::cerr << "Failed to create the startup Game scene.\n";
        return 1;
    }
    app.SetScene(std::move(startupScene));

    Raven::Scene* runtimeScene = app.GetScene();
    if (runtimeScene != nullptr)
    {
        // Character本体はScene-ownedのまま維持し、診断表示だけをApplication-owned Overlayへ分離します。
        // OverlayはCharacter Layerを非所有pointerで参照しますが、ApplicationはApplication LayerをSceneより先に
        // 破棄するため、終了順序上もdangling pointerになりません。
        //
        // FluidデモはTerrainの影響を避けるため原点から離れた位置へ配置しています。
        // そのためデモエリアへ移動するときに現在座標を確認できるよう、Character診断HUDを有効にします。
        // HUDは表示専用のApplication Layerであり、Character Controller本体のPhysics更新順には影響しません。
        auto characterLayer = Raven::CreateScope<Raven::CharacterControllerDemoLayer>(*runtimeScene);
        Raven::CharacterControllerDemoLayer* characterLayerPointer = characterLayer.get();

        runtimeScene->PushLayer(std::move(characterLayer));

        if (characterLayerPointer != nullptr)
        {
            // 水槽本体は(50, 4, 50)を中心にXZ各4mの範囲です。
            // Teleport先は水槽の+Z側とし、視点は通常のCharacter Cameraで操作します。
            const Raven::math::Vec3 fluidDemoCharacterDebugPosition{ 50.0f, 0.0f, 58.0f };

            app.PushLayer(
                Raven::CreateScope<Raven::CharacterLocomotionDebugOverlayLayer>(app));

            app.PushLayer(
                Raven::CreateScope<Raven::CharacterPositionDebugOverlayLayer>(
                    app,
                    fluidDemoCharacterDebugPosition));
        }
    }

    app.PushLayer(Raven::CreateScope<Raven::SoftBodyClothDemoLayer>(app));
    app.PushLayer(Raven::CreateScope<Raven::SoftBodyJellyDemoLayer>(app));
    // SPH Particleも通常EntityとしてActive Sceneへ登録し、既存ECS描画経路で可視化します。
    app.PushLayer(Raven::CreateScope<Raven::FluidSPHDemoLayer>(app));
    // Fluid LayerがBox / Sphereを生成した後にHUDを登録し、起動時Resetで水面付近へ揃えます。
    // Solver/Coupling本体へDebug入力依存を持ち込まず、検証操作だけをApplication Overlayへ分離します。
    app.PushLayer(Raven::CreateScope<Raven::FluidBuoyancyDebugOverlayLayer>(app));

#ifdef _DEBUG
    // 実ファイルの読み込みからUI Tree展開、AnimationClip再生、OpenGL UI描画までを
    // 起動中に一続きで確認するSVG検証Layerです。Asset固有PathはDebug Layer内へ閉じ込めます。
    app.PushLayer(Raven::CreateScope<Raven::UISvgDemoLayer>(app));
    // 独自UIの文字描画をEditorと並行して確認します。Font未検出時はLayer側で安全にスキップします。
    app.PushLayer(Raven::CreateScope<Raven::UITextDemoLayer>(app));
#endif

    // Editorの選択・Command履歴等のRuntime状態はBackend非依存なので常に登録します。
    // OpenGLはFramebuffer、DX12 / VulkanはRHI off-screen Targetを使用します。
    // 将来の未対応Explicit BackendではCapability判定によりPanel生成を安全に抑止します。
    app.PushLayer(Raven::CreateScope<Raven::EditorLayer>(app));

    if (testSceneFluid)
    {
        app.PushLayer(Raven::CreateSceneFluidVerificationLayer(app, hasPassedSceneFluid));
    }
    if (pSceneGameRewindInput != nullptr)
    {
        app.PushLayer(Raven::tests::CreateSceneGameRewindTestLayer(app, *pSceneGameRewindInput, hasPassedSceneGameRewind));
    }
    app.Run();
    if (pSceneGameRewindInput != nullptr && hasPassedSceneGameRewind == false)
    {
        return 1;
    }
    return testSceneFluid && hasPassedSceneFluid == false ? 1 : 0;
}
