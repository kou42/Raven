#pragma once

#include <cstdint>
#include <vector>

#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformer.h"
#include "Raven/Scene/SceneRewindParticipant.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"

namespace Raven
{

// ============================================================================
// SoftBodyClothDeformer
// ============================================================================
// Dynamic Gridの頂点とXPBD Cloth Particleを1対1で対応させるMeshDeformerです。
// 従来はScene側がSoftBodyの具体的なSolver処理を知らず、既存MeshDeformationSystemから
// Update()を呼ぶだけで物理更新、頂点反映、法線再計算、GPU同期まで進む構造でした。
// 現在も互換Update()ではその契約を維持しつつ、Physics State更新とMesh同期を分離して
// SimulationをFixed Stepへ移管できる境界を追加しています。
//
// 現段階の物理計算はClothローカル空間で完結します。World-spaceのRigidBodyとの双方向連成は
// このDeformerへ直接混ぜず、後続の連成レイヤーからSolverへCollider情報を渡す想定です。
class SoftBodyClothDeformer : public MeshDeformer, public SceneRewindParticipant
{
public:
    SoftBodyClothDeformer(uint32_t rows, uint32_t columns);

    // 初回はDynamic GridからClothを構築し、以降はSolver更新結果をMeshへ同期する従来契約を維持します。
    // 内部では Prepare -> Simulation -> Mesh同期へ責務を分離し、Fixed Step経路から個別に呼び出せます。
    void Update(Mesh& mesh, float deltaTime) override;

    // Clothは初回だけDynamic Grid頂点からParticleを構築するため、Mesh依存初期化を
    // Physics Step本体から切り離します。初期化済みなら副作用なくtrueを返します。
    bool PrepareSimulation(Mesh& mesh);

    // XPBD SolverとProfiler Counterだけを更新し、Mesh / GPUには触れません。
    void Simulate(float deltaTime);

    // 現在のParticle PositionをMeshへ反映し、Normal再計算とGPU同期を行います。
    // Physics Stateは変更しません。
    void SynchronizeMesh(Mesh& mesh);

    // MeshDeformationSystemが具体的なCloth型を知らずにSoftBodyWorldへ登録するための境界です。
    // Solverの所有権は引き続きDeformerが保持し、返却pointerは非所有参照としてのみ使用します。
    ph::SoftBodySolver* GetSoftBodySolver() override { return &m_Solver; }

    // Jellyと同じ共通SoftBody更新境界へClothの分離済み処理を接続します。
    bool HasSeparatedSoftBodyUpdate() const override { return true; }
    bool PrepareSoftBodySimulation(Mesh& mesh) override { return PrepareSimulation(mesh); }
    void SimulateSoftBody(float deltaTime) override { Simulate(deltaTime); }
    void SynchronizeSoftBodyMesh(Mesh& mesh) override { SynchronizeMesh(mesh); }

