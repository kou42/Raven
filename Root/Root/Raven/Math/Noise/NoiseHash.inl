#pragma once
namespace Raven::math
{
constexpr std::uint32_t NoiseMix32(std::uint32_t value) noexcept
{
    value ^= value >> 16;
    value *= 0x85ebca6bU;
    value ^= value >> 13;
    value *= 0xc2b2ae35U;
    value ^= value >> 16;
    return value;
}

constexpr std::uint32_t NoiseHash(std::int32_t x, std::uint32_t seed) noexcept
{
    // Seed に黄金比定数を加えてから攪拌し、Seed 0 と座標 0 の組でも 0 以外の値から始めます。
    std::uint32_t hash = NoiseMix32(seed + 0x9e3779b9U);
    hash = NoiseMix32(hash ^ static_cast<std::uint32_t>(x));
    return hash;
}

constexpr std::uint32_t NoiseHash(std::int32_t x, std::int32_t y, std::uint32_t seed) noexcept
{
    // 座標を1軸ずつ混ぜては攪拌するため、(x, y) と (y, x) は別のハッシュになります。
    return NoiseMix32(NoiseHash(x, seed) ^ static_cast<std::uint32_t>(y));
}

constexpr std::uint32_t NoiseHash(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t seed) noexcept
{
    return NoiseMix32(NoiseHash(x, y, seed) ^ static_cast<std::uint32_t>(z));
}
}
