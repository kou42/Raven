#pragma once

namespace Raven
{
class SceneRewindParticipant;
}

namespace Raven::ph
{
// Sceneとの連成の設定です。このヘッダーをCPUだけの利用側でもincludeできるよう、定義は読み込みません。
// 連成を使うParticipantは、FluidCouplingBinding.hも直接includeしてください。
struct FluidCouplingBinding;

// ============================================================================
// FluidSimulationParticipant
// ============================================================================
// Fluid Simulationの所有場所(Debug Layerや将来のFluid Component/System等)を
// Physics Domainから隠したまま、Fixed StepでSimulationを進め、その後に外部出力同期を
// 要求するための最小境界です。
//
// PhysicsSimulationWorldはSPH / PBF / FLIPなど具体的なSolver型へ依存せず、
// FluidWorldへ登録されたParticipantの実行順序だけを統括します。
class FluidSimulationParticipant
{
public:
    virtual ~FluidSimulationParticipant() = default;

    virtual void SimulateFluid(float fixedDeltaTime) = 0;

    // Scene/RigidBody Couplingを必要とするParticipantだけBindingを公開します。
    // Particle-based Couplingを使わない実装は既定nullptrのまま利用できます。
    virtual FluidCouplingBinding* GetFluidCouplingBinding()
    {
        return nullptr;
    }

    // 粒子をSceneと一緒に過去へ戻せる場合に、その窓口を返します。所有する側がSceneへ登録してください。
    // nullptrの場合、または未登録の場合は、流体だけが未来の状態で残らないようSceneの保存を拒否します。
    virtual SceneRewindParticipant* GetRewindParticipant() { return nullptr; }

    // Simulation参加者がRender EntityやGPU Bufferなど外部出力を持つ場合だけoverrideします。
    // 純粋なPhysics Test Participantは既定no-opのまま利用できます。
    virtual void SynchronizeFluidOutput() {}
};

} // namespace Raven::ph
