#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
namespace Raven::math
{
// 単回帰 y ≈ m_Slope·x + m_Intercept の結果です。m_RSquared は決定係数 1 - SS_res/SS_tot です（y が定数なら 1）。
template<std::floating_point T>
struct LinearRegressionResult
{
    T m_Slope = 0;
    T m_Intercept = 0;
    T m_RSquared = 0;
};

// 最小二乗法による単回帰です。平均を引いた偏差で計算するため、x が大きなオフセットを持っても桁落ちしにくくなります。
// 要素数の不一致、n < 2、x の分散が 0（傾きが定まらない）の場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<LinearRegressionResult<T>> LinearRegression(std::span<const T> x, std::span<const T> y);

// 最小二乗法による多項式回帰 y ≈ c₀ + c₁x + ... + c_D x^D です。係数を次数の昇順で返します。
// 各データ行 (1, x, ..., x^D) を Givens 回転で上三角行列 R へ逐次取り込む QR 分解で解き、正規方程式による条件数の二乗化を避けます。
// 作業領域は (D+1)×(D+1) 固定で、データ数に比例した確保をしません。
// 要素数の不一致、データ数 <= D、|R_ii| が tolerance 以下（列が一次従属、相異なる x が D+1 個未満など）の場合は nullopt です。
// tolerance が負の場合は (D+1)·ε·max|R_ii| を使います。x の範囲が広く次数が高いと条件が悪くなるため、x を正規化してから使ってください。
template<std::size_t Degree, std::floating_point T>
[[nodiscard]] std::optional<DenseVector<T, Degree + 1>> PolynomialRegression(std::span<const T> x, std::span<const T> y, T tolerance = -1);
}
#include "Raven/Math/Statistics/Regression.inl"
