#pragma once

#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Physics/Continuum/ContinuumConservation.h"
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearElasticDynamics.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Physics/Continuum/LinearElasticStatic.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Physics Subsystem Integration PSI09: 線形動的 FEM を固定ステップで進める参加者です。
//
// 責務: 静止形状・材料・拘束から作った系と状態を所有し、1 ステップの候補を計算して、合格した候補だけを採用します。
//
// 規約:
// - 計算は AdvanceLinearElasticNewmark をそのまま使います。単独で呼んだ場合と同じ値になります。
// - 採用の条件は、PCG の収束、診断（ContinuumConservation）で計算し直した残差、有限値のすべてです。1 つでも満たさなければ
//   直前に採用した状態を保ち、理由を記録します。時間刻みを変えた再試行は行いません。
// - 時間刻みは準備時の値に固定です。材料・拘束・形状・時間刻みを変えるには Prepare を呼び直します。
// - 外部荷重と固定拘束だけを扱います。接触、減衰、他の Domain への反作用、非線形の動的問題は対象外です。
namespace Raven::ph::continuum
{
class ContinuumWorld;

// Prepare の間だけ借用します。
struct ContinuumDynamicsDefinition
{
    std::span<const math::DVec3> m_RestPositions;
    std::span<const TetCell> m_Cells;
    LinearElasticMaterial m_Material;
    double m_Density = 0.0;
    std::span<const DirichletCondition> m_Conditions;
    // World が渡す float の刻みを double にした値と一致させます（例: static_cast<double>(1.0f / 60.0f)）。
    double m_TimeStep = 0.0;
    math::IterativeSolveOptions<double> m_Solve{1e-12, 10000};
    // 採用を認める残差の上限です。力の成分の最大絶対値に対する、自由自由度の残差の最大絶対値の比です。
    // 変位が大きいときの丸め誤差は、これとは別に、有効行列と変位の積の 1e-12 倍まで認めます。
    double m_ResidualTolerance = 1e-8;
};

// 固定ステップを呼ぶ側の時計です。
struct ContinuumStepInput
{
    double m_TimeStep = 0.0;
    std::uint64_t m_Tick = 0;
    double m_TimeSeconds = 0.0;
};

enum class ContinuumStepOutcome : std::uint8_t
{
    // まだステップを受け取っていません。
    None,
    Accepted,
    NotPrepared,
    TimeStepMismatch,
    // 求解または診断が入力の誤り・非有限値を返しました（m_Error に理由があります）。
    Failed,
    NotConverged,
    ResidualExceeded
};

// 採用した状態の識別です。
struct ContinuumDynamicsStamp
{
    // Prepare に成功するたびに増えます。
    std::uint64_t m_DefinitionGeneration = 0;
    // 初期状態は 0 で、候補を採用するたびに増えます。
    std::uint64_t m_StateGeneration = 0;
    // 採用したステップを渡した側の時計です。拒否したステップがあれば、呼出側の現在の時計より遅れます。
    std::uint64_t m_Tick = 0;
    double m_TimeSeconds = 0.0;

    bool operator==(const ContinuumDynamicsStamp&) const = default;
};

struct ContinuumStepReport
{
    ContinuumStepOutcome m_Outcome = ContinuumStepOutcome::None;
    std::optional<ContinuumError> m_Error;
    math::MatrixFreeResult<double> m_Solve;
    // 力がほぼ 0 の並進などでは、丸め誤差として採用した場合も m_ResidualTolerance を超えます。
    double m_RelativeResidual = 0.0;
    // 残差、反力、区間の収支です。診断まで進まなかったステップでは値を持ちません。
    std::optional<LinearElasticStepDiagnostics> m_Diagnostics;
};

struct ContinuumDynamicsStatistics
{
    std::uint64_t m_AcceptedSteps = 0;
    std::uint64_t m_RejectedSteps = 0;
    std::uint64_t m_Publications = 0;
};

// SynchronizeOutputs で公開した値です。
struct ContinuumDynamicsOutput
{
    ContinuumDynamicsStamp m_Stamp;
    std::vector<double> m_Displacement;
    std::vector<double> m_Velocity;
};

class ContinuumDynamicsParticipant
{
public:
    // Step を跨いで持ち越す値の写しです。準備した行列と、計測・診断の値は含みません。
    struct RuntimeState
    {
        [[nodiscard]] std::size_t GetAllocatedBytes() const;

