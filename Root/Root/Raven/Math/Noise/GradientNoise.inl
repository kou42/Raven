#pragma once
#include "Raven/Math/MathConstants.h"
#include "Raven/Math/Noise/NoiseHash.h"
#include <array>
#include <cmath>
namespace Raven::math
{
namespace detail
{
// 2次元の8方向単位勾配です（軸方向4つと対角方向4つ）。
template<std::floating_point T>
DenseVector<T, 2> NoiseGradient2(std::uint32_t hash)
{
    constexpr T D = InvSqrt2V<T>;
    constexpr std::array<std::array<T, 2>, 8> Gradients = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {D, D}, {-D, D}, {D, -D}, {-D, -D}}};
    // 下位ビットより攪拌の良い上位ビットを使います。
    const std::array<T, 2>& g = Gradients[hash >> 29];
    return DenseVector<T, 2>{g[0], g[1]};
}

// 3次元の勾配は Perlin の参照実装と同じ立方体の12辺の中点方向です。
template<std::floating_point T>
DenseVector<T, 3> NoiseGradient3(std::uint32_t hash)
{
    constexpr std::array<std::array<T, 3>, 12> Gradients = {{{1, 1, 0}, {-1, 1, 0}, {1, -1, 0}, {-1, -1, 0}, {1, 0, 1}, {-1, 0, 1}, {1, 0, -1}, {-1, 0, -1}, {0, 1, 1}, {0, -1, 1}, {0, 1, -1}, {0, -1, -1}}};
    // 上位ビットを 0..11 へ写します（2^32 が 12 の倍数でないことによる偏りは約 2^-30 で無視できます）。
    const std::array<T, 3>& g = Gradients[static_cast<std::size_t>((static_cast<std::uint64_t>(hash) * 12) >> 32)];
    return DenseVector<T, 3>{g[0], g[1], g[2]};
}

// 5次 fade 6t⁵ - 15t⁴ + 10t³ と、その導関数 30t²(t - 1)² です。t = 0, 1 で1階・2階微分が 0 になります。
template<std::floating_point T>
T NoiseFade(T t)
{
    return t * t * t * (t * (t * T(6) - T(15)) + T(10));
}

template<std::floating_point T>
T NoiseFadeDerivative(T t)
{
    return T(30) * t * t * (t - T(1)) * (t - T(1));
}

// 格子座標を周期で折り返します。period <= 0 は折り返しません。結果は int32 に収まる前提です。
inline std::int32_t WrapLattice(std::int64_t lattice, std::int32_t period)
{
    if (period <= 0)
    {
        return static_cast<std::int32_t>(lattice);
    }
    std::int64_t wrapped = lattice % period;
    if (wrapped < 0)
    {
        wrapped += period;
    }
    return static_cast<std::int32_t>(wrapped);
}

template<std::floating_point T>
NoiseSample<T, 2> PerlinNoise2D(T x, T y, std::uint32_t seed, std::int32_t periodX, std::int32_t periodY)
{
    const T floorX = std::floor(x);
    const T floorY = std::floor(y);
    const std::int64_t baseX = static_cast<std::int64_t>(floorX);
    const std::int64_t baseY = static_cast<std::int64_t>(floorY);
    const DenseVector<T, 2> fraction{x - floorX, y - floorY};
    const DenseVector<T, 2> fade{NoiseFade(fraction[0]), NoiseFade(fraction[1])};
    const DenseVector<T, 2> fadeDerivative{NoiseFadeDerivative(fraction[0]), NoiseFadeDerivative(fraction[1])};
    NoiseSample<T, 2> result;
    // 4隅の寄与 n_c = g_c·(p - c) を重み w_c = Π(軸ごとの fade または 1 - fade) で足し合わせます。
    // 勾配は積の微分 Σ(∂w_c n_c + w_c g_c) で解析的に求めます。
    for (std::uint32_t corner = 0; corner < 4; ++corner)
    {
        const std::int32_t offsetX = static_cast<std::int32_t>(corner & 1);
        const std::int32_t offsetY = static_cast<std::int32_t>((corner >> 1) & 1);
        const std::uint32_t hash = NoiseHash(WrapLattice(baseX + offsetX, periodX), WrapLattice(baseY + offsetY, periodY), seed);
        const DenseVector<T, 2> g = NoiseGradient2<T>(hash);
        const T dx = fraction[0] - static_cast<T>(offsetX);
        const T dy = fraction[1] - static_cast<T>(offsetY);
        const T n = g[0] * dx + g[1] * dy;
        const T wx = offsetX == 1 ? fade[0] : T(1) - fade[0];
        const T wy = offsetY == 1 ? fade[1] : T(1) - fade[1];
        const T dwx = offsetX == 1 ? fadeDerivative[0] : -fadeDerivative[0];
        const T dwy = offsetY == 1 ? fadeDerivative[1] : -fadeDerivative[1];
        result.m_Value += wx * wy * n;
        result.m_Gradient[0] += dwx * wy * n + wx * wy * g[0];
        result.m_Gradient[1] += wx * dwy * n + wx * wy * g[1];
    }
    // 全勾配がセル中心から各隅を向いたときのセル中心の値 √2/2 で割ります（GradientNoise.h を参照）。
    constexpr T Scale = Sqrt2V<T>;
    result.m_Value *= Scale;
    result.m_Gradient[0] *= Scale;
    result.m_Gradient[1] *= Scale;
    return result;
}

