#pragma once
#include "Raven/Math/Approximation/FastMath.h"
#include "Raven/Math/MathConstants.h"
#include <cmath>
#include <limits>
#include <numbers>
namespace Raven::math::simd
{
inline void MultiplyMatrix4(const float* pA, const float* pB, float* pOut) noexcept
{
    // C の i 行 = Σ_k A[i][k]·(B の k 行) として、B の行をそのまま Float4 で読み込んで計算します（転置不要）。
    const Float4 b0 = Float4::Load(pB);
    const Float4 b1 = Float4::Load(pB + 4);
    const Float4 b2 = Float4::Load(pB + 8);
    const Float4 b3 = Float4::Load(pB + 12);
    Float4 rows[4];
    for (int i = 0; i < 4; ++i)
    {
        const float* pRow = pA + i * 4;
        rows[i] = MulAdd(Float4::Splat(pRow[3]), b3, MulAdd(Float4::Splat(pRow[2]), b2, MulAdd(Float4::Splat(pRow[1]), b1, Float4::Splat(pRow[0]) * b0)));
    }
    for (int i = 0; i < 4; ++i)
    {
        rows[i].Store(pOut + i * 4);
    }
}

namespace sse2
{
using Float = Float4;
using Int = Int4;
using Mask = Mask4;
inline constexpr std::size_t Width = 4;

inline Float RoundKernel(Float x) noexcept
{
    return RoundNearest(x);
}

#define RAVEN_SIMD_KERNEL_ATTRIBUTE
#include "Raven/Math/SIMD/SimdKernels.inl"
#undef RAVEN_SIMD_KERNEL_ATTRIBUTE
}

#if RAVEN_SIMD_X86
namespace sse41
{
using Float = Float4;
using Int = Int4;
using Mask = Mask4;
inline constexpr std::size_t Width = 4;

RAVEN_SIMD_TARGET_SSE41 inline Float RoundKernel(Float x) noexcept
{
    return Float{_mm_round_ps(x.m_Value, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC)};
}

#define RAVEN_SIMD_KERNEL_ATTRIBUTE RAVEN_SIMD_TARGET_SSE41
#include "Raven/Math/SIMD/SimdKernels.inl"
#undef RAVEN_SIMD_KERNEL_ATTRIBUTE
}

namespace avx2
{
using Float = Float8;
using Int = Int8;
using Mask = Mask8;
inline constexpr std::size_t Width = 8;

RAVEN_SIMD_TARGET_AVX2 inline Float RoundKernel(Float x) noexcept
{
    return RoundNearest(x);
}

#define RAVEN_SIMD_KERNEL_ATTRIBUTE RAVEN_SIMD_TARGET_AVX2
#include "Raven/Math/SIMD/SimdKernels.inl"
#undef RAVEN_SIMD_KERNEL_ATTRIBUTE
}
#endif

using sse2::SinCos;
using sse2::Sin;
using sse2::Cos;
using sse2::Exp;
using sse2::Log;
using sse2::Dot;
using sse2::Cross;
using sse2::Length;
using sse2::Normalize;
using sse2::TransformPoint;
using sse2::TransformDirection;
#if RAVEN_SIMD_X86
using avx2::SinCos;
using avx2::Sin;
using avx2::Cos;
using avx2::Exp;
using avx2::Log;
using avx2::Dot;
using avx2::Cross;
using avx2::Length;
using avx2::Normalize;
using avx2::TransformPoint;
using avx2::TransformDirection;
#endif
}
