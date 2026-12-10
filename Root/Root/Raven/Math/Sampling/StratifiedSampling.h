#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Random/RandomEngine.h"
#include <concepts>
#include <cstddef>
#include <vector>
namespace Raven::math
{
// [0,1) / [0,1)² を等分した層（stratum）ごとに1点ずつ置くサンプリングです。
// 各層に必ず1点入るため、一様乱数より点の偏り（クラスタや空白）が少なくなります。
// 返す順は1次元では層の昇順、2次元では行優先（y の層ごとに x の層が昇順）です。

// 各層の中心 (i + 0.5)/count です（決定的）。count == 0 は空を返します。
template<std::floating_point T>
[[nodiscard]] std::vector<T> StratifiedSamples1D(std::size_t count);

// 各層の中心 ((i + 0.5)/countX, (j + 0.5)/countY) です（決定的）。
template<std::floating_point T>
[[nodiscard]] std::vector<DenseVector<T, 2>> StratifiedSamples2D(std::size_t countX, std::size_t countY);

// 各層内の一様乱数位置 (i + u)/count です（Jittered）。層ごとに一様乱数を1個消費します。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::vector<T> JitteredSamples1D(E& engine, std::size_t count);

// 各層内の一様乱数位置です。層ごとに x, y の順で一様乱数を2個消費します。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::vector<DenseVector<T, 2>> JitteredSamples2D(E& engine, std::size_t countX, std::size_t countY);
}
#include "Raven/Math/Sampling/StratifiedSampling.inl"
