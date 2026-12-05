#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>
#include <limits>
#include <numeric>

#if defined(_M_X64) || defined(__x86_64__)
#include <emmintrin.h>
#endif

namespace Raven::ph::numerical
{
namespace
{
double DotSerial(std::span<const double> left, std::span<const double> right)
{
    return std::inner_product(left.begin(), left.end(), right.begin(), 0.0);
}

double DotSimd(std::span<const double> left, std::span<const double> right)
{
#if defined(_M_X64) || defined(__x86_64__)
    __m128d sum = _mm_setzero_pd();
    constexpr std::size_t width = 2;
    const auto vectorEnd = left.size() - left.size() % width;
    for (std::size_t i = 0; i < vectorEnd; i += width)
    {
        // span の先頭は 16 バイト境界に揃っているとは限らない。
        sum = _mm_add_pd(sum, _mm_mul_pd(_mm_loadu_pd(left.data() + i), _mm_loadu_pd(right.data() + i)));
    }
    double lanes[width]{};
    _mm_storeu_pd(lanes, sum);
    const double vectorSum = lanes[0] + lanes[1];
    return vectorSum + DotSerial(left.subspan(vectorEnd), right.subspan(vectorEnd));
#else
    return DotSerial(left, right);
#endif
}
}

double DotProduct(std::span<const double> left, std::span<const double> right,
    const CpuExecution& execution, DotWorkspace& workspace)
{
    if (left.size() != right.size())
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (execution.m_Mode == CpuExecutionMode::Simd)
    {
        return DotSimd(left, right);
    }
    if (execution.m_Mode != CpuExecutionMode::Jobs || execution.m_pJobs == nullptr)
    {
        return DotSerial(left, right);
    }

    auto& jobs = *execution.m_pJobs;
    const auto ranges = std::min(left.size(), jobs.GetWorkerCount());
    if (ranges < 2)
    {
        return DotSerial(left, right);
    }

    auto& pending = workspace.m_Pending;
    pending.reserve(ranges);
    const auto drain = [&pending]
    {
        for (auto& future : pending)
        {
            if (future.valid())
            {
                future.wait();
            }
        }
        pending.clear();
    };

    try
    {
        const auto baseSize = left.size() / ranges;
        const auto remainder = left.size() % ranges;
        std::size_t begin = 0;
        for (std::size_t range = 0; range < ranges; ++range)
        {
            const auto size = baseSize + (range < remainder ? 1u : 0u);
            auto future = jobs.Submit([a = left.subspan(begin, size), b = right.subspan(begin, size)]
            {
                return DotSerial(a, b);
            });
            if (future.valid() == false)
            {
                drain();
                return DotSerial(left, right);
            }
            pending.push_back(future.share());
            begin += size;
        }

        // 完了順を使うと丸めが実行ごとに変わるため、投入順で縮約する。
        double sum = 0.0;
        for (auto& future : pending)
        {
            sum += future.get();
        }
        pending.clear();
        return sum;
    }
    catch (...)
    {
        // 借用した span を読み続ける Job が残らないよう、例外を返す前に待つ。
        drain();
        throw;
    }
}

} // namespace Raven::ph::numerical
