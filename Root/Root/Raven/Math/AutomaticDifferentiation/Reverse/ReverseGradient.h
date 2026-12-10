#pragma once
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseOperators.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 逆モード勾配の結果です。m_IsValid が false の場合（f が無効なハンドルを返した場合など）、値は NaN、勾配は0です。
template<std::floating_point T, std::size_t N> struct ReverseGradientResult
{
    T m_Value = std::numeric_limits<T>::quiet_NaN();
    DenseVector<T, N> m_Gradient{};
    std::size_t m_NodeCount = 0;
    bool m_IsValid = false;
};

// 逆モード自動微分で勾配を求めます。f は std::array<Variable<T>,N> を受け取り Variable<T> を返します。
// 入力次元 N に依らず、f の1回の評価と1回の逆伝播で全成分が求まります。
// tape は呼び出しの最初に Clear() されるため、それ以前の Variable は無効になります。同じ tape を使い回すと確保済み容量を再利用できます。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] ReverseGradientResult<T, N> ReverseGradient(Tape<T>& tape, F&& f, const DenseVector<T, N>& x);

// 一時的な Tape を内部で作る簡易版です。呼び出しのたびにノード領域を確保します。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] ReverseGradientResult<T, N> ReverseGradient(F&& f, const DenseVector<T, N>& x);
}
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseGradient.inl"
