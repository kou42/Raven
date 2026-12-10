#pragma once
#include "Raven/Math/Calculus/Differentiation.h"
#include <algorithm>
#include <complex>
namespace Raven::math
{
// 適応数値微分の結果です。
// m_Error は隣接する外挿値の差による経験的な推定値であり、厳密な誤差上限ではありません。
template<std::floating_point T> struct DerivativeResult
{
    T m_Value = std::numeric_limits<T>::quiet_NaN();
    T m_Error = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    bool m_Converged = false;
};

// 中心差分用の初期刻み幅を推定します。
// 打ち切り誤差 O(h²) と丸め誤差 O(ε/h) の釣り合う h ≈ ε^(1/3)·max(1,|x|) を用います。
template<std::floating_point T>
[[nodiscard]] T DerivativeStep(T x);

// 刻み幅を半減した2つの近似値から Richardson 外挿を行います。
// order は coarse / fine の誤差の主要項の次数です（中心差分なら2）。
template<std::floating_point T>
[[nodiscard]] T RichardsonExtrapolation(T coarse, T fine, unsigned order);

// 中心差分を反復し、絶対誤差推定値が許容値以下なら収束とします。
// 誤差推定値が増加に転じた時点で丸め誤差が支配的と判断して打ち切り、それまでの最良値を返します。
// limit は刻み幅を半減する最大回数です。f の評価回数は 2·(limit+1) 回以下です。
template<class F, std::floating_point T>
[[nodiscard]] DerivativeResult<T> DifferentiateAdaptive(F&& f, T x, T tolerance, std::size_t limit = 16);

// 実軸上で実数値を取る解析関数の複素ステップ微分です。
// 差の打ち消しが起きないため h を極小（例: 1e-20）にできますが、
// f が std::complex<T> を受け取り、解析的に評価できることが前提です。abs や比較を含む関数には使えません。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateComplexStep(F&& f, T x, T h);
}
#include "Raven/Math/Calculus/DifferentiationAdaptive.inl"
