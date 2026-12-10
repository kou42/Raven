#pragma once
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// 周期的な Perlin ノイズです。格子座標を周期で折り返すため、noise(x + periodX, y) = noise(x, y) が（丸め誤差を除き）成り立ち、
// テクスチャを継ぎ目なく敷き詰められます。周期は格子セル数（正の整数）で指定し、0 以下の軸は周期化しません。
// 周期化しない場合の値は PerlinNoise と一致します。
template<std::floating_point T>
[[nodiscard]] T TileablePerlinNoise(T x, T y, std::int32_t periodX, std::int32_t periodY, std::uint32_t seed = 0);

template<std::floating_point T>
[[nodiscard]] T TileablePerlinNoise(T x, T y, T z, std::int32_t periodX, std::int32_t periodY, std::int32_t periodZ, std::uint32_t seed = 0);

// 周期的な fBm です。オクターブ k は周期 period·2^k で評価するため、各オクターブも元の周期で繰り返し、合計も周期的になります。
// 周期を保つために lacunarity は 2 に固定します（非整数倍だと周期が崩れるため）。gain と octaves のみ指定できます。
// period·2^k が int32 を超えるオクターブは打ち切ります。
template<std::floating_point T>
[[nodiscard]] T TileableFbm(T x, T y, std::int32_t periodX, std::int32_t periodY, std::uint32_t octaves, T gain, std::uint32_t seed = 0);
}
#include "Raven/Math/Noise/TileableNoise.inl"
