#pragma once
#include <concepts>
#include <span>
#include <vector>
namespace Raven::math
{
// 1次の IIR ローパスフィルタ y[n] = y[n-1] + α(x[n] - y[n-1]) です（指数平滑と同じ形）。
// α ∈ (0, 1]。α が範囲外または NaN の場合は 1（フィルタなし）として扱います。初期出力は 0 で、Reset で変更できます。
template<std::floating_point T>
class LowPassFilter
{
public:
    explicit LowPassFilter(T alpha);

    // RC 回路の後退 Euler 離散化 α = Δt / (RC + Δt)、RC = 1/(2π·cutoff)、Δt = 1/sampleRate で α を決めます。
    // cutoff または sampleRate が正でない場合は α = 1 です。
    [[nodiscard]] static LowPassFilter FromCutoff(T cutoffFrequency, T sampleRate);

    T Process(T input);
    void Reset(T output = 0);

    [[nodiscard]] T GetAlpha() const noexcept;

private:
    T m_Alpha = 1;
    T m_Output = 0;
};

// 1次の IIR ハイパスフィルタ y[n] = α(y[n-1] + x[n] - x[n-1]) です（RC ハイパス回路の離散化）。
// α ∈ [0, 1)。直流成分（一定入力）は時間とともに 0 へ減衰します。α が範囲外または NaN の場合は 0（出力は常に 0）として扱います。
template<std::floating_point T>
class HighPassFilter
{
public:
    explicit HighPassFilter(T alpha);

    // α = RC / (RC + Δt)、RC = 1/(2π·cutoff)、Δt = 1/sampleRate です。cutoff または sampleRate が正でない場合は α = 0 です。
    [[nodiscard]] static HighPassFilter FromCutoff(T cutoffFrequency, T sampleRate);

    T Process(T input);
    // 内部状態を 0 に戻します（最初の入力をステップ入力として扱います）。
    void Reset();

    [[nodiscard]] T GetAlpha() const noexcept;

private:
    T m_Alpha = 0;
    T m_PreviousInput = 0;
    T m_PreviousOutput = 0;
};

// 標準偏差 sigma のガウスカーネル（長さ 2·radius + 1、総和 1 に正規化）です。
// radius が負の場合は ceil(3·sigma) を使います（±3σ の外側の重みは全体の約 0.27%）。sigma が正の有限値でない場合は空を返します。
template<std::floating_point T>
[[nodiscard]] std::vector<T> GaussianKernel(T sigma, int radius = -1);

// ガウスフィルタ（GaussianKernel との畳み込み）です。出力は入力と同じ長さで、範囲外は端の値を繰り返す（clamp）扱いです。
// 境界を 0 埋めにしないのは、端で値が 0 側へ引き込まれるのを防ぐためです。カーネルが空なら入力のコピーを返します。
template<std::floating_point T>
[[nodiscard]] std::vector<T> GaussianFilter(std::span<const T> input, T sigma, int radius = -1);
}
#include "Raven/Math/Signal/Filter.inl"
