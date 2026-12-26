#pragma once

#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/HyperelasticStatic.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearElasticDynamics.h"
#include "Raven/Physics/Continuum/LinearElasticMatrixFree.h"
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include "Raven/Physics/Continuum/NeoHookeanMaterial.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Physics Subsystem Integration PSI08: Continuum/FEM の独立診断です。
//
// 責務: 既存ソルバーの入力と結果を読み取り、残差・反力・つり合い・保存量を計算し直します。ソルバーの計算と結果は変えません。
//
// 規約:
// - 静的解は「内力と外力のつり合い」だけを診断します。時間方向の保存としては扱いません。
// - 求解が収束していない場合は NotConverged とし、つり合いと保存量を返しません（合格と区別するため）。残差は収束の有無に
//   よらず返します。入力の誤りは ContinuumResult の失敗で返し、未収束とは区別します。
// - 反力は拘束自由度に働く力 r = K u + M a − f です（有限変形静的では f_int − f）。
// - 座標と変位は同じ慣性座標系の SI 単位です。モーメントと角運動量の原点は呼出側が渡します。
// - 対象は AssembleLinearElasticStiffness の標準 P1 剛性です。平均節点圧力（AveragedNodalPressure）の剛性は対象外です。
namespace Raven::ph::continuum
{
enum class ContinuumEvaluation : std::uint8_t
{
    Evaluated,
    NotConverged
};

// 線形求解の状態を評価の可否に変えます。IterationLimit と Breakdown は NotConverged です。
// 失敗: InvalidInput は InvalidArgument、OperatorFailure・PreconditionerFailure は SolveFailed。
[[nodiscard]] ContinuumResult<ContinuumEvaluation> EvaluateLinearSolve(const math::MatrixFreeResult<double>& solve);

struct ContinuumMass
{
    double m_Volume = 0.0;
    double m_TotalMass = 0.0;
    // 節点の集中質量 Σ ρV/4（n 要素）です。
    std::vector<double> m_NodeMass;
};

// 一様な密度の集中質量です。
// 失敗: 点・セルが空なら EmptyInput、節点番号が範囲外なら IndexOutOfRange、要素の形状は BuildLinearTetElement と同じ
// （以上の m_Element はセルの添字）。密度が正の有限値でなければ InvalidArgument。
[[nodiscard]] ContinuumResult<ContinuumMass> ComputeContinuumMass(std::span<const math::DVec3> restPositions,
                                                                std::span<const TetCell> cells,
                                                                double density);

// 自由自由度に残った力 [N] です。
struct ContinuumFreeResidual
{
    double m_Max = 0.0;
    double m_Norm = 0.0;
    // 内力・外力・慣性力の成分の最大絶対値です。相対残差の分母に使います。
    double m_ForceScale = 0.0;
    // 時間積分の有効行列と変位から求めた、丸め誤差の基準です（動的な線形弾性だけ。ほかは 0）。
    // 並進などで変位が大きいと、力がほぼ 0 でも、相殺する前の項の大きさに応じた丸め誤差が残ります。
    double m_RoundingScale = 0.0;
};

// 物体全体の力 [N] とモーメント [N·m] のつり合いです。Sum は外力と反力の和で、静的平衡では 0 になります。
struct ContinuumForceBalance
{
    math::DVec3 m_ExternalForce{};
    math::DVec3 m_ReactionForce{};
    math::DVec3 m_ForceSum{};
    math::DVec3 m_ExternalMoment{};
    math::DVec3 m_ReactionMoment{};
    math::DVec3 m_MomentSum{};
    // ソルバーが返した反力と、ここで計算し直した反力の差の最大絶対値です（自由自由度の 0 も含めて比べます）。
    double m_ReactionMismatch = 0.0;
};

struct LinearElasticStaticDiagnostics
{
    ContinuumEvaluation m_Evaluation = ContinuumEvaluation::NotConverged;
    math::MatrixFreeResult<double> m_Solve;
    ContinuumFreeResidual m_Residual;
    // 収束した場合だけ値を持ちます。モーメントの腕は静止座標 X です（微小変形の内力は X についてつり合うため）。
    std::optional<ContinuumForceBalance> m_Balance;
};

// 失敗: 配列の長さの不一致・拘束の重複は InvalidArgument、拘束の節点・軸の範囲外は IndexOutOfRange、非有限値は NonFiniteInput。
[[nodiscard]] ContinuumResult<LinearElasticStaticDiagnostics> DiagnoseLinearElasticStatic(const math::SparseMatrix<double>& stiffness,
                                                                                         std::span<const math::DVec3> restPositions,
                                                                                         std::span<const double> load,
                                                                                         std::span<const DirichletCondition> conditions,
                                                                                         const LinearElasticStaticResult& result,
                                                                                         const math::DVec3& origin);

// 動的問題のモデルです。すべて借用で、診断の関数の実行中だけ参照します。
struct LinearElasticDynamicsModel
{
    const math::SparseMatrix<double>& m_Stiffness;
    std::span<const math::DVec3> m_RestPositions;
    const LinearElasticNewmarkSystem& m_System;
};

// 1 時刻の状態量です。
struct LinearElasticStateQuantities
{
    // 節点の質量を 1 回ずつ足した値です（system.m_Mass は 3 軸に複製されているため、そのまま合計しません）。
    double m_TotalMass = 0.0;
    math::DVec3 m_LinearMomentum{};
    // Σ (X − o) × m v。線形弾性の内力は静止座標についてだけモーメントが 0 なので、時間発展の収支はこの定義で成り立ちます。
    math::DVec3 m_RestAngularMomentum{};
    // Σ (X + u − o) × m v。変形後の位置で測った値で、線形弾性では外力がなくても一般には保存しません。
    math::DVec3 m_DeformedAngularMomentum{};
    double m_KineticEnergy = 0.0;
    // ½ uᵀ K u です。
    double m_ElasticEnergy = 0.0;
};

// 失敗: 配列の長さの不一致、節点質量が正でない・3 軸で一致しない場合は InvalidArgument、非有限値は NonFiniteInput。
[[nodiscard]] ContinuumResult<LinearElasticStateQuantities> ComputeLinearElasticStateQuantities(const LinearElasticDynamicsModel& model,
                                                                                               const LinearElasticDynamicsState& state,
                                                                                               const math::DVec3& origin);

// 1 ステップの収支です。Mismatch は「状態量の変化 − 外力と拘束による入力」です。
struct LinearElasticStepAccounting
{
    LinearElasticStateQuantities m_Before;
    LinearElasticStateQuantities m_After;
    // 時間積分と同じ台形則 Δt/2 (f_n + f_{n+1}) で求めた力積 [N·s] です。
    math::DVec3 m_ExternalImpulse{};
    math::DVec3 m_ConstraintImpulse{};
    math::DVec3 m_MomentumMismatch{};
    // 静止座標を腕とする角力積 [N·m·s] です。
    math::DVec3 m_ExternalAngularImpulse{};
    math::DVec3 m_ConstraintAngularImpulse{};
    math::DVec3 m_RestAngularMomentumMismatch{};
    // 仕事 ½ (f_n + f_{n+1}) · Δu [J] です。拘束値は時間によらないため、拘束の仕事は 0 になります。
    double m_ExternalWork = 0.0;
    double m_ConstraintWork = 0.0;
    double m_EnergyMismatch = 0.0;
};

struct LinearElasticStepDiagnostics
{
    ContinuumEvaluation m_Evaluation = ContinuumEvaluation::NotConverged;
    math::MatrixFreeResult<double> m_Solve;
    // ステップ後の運動方程式 K u + M a − f の残差です。
    ContinuumFreeResidual m_Residual;
    // ステップ後の時刻の反力（3n）です。自由自由度は 0 です。
    std::vector<double> m_Reaction;
    // 収束した場合だけ値を持ちます。
    std::optional<LinearElasticStepAccounting> m_Accounting;
};

// loadBefore は stateBefore の加速度を求めたときの荷重、loadAfter は AdvanceLinearElasticNewmark へ渡した荷重です。
// 失敗は ComputeLinearElasticStateQuantities と EvaluateLinearSolve と同じです。
[[nodiscard]] ContinuumResult<LinearElasticStepDiagnostics> DiagnoseLinearElasticStep(const LinearElasticDynamicsModel& model,
                                                                                    std::span<const double> loadBefore,
                                                                                    const LinearElasticDynamicsState& stateBefore,
                                                                                    std::span<const double> loadAfter,
                                                                                    const LinearElasticDynamicsState& stateAfter,
                                                                                    const math::MatrixFreeResult<double>& solve,
                                                                                    const math::DVec3& origin);

enum class ContinuumAngularMomentumDefinition : std::uint8_t
{
    RestPosition,
    DeformedPosition
};

struct LinearElasticObservationSource
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_MembershipGeneration = 0;
    ContinuumAngularMomentumDefinition m_AngularMomentum = ContinuumAngularMomentumDefinition::RestPosition;
};