        std::uint64_t m_PreparationId = 0;
        LinearElasticDynamicsState m_Accepted;
        std::vector<double> m_AcceptedLoad;
        std::vector<double> m_NextLoad;
        ContinuumDynamicsStamp m_Stamp;
        std::optional<ContinuumDynamicsOutput> m_Output;
    };

    void CaptureRuntimeState(RuntimeState& state) const;
    // 保存後に Prepare や Reset で系を作り直した場合は false を返します。
    [[nodiscard]] bool CanRestoreRuntimeState(const RuntimeState& state) const;
    // CanRestoreRuntimeState が true の場合だけ呼んでください。
    void RestoreRuntimeState(RuntimeState& state) noexcept;

    ContinuumDynamicsParticipant() = default;
    // 登録中なら、World から外れてから破棄されます。
    ~ContinuumDynamicsParticipant();
    // World が参照を持つため、コピーと移動は行いません。
    ContinuumDynamicsParticipant(const ContinuumDynamicsParticipant&) = delete;
    ContinuumDynamicsParticipant& operator=(const ContinuumDynamicsParticipant&) = delete;

    // load（3n、初期時刻の外力）と初期の変位・速度（3n）から準備します。公開済みの値は無効になります。
    // GetAcceptedState() の配列をそのまま初期値に渡せます。
    // 失敗した場合は未準備になります。古い系を残すと、変更が反映されないまま計算が進むためです。
    // 失敗: 材料・密度・残差の上限が不正なら InvalidMaterial または InvalidArgument。その他は AssembleLinearElasticStiffness、
    // ComputeContinuumMass、PrepareLinearElasticNewmark、InitializeLinearElasticDynamics と同じです。
    [[nodiscard]] ContinuumResult<ContinuumDynamicsStamp> Prepare(const ContinuumDynamicsDefinition& definition, std::span<const double> load,
                                                                 std::span<const double> displacement, std::span<const double> velocity);

    // 次のステップの終わりの時刻に働く外力（3n）です。未準備、長さの不一致、非有限値は false で、以前の荷重を保ちます。
    [[nodiscard]] bool SetLoad(std::span<const double> load);

    ContinuumStepOutcome StepSimulation(const ContinuumStepInput& input);
    // 前回の公開より新しい採用済みの状態がある場合だけ公開します。
    void SynchronizeOutputs();
    // 系、状態、公開済みの値を破棄して未準備に戻します。登録は保ちます。
    void Reset();

    [[nodiscard]] bool IsPrepared() const;
    [[nodiscard]] bool IsRegistered() const;
    // 未準備なら nullptr です。次の Prepare・StepSimulation・Reset まで有効です。
    [[nodiscard]] const LinearElasticDynamicsState* GetAcceptedState() const;
    [[nodiscard]] const ContinuumDynamicsStamp& GetStamp() const;
    // まだ公開していなければ nullptr です。次の Prepare・SynchronizeOutputs・Reset まで有効です。
    [[nodiscard]] const ContinuumDynamicsOutput* GetOutput() const;
    [[nodiscard]] const ContinuumStepReport& GetLastReport() const;
    [[nodiscard]] const ContinuumDynamicsStatistics& GetStatistics() const;

private:
    friend class ContinuumWorld;

    struct Prepared
    {
        std::vector<math::DVec3> m_RestPositions;
        math::SparseMatrix<double> m_Stiffness;
        LinearElasticNewmarkSystem m_System;
        math::IterativeSolveOptions<double> m_Solve;
        double m_ResidualTolerance = 0.0;
        LinearElasticDynamicsState m_Accepted;
        // 毎ステップの割当を避けるため、候補の配列を使い回します。
        LinearElasticDynamicsState m_Candidate;
        // 採用済みの加速度を求めたときの荷重です。
        std::vector<double> m_AcceptedLoad;
        std::vector<double> m_NextLoad;
    };

    [[nodiscard]] static ContinuumResult<Prepared> MakePrepared(const ContinuumDynamicsDefinition& definition, std::span<const double> load,
                                                               std::span<const double> displacement, std::span<const double> velocity);
    ContinuumStepOutcome Reject(ContinuumStepOutcome outcome);

    ContinuumWorld* m_pWorld = nullptr;
    std::optional<Prepared> m_Prepared;
    // 準備した系を識別する番号です。別の参加者とも重なりません。0 は未準備です。
    std::uint64_t m_PreparationId = 0;
    std::uint64_t m_DefinitionGeneration = 0;
    ContinuumDynamicsStamp m_Stamp;
    std::optional<ContinuumDynamicsOutput> m_Output;
    ContinuumStepReport m_Report;
    ContinuumDynamicsStatistics m_Statistics;
};
}
