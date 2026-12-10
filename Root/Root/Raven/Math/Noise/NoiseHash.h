#pragma once
#include <cstdint>
namespace Raven::math
{
// ノイズ関数が格子点ごとの乱数（勾配の選択・特徴点・格子値）を決めるための整数ハッシュです。
// Ken Perlin の参照実装は 256 要素の置換表を使いますが、ここでは表を持たずに格子座標と Seed からハッシュを計算します。
// 置換表と違い周期 256 の繰り返しがなく、Seed を変えるだけで独立なノイズ場を作れます。
// そのため出力値は参照実装の Perlin / Simplex とは一致しません（アルゴリズムの構造は同じです）。

// MurmurHash3 の最終攪拌関数 fmix32 です（Appleby, MurmurHash3）。入力の1bitの変化が出力全体へ広がります。
[[nodiscard]] constexpr std::uint32_t NoiseMix32(std::uint32_t value) noexcept;

// 格子座標と Seed のハッシュです。座標は2の補数で uint32 として扱うため、負の座標も一意に区別されます。
[[nodiscard]] constexpr std::uint32_t NoiseHash(std::int32_t x, std::uint32_t seed) noexcept;
[[nodiscard]] constexpr std::uint32_t NoiseHash(std::int32_t x, std::int32_t y, std::uint32_t seed) noexcept;
[[nodiscard]] constexpr std::uint32_t NoiseHash(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t seed) noexcept;
}
#include "Raven/Math/Noise/NoiseHash.inl"
