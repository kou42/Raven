#include "Raven/Math/SIMD/SimdDispatch.h"
#include "Raven/Math/SIMD/SimdMath.h"
#include "Raven/Math/Approximation/FastMath.h"
#include <cmath>
namespace Raven::math::simd
{
namespace
{
// SimdLevel ごとの関数を選ぶ共通処理です。Scalar は 1 要素ずつ fast:: の関数を呼びます。
// SSE4.1 / AVX2 の関数は target 属性付きなので、ResolveSimdLevel で CPU の対応を確認した後にだけ呼び出します。
enum class UnaryOperation
{
    Sin,
    Cos,
    Exp,
    Log,
};

float ApplyScalar(UnaryOperation operation, float x)
{
    switch (operation)
    {
    case UnaryOperation::Sin:
        return fast::FastSin(x);
    case UnaryOperation::Cos:
        return fast::FastCos(x);
    case UnaryOperation::Exp:
        return fast::FastExp(x);
    case UnaryOperation::Log:
        return fast::FastLog(x);
    }
    return x;
}

// 端数の埋め草です。Log は 1（結果 0）にして、無駄な NaN・-∞ の計算を避けます。
float GetFillValue(UnaryOperation operation)
{
    return operation == UnaryOperation::Log ? 1.0f : 0.0f;
}

// 各段階の配列関数はポインタと要素数だけを受け取るため、target 属性のない関数から呼んでも SIMD 値の受け渡し（ABI の違い）は起きません。
void RunSse2(UnaryOperation operation, const float* pInput, float* pOutput, std::size_t count)
{
    const float fillValue = GetFillValue(operation);
    switch (operation)
    {
    case UnaryOperation::Sin:
        sse2::ApplyToArray<sse2::SinOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Cos:
        sse2::ApplyToArray<sse2::CosOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Exp:
        sse2::ApplyToArray<sse2::ExpOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Log:
        sse2::ApplyToArray<sse2::LogOperation>(pInput, pOutput, count, fillValue);
        break;
    }
}

#if RAVEN_SIMD_X86
void RunSse41(UnaryOperation operation, const float* pInput, float* pOutput, std::size_t count)
{
    const float fillValue = GetFillValue(operation);
    switch (operation)
    {
    case UnaryOperation::Sin:
        sse41::ApplyToArray<sse41::SinOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Cos:
        sse41::ApplyToArray<sse41::CosOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Exp:
        sse41::ApplyToArray<sse41::ExpOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Log:
        sse41::ApplyToArray<sse41::LogOperation>(pInput, pOutput, count, fillValue);
        break;
    }
}

void RunAvx2(UnaryOperation operation, const float* pInput, float* pOutput, std::size_t count)
{
    const float fillValue = GetFillValue(operation);
    switch (operation)
    {
    case UnaryOperation::Sin:
        avx2::ApplyToArray<avx2::SinOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Cos:
        avx2::ApplyToArray<avx2::CosOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Exp:
        avx2::ApplyToArray<avx2::ExpOperation>(pInput, pOutput, count, fillValue);
        break;
    case UnaryOperation::Log:
        avx2::ApplyToArray<avx2::LogOperation>(pInput, pOutput, count, fillValue);
        break;
    }
}

#endif

bool ApplyUnary(UnaryOperation operation, std::span<const float> input, std::span<float> output, SimdLevel level)
{
    if (input.size() != output.size())
    {
        return false;
    }
    const std::size_t count = input.size();
    switch (ResolveSimdLevel(level))
    {
    case SimdLevel::Scalar:
        for (std::size_t i = 0; i < count; ++i)
        {
            output[i] = ApplyScalar(operation, input[i]);
        }
        return true;
    case SimdLevel::Sse2:
        RunSse2(operation, input.data(), output.data(), count);
        return true;
#if RAVEN_SIMD_X86
    case SimdLevel::Sse41:
        RunSse41(operation, input.data(), output.data(), count);
        return true;
    case SimdLevel::Avx2:
        RunAvx2(operation, input.data(), output.data(), count);
        return true;
#else
    default:
        RunSse2(operation, input.data(), output.data(), count);
        return true;
#endif
    }
    return false;
}

bool IsSameCount(const SoAVector3View& a, std::size_t count)
{
    return a.HasConsistentSize() == true && a.GetCount() == count;
}
}

bool SinArray(std::span<const float> input, std::span<float> output, SimdLevel level)
{
    return ApplyUnary(UnaryOperation::Sin, input, output, level);
}

bool CosArray(std::span<const float> input, std::span<float> output, SimdLevel level)
{
    return ApplyUnary(UnaryOperation::Cos, input, output, level);
}

bool ExpArray(std::span<const float> input, std::span<float> output, SimdLevel level)
{
    return ApplyUnary(UnaryOperation::Exp, input, output, level);
}

bool LogArray(std::span<const float> input, std::span<float> output, SimdLevel level)
{
    return ApplyUnary(UnaryOperation::Log, input, output, level);
}

bool DotArray(const SoAVector3View& a, const SoAVector3View& b, std::span<float> output, SimdLevel level)
{
    const std::size_t count = output.size();
    if (IsSameCount(a, count) == false || IsSameCount(b, count) == false)
    {
        return false;
    }
    switch (ResolveSimdLevel(level))
    {
    case SimdLevel::Scalar:
        for (std::size_t i = 0; i < count; ++i)
        {
            // SIMD 版と同じ順序 z·z + (y·y + x·x)（融合しない）で計算します。
            const float xx = a.m_X[i] * b.m_X[i];
            const float yy = a.m_Y[i] * b.m_Y[i];
            const float xy = yy + xx;
            const float zz = a.m_Z[i] * b.m_Z[i];
            output[i] = zz + xy;
        }
        return true;
#if RAVEN_SIMD_X86
    case SimdLevel::Sse41:
        sse41::DotArray(a.m_X.data(), a.m_Y.data(), a.m_Z.data(), b.m_X.data(), b.m_Y.data(), b.m_Z.data(), output.data(), count);
        return true;
    case SimdLevel::Avx2:
        avx2::DotArray(a.m_X.data(), a.m_Y.data(), a.m_Z.data(), b.m_X.data(), b.m_Y.data(), b.m_Z.data(), output.data(), count);
        return true;
#endif
    default:
        sse2::DotArray(a.m_X.data(), a.m_Y.data(), a.m_Z.data(), b.m_X.data(), b.m_Y.data(), b.m_Z.data(), output.data(), count);
        return true;
    }
}

bool NormalizeArray(const SoAVector3View& input, const SoAVector3Span& output, SimdLevel level)
{
    const std::size_t count = input.GetCount();
    if (IsSameCount(input, count) == false || IsSameCount(output.AsView(), count) == false)
    {
        return false;
    }
    switch (ResolveSimdLevel(level))
    {
    case SimdLevel::Scalar:
        for (std::size_t i = 0; i < count; ++i)
        {
            const float x = input.m_X[i];
            const float y = input.m_Y[i];
            const float z = input.m_Z[i];
            const float length = std::sqrt(z * z + (y * y + x * x));
            const bool isValid = length > 0.0f;
            const float inverse = 1.0f / (isValid == true ? length : 1.0f);
            output.m_X[i] = isValid == true ? x * inverse : 0.0f;
            output.m_Y[i] = isValid == true ? y * inverse : 0.0f;
            output.m_Z[i] = isValid == true ? z * inverse : 0.0f;
        }
        return true;
#if RAVEN_SIMD_X86
    case SimdLevel::Sse41:
        sse41::NormalizeArray(input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
    case SimdLevel::Avx2:
        avx2::NormalizeArray(input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
#endif
    default:
        sse2::NormalizeArray(input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
    }
}

bool TransformPointArray(std::span<const float, 16> matrix, const SoAVector3View& input, const SoAVector3Span& output, SimdLevel level)
{
    const std::size_t count = input.GetCount();
    if (IsSameCount(input, count) == false || IsSameCount(output.AsView(), count) == false)
    {
        return false;
    }
    const float* pMatrix = matrix.data();
    switch (ResolveSimdLevel(level))
    {
    case SimdLevel::Scalar:
        for (std::size_t i = 0; i < count; ++i)
        {
            const float x = input.m_X[i];
            const float y = input.m_Y[i];
            const float z = input.m_Z[i];
            float result[3];
            for (int row = 0; row < 3; ++row)
            {
                const float* pRow = pMatrix + row * 4;
                // SIMD 版の TransformRow と同じ順序 ((m0·x + m3) + m1·y) + m2·z で計算します。
                const float term0 = pRow[0] * x;
                const float sum0 = term0 + pRow[3];
                const float term1 = pRow[1] * y;
                const float sum1 = term1 + sum0;
                const float term2 = pRow[2] * z;
                result[row] = term2 + sum1;
            }
            output.m_X[i] = result[0];
            output.m_Y[i] = result[1];
            output.m_Z[i] = result[2];
        }
        return true;
#if RAVEN_SIMD_X86
    case SimdLevel::Sse41:
        sse41::TransformPointArray(pMatrix, input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
    case SimdLevel::Avx2:
        avx2::TransformPointArray(pMatrix, input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
#endif
    default:
        sse2::TransformPointArray(pMatrix, input.m_X.data(), input.m_Y.data(), input.m_Z.data(), output.m_X.data(), output.m_Y.data(), output.m_Z.data(), count);
        return true;
    }
}
}
