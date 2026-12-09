#pragma once
#include "Raven/Math/Calculus/Integration.h"
#include <algorithm>
#include <numeric>
namespace Raven::math
{
template<std::floating_point T> struct QuadratureResult
{
    T m_Value=0;
    T m_Error=std::numeric_limits<T>::infinity();
    std::size_t m_Evaluations=0;
    bool m_Converged=false;
};
// Gauss-Legendre 求積を行います。次数は2,3,5,8,16に対応します。
template<class F,std::floating_point T> T IntegrateGaussLegendre(F&& f,T a,T b,unsigned n)
{
    if ((n!=2 && n!=3 && n!=5 && n!=8 && n!=16) || std::isfinite(a)==false || std::isfinite(b)==false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    const T mid=std::midpoint(a,b);
    const T half=b/2-a/2;
    T sum=0;
    for (unsigned i=0;i<n;++i)
    {
        T x=std::cos(std::acos(T(-1))*(T(i)+T(0.75))/(T(n)+T(0.5)));
        T derivative=0;
        bool converged=false;
        for (unsigned j=0;j<64;++j)
        {
            T p=1;
            T q=x;
            for (unsigned k=2;k<=n;++k)
            {
                const T next=((2*T(k)-1)*x*q-(T(k)-1)*p)/T(k);
                p=q;
                q=next;
            }
            derivative=T(n)*(p-x*q)/(1-x*x);
            const T step=q/derivative;
            if (std::abs(step)<=4*std::numeric_limits<T>::epsilon())
            {
                converged=true;
                break;
            }
            x-=step;
        }
        if (converged==false)
        {
            return std::numeric_limits<T>::quiet_NaN();
        }
        sum+=2*f(mid+half*x)/((1-x*x)*derivative*derivative);
    }
    return half*sum;
}
// 複合 Simpson の分割数を倍増し、誤差を推定します。局所適応ではありません。
template<class F,std::floating_point T> QuadratureResult<T> IntegrateAdaptiveSimpson(F&& f,T a,T b,T tolerance,std::size_t maxEvaluations=100000)
{
    QuadratureResult<T> result;
    if (tolerance<=0 || std::isfinite(tolerance)==false || maxEvaluations<3)
    {
        return result;
    }
    T previous=IntegrateSimpson(f,a,b,2);
    result.m_Value=previous;
    result.m_Evaluations=3;
    // 既存複合公式は各パネルで3回評価するため、その回数を計上する。
    for (std::size_t n=4;n<=maxEvaluations/2;n*=2)
    {
        const std::size_t cost=n/2*3;
        if (cost>maxEvaluations-result.m_Evaluations)
        {
            break;
        }
        const T current=IntegrateSimpson(f,a,b,n);
        const T error=std::abs(current-previous)/15;
        result={current+(current-previous)/15,error,result.m_Evaluations+cost,std::isfinite(error) && error<=tolerance};
        if (result.m_Converged || std::isfinite(current)==false)
        {
            break;
        }
        previous=current;
    }
    return result;
}
// 長方形領域の二重積分を中点則で評価します。
template<class F,std::floating_point T> T IntegrateDouble(F&& f,T a,T b,T c,T d,std::size_t n)
{
    return IntegrateMidpoint([&](T x){return IntegrateMidpoint([&](T y){return f(x,y);},c,d,n);},a,b,n);
}
// 直方体領域の三重積分を中点則で評価します。
template<class F,std::floating_point T> T IntegrateTriple(F&& f,T a,T b,T c,T d,T e,T g,std::size_t n)
{
    return IntegrateMidpoint([&](T x){return IntegrateDouble([&](T y,T z){return f(x,y,z);},c,d,e,g,n);},a,b,n);
}
}