template<std::floating_point T>
NoiseSample<T, 3> PerlinNoise3D(T x, T y, T z, std::uint32_t seed, std::int32_t periodX, std::int32_t periodY, std::int32_t periodZ)
{
    const DenseVector<T, 3> floors{std::floor(x), std::floor(y), std::floor(z)};
    const std::array<std::int64_t, 3> base = {static_cast<std::int64_t>(floors[0]), static_cast<std::int64_t>(floors[1]), static_cast<std::int64_t>(floors[2])};
    const std::array<std::int32_t, 3> periods = {periodX, periodY, periodZ};
    const DenseVector<T, 3> fraction{x - floors[0], y - floors[1], z - floors[2]};
    DenseVector<T, 3> fade{};
    DenseVector<T, 3> fadeDerivative{};
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        fade[axis] = NoiseFade(fraction[axis]);
        fadeDerivative[axis] = NoiseFadeDerivative(fraction[axis]);
    }
    NoiseSample<T, 3> result;
    for (std::uint32_t corner = 0; corner < 8; ++corner)
    {
        std::array<std::int32_t, 3> offset{};
        std::array<std::int32_t, 3> lattice{};
        DenseVector<T, 3> weight{};
        DenseVector<T, 3> weightDerivative{};
        DenseVector<T, 3> delta{};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            offset[axis] = static_cast<std::int32_t>((corner >> axis) & 1);
            lattice[axis] = WrapLattice(base[axis] + offset[axis], periods[axis]);
            weight[axis] = offset[axis] == 1 ? fade[axis] : T(1) - fade[axis];
            weightDerivative[axis] = offset[axis] == 1 ? fadeDerivative[axis] : -fadeDerivative[axis];
            delta[axis] = fraction[axis] - static_cast<T>(offset[axis]);
        }
        const DenseVector<T, 3> g = NoiseGradient3<T>(NoiseHash(lattice[0], lattice[1], lattice[2], seed));
        const T n = g[0] * delta[0] + g[1] * delta[1] + g[2] * delta[2];
        const T w = weight[0] * weight[1] * weight[2];
        result.m_Value += w * n;
        result.m_Gradient[0] += weightDerivative[0] * weight[1] * weight[2] * n + w * g[0];
        result.m_Gradient[1] += weight[0] * weightDerivative[1] * weight[2] * n + w * g[1];
        result.m_Gradient[2] += weight[0] * weight[1] * weightDerivative[2] * n + w * g[2];
    }
    // 勾配長 √2・n = 3 で同じ考え方の値 √2·√3/2 = √(3/2) で割ります。
    const T scale = T(1) / std::sqrt(T(1.5));
    result.m_Value *= scale;
    for (T& component : result.m_Gradient)
    {
        component *= scale;
    }
    return result;
}

// Simplex ノイズの正規化係数です。寄与半径 r² < 0.5 では点を含む単体の頂点だけが寄与するため、
// 1つの単体内で全勾配の組合せ（2D: 8³、3D: 12⁴）について位置を格子探索し局所最適化した最大絶対値
// （2D: 約 0.0100802、3D: 約 0.0130067）を求め、その逆数を少し切り下げた値にしています。
// 探索は数値的なものであり、真の最大値であることの証明ではありません。
template<std::floating_point T>
inline constexpr T SimplexScale2D = T(99);

template<std::floating_point T>
inline constexpr T SimplexScale3D = T(76.5);
}

template<std::floating_point T>
T PerlinNoise(T x, T y, std::uint32_t seed)
{
    return detail::PerlinNoise2D(x, y, seed, 0, 0).m_Value;
}

template<std::floating_point T>
T PerlinNoise(T x, T y, T z, std::uint32_t seed)
{
    return detail::PerlinNoise3D(x, y, z, seed, 0, 0, 0).m_Value;
}

template<std::floating_point T>
NoiseSample<T, 2> PerlinNoiseWithGradient(T x, T y, std::uint32_t seed)
{
    return detail::PerlinNoise2D(x, y, seed, 0, 0);
}

template<std::floating_point T>
NoiseSample<T, 3> PerlinNoiseWithGradient(T x, T y, T z, std::uint32_t seed)
{
    return detail::PerlinNoise3D(x, y, z, seed, 0, 0, 0);
}

