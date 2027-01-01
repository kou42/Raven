#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"
#if RAVEN_PHYSICS_ENABLE_JOBS
#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"
#endif

#include <algorithm>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <utility>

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

#if RAVEN_PHYSICS_ENABLE_JOBS
struct DotRange
{
    std::size_t m_Begin;
    std::size_t m_Size;
};

DotRange SplitRange(std::size_t count, std::size_t ranges, std::size_t index)
{
    // 余りは先頭の区画から配る。両経路で区画境界を揃えて丸め順を維持する。
    const auto baseSize = count / ranges;
    const auto remainder = count % ranges;
    return { index * baseSize + std::min(index, remainder), baseSize + (index < remainder ? 1u : 0u) };
}

[[noreturn]] void ThrowGraphError(const JobError& error)
{
    if (error.m_Code == JobErrorCode::ResourceFailure)
    {
        throw std::bad_alloc();
    }
    throw std::logic_error("DotProduct: invalid JobGraph");
}

double DotGraph(std::span<const double> left, std::span<const double> right,
    JobSystem& jobs, std::size_t ranges, std::vector<double>& partialSums)
{
    partialSums.resize(ranges);
    JobGraphBuilder builder;
    double sum = 0.0;
    // 全区画の成功後に一つのJobが固定順で加算する。失敗時は縮約を実行しない。
    const auto reduction = builder.AddJob("DotReduction", [&]
    {
        sum = std::accumulate(partialSums.begin(), partialSums.end(), 0.0);
    });
    if (reduction.HasValue() == false)
    {
        ThrowGraphError(reduction.GetError());
    }
    for (std::size_t index = 0; index < ranges; ++index)
    {
        const auto range = SplitRange(left.size(), ranges, index);
        const auto partial = builder.AddJob("DotPartial",
            [a = left.subspan(range.m_Begin, range.m_Size), b = right.subspan(range.m_Begin, range.m_Size),
                &partialSums, index]
            {
                partialSums[index] = DotSerial(a, b);
            });
        if (partial.HasValue() == false)
        {
            ThrowGraphError(partial.GetError());
        }
        const auto dependency = builder.AddDependency(partial.GetValue(), reduction.GetValue());
        if (dependency.HasValue() == false)
        {
            ThrowGraphError(dependency.GetError());
        }
    }

    auto graph = std::move(builder).Compile();
    if (graph.HasValue() == false)
    {
        ThrowGraphError(graph.GetError());
    }
    auto run = JobGraphExecutor(jobs).Execute(std::move(graph.GetValue()));
    if (run.HasValue() == false)
    {
        // Graphの受付拒否では一件も公開されないため、入力全体を直列で処理できる。
        if (run.GetError().m_Code == JobErrorCode::RejectedStopping)
        {
            return DotSerial(left, right);
        }
        ThrowGraphError(run.GetError());
    }
    // 借用したspan、部分和、sumの寿命を保つため、例外時も全頂点の終端を待つ。
    const auto completed = run.GetValue().RethrowIfFailed();
    if (completed.HasValue() == false)
    {
        ThrowGraphError(completed.GetError());
    }
    return sum;
}
#endif
}

bool IsCpuExecutionModeAvailable(CpuExecutionMode mode) noexcept
{
    switch (mode)
    {
    case CpuExecutionMode::Serial:
        return true;
    case CpuExecutionMode::Simd:
#if defined(_M_X64) || defined(__x86_64__)
        return true;
#else
        return false;
#endif
    case CpuExecutionMode::Jobs:
    case CpuExecutionMode::JobGraph:
        return RAVEN_PHYSICS_ENABLE_JOBS != 0;
    default:
        return false;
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
#if RAVEN_PHYSICS_ENABLE_JOBS
    if (execution.m_pJobs == nullptr ||
        (execution.m_Mode != CpuExecutionMode::Jobs && execution.m_Mode != CpuExecutionMode::JobGraph))
    {
        return DotSerial(left, right);
    }

    auto& jobs = *execution.m_pJobs;
    // Jobs と JobGraph の両方で同一 Pool の Worker が自分の完了を待たないようにする。
    if (jobs.IsWorkerThread())
    {
        return DotSerial(left, right);
    }
    const auto ranges = std::min(left.size(), jobs.GetWorkerCount());
    if (ranges < 2)
    {
        return DotSerial(left, right);
    }

    if (execution.m_Mode == CpuExecutionMode::JobGraph)
    {
        return DotGraph(left, right, jobs, ranges, workspace.m_PartialSums);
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
        for (std::size_t range = 0; range < ranges; ++range)
        {
            const auto part = SplitRange(left.size(), ranges, range);
            auto future = jobs.Submit([a = left.subspan(part.m_Begin, part.m_Size),
                b = right.subspan(part.m_Begin, part.m_Size)]
            {
                return DotSerial(a, b);
            });
            if (future.valid() == false)
            {
                drain();
                return DotSerial(left, right);
            }
            pending.push_back(future.share());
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
#else
    // JobSystem の実体もリンクも不要。借用ポインタには触れない。
    (void)workspace;
    return DotSerial(left, right);
#endif
}

} // namespace Raven::ph::numerical
