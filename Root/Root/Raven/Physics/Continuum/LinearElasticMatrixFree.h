#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Math/MathVector.h"
#include <cstddef>
#include <span>
#include <vector>

// Continuum Advanced Candidates CA05: 組立なしの線形弾性の剛性作用です（Raven_Continuum_CA00_Baseline.md CA05）。
//
// 責務: K（CM03 の AssembleLinearElasticStiffness と同じ行列）を CSR に組まずに、y = K x を要素ごとの内力
// f_e = V σ(ε(x_e)) ∇N（CM02 の ComputeElementInternalForce）の和として求めます。CA01 (b) で、組立時間の 81〜90% が
// COO の並べ替えと CSR 化（FromCOO）だったことが動機です（Roadmap §15）。
//
// 規約:
// - Math の MatrixFreeOperator（GetSize、Apply）を満たし、SolveMatrixFreePCG などにそのまま渡せます。
// - 構築時にセルと要素の不変量（静止体積と形状関数の勾配）と K の対角を保持します。入力の点とセルは構築後に参照しません。
// - 自由度の並びは CM03 と同じ（節点 i の x、y、z が 3i、3i + 1、3i + 2）。
// - 同じ入力に対する Apply の結果は、CSR の Apply と丸め誤差の範囲で一致します（足し込みの順序が異なるため、ビット一致はしません）。
namespace Raven::ph::continuum
{
class LinearElasticStiffnessOperator
{
public:
    // 失敗は AssembleLinearElasticStiffness と同じです（EmptyInput、IndexOutOfRange、NonFiniteInput、DegenerateElement、
    // InvertedElement。m_Element はセルの添字）。
    [[nodiscard]] static ContinuumResult<LinearElasticStiffnessOperator> Build(std::span<const math::DVec3> restPositions,
                                                                             std::span<const TetCell> cells,
                                                                             const LinearElasticMaterial& material);

    // 行列の次元 3n です。
    [[nodiscard]] std::size_t GetSize() const;

    // output = K input です。長さが 3n でない場合、または input と output が同じ領域の場合は false を返し、output を変更しません。
    [[nodiscard]] bool Apply(std::span<const double> input, std::span<double> output) const;

    // K の対角（3n）です。Jacobi 前処理に使います。長さが 3n でなければ false です。
    [[nodiscard]] bool GetDiagonal(std::span<double> diagonal) const;

    // 保持している配列の容量の合計（バイト）です。
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    LinearElasticStiffnessOperator() = default;

    std::size_t m_DofCount = 0;
    LinearElasticMaterial m_Material{};
    std::vector<TetCell> m_Cells;
    std::vector<LinearTetElement> m_Elements;
    std::vector<double> m_Diagonal;
};
}
