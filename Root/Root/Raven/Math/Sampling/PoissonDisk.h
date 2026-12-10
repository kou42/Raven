#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Random/RandomEngine.h"
#include <concepts>
#include <cstddef>
#include <vector>
namespace Raven::math
{
// 矩形 [0, width) × [0, height) 内の2次元 Poisson Disk サンプリングです（Bridson, "Fast Poisson Disk Sampling in Arbitrary Dimensions", 2007）。
// 返す点どうしの距離はすべて minDistance 以上です。各アクティブ点の周り [r, 2r) の円環から最大 attempts 個の候補を試し、
// 置けなければその点をアクティブ集合から外します。セル幅 r/√2 の格子で近傍判定を O(1) にします。
// 最初の点を含め、エンジンからの消費列が固定のため同じ Seed で同じ点集合になります。
// width / height / minDistance が正の有限値でない場合や、格子のセル数が maxGridCells を超える場合は空を返します
// （極端に小さい minDistance で巨大な配列を確保しないための上限です）。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::vector<DenseVector<T, 2>> PoissonDiskSample2D(E& engine, T width, T height, T minDistance, std::size_t attempts = 30, std::size_t maxGridCells = std::size_t{1} << 24);
}
#include "Raven/Math/Sampling/PoissonDisk.inl"
