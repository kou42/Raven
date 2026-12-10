#pragma once
#include <bit>
#include <cmath>
#include <limits>
namespace Raven::math::simd
{
#if RAVEN_SIMD_X86
// ===== SSE2 実装 =====
inline Float4 Float4::Zero() noexcept
{
    return Float4{_mm_setzero_ps()};
}

inline Float4 Float4::Splat(float value) noexcept
{
    return Float4{_mm_set1_ps(value)};
}

inline Float4 Float4::Set(float x0, float x1, float x2, float x3) noexcept
{
    // _mm_set_ps は引数を上位要素から受け取るため、逆順に渡します。
    return Float4{_mm_set_ps(x3, x2, x1, x0)};
}

inline Float4 Float4::Load(const float* pSource) noexcept
{
    return Float4{_mm_loadu_ps(pSource)};
}

inline void Float4::Store(float* pDestination) const noexcept
{
    _mm_storeu_ps(pDestination, m_Value);
}

inline float Float4::GetLane(int index) const noexcept
{
    alignas(16) float lanes[4];
    _mm_store_ps(lanes, m_Value);
    return lanes[index & 3];
}

inline Int4 Int4::Splat(std::int32_t value) noexcept
{
    return Int4{_mm_set1_epi32(value)};
}

inline Int4 Int4::Set(std::int32_t x0, std::int32_t x1, std::int32_t x2, std::int32_t x3) noexcept
{
    return Int4{_mm_set_epi32(x3, x2, x1, x0)};
}

inline Int4 Int4::Load(const std::int32_t* pSource) noexcept
{
    return Int4{_mm_loadu_si128(reinterpret_cast<const __m128i*>(pSource))};
}

inline void Int4::Store(std::int32_t* pDestination) const noexcept
{
    _mm_storeu_si128(reinterpret_cast<__m128i*>(pDestination), m_Value);
}

inline std::int32_t Int4::GetLane(int index) const noexcept
{
    alignas(16) std::int32_t lanes[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(lanes), m_Value);
    return lanes[index & 3];
}

inline Float4 operator+(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_add_ps(a.m_Value, b.m_Value)};
}

inline Float4 operator-(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_sub_ps(a.m_Value, b.m_Value)};
}

inline Float4 operator*(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_mul_ps(a.m_Value, b.m_Value)};
}

inline Float4 operator/(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_div_ps(a.m_Value, b.m_Value)};
}

inline Float4 operator-(Float4 a) noexcept
{
    // 0 - a では -0 にならない（0 - 0 = +0）ため、符号ビットを反転します。
    return Float4{_mm_xor_ps(a.m_Value, _mm_set1_ps(-0.0f))};
}