template<std::floating_point T>
T SimplexNoise(T x, T y, std::uint32_t seed)
{
    // 正三角形格子を正方格子へ写す skew 係数 F2 = (√3 - 1)/2 と、その逆変換の unskew 係数 G2 = (3 - √3)/6 です。
    const T F2 = (Sqrt3V<T> - T(1)) / T(2);
    const T G2 = (T(3) - Sqrt3V<T>) / T(6);
    const T skew = (x + y) * F2;
    const T cellX = std::floor(x + skew);
    const T cellY = std::floor(y + skew);
    const T unskew = (cellX + cellY) * G2;
    const T x0 = x - (cellX - unskew);
    const T y0 = y - (cellY - unskew);
    // 単体（三角形）の2番目の頂点は、セル内の位置で上下どちらの三角形かを判定して決めます。
    const std::int32_t i1 = x0 > y0 ? 1 : 0;
    const std::int32_t j1 = x0 > y0 ? 0 : 1;
    const std::array<std::array<T, 2>, 3> offsets = {{{x0, y0}, {x0 - static_cast<T>(i1) + G2, y0 - static_cast<T>(j1) + G2}, {x0 - T(1) + T(2) * G2, y0 - T(1) + T(2) * G2}}};
    const std::int64_t baseX = static_cast<std::int64_t>(cellX);
    const std::int64_t baseY = static_cast<std::int64_t>(cellY);
    const std::array<std::array<std::int32_t, 2>, 3> corners = {{{0, 0}, {i1, j1}, {1, 1}}};
    T sum = 0;
    for (std::size_t c = 0; c < 3; ++c)
    {
        const T dx = offsets[c][0];
        const T dy = offsets[c][1];
        const T t = T(0.5) - dx * dx - dy * dy;
        if (t <= 0)
        {
            continue;
        }
        const std::uint32_t hash = NoiseHash(static_cast<std::int32_t>(baseX + corners[c][0]), static_cast<std::int32_t>(baseY + corners[c][1]), seed);
        const DenseVector<T, 2> g = detail::NoiseGradient2<T>(hash);
        const T t2 = t * t;
        sum += t2 * t2 * (g[0] * dx + g[1] * dy);
    }
    return detail::SimplexScale2D<T> * sum;
}

template<std::floating_point T>
T SimplexNoise(T x, T y, T z, std::uint32_t seed)
{
    // 3次元の skew 係数 F3 = 1/3、unskew 係数 G3 = 1/6 です。
    constexpr T F3 = T(1) / T(3);
    constexpr T G3 = T(1) / T(6);
    const T skew = (x + y + z) * F3;
    const T cellX = std::floor(x + skew);
    const T cellY = std::floor(y + skew);
    const T cellZ = std::floor(z + skew);
    const T unskew = (cellX + cellY + cellZ) * G3;
    const T x0 = x - (cellX - unskew);
    const T y0 = y - (cellY - unskew);
    const T z0 = z - (cellZ - unskew);
    // セル内の座標の大小順で、立方体を6分割した四面体のどれに入るかを決めます。
    std::array<std::int32_t, 3> first{};
    std::array<std::int32_t, 3> second{};
    if (x0 >= y0)
    {
        if (y0 >= z0)
        {
            first = {1, 0, 0};
            second = {1, 1, 0};
        }
        else if (x0 >= z0)
        {
            first = {1, 0, 0};
            second = {1, 0, 1};
        }
        else
        {
            first = {0, 0, 1};
            second = {1, 0, 1};
        }
    }
    else
    {
        if (y0 < z0)
        {
            first = {0, 0, 1};
            second = {0, 1, 1};
        }
        else if (x0 < z0)
        {
            first = {0, 1, 0};
            second = {0, 1, 1};
        }
        else
        {
            first = {0, 1, 0};
            second = {1, 1, 0};
        }
    }
    const std::array<std::array<std::int32_t, 3>, 4> corners = {{{0, 0, 0}, first, second, {1, 1, 1}}};
    const std::array<std::int64_t, 3> base = {static_cast<std::int64_t>(cellX), static_cast<std::int64_t>(cellY), static_cast<std::int64_t>(cellZ)};
    const std::array<T, 3> origin = {x0, y0, z0};
    T sum = 0;
    for (std::size_t c = 0; c < 4; ++c)
    {
        // 頂点 c の unskew 後の位置は c·(1, 1, 1)·G3 だけずれます（c は頂点の成分和）。
        const T shift = static_cast<T>(corners[c][0] + corners[c][1] + corners[c][2]) * G3;
        const T dx = origin[0] - static_cast<T>(corners[c][0]) + shift;
        const T dy = origin[1] - static_cast<T>(corners[c][1]) + shift;
        const T dz = origin[2] - static_cast<T>(corners[c][2]) + shift;
        const T t = T(0.5) - dx * dx - dy * dy - dz * dz;
        if (t <= 0)
        {
            continue;
        }
        const std::uint32_t hash = NoiseHash(static_cast<std::int32_t>(base[0] + corners[c][0]), static_cast<std::int32_t>(base[1] + corners[c][1]), static_cast<std::int32_t>(base[2] + corners[c][2]), seed);
        const DenseVector<T, 3> g = detail::NoiseGradient3<T>(hash);
        const T t2 = t * t;
        sum += t2 * t2 * (g[0] * dx + g[1] * dy + g[2] * dz);
    }
    return detail::SimplexScale3D<T> * sum;
}
}