    SceneRewindParticipant* GetRewindParticipant() override { return this; }
    const char* GetRewindName() const override { return "SoftBodyClothDeformer"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

    // Clothローカル空間上の静的Sphere Colliderを設定します。
    // 初期化後に変更された場合もSolverへ設定を再登録します。
    void SetCollisionSphere(const math::Vec3& center, float radius);
    void DisableCollisionSphere();

    // PhysicsSimulationWorldへRigid -> Soft同期先を登録するときだけ使用するIndex参照です。
    // Colliderが無効ならfalseを返し、未初期化時のIndexを有効値として扱わないようにします。
    bool TryGetCollisionSphereIndex(uint32_t& outColliderIndex) const
    {
        if (m_Collision.m_SphereEnabled == false || m_Initialized == false)
        {
            return false;
        }

        outColliderIndex = m_Collision.m_SphereIndex;
        return true;
    }

    // MeshDeformationSystemのECS Coupling構築では具体的なCloth型を知らないため、
    // 基底の共通境界から既存Collision Sphere Indexを公開します。
    bool TryGetSoftBodySphereColliderIndex(uint32_t& outColliderIndex) const override
    {
        return TryGetCollisionSphereIndex(outColliderIndex);
    }

    // Clothローカル空間のPlane Colliderです。
    // Plane式は dot(normal, x) - offset = 0 とし、normal側をClothが存在できる外側とします。
    void SetCollisionPlane(const math::Vec3& normal, float offset);
    void DisableCollisionPlane();

    // Particle-Triangle Broad PhaseのCell Size比較用設定です。
    // 0以下はSpatial Hash側の最小値へ丸められますが、通常はSettingsに定義した
    // 0.04 / 0.05 / 0.06の比較プリセットを使用します。
    void SetParticleTriangleSpatialHashCellSize(float cellSize);
    float GetParticleTriangleSpatialHashCellSize() const
    {
        return m_ParticleTriangleSpatialHashCellSize;
    }

    // ========================================================================
    // Solver Temporary Allocator Before / After Comparison
    // ========================================================================
    // ④の計測ではCloth構成やSolverIterationsを変えず、Temporary Allocator Modeだけを
    // Heap / FrameAllocatorで切り替えて比較します。
    //
    // GetSettings()の非const参照へ直接Modeを書き込むと、SolverTemporaryAllocationStatistics側の
    // Backing Allocator切替処理を通らず、設定値と実際の確保元が不一致になる可能性があります。
    // 必ずSetSettings()を経由するこのAPIを使い、比較条件とBackingを同時に切り替えます。
    void SetTemporaryAllocatorMode(ph::SoftBodyTemporaryAllocatorMode mode)
    {
        ph::SoftBodySolverSettings settings = m_Solver.GetSettings();
        settings.TemporaryAllocatorMode = mode;
        m_Solver.SetSettings(settings);
    }

    ph::SoftBodyTemporaryAllocatorMode GetTemporaryAllocatorMode() const
    {
        return m_Solver.GetSettings().TemporaryAllocatorMode;
    }

    // デバッグや将来の連成処理用の参照です。Solverの所有権はDeformerが保持します。
    ph::SoftBodySolver& GetSolver() { return m_Solver; }
    const ph::SoftBodySolver& GetSolver() const { return m_Solver; }

    // Browser Debug Writerなど、PhysicsのParticle Indexへ変換したTopologyが必要な
    // デバッグ処理向けの読み取り専用参照です。Clothの所有権と変更責務はDeformerに残します。
    const ph::SoftBodyCloth& GetCloth() const { return m_Cloth; }

private:
    // Dynamic Gridの頂点数を検証し、同じrow-major順でCloth Particleを生成します。
    bool InitializeFromMesh(Mesh& mesh);

    // Solver::Clear()後にもCollider設定を復元できるよう、保持値から再登録します。
    void ApplyCollisionSphereToSolver();
    void ApplyCollisionPlaneToSolver();

private:
    uint32_t m_Rows = 0u;
    uint32_t m_Columns = 0u;
    bool m_Initialized = false;

    // Collider設定はDeformer側にも保持し、Cloth再構築後にSolverへ復元します。
    // Solver側のColliderと食い違わないよう、巻き戻しではSolverの値と一緒に戻します。
    struct CollisionState
    {
        bool m_SphereEnabled = false;
        math::Vec3 m_SphereCenter{};
        float m_SphereRadius = 0.0f;
        uint32_t m_SphereIndex = 0u;

        bool m_PlaneEnabled = false;
        math::Vec3 m_PlaneNormal{ 0.0f, 1.0f, 0.0f };
        float m_PlaneOffset = 0.0f;
        uint32_t m_PlaneIndex = 0u;
    };
    class RewindState;

    CollisionState m_Collision;

    // 0.04 / 0.05 / 0.06比較で最短だった0.06を通常デフォルトにします。
    // RuntimeからSetterで変更してもClothを再構築せず、次StepからBroad Phaseだけ差し替えられます。
    float m_ParticleTriangleSpatialHashCellSize = 0.06f;

    ph::SoftBodySolver m_Solver;
    ph::SoftBodyCloth m_Cloth;

    // Geometry側の頂点Bufferと毎frame swapして再利用する作業領域です。
    // Position / Normalだけを書き換え、Color / TexCoordは前frame値をそのまま維持します。
    std::vector<MeshVertex> m_DeformedVertices;
};

} // namespace Raven