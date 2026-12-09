#pragma once
#include <array>
#include <concepts>
#include <cmath>
#include <optional>
#include <algorithm>
#include <limits>
namespace Raven::math
{
template<std::floating_point T,std::size_t N>
using DenseMatrix=std::array<std::array<T,N>,N>;

// 正方行列の対角成分の和を返します。
template<std::floating_point T,std::size_t N> T Trace(const DenseMatrix<T,N>& a)
{
    T sum=0;
    for (std::size_t i=0;i<N;++i)
    {
        sum+=a[i][i];
    }
    return sum;
}
// 行列の Frobenius ノルムを hypot による累積で求めます。
template<std::floating_point T,std::size_t N> T FrobeniusNorm(const DenseMatrix<T,N>& a)
{
    T norm=0;
    for (const auto& row:a)
    {
        for (T value:row)
        {
            norm=std::hypot(norm,value);
        }
    }
    return norm;
}
template<std::floating_point T,std::size_t N> struct LUResult
{
    DenseMatrix<T,N> m_Factors;
    std::array<std::size_t,N> m_Permutation;
    int m_Sign=1;
};
// 部分ピボット付き LU 分解を行います。絶対ピボット許容値以下なら失敗します。
template<std::floating_point T,std::size_t N> std::optional<LUResult<T,N>> LUDecompose(DenseMatrix<T,N> a,T tolerance=0)
{
    if (tolerance<0 || std::isfinite(tolerance)==false)
    {
        return std::nullopt;
    }
    LUResult<T,N> result{};
    for (std::size_t i=0;i<N;++i)
    {
        result.m_Permutation[i]=i;
        for (T value:a[i])
        {
            if (std::isfinite(value)==false)
            {
                return std::nullopt;
            }
        }
    }
    for (std::size_t k=0;k<N;++k)
    {
        std::size_t pivot=k;
        for (std::size_t i=k+1;i<N;++i)
        {
            if (std::abs(a[i][k])>std::abs(a[pivot][k]))
            {
                pivot=i;
            }
        }
        if (std::abs(a[pivot][k])<=tolerance || std::isfinite(a[pivot][k])==false)
        {
            return std::nullopt;
        }
        if (pivot!=k)
        {
            std::swap(a[pivot],a[k]);
            std::swap(result.m_Permutation[pivot],result.m_Permutation[k]);
            result.m_Sign=-result.m_Sign;
        }
        for (std::size_t i=k+1;i<N;++i)
        {
            a[i][k]/=a[k][k];
            for (std::size_t j=k+1;j<N;++j)
            {
                a[i][j]=std::fma(-a[i][k],a[k][j],a[i][j]);
            }
        }
    }
    result.m_Factors=a;
    return result;
}
// LU 分解済み行列から前進・後退代入で連立方程式を解きます。
template<std::floating_point T,std::size_t N> std::optional<std::array<T,N>> LUSolve(const LUResult<T,N>& lu,const std::array<T,N>& b)
{
    std::array<T,N> x{};
    for (std::size_t i=0;i<N;++i)
    {
        if (lu.m_Permutation[i]>=N)
        {
            return std::nullopt;
        }
        x[i]=b[lu.m_Permutation[i]];
        for (std::size_t j=0;j<i;++j)
        {
            x[i]-=lu.m_Factors[i][j]*x[j];
        }
    }
    for (std::size_t i=N;i>0;)
    {
        --i;
        for (std::size_t j=i+1;j<N;++j)
        {
            x[i]-=lu.m_Factors[i][j]*x[j];
        }
        x[i]/=lu.m_Factors[i][i];
        if (std::isfinite(x[i])==false)
        {
            return std::nullopt;
        }
    }
    return x;
}
// 部分ピボット付き消去法で Ax=b を解きます。特異行列は nullopt です。
template<std::floating_point T,std::size_t N> std::optional<std::array<T,N>> GaussianElimination(const DenseMatrix<T,N>& a,const std::array<T,N>& b,T tolerance=0)
{
    const auto lu=LUDecompose(a,tolerance);
    if (lu.has_value()==false)
    {
        return std::nullopt;
    }
    return LUSolve(*lu,b);
}
// LU 分解から行列式を計算します。分解失敗時は nullopt です。
template<std::floating_point T,std::size_t N> std::optional<T> Determinant(const DenseMatrix<T,N>& a)
{
    const auto lu=LUDecompose(a);
    if (lu.has_value()==false)
    {
        return std::nullopt;
    }
    T value=T(lu->m_Sign);
    for (std::size_t i=0;i<N;++i)
    {
        value*=lu->m_Factors[i][i];
    }
    return value;
}
// 対称正定値行列を LL^T に分解します。非対称・非正定値は nullopt です。
template<std::floating_point T,std::size_t N> std::optional<DenseMatrix<T,N>> Cholesky(const DenseMatrix<T,N>& a)
{
    DenseMatrix<T,N> l{};
    for (std::size_t i=0;i<N;++i)
    {
        for (std::size_t j=0;j<=i;++j)
        {
            if (a[i][j]!=a[j][i] || std::isfinite(a[i][j])==false)
            {
                return std::nullopt;
            }
            T sum=a[i][j];
            for (std::size_t k=0;k<j;++k)
            {
                sum-=l[i][k]*l[j][k];
            }
            if (i==j)
            {
                if (sum<=0 || std::isfinite(sum)==false)
                {
                    return std::nullopt;
                }
                l[i][j]=std::sqrt(sum);
            }
            else
            {
                l[i][j]=sum/l[j][j];
            }
        }
    }
    return l;
}
}
