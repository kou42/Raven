#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ph::continuum
{
// Computational Science ロードマップ Phase 5 Advanced Candidates CA02: 線形弾性の動的時間積分です
// （Raven_Continuum_CA00_Baseline.md §4 CA02）。
// 運動方程式 M ü + K u = f(t) を Newmark 平均加速度法（γ = 1/2、β = 1/4）で積分します。
// - M は節点の集中質量（VolumeRestData::m_NodeMass と同じ ρV/4 の和）で、各節点の 3 軸に同じ値を使う対角行列です。
// - 更新式: u_{n+1} = u_n + Δt v_n + Δt²/4 (a_n + a_{n+1})、v_{n+1} = v_n + Δt/2 (a_n + a_{n+1})、M a_{n+1} + K u_{n+1} = f_{n+1}。
//   これを u_{n+1} について解くと (K + 4/Δt² M) u_{n+1} = f_{n+1} + M (4/Δt² u_n + 4/Δt v_n + a_n) になります。
// - 有効行列 K + 4/Δt² M は、K が半正定値で M が正の対角なので SPD です。拘束のない成分（剛体運動が自由な物体）でも特異に
//   なりません。このため静的求解（SolveLinearElasticStatic）の Unconstrained の事前判定は行いません。
// - Dirichlet 拘束は時間によらない固定値です。拘束自由度では u = 指定値、v = a = 0 とします。
// - 減衰（Rayleigh など）は含めません。保存系では全エネルギー ½vᵀMv + ½uᵀKu が保存されることが文献で示されています
//   （Farhat AA242B Ch.7 slide 33。厳密に解いた場合）。各ステップは PCG で近似的に解くため、保存は PCG の許容値の範囲になります。

// 1 ステップに使う時間刻み・拘束・有効行列を前もって組んだものです。Δt と拘束が変わらない間は再利用できます。
struct LinearElasticNewmarkSystem
{
    double m_TimeStep = 0.0;
    // 全自由度（3n）の集中質量。節点の質量を 3 軸に複製したものです。
    std::vector<double> m_Mass;
    // 全自由度の拘束値（拘束されていない自由度は 0）と、拘束の有無。
    std::vector<double> m_PrescribedDisplacement;
    std::vector<bool> m_IsConstrained;
    // 自由自由度の全体番号（未知数の順）。
    std::vector<std::size_t> m_FreeDofs;
    // 縮約した有効行列 K_ff + 4/Δt² M_ff（CSR）と、その対角。未知数が 0（全自由度を拘束）の場合は持ちません。
    std::optional<math::SparseMatrix<double>> m_Effective;
    std::vector<double> m_EffectiveDiagonal;
    // 拘束値が自由自由度へ及ぼす力 K_fc u_c（未知数の順）。拘束値は時間によらないため前もって計算します。
    std::vector<double> m_PrescribedForce;
};

// 状態 (u, v, a)。各配列の長さは全自由度 3n です。
struct LinearElasticDynamicsState
{
    std::vector<double> m_Displacement;
    std::vector<double> m_Velocity;
    std::vector<double> m_Acceleration;
};

// Newmark 法の準備をします。
// 失敗:
// - K が空・正方でない・行数が 3 の倍数でない、nodeMass の長さが n でない、Δt が正の有限値でない、重複した拘束
//   （m_Element は conditions 上の添字）は InvalidArgument。
// - 節点質量が正の有限値でない場合は InvalidArgument（m_Element は節点番号）。拘束値の非有限は NonFiniteInput（m_Element は conditions 上の添字）。
// - 拘束の節点番号が n 以上、軸が 3 以上は IndexOutOfRange（m_Element は conditions 上の添字）。
// - 有効行列の構築や Jacobi 前処理の作成に失敗した場合は SolveFailed。
[[nodiscard]] ContinuumResult<LinearElasticNewmarkSystem> PrepareLinearElasticNewmark(const math::SparseMatrix<double>& stiffness,
                                                                                     std::span<const double> nodeMass,
                                                                                     std::span<const DirichletCondition> conditions,
                                                                                     double timeStep);

// 初期状態を作ります。拘束自由度の u は拘束値で上書きし、v・a は 0 にします。自由自由度の初期加速度は
// M a0 = f0 − K u0 から求めます（M は対角なので割り算だけです）。
// 失敗: 配列の長さの不一致は InvalidArgument、非有限な値は NonFiniteInput（m_Element は自由度番号）。
[[nodiscard]] ContinuumResult<LinearElasticDynamicsState> InitializeLinearElasticDynamics(const math::SparseMatrix<double>& stiffness,
                                                                                          const LinearElasticNewmarkSystem& system,
                                                                                          std::span<const double> load,
                                                                                          std::span<const double> displacement,
                                                                                          std::span<const double> velocity);

// 時刻 t_{n+1} の荷重 load で 1 ステップ進め、state を (u_{n+1}, v_{n+1}, a_{n+1}) に更新します。
// PCG が収束しなかった場合も失敗にはせず、最後の反復値で状態を更新して PCG の結果を返します（SolveLinearElasticStatic と同じ扱い）。
// 失敗（state は変更しません）: 配列の長さの不一致は InvalidArgument、荷重の非有限は NonFiniteInput（m_Element は自由度番号）。
[[nodiscard]] ContinuumResult<math::MatrixFreeResult<double>> AdvanceLinearElasticNewmark(const LinearElasticNewmarkSystem& system,
                                                                                         std::span<const double> load,
                                                                                         LinearElasticDynamicsState& state,
                                                                                         const math::IterativeSolveOptions<double>& options = {});
}
