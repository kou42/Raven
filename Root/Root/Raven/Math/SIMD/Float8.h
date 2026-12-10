#pragma once
#include "Raven/Math/SIMD/SimdConfig.h"
#include <cstdint>
#if RAVEN_SIMD_X86
namespace Raven::math::simd
{
// 8要素の float / int32 / 比較マスクの AVX2 の SIMD 値です。API は Float4 / Int4 / Mask4 と同じです。
// すべての関数に RAVEN_SIMD_TARGET_AVX2 属性が付いており、AVX2 と FMA に対応した CPU（GetCpuFeatures で確認）でだけ呼び出せます。
// gcc / clang で使う場合、呼び出し側の関数にも RAVEN_SIMD_TARGET_AVX2 を付けてください。
// 付けない関数から呼ぶとインライン展開されず、__m256 を値渡しする ABI の違いにより遅くなります（-Wpsabi の警告対象）。
// x86 以外には移植版がありません（ARM では SimdLevel::Avx2 は選ばれません）。
struct Float8
{
    __m256 m_Value;

    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Float8 Zero() noexcept;
    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Float8 Splat(float value) noexcept;
    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Float8 Set(float x0, float x1, float x2, float x3, float x4, float x5, float x6, float x7) noexcept;
    // 8要素を読み込みます。アドレスの境界整列は不要です。
    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Float8 Load(const float* pSource) noexcept;
    RAVEN_SIMD_TARGET_AVX2 inline void Store(float* pDestination) const noexcept;
    [[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline float GetLane(int index) const noexcept;
};

struct Int8
{
    __m256i m_Value;

    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Int8 Splat(std::int32_t value) noexcept;
    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Int8 Set(std::int32_t x0, std::int32_t x1, std::int32_t x2, std::int32_t x3, std::int32_t x4, std::int32_t x5, std::int32_t x6, std::int32_t x7) noexcept;
    [[nodiscard]] static RAVEN_SIMD_TARGET_AVX2 inline Int8 Load(const std::int32_t* pSource) noexcept;
    RAVEN_SIMD_TARGET_AVX2 inline void Store(std::int32_t* pDestination) const noexcept;
    [[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline std::int32_t GetLane(int index) const noexcept;
};

struct Mask8
{
    __m256 m_Value;
};

// ===== Float8 =====
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 operator+(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 operator-(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 operator*(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 operator/(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 operator-(Float8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<=(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>=(Float8 a, Float8 b) noexcept;
// NaN を含む要素は偽です（IEEE 754 の順序なし比較）。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator==(Float8 a, Float8 b) noexcept;
// NaN を含む要素は真です。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator!=(Float8 a, Float8 b) noexcept;
// a·b + c を融合積和（FMA、中間丸めなし）で計算します。Float4 の MulAdd とは丸め誤差の範囲で結果が異なります。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 MulAdd(Float8 a, Float8 b, Float8 c) noexcept;
// 要素ごとの最小・最大です。どちらかが NaN の要素では b を返します（vminps / vmaxps）。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 Min(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 Max(Float8 a, Float8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 Abs(Float8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 Sqrt(Float8 a) noexcept;
// 最近接偶数への丸めです（vroundps）。現在の丸めモードに依存しません。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 RoundNearest(Float8 a) noexcept;
// mask が真の要素は ifTrue、偽の要素は ifFalse を選びます。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 Select(Mask8 mask, Float8 ifTrue, Float8 ifFalse) noexcept;
// 8要素の総和です。加算順序は ((x0 + x4) + (x2 + x6)) + ((x1 + x5) + (x3 + x7)) です。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline float HorizontalSum(Float8 a) noexcept;
// ビット列をそのまま int32 として解釈します。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 BitCastToInt(Float8 a) noexcept;
// 0 方向への切り捨てで int32 に変換します。範囲外・NaN の要素の結果は規定しません。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 ConvertToIntTruncate(Float8 a) noexcept;

// ===== Int8 =====
// 加減乗算は 2 の補数で折り返します（オーバーフローしても未定義動作になりません）。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator+(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator-(Int8 a, Int8 b) noexcept;
// 下位 32 ビットの積です（vpmulld）。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator*(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator&(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator|(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 operator^(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator==(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>(Int8 a, Int8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<(Int8 a, Int8 b) noexcept;
// シフト量はコンパイル時定数です。0 <= Count < 32。
template<int Count>
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftLeft(Int8 a) noexcept;
// 算術右シフト（符号拡張）です。
template<int Count>
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftRightArithmetic(Int8 a) noexcept;
// 論理右シフト（0 埋め）です。
template<int Count>
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftRightLogical(Int8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Int8 Select(Mask8 mask, Int8 ifTrue, Int8 ifFalse) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 BitCastToFloat(Int8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Float8 ConvertToFloat(Int8 a) noexcept;

// ===== Mask8 =====
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator&(Mask8 a, Mask8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator|(Mask8 a, Mask8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator^(Mask8 a, Mask8 b) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline Mask8 Not(Mask8 a) noexcept;
// 要素 i が真ならビット i が立つ 8 ビットの整数です。
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline int ToBits(Mask8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline bool Any(Mask8 a) noexcept;
[[nodiscard]] RAVEN_SIMD_TARGET_AVX2 inline bool All(Mask8 a) noexcept;
}
#endif
#include "Raven/Math/SIMD/Float8.inl"
