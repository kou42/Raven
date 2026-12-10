#pragma once
#include "Raven/Math/SIMD/SimdConfig.h"
#include <array>
#include <cstdint>
namespace Raven::math::simd
{
// 4要素の float / int32 / 比較マスクの SIMD 値です。x86 では SSE2 のレジスタ（__m128 / __m128i）を、
// それ以外（ARM・RAVEN_SIMD_FORCE_SCALAR 定義時）では std::array による移植版を使います。移植版も同じ API・同じ演算順序で、
// 丸め方法（最近接偶数）と整数変換（切り捨て）も一致するよう実装しています。
// SSE2 には融合積和がないため、MulAdd は a·b を丸めてから c を足します（移植版も同じ）。
//
// Mask4 の各要素は全ビット 1（真）か全ビット 0（偽）です。比較演算の結果として作り、Select・Any・All で使います。
// 要素の順序は Set(x0, x1, x2, x3) の x0 が要素 0（メモリ上の先頭）です。
struct Float4
{
#if RAVEN_SIMD_X86
    __m128 m_Value;
#else
    std::array<float, 4> m_Value;
#endif

    [[nodiscard]] static inline Float4 Zero() noexcept;
    [[nodiscard]] static inline Float4 Splat(float value) noexcept;
    [[nodiscard]] static inline Float4 Set(float x0, float x1, float x2, float x3) noexcept;
    // 4要素を読み込みます。アドレスの境界整列は不要です。
    [[nodiscard]] static inline Float4 Load(const float* pSource) noexcept;
    inline void Store(float* pDestination) const noexcept;
    [[nodiscard]] inline float GetLane(int index) const noexcept;
};

struct Int4
{
#if RAVEN_SIMD_X86
    __m128i m_Value;
#else
    std::array<std::int32_t, 4> m_Value;
#endif

    [[nodiscard]] static inline Int4 Splat(std::int32_t value) noexcept;
    [[nodiscard]] static inline Int4 Set(std::int32_t x0, std::int32_t x1, std::int32_t x2, std::int32_t x3) noexcept;
    [[nodiscard]] static inline Int4 Load(const std::int32_t* pSource) noexcept;
    inline void Store(std::int32_t* pDestination) const noexcept;
    [[nodiscard]] inline std::int32_t GetLane(int index) const noexcept;
};

struct Mask4
{
#if RAVEN_SIMD_X86
    __m128 m_Value;
#else
    std::array<std::uint32_t, 4> m_Value;
#endif
};

// ===== Float4 =====
[[nodiscard]] inline Float4 operator+(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 operator-(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 operator*(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 operator/(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 operator-(Float4 a) noexcept;
[[nodiscard]] inline Mask4 operator<(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Mask4 operator<=(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Mask4 operator>(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Mask4 operator>=(Float4 a, Float4 b) noexcept;
// NaN を含む要素は偽です（IEEE 754 の順序なし比較）。
[[nodiscard]] inline Mask4 operator==(Float4 a, Float4 b) noexcept;
// NaN を含む要素は真です。
[[nodiscard]] inline Mask4 operator!=(Float4 a, Float4 b) noexcept;
// a·b + c（融合しない）です。
[[nodiscard]] inline Float4 MulAdd(Float4 a, Float4 b, Float4 c) noexcept;
// 要素ごとの最小・最大です。どちらかが NaN の要素では b を返します（SSE の minps / maxps と同じ）。
[[nodiscard]] inline Float4 Min(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 Max(Float4 a, Float4 b) noexcept;
[[nodiscard]] inline Float4 Abs(Float4 a) noexcept;
[[nodiscard]] inline Float4 Sqrt(Float4 a) noexcept;
// 最近接偶数への丸めです。|x| >= 2^23 の要素（既に整数）と NaN はそのまま返します。
// SSE2 に丸め命令がないため、2^23 を足して引く方法で実装しています（既定の丸めモードが前提）。
[[nodiscard]] inline Float4 RoundNearest(Float4 a) noexcept;
// mask が真の要素は ifTrue、偽の要素は ifFalse を選びます。
[[nodiscard]] inline Float4 Select(Mask4 mask, Float4 ifTrue, Float4 ifFalse) noexcept;
// 4要素の総和です。加算順序は (x0 + x2) + (x1 + x3) です。
[[nodiscard]] inline float HorizontalSum(Float4 a) noexcept;
// ビット列をそのまま int32 として解釈します。
[[nodiscard]] inline Int4 BitCastToInt(Float4 a) noexcept;
// 0 方向への切り捨てで int32 に変換します。範囲外・NaN の要素の結果は規定しません（x86 の命令は INT32_MIN を返しますが、
// コンパイラが定数に対して畳み込む場合は異なる値になり得るためです。移植版は未定義動作を避けて INT32_MIN を返します）。
[[nodiscard]] inline Int4 ConvertToIntTruncate(Float4 a) noexcept;

// ===== Int4 =====
// 加減乗算は 2 の補数で折り返します（オーバーフローしても未定義動作になりません）。
[[nodiscard]] inline Int4 operator+(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Int4 operator-(Int4 a, Int4 b) noexcept;
// 下位 32 ビットの積です。SSE2 には 32 ビット積の命令（pmulld は SSE4.1）がないため、2回の pmuludq で計算します。
[[nodiscard]] inline Int4 operator*(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Int4 operator&(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Int4 operator|(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Int4 operator^(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Mask4 operator==(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Mask4 operator>(Int4 a, Int4 b) noexcept;
[[nodiscard]] inline Mask4 operator<(Int4 a, Int4 b) noexcept;
// シフト量はコンパイル時定数です（SSE2 の即値シフト命令に対応させるため）。0 <= Count < 32。
template<int Count>
[[nodiscard]] inline Int4 ShiftLeft(Int4 a) noexcept;
// 算術右シフト（符号拡張）です。
template<int Count>
[[nodiscard]] inline Int4 ShiftRightArithmetic(Int4 a) noexcept;
// 論理右シフト（0 埋め）です。
template<int Count>
[[nodiscard]] inline Int4 ShiftRightLogical(Int4 a) noexcept;
[[nodiscard]] inline Int4 Select(Mask4 mask, Int4 ifTrue, Int4 ifFalse) noexcept;
[[nodiscard]] inline Float4 BitCastToFloat(Int4 a) noexcept;
[[nodiscard]] inline Float4 ConvertToFloat(Int4 a) noexcept;

// ===== Mask4 =====
[[nodiscard]] inline Mask4 operator&(Mask4 a, Mask4 b) noexcept;
[[nodiscard]] inline Mask4 operator|(Mask4 a, Mask4 b) noexcept;
[[nodiscard]] inline Mask4 operator^(Mask4 a, Mask4 b) noexcept;
[[nodiscard]] inline Mask4 Not(Mask4 a) noexcept;
// 要素 i が真ならビット i が立つ 4 ビットの整数です。
[[nodiscard]] inline int ToBits(Mask4 a) noexcept;
[[nodiscard]] inline bool Any(Mask4 a) noexcept;
[[nodiscard]] inline bool All(Mask4 a) noexcept;
}
#include "Raven/Math/SIMD/Float4.inl"
