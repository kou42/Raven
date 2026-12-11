#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <array>
#include <concepts>
#include <cstdint>
#include <span>
namespace Raven::math
{
// グラフィックス向けのスカラー数学です。GPU リソースや描画 API には依存せず、シェーダーと同じ式を CPU で評価・検証するためのものです。
// 色は線形空間・sRGB 空間とも成分ごとのスカラーで扱います（RGB の3成分には成分ごとに適用してください）。

// ===== 色空間 =====
// sRGB の伝達関数（IEC 61966-2-1）です。線形値 [0, 1] を sRGB 符号化値 [0, 1] へ変換します。
// x <= 0.0031308 は 12.92x、それ以外は 1.055·x^(1/2.4) - 0.055 です。負の入力は線形区間の式（負の値）を返します。
template<std::floating_point T>
[[nodiscard]] T LinearToSRGB(T linear);

// sRGB 符号化値を線形値へ戻します。x <= 0.04045 は x/12.92、それ以外は ((x + 0.055)/1.055)^2.4 です。
template<std::floating_point T>
[[nodiscard]] T SRGBToLinear(T encoded);

// 露出 color·2^exposureEV です。EV（絞り段数）を 1 上げると明るさが2倍になります。
template<std::floating_point T>
[[nodiscard]] T ApplyExposure(T color, T exposureEV);

// ===== トーンマッピング =====
// 入力は非負の線形 HDR 値、出力は [0, 1] の線形 LDR 値です（sRGB 符号化は別途 LinearToSRGB で行います）。
// 負の入力は 0 として扱います。

// Reinhard: x / (1 + x)。
template<std::floating_point T>
[[nodiscard]] T ToneMapReinhard(T x);

// 白色点付き Reinhard: x(1 + x/w²) / (1 + x)。x = w で 1 になります（Reinhard et al., 2002）。結果は [0, 1] に丸めます。
// whitePoint <= 0 は ToneMapReinhard と同じです。
template<std::floating_point T>
[[nodiscard]] T ToneMapReinhardExtended(T x, T whitePoint);

// Narkowicz による ACES Filmic の有理近似 x(2.51x + 0.03) / (x(2.43x + 0.59) + 0.14) を [0, 1] に丸めたものです
// （Narkowicz, "ACES Filmic Tone Mapping Curve", 2016）。ACES RRT+ODT の厳密な実装ではありません。
template<std::floating_point T>
[[nodiscard]] T ToneMapAcesApproximation(T x);

// ===== BRDF の構成要素 =====
// cos 値は法線と方向の内積で、呼び出し側で正規化済みのベクトルから求めたものを渡します。

// 誘電体の非偏光 Fresnel 反射率（s 偏光と p 偏光の平均）です。eta は透過側 / 入射側の屈折率比 n_t / n_i です。
// cosThetaI は [0, 1] に丸めます。全反射（sinθt >= 1）の場合は 1 を返します。eta が正の有限値でない場合は NaN です。
template<std::floating_point T>
[[nodiscard]] T FresnelDielectric(T cosThetaI, T eta);

// Schlick の Fresnel 近似 F0 + (1 - F0)(1 - cosθ)⁵ です（Schlick, 1994）。cosTheta は [0, 1] に丸めます。
template<std::floating_point T>
[[nodiscard]] T FresnelSchlick(T cosTheta, T f0);

// 屈折率比 eta から垂直入射の反射率 F0 = ((eta - 1)/(eta + 1))² を求めます。
template<std::floating_point T>
[[nodiscard]] T FresnelF0FromIor(T eta);

// GGX（Trowbridge-Reitz）の法線分布関数 D(h) = α² / (π((n·h)²(α² - 1) + 1)²) です（Walter et al., 2007）。
// alpha は粗さ（通常 roughness²）で、正規化 ∫ D(h)(n·h) dω = 1 を満たします。n·h <= 0 は 0 を返します。
// alpha <= 0 は鏡面のデルタ分布に相当し、関数として表せないため 0 を返します。
template<std::floating_point T>
[[nodiscard]] T DistributionGGX(T cosThetaH, T alpha);

// Beckmann の法線分布関数 D(h) = exp(-tan²θ/α²) / (πα²cos⁴θ) です。同じ正規化を満たします。n·h <= 0 または alpha <= 0 は 0 です。
template<std::floating_point T>
[[nodiscard]] T DistributionBeckmann(T cosThetaH, T alpha);

// ===== 深度 =====
// 透視投影の深度バッファ値の規約です。いずれも視点からの距離 z（near <= z <= far、正の値）を写す前提です。
enum class DepthConvention
{
    // Direct3D / Vulkan 型: near → 0、far → 1。d = f(z - n) / (z(f - n))。
    ZeroToOne,
    // Reversed-Z: near → 1、far → 0。d = n(f - z) / (z(f - n))。浮動小数点深度の精度を遠方で改善します。
    ReversedZeroToOne,
    // OpenGL 型（NDC）: near → -1、far → +1。d = (f + n)/(f - n) - 2fn / (z(f - n))。
    NegativeOneToOne,
};

// 深度値 depth を視点からの距離へ戻します。near / far は正で near < far である必要があり、満たさない場合は NaN です。
template<std::floating_point T>
[[nodiscard]] T LinearizeDepth(T depth, T nearPlane, T farPlane, DepthConvention convention);

// 視点からの距離 viewDepth を深度値へ写します（LinearizeDepth の逆変換）。
template<std::floating_point T>
[[nodiscard]] T ViewDepthToDeviceDepth(T viewDepth, T nearPlane, T farPlane, DepthConvention convention);

// ===== 量子化・半精度 =====
// [0, 1] の値を Bits ビットの符号なし正規化整数へ量子化します。round(clamp(v, 0, 1)·(2^Bits - 1)) で、
// 丸めは 0.5 を 0 から遠い側へ丸めます（std::round）。NaN は 0 です。
template<unsigned Bits, std::floating_point T>
requires (Bits >= 1 && Bits <= 24)
[[nodiscard]] std::uint32_t PackUNorm(T value);

template<unsigned Bits, std::floating_point T>
requires (Bits >= 1 && Bits <= 24)
[[nodiscard]] T UnpackUNorm(std::uint32_t packed);

// [-1, 1] の値を Bits ビットの符号付き正規化整数へ量子化します。round(clamp(v, -1, 1)·(2^(Bits-1) - 1)) です。
// 符号付き整数として返します（ビット詰めは呼び出し側の責務です）。NaN は 0 です。
template<unsigned Bits, std::floating_point T>
requires (Bits >= 2 && Bits <= 24)
[[nodiscard]] std::int32_t PackSNorm(T value);

// 符号付き正規化整数を [-1, 1] へ戻します。max(c / (2^(Bits-1) - 1), -1) で、最小値 -2^(Bits-1) は -1 に丸めます。
template<unsigned Bits, std::floating_point T>
requires (Bits >= 2 && Bits <= 24)
[[nodiscard]] T UnpackSNorm(std::int32_t packed);

// 以下2つは非テンプレートですが、ヘッダーだけで使えるよう inline 関数として MathGraphics.inl に定義します。
// float を IEEE 754 binary16 のビット列へ変換します。丸めは最近接偶数丸め、範囲外は ±∞、
// 半精度の正規数より小さい値は非正規化数（または ±0）になります。NaN は quiet NaN（仮数の上位ビットを保持）です。
[[nodiscard]] inline std::uint16_t FloatToHalf(float value) noexcept;

// IEEE 754 binary16 のビット列を float へ変換します。全ての値（非正規化数・∞・NaN を含む）を厳密に表現できます。
[[nodiscard]] inline float HalfToFloat(std::uint16_t half) noexcept;

// ===== 球面座標・球面調和関数 =====
// 球面座標です。数学の慣習に合わせ、m_Polar は +Z 軸からの天頂角 θ ∈ [0, π]、m_Azimuth は +X 軸から +Y 軸方向へ測る方位角 φ ∈ [-π, π]（std::atan2(y, x) の値）です。
// ゲームの Y-up 座標系などで使う場合は、軸の対応付けを呼び出し側で行ってください。
template<std::floating_point T>
struct SphericalCoordinates
{
    T m_Radius = 0;
    T m_Polar = 0;
    T m_Azimuth = 0;
};

// 直交座標を球面座標へ変換します。原点は半径 0・角度 0、Z 軸上は方位角 0 です。
template<std::floating_point T>
[[nodiscard]] SphericalCoordinates<T> CartesianToSpherical(const DenseVector<T, 3>& point);

// 球面座標を直交座標 (r sinθ cosφ, r sinθ sinφ, r cosθ) へ変換します。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> SphericalToCartesian(const SphericalCoordinates<T>& coordinates);

// Legendre 多項式 P_n(x) です。3項漸化式 (k+1)P_(k+1) = (2k+1)xP_k - kP_(k-1) で計算します。
template<std::floating_point T>
[[nodiscard]] T LegendrePolynomial(unsigned n, T x);

// ルジャンドル陪関数 P_l^m(x)（0 <= m <= l、|x| <= 1）です。Condon-Shortley 位相 (-1)^m を含みません。
// P_m^m = (2m-1)!!(1-x²)^(m/2) から l 方向の漸化式で求めます。m > l は 0 です。
template<std::floating_point T>
[[nodiscard]] T AssociatedLegendre(unsigned l, unsigned m, T x);

// 実球面調和関数 Y_l^m（-l <= m <= l）を単位方向 direction で評価します。正規直交（∫ Y_l^m Y_l'^m' dω = δδ）です。
// m > 0 は √2·K·cos(mφ)·P_l^m(cosθ)、m < 0 は √2·K·sin(|m|φ)·P_l^|m|(cosθ)、m = 0 は K·P_l^0(cosθ)、
// K = √((2l+1)/(4π)·(l-|m|)!/(l+|m|)!) です。Condon-Shortley 位相を含まないため、l = 1 は (y, z, x) に正の係数が付く
// グラフィックスで一般的な符号になります。|m| > l は 0 です。direction は正規化済みである必要があります。
template<std::floating_point T>
[[nodiscard]] T SphericalHarmonic(int l, int m, const DenseVector<T, 3>& direction);

// 2次（l = 0..2）までの実球面調和関数の係数9個です。添字は l(l+1) + m です。
template<std::floating_point T>
using SphericalHarmonicsL2 = std::array<T, 9>;

// l = 0..2 の基底9個を、多項式の閉じた式で一度に評価します。SphericalHarmonic と同じ符号・正規化です。
template<std::floating_point T>
[[nodiscard]] SphericalHarmonicsL2<T> EvaluateSphericalHarmonicsL2(const DenseVector<T, 3>& direction);

// 係数 coefficients で表された関数を方向 direction で再構成します（Σ cᵢ·Yᵢ(direction)）。
template<std::floating_point T>
[[nodiscard]] T ReconstructSphericalHarmonicsL2(const SphericalHarmonicsL2<T>& coefficients, const DenseVector<T, 3>& direction);

template<std::floating_point T>
struct SphericalHarmonicsSample
{
    DenseVector<T, 3> m_Direction;
    T m_Value;
    T m_SolidAngle;
};

// 単位方向のサンプルに立体角（sr）を掛けて球面積分を近似します。
template<std::floating_point T>
[[nodiscard]] std::optional<SphericalHarmonicsL2<T>> ProjectSphericalHarmonicsL2(
    std::span<const SphericalHarmonicsSample<T>> samples);

// 列ベクトルへ作用する正規回転 R を使い、回転後の関数を f(Rᵀ·direction) とします。
template<std::floating_point T>
[[nodiscard]] SphericalHarmonicsL2<T> RotateSphericalHarmonicsL2(
    const SphericalHarmonicsL2<T>& coefficients, const DenseMatrix<T, 3>& rotation);

// +Z 軸対称カーネルの実 SH 係数 (h00,h10,h20) を使ってバンドごとに畳み込みます。
template<std::floating_point T>
[[nodiscard]] SphericalHarmonicsL2<T> ConvolveSphericalHarmonicsL2(
    const SphericalHarmonicsL2<T>& coefficients, const std::array<T, 3>& zonalKernel);
}
#include "Raven/Math/MathGraphics.inl"
