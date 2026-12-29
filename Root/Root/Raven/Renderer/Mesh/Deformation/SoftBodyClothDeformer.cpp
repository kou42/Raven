#include "Raven/Renderer/Mesh/Deformation/SoftBodyClothDeformer.h"

#include <algorithm>
#include <vector>

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.h"
#include "Raven/Physics/SoftBody/SoftBodySelfCollision.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"

namespace Raven
{
namespace
{
// ============================================================================
// RecalculateClothNormals
// ============================================================================
// SoftBodyでPositionが毎フレーム変化すると、Primitive生成時のNormalは現在形状を表さなくなります。
// Fixed TopologyのIndexを使って各Triangleの面法線を頂点へ蓄積し、最後に正規化して
// Smooth Normalを再構築します。
void RecalculateClothNormals(
    std::vector<MeshVertex>& vertices,
    const std::vector<uint32_t>& indices)
{
    // 前フレームのNormalを残すと蓄積してしまうため、毎回ゼロから作り直します。
    for (MeshVertex& vertex : vertices)
    {
        vertex.Normal = math::Vec3{};
    }

    for (size_t index = 0u; index + 2u < indices.size(); index += 3u)
    {
        const uint32_t indexA = indices[index];
        const uint32_t indexB = indices[index + 1u];
        const uint32_t indexC = indices[index + 2u];

        // Dynamic Topologyはまだ扱わない設計ですが、壊れたIndexからメモリ外参照しないよう防御します。
        if (indexA >= vertices.size()
            || indexB >= vertices.size()
            || indexC >= vertices.size())
        {
            continue;
        }

        const math::Vec3 edgeAB = vertices[indexB].Position - vertices[indexA].Position;
        const math::Vec3 edgeAC = vertices[indexC].Position - vertices[indexA].Position;
        const math::Vec3 faceNormal = math::Vec3::Cross(edgeAB, edgeAC);

        // 面積0のTriangleはNormalを定義できないため寄与させません。
        if (faceNormal.LengthSq() <= math::Epsilon * math::Epsilon)
        {
            continue;
        }

        // 面法線を正規化せず加算することで、面積の大きいTriangleほど強く寄与する
        // area-weighted vertex normalになります。
        vertices[indexA].Normal += faceNormal;
        vertices[indexB].Normal += faceNormal;
        vertices[indexC].Normal += faceNormal;
    }

    for (MeshVertex& vertex : vertices)
    {
        if (vertex.Normal.LengthSq() <= math::Epsilon * math::Epsilon)
        {
            // ClothはXY平面を基準に生成するため、退化時の安全なfallbackを+Zにします。
            vertex.Normal = { 0.0f, 0.0f, 1.0f };
            continue;
        }

        vertex.Normal.Normalize();
    }
}
} // namespace

class SoftBodyClothDeformer::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override { return sizeof(RewindState) + Solver.GetAllocatedBytes(); }

    CollisionState Collision;
    ph::SoftBodySolver::RuntimeState Solver;
};

std::unique_ptr<SceneRewindState> SoftBodyClothDeformer::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void SoftBodyClothDeformer::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.Collision = m_Collision;
    m_Solver.CaptureRuntimeState(destination.Solver);
}

bool SoftBodyClothDeformer::CanRestoreRewindState(const SceneRewindState& state) const
{
    // Meshからの初期化でSolverを作り直すため、初期化をまたぐ復元もここで拒否されます。
    return m_Solver.CanRestoreRuntimeState(static_cast<const RewindState&>(state).Solver);
}

void SoftBodyClothDeformer::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    m_Collision = source.Collision;
    m_Solver.RestoreRuntimeState(source.Solver);
}