inline Mask4 operator<(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmplt_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator<=(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmple_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator>(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmpgt_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator>=(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmpge_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator==(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmpeq_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator!=(Float4 a, Float4 b) noexcept
{
    return Mask4{_mm_cmpneq_ps(a.m_Value, b.m_Value)};
}

inline Float4 MulAdd(Float4 a, Float4 b, Float4 c) noexcept
{
    return Float4{_mm_add_ps(_mm_mul_ps(a.m_Value, b.m_Value), c.m_Value)};
}

inline Float4 Min(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_min_ps(a.m_Value, b.m_Value)};
}

inline Float4 Max(Float4 a, Float4 b) noexcept
{
    return Float4{_mm_max_ps(a.m_Value, b.m_Value)};
}

inline Float4 Abs(Float4 a) noexcept
{
    return Float4{_mm_andnot_ps(_mm_set1_ps(-0.0f), a.m_Value)};
}

inline Float4 Sqrt(Float4 a) noexcept
{
    return Float4{_mm_sqrt_ps(a.m_Value)};
}

inline Float4 RoundNearest(Float4 a) noexcept
{
    // |a| < 2^23 の要素に符号付きの 2^23 を足して引くと、仮数の小数部分が丸めで消えて最近接偶数の整数になります。
    const __m128 signMask = _mm_set1_ps(-0.0f);
    const __m128 magnitude = _mm_andnot_ps(signMask, a.m_Value);
    const __m128 bias = _mm_or_ps(_mm_and_ps(signMask, a.m_Value), _mm_set1_ps(8388608.0f));
    const __m128 rounded = _mm_sub_ps(_mm_add_ps(a.m_Value, bias), bias);
    // 符号付きゼロを保つため、丸め結果の符号ビットを元の値の符号に合わせます（-0.3 → -0）。
    const __m128 signedRounded = _mm_or_ps(_mm_andnot_ps(signMask, rounded), _mm_and_ps(signMask, a.m_Value));
    const __m128 isSmall = _mm_cmplt_ps(magnitude, _mm_set1_ps(8388608.0f));
    return Float4{_mm_or_ps(_mm_and_ps(isSmall, signedRounded), _mm_andnot_ps(isSmall, a.m_Value))};
}

inline Float4 Select(Mask4 mask, Float4 ifTrue, Float4 ifFalse) noexcept
{
    return Float4{_mm_or_ps(_mm_and_ps(mask.m_Value, ifTrue.m_Value), _mm_andnot_ps(mask.m_Value, ifFalse.m_Value))};
}

inline float HorizontalSum(Float4 a) noexcept
{
    // (x0 + x2, x1 + x3, ...) を作り、その要素 0 と 1 を足します。
    const __m128 high = _mm_movehl_ps(a.m_Value, a.m_Value);
    const __m128 pair = _mm_add_ps(a.m_Value, high);
    const __m128 second = _mm_shuffle_ps(pair, pair, _MM_SHUFFLE(1, 1, 1, 1));
    return _mm_cvtss_f32(_mm_add_ss(pair, second));
}

inline Int4 BitCastToInt(Float4 a) noexcept
{
    return Int4{_mm_castps_si128(a.m_Value)};
}

inline Int4 ConvertToIntTruncate(Float4 a) noexcept
{
    return Int4{_mm_cvttps_epi32(a.m_Value)};
}

inline Int4 operator+(Int4 a, Int4 b) noexcept
{
    return Int4{_mm_add_epi32(a.m_Value, b.m_Value)};
}

inline Int4 operator-(Int4 a, Int4 b) noexcept
{
    return Int4{_mm_sub_epi32(a.m_Value, b.m_Value)};
}

inline Int4 operator*(Int4 a, Int4 b) noexcept
{
    // pmuludq は要素 0 と 2 の 32×32→64 ビット積を作るため、要素 1 と 3 は 4 バイトずらして同じ命令で計算し、下位 32 ビットを並べ直します。
    const __m128i even = _mm_mul_epu32(a.m_Value, b.m_Value);
    const __m128i odd = _mm_mul_epu32(_mm_srli_si128(a.m_Value, 4), _mm_srli_si128(b.m_Value, 4));
    const __m128i evenLow = _mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0));
    const __m128i oddLow = _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0));
    return Int4{_mm_unpacklo_epi32(evenLow, oddLow)};
}

inline Int4 operator&(Int4 a, Int4 b) noexcept
{
    return Int4{_mm_and_si128(a.m_Value, b.m_Value)};
}

inline Int4 operator|(Int4 a, Int4 b) noexcept
{
    return Int4{_mm_or_si128(a.m_Value, b.m_Value)};
}

inline Int4 operator^(Int4 a, Int4 b) noexcept
{
    return Int4{_mm_xor_si128(a.m_Value, b.m_Value)};
}

inline Mask4 operator==(Int4 a, Int4 b) noexcept
{
    return Mask4{_mm_castsi128_ps(_mm_cmpeq_epi32(a.m_Value, b.m_Value))};
}

inline Mask4 operator>(Int4 a, Int4 b) noexcept
{
    return Mask4{_mm_castsi128_ps(_mm_cmpgt_epi32(a.m_Value, b.m_Value))};
}

inline Mask4 operator<(Int4 a, Int4 b) noexcept
{
    return Mask4{_mm_castsi128_ps(_mm_cmplt_epi32(a.m_Value, b.m_Value))};
}

template<int Count>
Int4 ShiftLeft(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int4{_mm_slli_epi32(a.m_Value, Count)};
}

template<int Count>
Int4 ShiftRightArithmetic(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int4{_mm_srai_epi32(a.m_Value, Count)};
}

template<int Count>
Int4 ShiftRightLogical(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int4{_mm_srli_epi32(a.m_Value, Count)};
}

inline Int4 Select(Mask4 mask, Int4 ifTrue, Int4 ifFalse) noexcept
{
    const __m128i bits = _mm_castps_si128(mask.m_Value);
    return Int4{_mm_or_si128(_mm_and_si128(bits, ifTrue.m_Value), _mm_andnot_si128(bits, ifFalse.m_Value))};
}

