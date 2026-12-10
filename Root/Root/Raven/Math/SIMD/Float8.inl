#pragma once
#if RAVEN_SIMD_X86
namespace Raven::math::simd
{
RAVEN_SIMD_TARGET_AVX2 inline Float8 Float8::Zero() noexcept
{
    return Float8{_mm256_setzero_ps()};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Float8::Splat(float value) noexcept
{
    return Float8{_mm256_set1_ps(value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Float8::Set(float x0, float x1, float x2, float x3, float x4, float x5, float x6, float x7) noexcept
{
    return Float8{_mm256_set_ps(x7, x6, x5, x4, x3, x2, x1, x0)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Float8::Load(const float* pSource) noexcept
{
    return Float8{_mm256_loadu_ps(pSource)};
}

RAVEN_SIMD_TARGET_AVX2 inline void Float8::Store(float* pDestination) const noexcept
{
    _mm256_storeu_ps(pDestination, m_Value);
}

RAVEN_SIMD_TARGET_AVX2 inline float Float8::GetLane(int index) const noexcept
{
    alignas(32) float lanes[8];
    _mm256_store_ps(lanes, m_Value);
    return lanes[index & 7];
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 Int8::Splat(std::int32_t value) noexcept
{
    return Int8{_mm256_set1_epi32(value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 Int8::Set(std::int32_t x0, std::int32_t x1, std::int32_t x2, std::int32_t x3, std::int32_t x4, std::int32_t x5, std::int32_t x6, std::int32_t x7) noexcept
{
    return Int8{_mm256_set_epi32(x7, x6, x5, x4, x3, x2, x1, x0)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 Int8::Load(const std::int32_t* pSource) noexcept
{
    return Int8{_mm256_loadu_si256(reinterpret_cast<const __m256i*>(pSource))};
}

RAVEN_SIMD_TARGET_AVX2 inline void Int8::Store(std::int32_t* pDestination) const noexcept
{
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(pDestination), m_Value);
}

RAVEN_SIMD_TARGET_AVX2 inline std::int32_t Int8::GetLane(int index) const noexcept
{
    alignas(32) std::int32_t lanes[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lanes), m_Value);
    return lanes[index & 7];
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 operator+(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_add_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 operator-(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_sub_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 operator*(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_mul_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 operator/(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_div_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 operator-(Float8 a) noexcept
{
    return Float8{_mm256_xor_ps(a.m_Value, _mm256_set1_ps(-0.0f))};
}

// AVX の比較述語は順序付き・非シグナリング（_CMP_*_OQ）を使い、SSE の cmpltps 等と同じ NaN の扱いにします（!= のみ順序なし _CMP_NEQ_UQ）。
RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_LT_OQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<=(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_LE_OQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_GT_OQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>=(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_GE_OQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator==(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_EQ_OQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator!=(Float8 a, Float8 b) noexcept
{
    return Mask8{_mm256_cmp_ps(a.m_Value, b.m_Value, _CMP_NEQ_UQ)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 MulAdd(Float8 a, Float8 b, Float8 c) noexcept
{
    return Float8{_mm256_fmadd_ps(a.m_Value, b.m_Value, c.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Min(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_min_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Max(Float8 a, Float8 b) noexcept
{
    return Float8{_mm256_max_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Abs(Float8 a) noexcept
{
    return Float8{_mm256_andnot_ps(_mm256_set1_ps(-0.0f), a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Sqrt(Float8 a) noexcept
{
    return Float8{_mm256_sqrt_ps(a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 RoundNearest(Float8 a) noexcept
{
    return Float8{_mm256_round_ps(a.m_Value, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 Select(Mask8 mask, Float8 ifTrue, Float8 ifFalse) noexcept
{
    return Float8{_mm256_blendv_ps(ifFalse.m_Value, ifTrue.m_Value, mask.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline float HorizontalSum(Float8 a) noexcept
{
    // 上下 128 ビットを足して (x0 + x4, x1 + x5, x2 + x6, x3 + x7) にし、Float4 と同じ順序で畳み込みます。
    const __m128 low = _mm256_castps256_ps128(a.m_Value);
    const __m128 high = _mm256_extractf128_ps(a.m_Value, 1);
    const __m128 quad = _mm_add_ps(low, high);
    const __m128 pair = _mm_add_ps(quad, _mm_movehl_ps(quad, quad));
    return _mm_cvtss_f32(_mm_add_ss(pair, _mm_shuffle_ps(pair, pair, _MM_SHUFFLE(1, 1, 1, 1))));
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 BitCastToInt(Float8 a) noexcept
{
    return Int8{_mm256_castps_si256(a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 ConvertToIntTruncate(Float8 a) noexcept
{
    return Int8{_mm256_cvttps_epi32(a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator+(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_add_epi32(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator-(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_sub_epi32(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator*(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_mullo_epi32(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator&(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_and_si256(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator|(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_or_si256(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 operator^(Int8 a, Int8 b) noexcept
{
    return Int8{_mm256_xor_si256(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator==(Int8 a, Int8 b) noexcept
{
    return Mask8{_mm256_castsi256_ps(_mm256_cmpeq_epi32(a.m_Value, b.m_Value))};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator>(Int8 a, Int8 b) noexcept
{
    return Mask8{_mm256_castsi256_ps(_mm256_cmpgt_epi32(a.m_Value, b.m_Value))};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator<(Int8 a, Int8 b) noexcept
{
    return Mask8{_mm256_castsi256_ps(_mm256_cmpgt_epi32(b.m_Value, a.m_Value))};
}

template<int Count>
RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftLeft(Int8 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int8{_mm256_slli_epi32(a.m_Value, Count)};
}

template<int Count>
RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftRightArithmetic(Int8 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int8{_mm256_srai_epi32(a.m_Value, Count)};
}

template<int Count>
RAVEN_SIMD_TARGET_AVX2 inline Int8 ShiftRightLogical(Int8 a) noexcept
{
    static_assert(Count >= 0 && Count < 32);
    return Int8{_mm256_srli_epi32(a.m_Value, Count)};
}

RAVEN_SIMD_TARGET_AVX2 inline Int8 Select(Mask8 mask, Int8 ifTrue, Int8 ifFalse) noexcept
{
    return Int8{_mm256_castps_si256(_mm256_blendv_ps(_mm256_castsi256_ps(ifFalse.m_Value), _mm256_castsi256_ps(ifTrue.m_Value), mask.m_Value))};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 BitCastToFloat(Int8 a) noexcept
{
    return Float8{_mm256_castsi256_ps(a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Float8 ConvertToFloat(Int8 a) noexcept
{
    return Float8{_mm256_cvtepi32_ps(a.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator&(Mask8 a, Mask8 b) noexcept
{
    return Mask8{_mm256_and_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator|(Mask8 a, Mask8 b) noexcept
{
    return Mask8{_mm256_or_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 operator^(Mask8 a, Mask8 b) noexcept
{
    return Mask8{_mm256_xor_ps(a.m_Value, b.m_Value)};
}

RAVEN_SIMD_TARGET_AVX2 inline Mask8 Not(Mask8 a) noexcept
{
    return Mask8{_mm256_xor_ps(a.m_Value, _mm256_castsi256_ps(_mm256_set1_epi32(-1)))};
}

RAVEN_SIMD_TARGET_AVX2 inline int ToBits(Mask8 a) noexcept
{
    return _mm256_movemask_ps(a.m_Value);
}

RAVEN_SIMD_TARGET_AVX2 inline bool Any(Mask8 a) noexcept
{
    return ToBits(a) != 0;
}

RAVEN_SIMD_TARGET_AVX2 inline bool All(Mask8 a) noexcept
{
    return ToBits(a) == 0xFF;
}
}
#endif