SoftBodyClothDeformer::SoftBodyClothDeformer(uint32_t rows, uint32_t columns)
    : m_Rows(rows),
      m_Columns(columns)
{
    ph::SoftBodySolverSettings solverSettings{};

    // Clothは多数のInternal / Collision Constraintが互いに影響するため、
    // RigidBody Contactより多めの反復を使います。まず12回を目視確認用の基準値とし、
    // 後から品質設定へ外出しできる構成にしています。
    // 現在の統合XPBD Stepでは、この反復回数がInternal Constraint・自己衝突・外部Colliderの
    // 全Constraint共通の収束回数になります。
    solverSettings.SolverIterations = 12u;
    solverSettings.CollisionThickness = 0.005f;
    m_Solver.SetSettings(solverSettings);

    // 0.04 / 0.05 / 0.06を同一Solver状態から比較した結果、0.06が最短だったため
    // 通常実行時の初期値にもLargeを採用します。
    // Setterで変更した場合はCloth再構築を行わず、次のStepからSpatial Hash構築だけへ反映されます。
    m_ParticleTriangleSpatialHashCellSize =
        ph::SoftBodyParticleTriangleSelfCollisionSettings::SpatialHashCellSizeLarge;

    // 最初の目視確認用にCloth中央より少し下へ静的Sphereを置きます。
    // Scene側からSetCollisionSphere()を呼べば任意の位置・半径へ差し替えられます。
    SetCollisionSphere({ 0.0f, -0.12f, 0.0f }, 0.20f);
}

void SoftBodyClothDeformer::SetCollisionSphere(const math::Vec3& center, float radius)
{
    // radius <= 0.0f は無効Colliderとして扱い、負の半径がSolverへ入らないようclampします。
    m_Collision.m_SphereEnabled = radius > 0.0f;
    m_Collision.m_SphereCenter = center;
    m_Collision.m_SphereRadius = std::max(0.0f, radius);

    if (m_Initialized == true)
    {
        ApplyCollisionSphereToSolver();
    }
}

void SoftBodyClothDeformer::DisableCollisionSphere()
{
    m_Collision.m_SphereEnabled = false;
    m_Collision.m_SphereRadius = 0.0f;

    if (m_Initialized == true)
    {
        m_Solver.ClearSphereColliders();
    }
}

void SoftBodyClothDeformer::SetCollisionPlane(const math::Vec3& normal, float offset)
{
    // Normalの正規化とゼロベクトルfallbackはSolver側へ集約します。
    m_Collision.m_PlaneEnabled = true;
    m_Collision.m_PlaneNormal = normal;
    m_Collision.m_PlaneOffset = offset;

    if (m_Initialized == true)
    {
        ApplyCollisionPlaneToSolver();
    }
}

void SoftBodyClothDeformer::DisableCollisionPlane()
{
    m_Collision.m_PlaneEnabled = false;

    if (m_Initialized == true)
    {
        m_Solver.ClearPlaneColliders();
    }
}

void SoftBodyClothDeformer::SetParticleTriangleSpatialHashCellSize(float cellSize)
{
    // Solver側でも最小値へclampしますが、Deformerの保持値も正規化しておくことで
    // Profilerへ表示するCellSizeと実際に使用するCellSizeを一致させます。
    m_ParticleTriangleSpatialHashCellSize = std::max(cellSize, 1.0e-4f);
}

void SoftBodyClothDeformer::ApplyCollisionSphereToSolver()
{
    // 現段階ではデモ用Sphereを1個だけ管理するため、一度全削除して設定値から再登録します。
    m_Solver.ClearSphereColliders();

    if (m_Collision.m_SphereEnabled == false || m_Collision.m_SphereRadius <= 0.0f)
    {
        return;
    }

    m_Collision.m_SphereIndex = m_Solver.AddSphereCollider(
        m_Collision.m_SphereCenter,
        m_Collision.m_SphereRadius);
}

void SoftBodyClothDeformer::ApplyCollisionPlaneToSolver()
{
    // Sphereと同じく、現在はDeformerが1枚の床Planeを管理する最小構成です。
    m_Solver.ClearPlaneColliders();

    if (m_Collision.m_PlaneEnabled == false)
    {
        return;
    }

    m_Collision.m_PlaneIndex = m_Solver.AddPlaneCollider(
        m_Collision.m_PlaneNormal,
        m_Collision.m_PlaneOffset);
}

