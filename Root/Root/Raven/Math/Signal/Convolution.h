#pragma once
#include <concepts>
#include <span>
#include <vector>
namespace Raven::math
{
// 離散畳み込み・相互相関です（直接計算、O(n·m)）。長い信号には FFT を使った高速化が有効ですが、ここでは誤差の小さい直接法のみ提供します。
// どちらかが空なら空を返します。

// full 畳み込み (a * b)[k] = Σᵢ a[i]·b[k - i]、長さ n + m - 1 です（numpy.convolve(a, b, 'full') と同じ定義）。交換則が成り立ちます。
template<std::floating_point T>
[[nodiscard]] std::vector<T> Convolve(std::span<const T> a, std::span<const T> b);

// full 相互相関です。長さ n + m - 1 で、添字 k はラグ k - (m - 1) に対応し、c[k] = Σᵢ a[i + k - (m - 1)]·b[i] です
// （numpy.correlate(a, b, 'full') と同じ定義）。b を反転した畳み込みと一致します。
template<std::floating_point T>
[[nodiscard]] std::vector<T> CrossCorrelate(std::span<const T> a, std::span<const T> b);
}
#include "Raven/Math/Signal/Convolution.inl"
