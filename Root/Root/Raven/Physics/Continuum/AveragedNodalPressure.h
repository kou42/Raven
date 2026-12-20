#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <span>

// Continuum Advanced Candidates CA06: 平均節点圧力（average nodal pressure、Bonet & Burton 1998）による、線形四面体の
// 体積 locking 対策です（ユーザーが 2026-12-20 に手法を選択。Roadmap §19）。
//
// 式（Joldes, Wittek, Miller 2009 §2.1 の式 (1)、(9)、(11)、(13)、(8) が要約する Bonet & Burton の要素を、微小変形に線形化したもの）:
// - 応力を偏差部 2μ dev ε と体積部 p I に分け、κ = λ + 2μ/3 とします。偏差部は標準の P1 要素のままです。
// - 節点体積 V_a = Σ_{e∋a} V_e / 4、節点の体積ひずみ Θ_a = Σ_{e∋a} (V_e / 4) tr ε_e / V_a（J_a − 1 の線形化）、
//   節点圧力 p_a = κ Θ_a、要素圧力は節点圧力の平均 p_e = Σ_{a∈e} p_a / 4、体積部の内力は f_b = Σ_e V_e p_e ∇N_b です。
// - この内力はエネルギー Σ_e V_e μ dev ε_e : dev ε_e + Σ_a (κ/2) V_a Θ_a² の勾配と一致するため、剛性は対称半正定値で、
//   CM03 の SolveLinearElasticStatic（PCG）でそのまま解けます。
//   K = Σ_e K_dev,e + Σ_a (κ / V_a) g_a g_aᵀ、g_a = Σ_{e∋a} (V_e / 4) ∇(tr ε_e)（tr ε_e の節点変位についての勾配）。
// - 一様なひずみでは全節点の Θ_a が tr ε に等しくなるため、標準の P1 と同じ結果になります（patch test）。
// - 体積部は節点の周囲のセルにまたがるため、K の非零の数は標準の P1 より多くなります。
//
// 失敗は AssembleLinearElasticStiffness と同じです（EmptyInput、IndexOutOfRange、NonFiniteInput、DegenerateElement、InvertedElement。
// m_Element はセルの添字。CSR の作成に失敗した場合は NonFiniteInput）。
namespace Raven::ph::continuum
{
[[nodiscard]] ContinuumResult<math::SparseMatrix<double>> AssembleAveragedNodalPressureStiffness(std::span<const math::DVec3> restPositions,
                                                                                                std::span<const TetCell> cells,
                                                                                                const LinearElasticMaterial& material);
}
