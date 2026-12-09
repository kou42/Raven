#pragma once
#include <concepts>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <array>
#include <algorithm>
namespace Raven::math
{
template<std::floating_point T> struct RootResult
{
    T m_Value=std::numeric_limits<T>::quiet_NaN();
    T m_Residual=std::numeric_limits<T>::infinity();
    std::size_t m_Iterations=0;
    bool m_Converged=false;
};
// 一次方程式の一意な有限実根を返します。
template<std::floating_point T> std::optional<T> SolveLinear(T a,T b)
{
    if (a==0 || std::isfinite(a)==false || std::isfinite(b)==false || std::isfinite(-b/a)==false)
    {
        return std::nullopt;
    }
    return -b/a;
}
// 二次方程式の実根を返します。重根は2要素に同じ値を格納します。
template<std::floating_point T> std::optional<std::array<T,2>> SolveQuadratic(T a,T b,T c)
{
    const T scale=std::max({std::abs(a),std::abs(b),std::abs(c)});
    if (a==0 || scale==0 || std::isfinite(scale)==false)
    {
        return std::nullopt;
    }
    a/=scale;
    b/=scale;
    c/=scale;
    const T d=std::fma(b,b,-4*a*c);
    if (d<0 || std::isfinite(d)==false || a==0)
    {
        return std::nullopt;
    }
    const T q=-(b+std::copysign(std::sqrt(d),b))/2;
    const T x=q==0 ? -b/(2*a) : q/a;
    const T y=q==0 ? x : c/q;
    if (std::isfinite(x)==false || std::isfinite(y)==false)
    {
        return std::nullopt;
    }
    return std::array<T,2>{std::min(x,y),std::max(x,y)};
}
// 符号変化区間を二分し、残差または区間幅が許容値以下なら収束とします。
template<class F,std::floating_point T> RootResult<T> Bisection(F&& f,T a,T b,T tolerance,std::size_t limit=128)
{
    RootResult<T> result;
    if (a>b || tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T fa=f(a);
    const T fb=f(b);
    if (std::isfinite(fa)==false || std::isfinite(fb)==false)
    {
        return result;
    }
    if (fa==0 || fb==0)
    {
        return {fa==0?a:b,0,0,true};
    }
    if (std::signbit(fa)==std::signbit(fb))
    {
        return result;
    }
    for (std::size_t i=0;i<limit;++i)
    {
        const T x=std::midpoint(a,b);
        const T fx=f(x);
        if (std::isfinite(fx)==false)
        {
            break;
        }
        result={x,std::abs(fx),i+1,std::abs(fx)<=tolerance || b-a<=tolerance};
        if (result.m_Converged || x==a || x==b)
        {
            break;
        }
        if (std::signbit(fx)==std::signbit(fa))
        {
            a=x;
            fa=fx;
        }
        else
        {
            b=x;
        }
    }
    return result;
}
// 解析導関数を使う Newton 法です。残差で収束を判定します。
template<class F,class D,std::floating_point T> RootResult<T> NewtonRaphson(F&& f,D&& df,T x,T tolerance,std::size_t limit=64)
{
    RootResult<T> result;
    if (tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    for (std::size_t i=0;i<limit;++i)
    {
        const T y=f(x);
        if (std::isfinite(y)==false)
        {
            break;
        }
        result={x,std::abs(y),i+1,std::abs(y)<=tolerance};
        if (result.m_Converged)
        {
            break;
        }
        const T d=df(x);
        if (d==0 || std::isfinite(d)==false)
        {
            break;
        }
        const T next=x-y/d;
        if (next==x || std::isfinite(next)==false)
        {
            break;
        }
        x=next;
    }
    return result;
}

// 割線法で実根を探索します。初期値2点を指定し、残差で収束判定します。
template<class F,std::floating_point T> RootResult<T> SecantMethod(F&& f,T a,T b,T tolerance,std::size_t limit=128)
{
    RootResult<T> result;
    if (tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T fa=f(a);
    for (std::size_t i=0;i<limit;++i)
    {
        const T fb=f(b);
        if (std::isfinite(fa)==false || std::isfinite(fb)==false)
        {
            break;
        }
        result={b,std::abs(fb),i+1,std::abs(fb)<=tolerance};
        if (result.m_Converged || fb==fa)
        {
            break;
        }
        const T next=b-fb/(fb-fa)*(b-a);
        if (std::isfinite(next)==false || next==b)
        {
            break;
        }
        a=b;
        fa=fb;
        b=next;
    }
    return result;
}
// 符号変化区間を維持する古典的な Regula Falsi 法です。
template<class F,std::floating_point T> RootResult<T> RegulaFalsi(F&& f,T a,T b,T tolerance,std::size_t limit=128)
{
    RootResult<T> result;
    if (a>b || tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T fa=f(a);
    T fb=f(b);
    if (std::isfinite(fa)==false || std::isfinite(fb)==false)
    {
        return result;
    }
    if (fa==0 || fb==0)
    {
        return {fa==0?a:b,0,0,true};
    }
    if (std::signbit(fa)==std::signbit(fb))
    {
        return result;
    }
    for (std::size_t i=0;i<limit;++i)
    {
        const T scale=std::max(std::abs(fa),std::abs(fb));
        const T u=std::abs(fa)/scale;
        const T v=std::abs(fb)/scale;
        const T x=std::lerp(a,b,u/(u+v));
        const T fx=f(x);
        if (std::isfinite(fx)==false)
        {
            break;
        }
        result={x,std::abs(fx),i+1,std::abs(fx)<=tolerance};
        if (result.m_Converged || x==a || x==b)
        {
            break;
        }
        if (std::signbit(fx)==std::signbit(fa))
        {
            a=x;
            fa=fx;
        }
        else
        {
            b=x;
            fb=fx;
        }
    }
    return result;
}
// 一階・二階導関数を用いる Halley 法です。分母が零なら非収束を返します。
template<class F,class D,class DD,std::floating_point T> RootResult<T> HalleyMethod(F&& f,D&& df,DD&& ddf,T x,T tolerance,std::size_t limit=64)
{
    RootResult<T> result;
    if (tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    for (std::size_t i=0;i<limit;++i)
    {
        const T y=f(x);
        if (std::isfinite(y)==false)
        {
            break;
        }
        result={x,std::abs(y),i+1,std::abs(y)<=tolerance};
        if (result.m_Converged)
        {
            break;
        }
        const T d=df(x);
        const T dd=ddf(x);
        if (d==0 || std::isfinite(d)==false || std::isfinite(dd)==false)
        {
            break;
        }
        const T step=y/d;
        const T denominator=1-step*(dd/d)/2;
        if (denominator==0 || std::isfinite(denominator)==false)
        {
            break;
        }
        const T next=x-step/denominator;
        if (next==x || std::isfinite(next)==false)
        {
            break;
        }
        x=next;
    }
    return result;
}
// Newton 法の候補が区間中央部を外れる場合は二分法に切り替えます。
template<class F,class D,std::floating_point T> RootResult<T> SafeguardedNewton(F&& f,D&& df,T a,T b,T tolerance,std::size_t limit=128)
{
    RootResult<T> result;
    if (a>b || tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T fa=f(a);
    const T fb=f(b);
    if (std::isfinite(fa)==false || std::isfinite(fb)==false)
    {
        return result;
    }
    if (fa==0 || fb==0)
    {
        return {fa==0?a:b,0,0,true};
    }
    if (std::signbit(fa)==std::signbit(fb))
    {
        return result;
    }
    T x=std::midpoint(a,b);
    for (std::size_t i=0;i<limit;++i)
    {
        const T y=f(x);
        if (std::isfinite(y)==false)
        {
            break;
        }
        result={x,std::abs(y),i+1,std::abs(y)<=tolerance || b-a<=tolerance};
        if (result.m_Converged)
        {
            break;
        }
        if (std::signbit(y)==std::signbit(fa))
        {
            a=x;
            fa=y;
        }
        else
        {
            b=x;
        }
        const T d=df(x);
        const T candidate=d==0 ? std::numeric_limits<T>::quiet_NaN() : x-y/d;
        const T left=std::lerp(a,b,T(0.1));
        const T right=std::lerp(a,b,T(0.9));
        const T next=std::isfinite(candidate) && candidate>left && candidate<right ? candidate : std::midpoint(a,b);
        if (next==x)
        {
            break;
        }
        x=next;
    }
    return result;
}
}