bool SoftBodyClothDeformer::InitializeFromMesh(Mesh& mesh)
{
    RAVEN_PROFILE_SCOPE("SoftBody.Cloth.Initialize");

    const Ref<MeshGeometry>& geometry = mesh.GetGeometry();
    if (geometry == nullptr || geometry->GetGeometryUsage() != GeometryUsage::Dynamic)
    {
        return false;
    }

    const std::vector<MeshVertex>& vertices = geometry->GetVertices();
    const size_t expectedVertexCount =
        static_cast<size_t>(m_Rows + 1u) * static_cast<size_t>(m_Columns + 1u);

    // CreateDynamicGrid(rows, columns)は(rows+1)*(columns+1)頂点をrow-majorで生成します。
    // Cloth Builderも同じ順序を使うため、頂点数が一致すればParticleとMesh頂点を1対1対応できます。
    if (vertices.size() != expectedVertexCount || m_Rows == 0u || m_Columns == 0u)
    {
        return false;
    }

    ph::SoftBodyClothSettings clothSettings{};
    clothSettings.Rows = m_Rows;
    clothSettings.Columns = m_Columns;
    clothSettings.Width = 1.0f;
    clothSettings.Height = 1.0f;
    clothSettings.InverseMass = 1.0f;

    // Structural: 縦横の伸びを抑える主要Constraint。
    clothSettings.StructuralCompliance = 0.000001f;

    // Shear: Quadが菱形へ潰れる変形を抑える対角Constraint。
    clothSettings.ShearCompliance = 0.000002f;

    // Bendingは隣接Triangle間の二面角を直接拘束するDihedralモデルを使用します。
    // 旧1頂点飛ばしDistance BendingもBuilder側に比較用として残しているため、
    // BendingModelをDistanceへ変更すれば挙動差を確認できます。
    clothSettings.BendingModel = ph::SoftBodyClothBendingModel::Dihedral;
    clothSettings.BendingCompliance = 0.00002f;
    clothSettings.PinTopLeft = true;
    clothSettings.PinTopRight = true;

    m_Solver.Clear();
    m_Cloth = ph::SoftBodyClothBuilder::Build(m_Solver, clothSettings);
    m_DeformedVertices = vertices;
    m_Initialized = true;

    // Solver::Clear()はColliderも消すため、Cloth再初期化後に現在のCollider設定を再登録します。
    ApplyCollisionSphereToSolver();
    ApplyCollisionPlaneToSolver();
    return true;
}

void SoftBodyClothDeformer::Update(Mesh& mesh, float deltaTime)
{
    RAVEN_PROFILE_SCOPE("SoftBody.Cloth.Update");

    // 互換Updateでは従来と同じく、初期化 -> Simulation -> Mesh/GPU同期を1回の呼び出しで完了します。
    // MeshDeformationSystemからFixed Stepへ参加する場合は、この3責務を個別hookとして呼び分けます。
    if (PrepareSimulation(mesh) == false)
    {
        return;
    }

    Simulate(deltaTime);
    SynchronizeMesh(mesh);
}

bool SoftBodyClothDeformer::PrepareSimulation(Mesh& mesh)
{
    if (m_Initialized == true)
    {
        return true;
    }

    return InitializeFromMesh(mesh);
}

