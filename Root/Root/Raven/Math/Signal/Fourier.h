#pragma once
#include <complex>
#include <concepts>
#include <span>
#include <vector>
namespace Raven::math
{
// 離散フーリエ変換です。符号と正規化は numpy.fft と同じで、
// 順変換 X[k] = Σₙ x[n]·e^(-2πi·kn/N)（正規化なし）、逆変換 x[n] = (1/N)·Σₖ X[k]·e^(+2πi·kn/N) です。
// 順変換してから逆変換すると、丸め誤差を除いて元の列に戻ります。

// 定義どおりの DFT（O(N²)）です。任意の長さに使えます。回転因子は kn mod N から計算し、大きな kn の角度誤差を避けます。
template<std::floating_point T>
[[nodiscard]] std::vector<std::complex<T>> Dft(std::span<const std::complex<T>> input);

// 逆 DFT（O(N²)）です。
template<std::floating_point T>
[[nodiscard]] std::vector<std::complex<T>> InverseDft(std::span<const std::complex<T>> input);

// 基数2の Cooley-Tukey FFT（O(N log N)）をその場で行います。長さは2の累乗（1 を含む）である必要があり、
// それ以外（0 を含む）では何もせず false を返します。回転因子は段ごとに std::polar で直接計算し、漸化式による誤差蓄積を避けます。
template<std::floating_point T>
bool Fft(std::span<std::complex<T>> data);

// 逆 FFT をその場で行います（1/N の正規化を含みます）。長さの条件は Fft と同じです。
template<std::floating_point T>
bool InverseFft(std::span<std::complex<T>> data);
}
#include "Raven/Math/Signal/Fourier.inl"
