#pragma once

#include "Raven/Math/Signal/Fourier.h"

#include <optional>

namespace Raven::math
{
enum class FftDirection { Forward, Inverse };
enum class FftExecution { Scalar, Simd };

template<std::floating_point T>
class FftPlan
{
public:
    // 基数2は回転因子と並べ替えを再利用し、その他の長さには Bluestein を用います。
    [[nodiscard]] static std::optional<FftPlan> Create(std::size_t size);
    [[nodiscard]] std::size_t GetSize() const;
    [[nodiscard]] std::size_t GetScratchSize() const;
    [[nodiscard]] static constexpr bool HasSimd();

    // 変換と作業領域は別領域です。逆変換だけを 1/N で正規化します。
    bool Execute(std::span<std::complex<T>> data, std::span<std::complex<T>> scratch,
        FftDirection direction = FftDirection::Forward, FftExecution execution = FftExecution::Scalar) const;

    // 実数スペクトルは DC から始まる floor(N/2)+1 個の複素数。作業領域は N+GetScratchSize() 要素。
    // 入力、出力、作業領域は互いに独立させます。逆変換は DC と存在する Nyquist の虚部にゼロを要求します。
    bool ExecuteReal(std::span<const T> input, std::span<std::complex<T>> output,
        std::span<std::complex<T>> scratch, FftExecution execution = FftExecution::Scalar) const;
    bool ExecuteInverseReal(std::span<const std::complex<T>> input, std::span<T> output,
        std::span<std::complex<T>> scratch, FftExecution execution = FftExecution::Scalar) const;

private:
    FftPlan() = default;
    void Radix2(std::span<std::complex<T>> data, FftExecution execution) const;
    void Forward(std::span<std::complex<T>> data, std::span<std::complex<T>> scratch, FftExecution execution) const;

    std::size_t m_Size = 0;
    std::vector<std::size_t> m_BitReverse;
    std::vector<std::complex<T>> m_Twiddles;
    std::vector<std::complex<T>> m_Chirp;
    std::vector<std::complex<T>> m_Kernel;
};
}

#include "Raven/Math/Signal/FftPlan.inl"
