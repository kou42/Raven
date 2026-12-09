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

// 台形則と Richardson 外挿による Romberg 積分。最大20段まで評価します。
template<class F,std::floating_point T> QuadratureResult<T> IntegrateRomberg(F&& f,T a,T b,T tolerance,unsigned levels=12)
{
    QuadratureResult<T> result;
    if (levels==0 || levels>20 || tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return result;
    }
    T row[20]{};
    row[0]=(b-a)*(f(a)+f(b))/2;
    result.m_Value=row[0];
    result.m_Evaluations=2;
    for (unsigned i=1;i<levels;++i)
    {
        const std::size_t n=std::size_t(1)<<i;
        const T h=(b-a)/T(n);
        T sum=0;
        for (std::size_t j=1;j<n;j+=2)
        {
            sum+=f(a+T(j)*h);
        }
        T old=row[0];
        row[0]=row[0]/2+h*sum;
        T factor=4;
        for (unsigned j=1;j<=i;++j)
        {
            const T next=row[j];
            row[j]=row[j-1]+(row[j-1]-old)/(factor-1);
            old=next;
            factor*=4;
        }
        const T error=std::abs(row[i]-result.m_Value);
        result={row[i],error,result.m_Evaluations+n/2,std::isfinite(error) && error<=tolerance};
        if (result.m_Converged || std::isfinite(row[i])==false)
        {
            break;
        }
    }
    return result;
}
// 半無限区間 [a,+∞) を変数変換し、端点を含まない Gauss 求積で評価します。
// 分割数倍増による経験的誤差推定であり、発散の厳密判定は行いません。
template<class F,std::floating_point T> QuadratureResult<T> IntegrateImproper(F&& f,T a,T tolerance,unsigned levels=12)
{
    QuadratureResult<T> result;
    if (levels==0 || levels>16 || tolerance<=0 || std::isfinite(tolerance)==false || std::isfinite(a)==false)
    {
        return result;
    }
    const auto transformed=[&](T t)
    {
        const T u=1-t;
        return f(a+t/u)/u/u;
    };
    for (unsigned i=0;i<levels;++i)
    {
        const unsigned n=1u<<i;
        T value=0;
        for (unsigned j=0;j<n;++j)
        {
            value+=IntegrateGaussLegendre(transformed,T(j)/T(n),T(j+1)/T(n),8);
        }
        const T error=i==0 ? std::numeric_limits<T>::infinity() : std::abs(value-result.m_Value);
        result={value,error,result.m_Evaluations+8*n,std::isfinite(error) && error<=tolerance};
        if (result.m_Converged || std::isfinite(value)==false)
        {
            break;
        }
    }
    return result;
}
// 7点 Gauss / 15点 Kronrod の埋め込み公式で有限区間を評価します。
template<class F,std::floating_point T> QuadratureResult<T> IntegrateGaussKronrod(F&& f,T a,T b,T tolerance)
{
    constexpr long double nodes[]={0.991455371120812639206854697526329L,0.949107912342758524526189684047851L,0.864864423359769072789712788640926L,0.741531185599394439863864773280788L,0.586087235467691130294144838258730L,0.405845151377397166906606412076961L,0.207784955007898467600689403773245L};
    constexpr long double weights[]={0.022935322010529224963732008058970L,0.063092092629978553290700663189204L,0.104790010322250183839876322541518L,0.140653259715525918745189590510238L,0.169004726639267902826583426598550L,0.190350578064785409913256402421014L,0.204432940075298892414161999234649L};
    constexpr long double gauss[]={0.129484966168869693270611432679082L,0.279705391489276667901467771423780L,0.381830050505118944950369775488975L};
    if (std::isfinite(a)==false || std::isfinite(b)==false || tolerance<=0 || std::isfinite(tolerance)==false)
    {
        return {};
    }
    const T mid=std::midpoint(a,b);
    const T half=b/2-a/2;
    const T center=f(mid);
    T k=center*T(0.209482141084727828012999174891714L);
    T g=center*T(0.417959183673469387755102040816327L);
    for (unsigned i=0;i<7;++i)
    {
        const T offset=half*T(nodes[i]);
        const T pair=f(mid-offset)+f(mid+offset);
        k+=T(weights[i])*pair;
        if (i%2==1)
        {
            g+=T(gauss[i/2])*pair;
        }
    }
    const T value=half*k;
    const T error=std::abs(half*(k-g));
    return {value,error,15,std::isfinite(value) && std::isfinite(error) && error<=tolerance};
}
}