inline Float4 BitCastToFloat(Int4 a) noexcept
{
    return Float4{_mm_castsi128_ps(a.m_Value)};
}

inline Float4 ConvertToFloat(Int4 a) noexcept
{
    return Float4{_mm_cvtepi32_ps(a.m_Value)};
}

inline Mask4 operator&(Mask4 a, Mask4 b) noexcept
{
    return Mask4{_mm_and_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator|(Mask4 a, Mask4 b) noexcept
{
    return Mask4{_mm_or_ps(a.m_Value, b.m_Value)};
}

inline Mask4 operator^(Mask4 a, Mask4 b) noexcept
{
    return Mask4{_mm_xor_ps(a.m_Value, b.m_Value)};
}

inline Mask4 Not(Mask4 a) noexcept
{
    return Mask4{_mm_xor_ps(a.m_Value, _mm_castsi128_ps(_mm_set1_epi32(-1)))};
}

inline int ToBits(Mask4 a) noexcept
{
    return _mm_movemask_ps(a.m_Value);
}
#else
// ===== 移植版（スカラーのフォールバック）=====
// SSE2 版と同じ結果になるよう、各要素で同じ演算を同じ順序で行います。
namespace detail
{
inline Mask4 MakeMask(bool x0, bool x1, bool x2, bool x3) noexcept
{
    const auto bits = [](bool value) -> std::uint32_t
    {
        return value == true ? 0xFFFFFFFFu : 0u;
    };
    return Mask4{{bits(x0), bits(x1), bits(x2), bits(x3)}};
}

template<class TFunction>
Float4 MapFloat(Float4 a, Float4 b, TFunction function) noexcept
{
    Float4 result{};
    for (int i = 0; i < 4; ++i)
    {
        result.m_Value[i] = function(a.m_Value[i], b.m_Value[i]);
    }
    return result;
}

template<class TFunction>
Mask4 CompareFloat(Float4 a, Float4 b, TFunction function) noexcept
{
    return MakeMask(function(a.m_Value[0], b.m_Value[0]), function(a.m_Value[1], b.m_Value[1]), function(a.m_Value[2], b.m_Value[2]), function(a.m_Value[3], b.m_Value[3]));
}

template<class TFunction>
Int4 MapInt(Int4 a, Int4 b, TFunction function) noexcept
{
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        // 2 の補数の折り返しを未定義動作なしで得るため、符号なし整数で計算します。
        result.m_Value[i] = static_cast<std::int32_t>(function(static_cast<std::uint32_t>(a.m_Value[i]), static_cast<std::uint32_t>(b.m_Value[i])));
    }
    return result;
}

template<class TFunction>
Mask4 CompareInt(Int4 a, Int4 b, TFunction function) noexcept
{
    return MakeMask(function(a.m_Value[0], b.m_Value[0]), function(a.m_Value[1], b.m_Value[1]), function(a.m_Value[2], b.m_Value[2]), function(a.m_Value[3], b.m_Value[3]));
}
}

inline Float4 Float4::Zero() noexcept
{
    return Float4{{0.0f, 0.0f, 0.0f, 0.0f}};
}

inline Float4 Float4::Splat(float value) noexcept
{
    return Float4{{value, value, value, value}};
}

inline Float4 Float4::Set(float x0, float x1, float x2, float x3) noexcept
{
    return Float4{{x0, x1, x2, x3}};
}

inline Float4 Float4::Load(const float* pSource) noexcept
{
    return Float4{{pSource[0], pSource[1], pSource[2], pSource[3]}};
}

inline void Float4::Store(float* pDestination) const noexcept
{
    for (int i = 0; i < 4; ++i)
    {
        pDestination[i] = m_Value[i];
    }
}

inline float Float4::GetLane(int index) const noexcept
{
    return m_Value[index & 3];
}

inline Int4 Int4::Splat(std::int32_t value) noexcept
{
    return Int4{{value, value, value, value}};
}

inline Int4 Int4::Set(std::int32_t x0, std::int32_t x1, std::int32_t x2, std::int32_t x3) noexcept
{
    return Int4{{x0, x1, x2, x3}};
}

inline Int4 Int4::Load(const std::int32_t* pSource) noexcept
{
    return Int4{{pSource[0], pSource[1], pSource[2], pSource[3]}};
}

inline void Int4::Store(std::int32_t* pDestination) const noexcept
{
    for (int i = 0; i < 4; ++i)
    {
        pDestination[i] = m_Value[i];
    }
}

inline std::int32_t Int4::GetLane(int index) const noexcept
{
    return m_Value[index & 3];
}

inline Float4 operator+(Float4 a, Float4 b) noexcept
{
    return detail::MapFloat(a, b, [](float x, float y) { return x + y; });
}

inline Float4 operator-(Float4 a, Float4 b) noexcept
{
    return detail::MapFloat(a, b, [](float x, float y) { return x - y; });
}

inline Float4 operator*(Float4 a, Float4 b) noexcept
{
    return detail::MapFloat(a, b, [](float x, float y) { return x * y; });
}

inline Float4 operator/(Float4 a, Float4 b) noexcept
{
    return detail::MapFloat(a, b, [](float x, float y) { return x / y; });
}

inline Float4 operator-(Float4 a) noexcept
{
    return Float4{{-a.m_Value[0], -a.m_Value[1], -a.m_Value[2], -a.m_Value[3]}};
}

inline Mask4 operator<(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x < y; });
}

