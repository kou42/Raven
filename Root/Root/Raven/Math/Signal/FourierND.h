#pragma once

#include "Raven/Math/Signal/FftPlan.h"

namespace Raven::math
{
// 軸は外側から内側へ並べます。stride は複素要素数で、行や面の余白を許します。
// 作業領域は max(軸長 + 軸の作業要素数) 個。逆変換は各軸で正規化します。
template<std::floating_point T>
bool FftND(std::span<std::complex<T>> data, std::span<const FftPlan<T>> axes,
    std::span<const std::size_t> strides, std::span<std::complex<T>> scratch,
    FftDirection direction = FftDirection::Forward, FftExecution execution = FftExecution::Scalar);

enum class StftWindow { Rectangular, Hann, Hamming };

template<std::floating_point T>
struct StftResult
{
    std::size_t m_FrameCount;
    std::size_t m_BinCount;
    std::vector<std::complex<T>> m_Bins;
};

// 先頭から hopSize ごとの完全なフレームだけを処理し、フレーム優先で片側スペクトルを返します。
// 窓は対称形で振幅補正を行いません。N=1 は窓の種類にかかわらず重み1です。
template<std::floating_point T>
[[nodiscard]] std::optional<StftResult<T>> Stft(std::span<const T> signal, const FftPlan<T>& plan,
    std::size_t hopSize, StftWindow window, FftExecution execution = FftExecution::Scalar);
}

#include "Raven/Math/Signal/FourierND.inl"