// 状態を共通の Snapshot に変えます。質量・運動量・角運動量・運動エネルギーは節点ごと、弾性エネルギーは物体全体で 1 件の
// Potential として渡します。角運動量の 2 つの定義は DefinitionId が異なるため、取り違えて比べることはできません。
// evaluation が NotConverged の場合、質量以外を未計測とします。collector の容量には節点数の 4 倍 + 1 が必要です。
// 失敗は ComputeLinearElasticStateQuantities と同じです。stamp や所有者の誤りは Snapshot の GetError が示します。
[[nodiscard]] ContinuumResult<conservation::ConservationSnapshot> ObserveLinearElasticState(const LinearElasticDynamicsModel& model,
                                                                                          const LinearElasticDynamicsState& state,
                                                                                          ContinuumEvaluation evaluation,
                                                                                          const LinearElasticObservationSource& source,
                                                                                          const conservation::ConservationObservationStamp& stamp,
                                                                                          conservation::ConservationCollector& collector);

// 有限変形の状態量です。
struct HyperelasticStateQuantities
{
    // Σ V Ψ(F) [J] です。
    double m_StrainEnergy = 0.0;
    // 全セルの det F の最小値と、そのセルの添字です。
    double m_MinimumJ = 0.0;
    std::size_t m_MinimumJCell = 0;
    // 内力（3n）です。
    std::vector<double> m_InternalForce;
};