inline Mask4 operator<=(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x <= y; });
}

inline Mask4 operator>(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x > y; });
}

inline Mask4 operator>=(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x >= y; });
}

inline Mask4 operator==(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x == y; });
}

inline Mask4 operator!=(Float4 a, Float4 b) noexcept
{
    return detail::CompareFloat(a, b, [](float x, float y) { return x != y; });
}

inline Float4 MulAdd(Float4 a, Float4 b, Float4 c) noexcept
{
    // 融合しない SSE2 版に合わせ、積を一度 float に丸めてから足します。
    // 同じ式でもコンパイラが融合積和へ縮約しないよう、積を変数に格納してから加算します。
    Float4 result{};
    for (int i = 0; i < 4; ++i)
    {
        const float product = a.m_Value[i] * b.m_Value[i];
        result.m_Value[i] = product + c.m_Value[i];
    }
    return result;
}

inline Float4 Min(Float4 a, Float4 b) noexcept
{
    // minps と同じく a < b のときだけ a を返し、それ以外（NaN を含む）は b を返します。
    return detail::MapFloat(a, b, [](float x, float y) { return x < y ? x : y; });
}

inline Float4 Max(Float4 a, Float4 b) noexcept
{
    return detail::MapFloat(a, b, [](float x, float y) { return x > y ? x : y; });
}

inline Float4 Abs(Float4 a) noexcept
{
    return Float4{{std::abs(a.m_Value[0]), std::abs(a.m_Value[1]), std::abs(a.m_Value[2]), std::abs(a.m_Value[3])}};
}

inline Float4 Sqrt(Float4 a) noexcept
{
    return Float4{{std::sqrt(a.m_Value[0]), std::sqrt(a.m_Value[1]), std::sqrt(a.m_Value[2]), std::sqrt(a.m_Value[3])}};
}

inline Float4 RoundNearest(Float4 a) noexcept
{
    Float4 result{};
    for (int i = 0; i < 4; ++i)
    {
        const float value = a.m_Value[i];
        if ((std::abs(value) < 8388608.0f) == false)
        {
            result.m_Value[i] = value;
            continue;
        }
        const float bias = std::copysign(8388608.0f, value);
        const float biased = value + bias;
        result.m_Value[i] = std::copysign(biased - bias, value);
    }
    return result;
}

inline Float4 Select(Mask4 mask, Float4 ifTrue, Float4 ifFalse) noexcept
{
    Float4 result{};
    for (int i = 0; i < 4; ++i)
    {
        result.m_Value[i] = mask.m_Value[i] != 0 ? ifTrue.m_Value[i] : ifFalse.m_Value[i];
    }
    return result;
}

inline float HorizontalSum(Float4 a) noexcept
{
    const float low = a.m_Value[0] + a.m_Value[2];
    const float high = a.m_Value[1] + a.m_Value[3];
    return low + high;
}

inline Int4 BitCastToInt(Float4 a) noexcept
{
    return Int4{{std::bit_cast<std::int32_t>(a.m_Value[0]), std::bit_cast<std::int32_t>(a.m_Value[1]), std::bit_cast<std::int32_t>(a.m_Value[2]), std::bit_cast<std::int32_t>(a.m_Value[3])}};
}

