#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 5（Continuum）CM03: Dirichlet 条件付きの静的釣合い K u = f の求解です
// （Raven_Continuum_CM00_Baseline.md §2、§6）。
//
// 手順: 拘束自由度を消去した K_ff u_f = f_f − K_fc u_c を CSR で組み、既存の SolveMatrixFreePCG と MatrixFreeJacobi で解きます。
// 反力 r_c = (K u)_c − f_c を拘束自由度について返します。
//
// 契約:
// - 時間・質量・速度は扱いません（静的問題のみ。Baseline §2）。
// - 拘束を 1 つも持たない連結成分（セルでつながる節点の集合。どのセルにも属さない節点は単独の成分）があれば、求解前に
//   Unconstrained で失敗します（m_Element はその成分の最小節点番号）。
// - 拘束はあるが剛体モードが残る場合（例: 1 節点だけを固定）は事前に判定しません。K_ff が特異になり、PCG の状態
//   （Breakdown、IterationLimit など）として結果の m_Solve に現れます。呼出側は m_Solve.m_Status を確認してください。
// - PCG が収束しなかった場合も失敗にはせず、最後の反復値を m_Displacement に入れて m_Solve で状態を返します（DE03 と同じ扱い）。
namespace Raven::ph::continuum
{
// 節点 m_Node の軸 m_Axis（0 = x、1 = y、2 = z）の変位を m_Value に固定します。
struct DirichletCondition
{
    std::uint32_t m_Node = 0;
    std::uint32_t m_Axis = 0;
    double m_Value = 0.0;
};

struct LinearElasticStaticResult
{
    // 全自由度の変位（3n）。拘束自由度は指定値です。
    std::vector<double> m_Displacement;
    // 反力（3n）。拘束自由度だけ (K u − f) の値で、自由自由度は 0 です。
    std::vector<double> m_Reaction;
    // 消去後の未知数（自由自由度）の数です。
    std::size_t m_UnknownCount = 0;
    math::MatrixFreeResult<double> m_Solve;
};

// stiffness は AssembleLinearElasticStiffness の結果（3n × 3n）、cells は同じセル（連結成分の判定に使います）、load は外力（3n）です。
// 失敗:
// - stiffness が正方でない、3 の倍数でない、load の長さが 3n でない、同じ自由度への拘束が重複している場合は InvalidArgument
//   （重複は m_Element が conditions 上の添字）。
// - 拘束の節点番号が n 以上、軸が 3 以上なら IndexOutOfRange（m_Element は conditions 上の添字）。セルの節点番号が n 以上なら
//   IndexOutOfRange（m_Element はセルの添字）。
// - load・拘束値の非有限は NonFiniteInput（m_Element は load または conditions 上の添字）。
// - 拘束のない連結成分は Unconstrained。
// - 消去後の対角が正でなく Jacobi 前処理を作れない場合は SolveFailed。
[[nodiscard]] ContinuumResult<LinearElasticStaticResult> SolveLinearElasticStatic(const math::SparseMatrix<double>& stiffness,
                                                                                 std::span<const TetCell> cells,
                                                                                 std::span<const double> load,
                                                                                 std::span<const DirichletCondition> conditions,
                                                                                 const math::IterativeSolveOptions<double>& options = {});
}
