#pragma once

#include "Raven/Math/Numerical/Optimization/LargeScaleOptimization.h"

#include <optional>
#include <span>
#include <vector>

namespace Raven::math
{
// 固定の対角による変数 scaling（前処理 M = diag(m)）です（Phase 3 Advanced Candidates、LA03）。
// DynamicPreconditioner を満たし、MinimizePreconditionedLBFGS・MinimizePreconditionedNewtonCG・
// MinimizePreconditionedTrustRegionNewtonCG に渡せます。
// - mᵢ は変数 xᵢ の「曲率の目安」（Hessian 対角の大きさなど）です。変数 xᵢ を cᵢ 倍で表した問題では mᵢ = 1 / cᵢ² が、
//   変数変換で元のスケールに戻すことに当たります。
// - Apply は x に依存しません。現在点に応じて変える対角（CVT のセル質量など）は、DynamicPreconditioner を満たす型を呼出側で作ってください。
// - 生成時に逆数を保持するため、Apply は割当をしません。
template<std::floating_point T>
class DiagonalScaling
{
public:
    // diagonal の全成分が正の有限値で、逆数も有限な場合だけ値を返します。空の対角は受け付けません。
    [[nodiscard]] static std::optional<DiagonalScaling> FromDiagonal(std::span<const T> diagonal);

    // output に M⁻¹·residual（成分ごとに residual / mᵢ）を書きます。residual・output の長さが対角と異なれば false です。
    [[nodiscard]] bool Apply(std::span<const T> x, std::span<const T> residual, std::span<T> output) const;

    [[nodiscard]] std::size_t GetSize() const;

private:
    std::vector<T> m_InverseDiagonal;
};
}

#include "Raven/Math/Numerical/Optimization/DiagonalScaling.inl"