void SoftBodyClothDeformer::Simulate(float deltaTime)
{
    RAVEN_PROFILE_SCOPE("SoftBody.Cloth.Simulate");

    // Physics StateがまだMeshから構築されていない場合、Fixed Step側からMeshへ逆依存して
    // 初期化することは避けます。必ずPrepareSimulation()を先に成功させる契約です。
    if (m_Initialized == false)
    {
        return;
    }

    // spacing計算では0除算を避ける必要があるため、Gridサイズを先に検証します。
    if (m_Rows == 0u || m_Columns == 0u)
    {
        return;
    }

    const float horizontalSpacing = 1.0f / static_cast<float>(m_Columns);
    const float verticalSpacing = 1.0f / static_cast<float>(m_Rows);
    const float minimumSpacing = std::min(horizontalSpacing, verticalSpacing);

    // Particle-Particle Self Collisionでは各Cloth頂点を小さなSphereとして扱います。
    // 半径は最小格子間隔の15%を基準にし、直径が格子間隔より十分小さくなるようにして
    // 正常な隣接頂点間隔を自己衝突で押し広げにくくします。
    ph::SoftBodySelfCollisionSettings particleSettings{};
    particleSettings.Enabled = true;
    particleSettings.ParticleRadius = minimumSpacing * 0.15f;
    particleSettings.Compliance = 0.0f;

    // Particle-Triangle Self CollisionのThicknessはParticle Sphere Diameterと同程度を基準にします。
    // Particle-ParticleとParticle-TriangleでClothの見かけ上の厚みが大きく乖離しない値です。
    ph::SoftBodyParticleTriangleSelfCollisionSettings particleTriangleSettings{};
    particleTriangleSettings.Enabled = true;
    particleTriangleSettings.Thickness = minimumSpacing * 0.30f;
    particleTriangleSettings.SpatialHashCellSize = m_ParticleTriangleSpatialHashCellSize;
    particleTriangleSettings.Compliance = 0.0f;

    // ========================================================================
    // Unified Cloth XPBD Step
    // ========================================================================
    // 旧実装:
    //   Solver::Step -> Particle-Particle後処理 -> Particle-Triangle後処理
    //
    // 現実装:
    //   [Distance -> Dihedral -> Particle-Particle -> Particle-Triangle
    //    -> Sphere -> Plane] x SolverIterations
    //
    // 全Constraintが同じ反復内で最新Positionを見られるため、外部Colliderへ押されたClothが
    // 自己貫通した場合も次iterationで直ちに再評価されます。またVelocity再構築は最後の1回だけです。
    {
        // 現在もっとも高コストになりやすい領域です。
        // 自己衝突Broad PhaseとConstraint反復もこの時間へ含まれるため、まずSolver全体の比率を確認します。
        RAVEN_PROFILE_SCOPE("SoftBody.Cloth.Solver");
        m_Solver.StepWithSelfCollisions(
            deltaTime,
            m_Cloth,
            particleSettings,
            particleTriangleSettings);
    }

    // ========================================================================
    // Temporary Allocation Counter Submission
    // ========================================================================
    // StepWithSelfCollisions()から戻った時点で、関数内のStep-local unordered_map / unordered_set /
    // candidate vectorはすべて破棄済みです。そのためAllocation/Deallocationの完成値と
    // FrameAllocatorのStep使用量を、Solver CPU Scopeと同じProfiler Frameへ安全に送信できます。
    //
    // 次Step冒頭のReset()にも未送信時のFallbackがありますが、通常のCloth経路ではここで送信済みとなるため
    // 1Step遅延や二重送信は発生しません。
    m_Solver.GetTemporaryAllocationStatistics().SubmitProfilerCounters();

    // ========================================================================
    // Particle-Triangle Spatial Hash / NarrowPhase Funnel Counters
    // ========================================================================
    // Scope時間と同じProfiler Frameへ比較条件と件数を記録します。
    // Candidate -> NarrowPhase -> Distance -> Constraint -> DeltaLambda -> PositionCorrection の順で並べ、
    // Constraint後半はDenominatorReject / DeltaLambdaRejectも別Counterとして記録します。
    // これによりConstraintへ到達した候補が、どの理由で実Position更新へ進まなかったかを直接確認できます。
    //
    // DenominatorRejectが多い場合は固定Particle構成など「そもそも解けないConstraint」の前倒し除外、
    // DeltaLambdaRejectが多い場合はLambda状態を利用したcheap rejectを次の最適化候補として判断できます。
    // Funnel Counterは調査時だけ必要です。通常frameで12回以上のAddCounter()を行うと、
    // Profiler内部のmutex・文字列copy・vector追記がCloth.Update時間へ混入します。
    // Solver側の詳細集計と同じopt-in設定へ揃え、通常Gameplayでは観測コストを発生させません。
    if (m_Solver.GetSettings().DetailedParticleTriangleProfilingEnabled
        && CPUProfiler::Get().IsEnabled())
    {
        const ph::SoftBodyParticleTriangleCollisionStatistics& particleTriangleStatistics =
            m_Solver.GetParticleTriangleCollisionStatistics();

        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.SpatialHashCellSize",
            static_cast<double>(m_ParticleTriangleSpatialHashCellSize));

        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.Candidate",
            static_cast<double>(particleTriangleStatistics.CandidateCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.NarrowPhase",
            static_cast<double>(particleTriangleStatistics.NarrowPhaseCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.Distance",
            static_cast<double>(particleTriangleStatistics.DistanceCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.Constraint",
            static_cast<double>(particleTriangleStatistics.ConstraintCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.DenominatorReject",
            static_cast<double>(particleTriangleStatistics.DenominatorRejectCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.DeltaLambda",
            static_cast<double>(particleTriangleStatistics.DeltaLambdaCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.DeltaLambdaReject",
            static_cast<double>(particleTriangleStatistics.DeltaLambdaRejectCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.PositionCorrection",
            static_cast<double>(particleTriangleStatistics.PositionCorrectionCount));

        double positionCorrectionRatio = 0.0;
        if (particleTriangleStatistics.ConstraintCount > 0u)
        {
            positionCorrectionRatio =
                static_cast<double>(particleTriangleStatistics.PositionCorrectionCount)
                / static_cast<double>(particleTriangleStatistics.ConstraintCount);
        }
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.Funnel.PositionCorrectionRatio",
            positionCorrectionRatio);

        // 既存名は過去Capture比較用に詳細診断経路内で維持します。
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.CandidateCount",
            static_cast<double>(particleTriangleStatistics.CandidateCount));
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.NarrowPhaseCount",
            static_cast<double>(particleTriangleStatistics.NarrowPhaseCount));

        double narrowPhaseRatio = 0.0;
        if (particleTriangleStatistics.CandidateCount > 0u)
        {
            narrowPhaseRatio =
                static_cast<double>(particleTriangleStatistics.NarrowPhaseCount)
                / static_cast<double>(particleTriangleStatistics.CandidateCount);
        }
        CPUProfiler::Get().AddCounter(
            "SoftBody.ParticleTriangle.NarrowPhaseRatio",
            narrowPhaseRatio);
    }
}

void SoftBodyClothDeformer::SynchronizeMesh(Mesh& mesh)
{
    RAVEN_PROFILE_SCOPE("SoftBody.Cloth.SynchronizeMesh");

    if (m_Initialized == false)
    {
        return;
    }

    const Ref<MeshGeometry>& geometry = mesh.GetGeometry();
    if (geometry == nullptr || geometry->GetGeometryUsage() != GeometryUsage::Dynamic)
    {
        return;
    }

    const std::vector<ph::SoftBodyParticle>& particles = m_Solver.GetParticles();
    if (geometry->GetVertices().size() != m_Cloth.ParticleIndices.size()
        || m_DeformedVertices.size() != m_Cloth.ParticleIndices.size())
    {
        return;
    }

    // Color / TexCoord等の属性は既存値を保持し、PositionとNormalだけを更新します。
    // m_DeformedVerticesはGeometryの旧Bufferとswapしてframe間でcapacityを往復利用するため、
    // 通常frameでは頂点vectorのHeap allocationや全属性copyが発生しません。
    {
        RAVEN_PROFILE_SCOPE("SoftBody.Cloth.MeshPositions");
        for (size_t vertexIndex = 0u; vertexIndex < m_DeformedVertices.size(); ++vertexIndex)
        {
            const uint32_t particleIndex = m_Cloth.ParticleIndices[vertexIndex];
            if (particleIndex >= particles.size())
            {
                return;
            }

            m_DeformedVertices[vertexIndex].Position = particles[particleIndex].Position;
        }
    }

    // Cloth変形後は生成時Normalが無効になるため、Fixed TopologyのIndexから毎フレーム再構築します。
    {
        RAVEN_PROFILE_SCOPE("SoftBody.Cloth.Normals");
        RecalculateClothNormals(m_DeformedVertices, geometry->GetIndices());
    }

    {
        // CPU側頂点配列の差し替えとGeometry revision更新を分離計測します。
        RAVEN_PROFILE_SCOPE("SoftBody.Cloth.SetVertices");
        // 失敗時は直前の形状を保ちます。GPUへの転送は、Revisionの違いから描画準備が行います。
        static_cast<void>(geometry->SwapVertices(m_DeformedVertices));
    }
}

} // namespace Raven
