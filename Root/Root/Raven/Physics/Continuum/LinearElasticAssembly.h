#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 5（Continuum）CM03: 全体剛性と荷重の組立です（Raven_Continuum_CM00_Baseline.md §6）。
//
// 責務: 節点の静止位置と四面体セルから、CM02 の要素剛性を全体の CSR 行列へ足し込み、体積力の一致荷重を作ります。
// 境界条件と求解は LinearElasticStatic.h が扱います。
//
// 規約:
// - 入力の点とセルは呼出側所有で、関数の実行中だけ借用します（保持しません）。Geometry の TetMesh には依存しません（Baseline §1）。
// - 全体の自由度は節点順で、節点 i の x、y、z が 3i、3i + 1、3i + 2 です（Baseline §3）。
// - 材料は全セルで 1 種類です。セルごとの材料は CM03 の範囲外です。
// - 失敗時の m_Element はセルの添字（入力 cells 上の位置）です。
namespace Raven::ph::continuum
{
using TetCell = std::array<std::uint32_t, 4>;

// 全体剛性 K（3n × 3n、CSR）を組みます。n は restPositions の長さです。
// どのセルにも属さない節点の行・列はすべてゼロです（その節点は全自由度を拘束しないと系が特異になります。CM03 の求解で検出）。
// 失敗:
// - 点またはセルが空なら EmptyInput。
// - セルの節点番号が n 以上なら IndexOutOfRange（m_Element はセルの添字）。
// - 要素の構築に失敗したセルは、その状態（NonFiniteInput、DegenerateElement、InvertedElement）で m_Element はセルの添字。
// - CSR の作成に失敗した場合（成分の加算が溢れるなど）は NonFiniteInput。
[[nodiscard]] ContinuumResult<math::SparseMatrix<double>> AssembleLinearElasticStiffness(std::span<const math::DVec3> restPositions,
                                                                                       std::span<const TetCell> cells,
                                                                                       const LinearElasticMaterial& material);

// 体積力（単位体積あたりの力、セルごとに一定）の一致荷重（3n）です。P1 では ∫N_a dV = V / 4 なので、各セルの V b / 4 を 4 節点に配ります。
// 失敗: 長さの不一致は InvalidArgument、非有限の体積力は NonFiniteInput（m_Element はセルの添字）、その他は上と同じです。
[[nodiscard]] ContinuumResult<std::vector<double>> AssembleBodyForceLoad(std::span<const math::DVec3> restPositions,
                                                                       std::span<const TetCell> cells,
                                                                       std::span<const math::DVec3> cellBodyForces);
}