inline Int4 ConvertToIntTruncate(Float4 a) noexcept
{
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        const float value = a.m_Value[i];
        // 範囲外・NaN の変換は C++ では未定義動作のため、cvttps2dq と同じ INT32_MIN を明示的に返します。
        if (value >= -2147483648.0f && value < 2147483648.0f)
        {
            result.m_Value[i] = static_cast<std::int32_t>(value);
        }
        else
        {
            result.m_Value[i] = std::numeric_limits<std::int32_t>::min();
        }
    }
    return result;
}

inline Int4 operator+(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x + y; });
}

inline Int4 operator-(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x - y; });
}

inline Int4 operator*(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x * y; });
}

inline Int4 operator&(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x & y; });
}

inline Int4 operator|(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x | y; });
}

inline Int4 operator^(Int4 a, Int4 b) noexcept
{
    return detail::MapInt(a, b, [](std::uint32_t x, std::uint32_t y) { return x ^ y; });
}

inline Mask4 operator==(Int4 a, Int4 b) noexcept
{
    return detail::CompareInt(a, b, [](std::int32_t x, std::int32_t y) { return x == y; });
}

inline Mask4 operator>(Int4 a, Int4 b) noexcept
{
    return detail::CompareInt(a, b, [](std::int32_t x, std::int32_t y) { return x > y; });
}

inline Mask4 operator<(Int4 a, Int4 b) noexcept
{
    return detail::CompareInt(a, b, [](std::int32_t x, std::int32_t y) { return x < y; });
}

template<int Count>
Int4 ShiftLeft(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        result.m_Value[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(a.m_Value[i]) << Count);
    }
    return result;
}

template<int Count>
Int4 ShiftRightArithmetic(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        // C++20 以降、符号付き整数の右シフトは算術シフトと規定されています。
        result.m_Value[i] = a.m_Value[i] >> Count;
    }
    return result;
}

template<int Count>
Int4 ShiftRightLogical(Int4 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        result.m_Value[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(a.m_Value[i]) >> Count);
    }
    return result;
}

inline Int4 Select(Mask4 mask, Int4 ifTrue, Int4 ifFalse) noexcept
{
    Int4 result{};
    for (int i = 0; i < 4; ++i)
    {
        result.m_Value[i] = mask.m_Value[i] != 0 ? ifTrue.m_Value[i] : ifFalse.m_Value[i];
    }
    return result;
}

inline Float4 BitCastToFloat(Int4 a) noexcept
{
    return Float4{{std::bit_cast<float>(a.m_Value[0]), std::bit_cast<float>(a.m_Value[1]), std::bit_cast<float>(a.m_Value[2]), std::bit_cast<float>(a.m_Value[3])}};
}

inline Float4 ConvertToFloat(Int4 a) noexcept
{
    return Float4{{static_cast<float>(a.m_Value[0]), static_cast<float>(a.m_Value[1]), static_cast<float>(a.m_Value[2]), static_cast<float>(a.m_Value[3])}};
}

inline Mask4 operator&(Mask4 a, Mask4 b) noexcept
{
    return Mask4{{a.m_Value[0] & b.m_Value[0], a.m_Value[1] & b.m_Value[1], a.m_Value[2] & b.m_Value[2], a.m_Value[3] & b.m_Value[3]}};
}

inline Mask4 operator|(Mask4 a, Mask4 b) noexcept
{
    return Mask4{{a.m_Value[0] | b.m_Value[0], a.m_Value[1] | b.m_Value[1], a.m_Value[2] | b.m_Value[2], a.m_Value[3] | b.m_Value[3]}};
}

inline Mask4 operator^(Mask4 a, Mask4 b) noexcept
{
    return Mask4{{a.m_Value[0] ^ b.m_Value[0], a.m_Value[1] ^ b.m_Value[1], a.m_Value[2] ^ b.m_Value[2], a.m_Value[3] ^ b.m_Value[3]}};
}

inline Mask4 Not(Mask4 a) noexcept
{
    return Mask4{{~a.m_Value[0], ~a.m_Value[1], ~a.m_Value[2], ~a.m_Value[3]}};
}

inline int ToBits(Mask4 a) noexcept
{
    int bits = 0;
    for (int i = 0; i < 4; ++i)
    {
        if (a.m_Value[i] != 0)
        {
            bits |= 1 << i;
        }
    }
    return bits;
}
#endif

inline bool Any(Mask4 a) noexcept
{
    return ToBits(a) != 0;
}

inline bool All(Mask4 a) noexcept
{
    return ToBits(a) == 0xF;
}
}
