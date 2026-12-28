#include "Raven/Core/Jobs/JobGroup.h"

#include <algorithm>
#include <stdexcept>

namespace Raven
{

template<typename Function>
auto JobSystem::Submit(Function&& function) -> std::future<std::invoke_result_t<Function>>
{
    using Result = std::invoke_result_t<Function>;
    auto task = std::make_shared<std::packaged_task<Result()>>(std::forward<Function>(function));
    auto future = task->get_future();
    if (Enqueue([task]() { (*task)(); }) == false)
    {
        return {};
    }
    return future;
}

template<typename Function>
void JobSystem::ParallelFor(std::size_t begin, std::size_t end, std::size_t grainSize, Function&& function)
{
    if (end < begin || grainSize == 0)
    {
        throw std::invalid_argument("ParallelFor requires begin <= end and a positive grain size");
    }
    if (begin == end)
    {
        return;
    }
    if (IsStopping() == true)
    {
        throw std::runtime_error("ParallelFor: JobSystem is stopping");
    }

    const auto runRange = [&function](std::size_t first, std::size_t last)
    {
        for (std::size_t index = first; index < last; ++index)
        {
            std::invoke(function, index);
        }
    };

    const std::size_t count = end - begin;
    // 同じPoolのWorkerを待機で占有すると、後続Jobを実行できなくなる。
    if (count <= grainSize || GetWorkerCount() == 1 || IsWorkerThread() == true)
    {
        runRange(begin, end);
        return;
    }

    // 切り上げ加算でsize_tを溢れさせず、投入前に全区画の作業領域を確保する。
    std::vector<std::function<void()>> tasks;
    tasks.reserve(1 + (count - 1) / grainSize);
    for (std::size_t first = begin; first < end;)
    {
        const std::size_t last = first + std::min(grainSize, end - first);
        tasks.emplace_back([runRange, first, last]() { runRange(first, last); });
        first = last;
    }

    JobGroup group(*this);
    std::exception_ptr submissionFailure;
    try
    {
        for (auto& task : tasks)
        {
            if (group.Submit(std::move(task)) != JobGroup::SubmitResult::Accepted)
            {
                throw std::runtime_error("ParallelFor: JobSystem rejected a range");
            }
        }
    }
    catch (...)
    {
        submissionFailure = std::current_exception();
    }

    // 部分受付でも借用中のCallableを残さず、既に実行した区画を再投入しない。
    group.Seal();
    group.Wait();
    if (submissionFailure != nullptr)
    {
        std::rethrow_exception(submissionFailure);
    }
    const auto summary = group.GetSummary();
    if (summary.m_FirstFailure != nullptr)
    {
        std::rethrow_exception(summary.m_FirstFailure);
    }
}

} // namespace Raven
