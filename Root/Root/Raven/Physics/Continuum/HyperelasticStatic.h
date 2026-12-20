#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include "Raven/Physics/Continuum/NeoHookeanMaterial.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseIterativeSolver.h"
#include "Raven/Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h"
#include <cstddef>
#include <span>
#include <vector>

// Continuum Advanced Candidates CA04: Dirichlet 条件付きの静的な有限変形問題です（Raven_Continuum_CA00_Baseline.md CA04）。
//
// 手順: 全ポテンシャルエネルギー Π(u_f) = Σe V_e Ψ(F_e) − f_fᵀ u_f（f は変形に依存しない外力、拘束自由度は指定値で固定）を、
// 自由自由度について Math の前処理付き trust region Newton-CG（MinimizePreconditionedTrustRegionNewtonCG、Phase 3 LA02）で最小化します。
// - Hessian（接線剛性）は格納せず、要素の接線剛性 K_e の作用の和として使います。K_e は反復点が変わったときだけ作り直します。
// - 前処理は変位 0 での接線剛性（CM01〜CM03 の線形剛性と同じ値）の対角の逆数（Jacobi）で、反復中は固定です。
// - 荷重増分: m_LoadSteps 回に分け、s 回目は外力と拘束値をそれぞれ s / m_LoadSteps 倍して解きます。初期値は前の増分の解
//   （拘束自由度は新しい拘束値）です。
// - 反転（J ≤ 0）した要素を含む試行点は、目的値を +∞ として返し、trust region が棄却して半径を縮めます（LA02 の非有限の扱い）。
//   その回数を増分ごとに数えます。初期点に反転した要素がある場合は、最小化の状態が NonFinite になります。
// - Newton 補正: trust region の受理判定は Π の差を使います。CA04 の初回検証で、勾配がある大きさ（単軸引張で約 1e−9）から
//   減らずに LineSearchFailed で止まる場合を確認しました（Roadmap §18）。そのため LineSearchFailed で止まった増分では、
//   接線系 K p = −∇Π を Math の PCG（同じ Jacobi 前処理）で解いて x ← x + p とする補正を、∇Π の 2 ノルムが減る間だけ
//   最大 m_MaxNewtonCorrections 回行います（Π ではなく勾配のノルムで受理します）。反転した要素を含む点は受理しません。
//
// 契約:
// - 増分の収束（m_IsConverged）は、最後の点の ∇Π の 2 ノルムが許容値以下であることです（trust region の Converged、または
//   Newton 補正で許容値に達した場合）。収束しなかった増分で止め、失敗にはせず、最後に受理した点を m_Displacement に入れて返します
//   （CM03 の PCG 非収束と同じ扱い）。呼出側は m_Steps の最後の m_IsConverged を確認してください。
// - 停止の許容値 m_TrustRegion.m_Base.m_Tolerance は ∇Π の 2 ノルムの絶対値です（荷重の大きさに合わせて呼出側が設定してください）。
namespace Raven::ph::continuum
{
struct HyperelasticStaticOptions
{
    // 荷重増分の数（1 以上）です。
    std::size_t m_LoadSteps = 1;
    math::TrustRegionOptions<double> m_TrustRegion{};
    // trust region が LineSearchFailed で止まった増分で行う Newton 補正の最大回数です（0 で行いません）。
    std::size_t m_MaxNewtonCorrections = 10;
    // Newton 補正の接線系を解く PCG の設定です（相対残差）。
    math::IterativeSolveOptions<double> m_CorrectionSolve{1e-10, 10000};
};

// 荷重増分 1 回分の結果です。
struct HyperelasticLoadStep
{
    math::LargeScaleOptimizationResult<double> m_Optimization;
    // 接線を作った反復点（初期点と、その後に受理した点のうち内側の反復を始めた点）の Π と、最後に受理した点の Π です。
    // trust region は減少する点だけを受理するため、単調非増加になります（テストで確認します）。
    std::vector<double> m_Energies;
    // 反転（InvertedElement）した要素を含むために +∞ として返した試行点の数です（Newton 補正の試行点を含みます）。
    std::size_t m_InvertedTrials = 0;
    // 受理した Newton 補正の回数です。補正で受理した点の Π は m_Energies に含めません（Π の丸めの範囲で増えることがあるため）。
    std::size_t m_NewtonCorrections = 0;
    // 最後の点の ∇Π の 2 ノルムです。
    double m_GradientNorm = 0.0;
    // m_GradientNorm が停止の許容値以下なら true です。
    bool m_IsConverged = false;
};

struct HyperelasticStaticResult
{
    // 全自由度の変位（3n）。拘束自由度は（最後に解いた増分の）指定値です。
    std::vector<double> m_Displacement;
    // 反力（3n）。拘束自由度だけ (f_int − f) の値で、自由自由度は 0 です。f は最後に解いた増分の外力です。
    std::vector<double> m_Reaction;
    // 自由自由度の数です。
    std::size_t m_UnknownCount = 0;
    // 解いた増分の結果です。最小化が収束しなかった増分で止まるため、長さが m_LoadSteps より短い場合があります。
    std::vector<HyperelasticLoadStep> m_Steps;
};

// restPositions（n 節点）、cells、material、load（外力 3n。最終の荷重）、conditions（最終の拘束値）から解きます。
// 失敗:
// - m_LoadSteps が 0、load の長さが 3n でない、同じ自由度への拘束が重複している場合は InvalidArgument（重複は m_Element が conditions 上の添字）。
// - セルの検査は AssembleLinearElasticStiffness と同じ（EmptyInput、IndexOutOfRange、NonFiniteInput、DegenerateElement、InvertedElement。
//   m_Element はセルの添字）。
// - 拘束の節点番号が n 以上、軸が 3 以上なら IndexOutOfRange、拘束値・load の非有限は NonFiniteInput（m_Element は conditions または load 上の添字）。
// - 拘束のない連結成分は Unconstrained（m_Element は成分の最小節点番号。SolveLinearElasticStatic と同じ判定）。
// - 自由自由度の前処理の対角が正でない場合は SolveFailed。
[[nodiscard]] ContinuumResult<HyperelasticStaticResult> SolveHyperelasticStatic(std::span<const math::DVec3> restPositions,
                                                                               std::span<const TetCell> cells,
                                                                               const NeoHookeanMaterial& material,
                                                                               std::span<const double> load,
                                                                               std::span<const DirichletCondition> conditions,
                                                                               const HyperelasticStaticOptions& options = {});
}
