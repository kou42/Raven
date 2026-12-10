#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
namespace Raven::math
{
// [0,1)² の一様な2次元乱数 u を、図形上の点へ写す関数群です（Pharr, Jakob, Humphreys, "Physically Based Rendering", 4th ed., A.5）。
// 乱数を引数で受け取るのは、一様乱数だけでなく Halton / Sobol などの低食い違い点列もそのまま使えるようにするためです。
// 半球は +Z 軸周り（z >= 0）、球面・半球の方向は単位ベクトルです。ワールド空間の法線へ向ける回転は呼び出し側の責務です。
// 各 Pdf 関数は対応する Sample 関数の確率密度で、面積測度（円板・三角形）または立体角測度（球面・半球）です。

// 単位円板上の一様分布です。Shirley-Chiu の同心写像で、u の近傍関係（低食い違い性）を保ちます。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 2> SampleUniformDisk(const DenseVector<T, 2>& u);

// 単位円板の面積測度の確率密度 1/π です。
template<std::floating_point T>
[[nodiscard]] T PdfUniformDisk();

// 単位球面上の一様分布です。z = 1 - 2u₀、φ = 2πu₁（Archimedes の帽子定理により z の一様分布で面積が一様）。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> SampleUniformSphere(const DenseVector<T, 2>& u);

// 単位球面の立体角測度の確率密度 1/(4π) です。
template<std::floating_point T>
[[nodiscard]] T PdfUniformSphere();

// +Z 半球上の一様分布です。z = u₀、φ = 2πu₁。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> SampleUniformHemisphere(const DenseVector<T, 2>& u);

// 半球の立体角測度の確率密度 1/(2π) です。
template<std::floating_point T>
[[nodiscard]] T PdfUniformHemisphere();

// +Z 半球上の cos 重み付き分布です（Malley の方法: 円板の一様点を半球へ持ち上げる）。
// Lambert 反射の積分で cosθ の項と密度が打ち消し合い、分散が小さくなります。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> SampleCosineHemisphere(const DenseVector<T, 2>& u);

// cos 重み付き半球の立体角測度の確率密度 cosθ/π です。cosTheta < 0 は 0 を返します。
template<std::floating_point T>
[[nodiscard]] T PdfCosineHemisphere(T cosTheta);

// 三角形上の一様分布の重心座標 (b₀, b₁, b₂) を返します（b₀ + b₁ + b₂ = 1）。
// √u₀ を使う写像で、点 = b₀·a + b₁·b + b₂·c です。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> SampleUniformTriangleBarycentric(const DenseVector<T, 2>& u);

// 頂点 a, b, c の三角形上の一様分布の点です（任意次元）。
template<std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> SampleUniformTriangle(const DenseVector<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& c, const DenseVector<T, 2>& u);

// 面積 area の三角形の面積測度の確率密度 1/area です。area <= 0 は 0 を返します。
template<std::floating_point T>
[[nodiscard]] T PdfUniformTriangle(T area);
}
#include "Raven/Math/Sampling/GeometricSampling.inl"
