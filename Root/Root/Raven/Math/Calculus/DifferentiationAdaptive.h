#pragma once
#include "Raven/Math/Calculus/Differentiation.h"
#include <algorithm>
#include <complex>
namespace Raven::math
{
template<std::floating_point T> struct DerivativeResult
{
    T m_Value=std::numeric_limits<T>::quiet_NaN();
    T m_Error=std::numeric_limits<T>::infinity();
    std::size_t m_Iterations=0;
    bool m_Converged=false;
};
// 中心差分用の初期刻み幅を推定します。
template<std::floating_point T> T DerivativeStep(T x)
{
    return std::cbrt(std::numeric_limits<T>::epsilon())*std::max(T(1),std::abs(x));
}
// 刻み幅を半減した2つの近似値から Richardson 外挿を行います。
template<std::floating_point T> T RichardsonExtrapolation(T coarse,T fine,unsigned order)
{
    return fine+(fine-coarse)/(std::exp2(T(order))-1);
}
// 中心差分を反復し、絶対誤差推定値が許容値以下なら収束とします。
template<class F,std::floating_point T> DerivativeResult<T> DifferentiateAdaptive(F&& f,T x,T tolerance,std::size_t limit=16)
{
    DerivativeResult<T> result;
    if (tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T h=DerivativeStep(x);
    T coarse=DifferentiateCentral(f,x,h);
    for (std::size_t i=0;i<limit;++i)
    {
        h/=2;
        const T fine=DifferentiateCentral(f,x,h);
        const T value=RichardsonExtrapolation(coarse,fine,2);
        const T error=std::abs(value-fine);
        if (std::isfinite(error)==false || error>result.m_Error)
        {
            break;
        }
        result={value,error,i+1,error<=tolerance};
        if (result.m_Converged)
        {
            break;
        }
        coarse=fine;
    }
    return result;
}
// 実軸上で実数値を取る解析関数の複素ステップ微分です。
template<class F,std::floating_point T> T DifferentiateComplexStep(F&& f,T x,T h)
{
    if (h<=0 || std::isfinite(h)==false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return std::imag(f(std::complex<T>(x,h)))/h;
}
}
