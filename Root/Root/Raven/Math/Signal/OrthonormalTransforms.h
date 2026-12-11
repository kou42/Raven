#pragma once

#include "Raven/Math/Signal/FftPlan.h"

namespace Raven::math
{
// 長さは2の累乗です。係数順は DC、粗い詳細、細かい詳細。作業領域は入力と別の N 要素です。
// 範囲外の演算結果は false を返し、それまでに成功した段は保持します。
template<std::floating_point T>
bool HaarTransform(std::span<T> data, std::span<T> scratch);

template<std::floating_point T>
bool InverseHaarTransform(std::span<T> data, std::span<T> scratch);

// 直交正規化 DCT-II とその逆（直交正規化 DCT-III）。任意の正の長さを扱います。
// 2N の偶対称拡張に対する FFT 計画と位相を再利用します。
template<std::floating_point T>
class DctPlan
{
public:
    [[nodiscard]] static std::optional<DctPlan> Create(std::size_t size);
    [[nodiscard]] std::size_t GetSize() const;
    [[nodiscard]] std::size_t GetScratchSize() const;

    // 呼び出し側の作業領域は data と別領域。非有限入力または非有限の結果は false です。
    bool Execute(std::span<T> data, std::span<std::complex<T>> scratch,
        FftDirection direction = FftDirection::Forward, FftExecution execution = FftExecution::Scalar) const;

private:
    DctPlan(FftPlan<T> fft, std::vector<std::complex<T>> phases);
    FftPlan<T> m_Fft;
    std::vector<std::complex<T>> m_Phases;
};
}

#include "Raven/Math/Signal/OrthonormalTransforms.inl"