// 失敗: 変位の長さの不一致は InvalidArgument、非有限の変位は NonFiniteInput。セルと材料の失敗は SolveHyperelasticStatic と同じで、
// det F <= 0 のセルは InvertedElement です（m_Element はセルの添字）。
[[nodiscard]] ContinuumResult<HyperelasticStateQuantities> ComputeHyperelasticStateQuantities(std::span<const math::DVec3> restPositions,
                                                                                             std::span<const TetCell> cells,
                                                                                             const NeoHookeanMaterial& material,
                                                                                             std::span<const double> displacement);

struct HyperelasticStaticDiagnostics
{
    ContinuumEvaluation m_Evaluation = ContinuumEvaluation::NotConverged;
    // 解き終えた荷重増分の数と、残差の計算に使った荷重の割合（最後に解いた増分 / 指定した増分数）です。
    std::size_t m_SolvedSteps = 0;
    double m_LoadFraction = 0.0;
    // ソルバーが最後の増分で返した勾配のノルムです。
    double m_SolverGradientNorm = 0.0;
    ContinuumFreeResidual m_Residual;
    // 以下は全増分が収束した場合だけ値を持ちます。モーメントの腕は変形後の位置 X + u です（有限変形の内力が
    // つり合うのは変形後の位置についてのため）。
    std::optional<HyperelasticStateQuantities> m_State;
    std::optional<ContinuumForceBalance> m_Balance;
};

// load と loadSteps は SolveHyperelasticStatic に渡した最終荷重と増分数です。
// 失敗: loadSteps が 0、または結果の増分数と矛盾する場合は InvalidArgument。その他は DiagnoseLinearElasticStatic と
// ComputeHyperelasticStateQuantities と同じです。
[[nodiscard]] ContinuumResult<HyperelasticStaticDiagnostics> DiagnoseHyperelasticStatic(std::span<const math::DVec3> restPositions,
                                                                                      std::span<const TetCell> cells,
                                                                                      const NeoHookeanMaterial& material,
                                                                                      std::span<const double> load,
                                                                                      std::span<const DirichletCondition> conditions,
                                                                                      std::size_t loadSteps,
                                                                                      const HyperelasticStaticResult& result,
                                                                                      const math::DVec3& origin);

struct StiffnessActionDifference
{
    double m_MaxDifference = 0.0;
    // 2 つの作用の成分の最大絶対値です。
    double m_Scale = 0.0;
};

// 組立済みの行列と組立なしの作用素の K x を比べます。
// 失敗: 長さの不一致は InvalidArgument、非有限の入力は NonFiniteInput。
[[nodiscard]] ContinuumResult<StiffnessActionDifference> CompareStiffnessAction(const math::SparseMatrix<double>& stiffness,
                                                                               const LinearElasticStiffnessOperator& matrixFree,
                                                                               std::span<const double> displacement);
}
