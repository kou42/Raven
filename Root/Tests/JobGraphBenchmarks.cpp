// JobGraph改修 JG08・JG09 の計測。
//
// - rebuild: 登録・Compile・一回限りのExecuteを毎回行う。reuse: 同じGraphを再実行する。
//   profile: reuseと同じ処理で、頂点ごとの記録を有効にする。
// - 時間は登録開始（reuse / profileではExecute開始）からWaitの復帰まで。3方式の測定順は毎回入れ替える。
// - 内訳はprofile方式の記録による。buildはrebuild方式での登録時間、notifyは全終端からWaitの復帰まで。
//   notifyにはprofileの完了時刻以後のcapture解放と、待機スレッドの起床を含む。
// - boundは実測したJob時間から求めたMakespanの下限で、max(合計 / Worker数, 最長経路)。
//   gapはMakespan / bound。スケジュール順・Queue競合・起床の改善で縮められる余地の上限を示す。
// - late_chainは独立Jobの後に直列の経路を登録し、投入順の実行で最長経路が遅れる形状。
//   unevenは16件に1件だけ16倍の処理を行う。
// - absent_runsは、Jobを1件も実行しなかったWorkerがいるrunの割合。last_joinは、参加したWorkerのうち
//   最後の1本が最初のJobを始めた時刻。同時に実行できるJobがWorker数より少ない形状では、不参加は正常。
// - --pin-strideはWorkerを論理CPUへ固定し、OSの配置による影響を切り分ける。製品の動作は変更しない。
// - 割当は時間計測と別の試行で、全スレッドのoperator newの回数と要求バイト数を数える。
//   newの置換はこの実行ファイルだけに限る。
// 時間は環境に依存する参考値で、合否には使わない。結果の一致だけをCheckで検査する。
#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <new>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// winspool.hのAddJobマクロが、JobGraphBuilder::AddJobの呼び出しを書き換えるのを防ぐ。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#else
#include <pthread.h>
#include <sched.h>
#endif

namespace
{
std::atomic<bool> g_IsCounting = false;
std::atomic<std::size_t> g_AllocationCount = 0;
std::atomic<std::size_t> g_AllocationBytes = 0;
}

void* operator new(std::size_t size)
{
    if (g_IsCounting.load(std::memory_order_relaxed) == true)
    {
        g_AllocationCount.fetch_add(1, std::memory_order_relaxed);
        g_AllocationBytes.fetch_add(size, std::memory_order_relaxed);
    }
    if (void* pMemory = std::malloc(std::max<std::size_t>(size, 1)))
    {
        return pMemory;
    }
    throw std::bad_alloc();
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

namespace
{
namespace Numerical = Raven::ph::numerical;
using Clock = std::chrono::steady_clock;

void Check(bool passed, const char* message)
{
    if (passed == false)
    {
        throw std::runtime_error(message);
    }
}

double ToMicroseconds(Clock::duration duration)
{
    return std::chrono::duration<double, std::micro>(duration).count();
}

double GetPercentile(std::vector<double> samples, double ratio)
{
    std::ranges::sort(samples);
    return samples[static_cast<std::size_t>(ratio * static_cast<double>(samples.size() - 1))];
}

struct AllocationCount
{
    std::size_t m_Count;
    std::size_t m_Bytes;
};

template<typename TFunction>
AllocationCount CountAllocations(TFunction&& function)
{
    g_AllocationCount = 0;
    g_AllocationBytes = 0;
    g_IsCounting = true;
    function();
    g_IsCounting = false;
    return { g_AllocationCount.load(), g_AllocationBytes.load() };
}

struct Shape
{
    const char* m_pName;
    std::vector<std::vector<std::size_t>> m_Parents;
};

std::vector<Shape> CreateShapes(std::size_t count)
{
    Shape chain{ "chain", std::vector<std::vector<std::size_t>>(count) };
    Shape wide{ "wide", std::vector<std::vector<std::size_t>>(count) };
    Shape reduction{ "reduction", std::vector<std::vector<std::size_t>>(count) };
    Shape lateChain{ "late_chain", std::vector<std::vector<std::size_t>>(count) };
    Shape sparse{ "sparse", std::vector<std::vector<std::size_t>>(count) };
    std::mt19937 random(20261229);
    for (std::size_t index = 1; index < count; ++index)
    {
        chain.m_Parents[index].push_back(index - 1);
        // 後半の1/4を一本の経路にする。
        if (index > count - count / 4)
        {
            lateChain.m_Parents[index].push_back(index - 1);
        }
        // 先頭から分岐し、末尾で合流する。
        if (index + 1 < count)
        {
            reduction.m_Parents[index].push_back(0);
            reduction.m_Parents[count - 1].push_back(index);
        }
        for (std::size_t parent = 0; parent < index; ++parent)
        {
            if (random() % 64 == 0)
            {
                sparse.m_Parents[index].push_back(parent);
            }
        }
    }
    return { std::move(chain), std::move(wide), std::move(reduction), std::move(sparse), std::move(lateChain) };
}

std::uint64_t Compute(std::uint64_t value, std::size_t iterations)
{
    for (std::size_t index = 0; index < iterations; ++index)
    {
        value = value * 6364136223846793005ull + 1442695040888963407ull;
        value ^= value >> 29u;
    }
    return value;
}

struct Workload
{
    const Shape& m_Shape;
    std::size_t m_Iterations;
    std::vector<std::uint64_t> m_Values;
    bool m_IsUneven = false;

    void Run(std::size_t index)
    {
        std::uint64_t value = index + 1;
        for (const auto parent : m_Shape.m_Parents[index])
        {
            value += m_Values[parent];
        }
        constexpr std::size_t unevenInterval = 16;
        constexpr std::size_t unevenScale = 16;
        const bool isHeavy = m_IsUneven && index % unevenInterval == 0;
        m_Values[index] = Compute(value, isHeavy ? m_Iterations * unevenScale : m_Iterations);
    }
};

void RegisterGraph(Raven::JobGraphBuilder& builder, Workload& workload)
{
    const auto count = workload.m_Shape.m_Parents.size();
    std::vector<Raven::JobGraphNodeHandle> handles;
    handles.reserve(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        handles.push_back(builder.AddJob("job", [&workload, index] { workload.Run(index); }).GetValue());
        for (const auto parent : workload.m_Shape.m_Parents[index])
        {
            Check(builder.AddDependency(handles[parent], handles[index]).HasValue(), "dependency");
        }
    }
}

void Finish(const Raven::JobResult<Raven::JobGraphRunHandle>& run)
{
    Check(run.HasValue() && run.GetValue().RethrowIfFailed().HasValue(), "run");
}

// 実行順や並列化の費用を除いた下限。親の添字は常に子より小さい。
double GetMakespanBound(const Shape& shape, const Raven::JobGraphProfile& profile)
{
    std::vector<double> path(shape.m_Parents.size());
    double longest = 0.0;
    for (std::size_t index = 0; index < path.size(); ++index)
    {
        for (const auto parent : shape.m_Parents[index])
        {
            path[index] = std::max(path[index], path[parent]);
        }
        path[index] += ToMicroseconds(profile.m_Nodes[index].GetExecutionTime());
        longest = std::max(longest, path[index]);
    }
    const double average = ToMicroseconds(profile.GetTotalExecutionTime()) / static_cast<double>(profile.m_WorkerCount);
    return std::max(longest, average);
}

struct Participation
{
    std::size_t m_WorkerCount = 0;
    double m_LastJoin = 0.0;
};

Participation GetParticipation(const Raven::JobGraphProfile& profile)
{
    std::vector<double> firstStarts(profile.m_WorkerCount, -1.0);
    for (const auto& node : profile.m_Nodes)
    {
        double& firstStart = firstStarts[node.m_WorkerIndex.value()];
        const double started = ToMicroseconds(node.m_StartedAt);
        if (firstStart < 0.0 || started < firstStart)
        {
            firstStart = started;
        }
    }
    Participation result;
    for (const double firstStart : firstStarts)
    {
        if (firstStart >= 0.0)
        {
            ++result.m_WorkerCount;
            result.m_LastJoin = std::max(result.m_LastJoin, firstStart);
        }
    }
    return result;
}

bool PinCurrentThread(std::size_t cpu)
{
#ifdef _WIN32
    // Processor Groupは切り替えないため、現在のGroup内の64論理CPUまでを対象にする。
    return cpu < 64 && SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{ 1 } << cpu) != 0;
#else
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#endif
}

void PinWorkers(Raven::JobSystem& jobs, std::size_t stride)
{
    const auto workers = jobs.GetWorkerCount();
    Check((workers - 1) * stride < std::thread::hardware_concurrency(), "not enough logical processors to pin");
    // 全員が揃うまで戻らないJobをWorker数だけ投入し、各Workerに1件ずつ実行させる。
    std::barrier rendezvous(static_cast<std::ptrdiff_t>(workers));
    std::vector<std::future<bool>> results;
    for (std::size_t index = 0; index < workers; ++index)
    {
        results.push_back(jobs.Submit([&rendezvous, cpu = index * stride]
        {
            const bool isPinned = PinCurrentThread(cpu);
            rendezvous.arrive_and_wait();
            return isPinned;
        }));
    }
    bool isPinned = true;
    for (auto& result : results)
    {
        isPinned = result.get() && isPinned;
    }
    Check(isPinned, "pin worker");
}

void MeasureShape(Raven::JobSystem& jobs, const Shape& shape, const char* pGrain, std::size_t iterations,
    std::size_t samples, bool isUneven = false)
{
    Raven::JobGraphExecutor executor(jobs);
    const auto count = shape.m_Parents.size();
    Workload workload{ shape, iterations, std::vector<std::uint64_t>(count), isUneven };
    std::vector<double> serial;
    for (std::size_t sample = 0; sample < samples; ++sample)
    {
        const auto started = Clock::now();
        for (std::size_t index = 0; index < count; ++index)
        {
            workload.Run(index);
        }
        serial.push_back(ToMicroseconds(Clock::now() - started));
    }
    const auto expected = workload.m_Values;

    Raven::JobGraphBuilder reusableBuilder;
    RegisterGraph(reusableBuilder, workload);
    auto graph = std::move(reusableBuilder).Compile().GetValue();
    double buildTime = 0.0;
    Raven::JobGraphProfile profile;
    double notifyTime = 0.0;
    const auto runMode = [&](std::size_t mode)
    {
        const auto started = Clock::now();
        if (mode == 0)
        {
            Raven::JobGraphBuilder builder;
            RegisterGraph(builder, workload);
            buildTime = ToMicroseconds(Clock::now() - started);
            auto compiled = std::move(builder).Compile().GetValue();
            Finish(executor.Execute(std::move(compiled)));
            return ToMicroseconds(Clock::now() - started);
        }
        const auto run = executor.Execute(graph, { mode == 2 });
        Finish(run);
        const auto elapsed = Clock::now() - started;
        if (mode == 2)
        {
            profile = run.GetValue().GetProfile().GetValue();
            notifyTime = ToMicroseconds(elapsed - profile.m_PrepareTime - profile.m_Makespan);
        }
        return ToMicroseconds(elapsed);
    };

    constexpr std::size_t modeCount = 3;
    constexpr std::size_t warmup = 5;
    constexpr std::array<const char*, modeCount> names{ "rebuild", "reuse", "profile" };
    std::array<std::vector<double>, modeCount> times;
    enum Part { Build, Compile, Prepare, FirstStart, QueueWait, Execution, Makespan, Notify, Utilization, Bound, Gap, LastJoin, PartCount };
    std::array<std::vector<double>, PartCount> parts;
    std::size_t absentRuns = 0;
    auto minimumWorkers = jobs.GetWorkerCount();
    for (std::size_t sample = 0; sample < samples + warmup; ++sample)
    {
        for (std::size_t order = 0; order < modeCount; ++order)
        {
            const auto mode = (sample + order) % modeCount;
            std::ranges::fill(workload.m_Values, 0);
            const double elapsed = runMode(mode);
            Check(workload.m_Values == expected, "graph result differs from serial");
            if (sample < warmup)
            {
                continue;
            }
            times[mode].push_back(elapsed);
            if (mode == 0)
            {
                parts[Build].push_back(buildTime);
            }
            if (mode == 2)
            {
                double queueWait = 0.0;
                auto firstStart = std::chrono::nanoseconds::max();
                for (const auto& node : profile.m_Nodes)
                {
                    queueWait += ToMicroseconds(node.GetQueueWait());
                    firstStart = std::min(firstStart, node.m_StartedAt);
                }
                parts[Compile].push_back(ToMicroseconds(profile.m_CompileTime));
                parts[Prepare].push_back(ToMicroseconds(profile.m_PrepareTime));
                parts[FirstStart].push_back(ToMicroseconds(firstStart));
                parts[QueueWait].push_back(queueWait / static_cast<double>(count));
                parts[Execution].push_back(ToMicroseconds(profile.GetTotalExecutionTime()) / static_cast<double>(count));
                parts[Makespan].push_back(ToMicroseconds(profile.m_Makespan));
                parts[Notify].push_back(notifyTime);
                const double bound = GetMakespanBound(shape, profile);
                parts[Bound].push_back(bound);
                parts[Gap].push_back(ToMicroseconds(profile.m_Makespan) / bound);
                parts[Utilization].push_back(100.0 * profile.GetWorkerUtilization());
                const auto participation = GetParticipation(profile);
                parts[LastJoin].push_back(participation.m_LastJoin);
                absentRuns += participation.m_WorkerCount < profile.m_WorkerCount ? 1u : 0u;
                minimumWorkers = std::min(minimumWorkers, participation.m_WorkerCount);
            }
        }
    }

    std::printf("%s %s V=%zu A=%zu workers=%zu serial_us=%.2f\n", shape.m_pName, pGrain, count,
        profile.m_ArcCount, jobs.GetWorkerCount(), GetPercentile(serial, 0.5));
    for (std::size_t mode = 0; mode < modeCount; ++mode)
    {
        const auto allocations = CountAllocations([&]
        {
            if (mode == 0)
            {
                Raven::JobGraphBuilder builder;
                RegisterGraph(builder, workload);
                Finish(executor.Execute(std::move(builder).Compile().GetValue()));
            }
            else
            {
                Finish(executor.Execute(graph, { mode == 2 }));
            }
        });
        std::printf("  %-8s median_us=%.2f p95_us=%.2f alloc=%zu bytes=%zu\n", names[mode],
            GetPercentile(times[mode], 0.5), GetPercentile(times[mode], 0.95), allocations.m_Count, allocations.m_Bytes);
    }
    const auto median = [&](Part part) { return GetPercentile(parts[part], 0.5); };
    std::printf("  parts_us build=%.2f compile=%.2f prepare=%.2f first_start=%.2f queue_per_job=%.3f"
        " run_per_job=%.3f makespan=%.2f notify=%.2f utilization=%.1f%% bound=%.2f gap=%.2f\n",
        median(Build), median(Compile), median(Prepare), median(FirstStart), median(QueueWait),
        median(Execution), median(Makespan), median(Notify), median(Utilization), median(Bound), median(Gap));
    std::printf("  workers absent_runs=%.1f%% minimum=%zu last_join_us=%.2f last_join_p95_us=%.2f\n",
        100.0 * static_cast<double>(absentRuns) / static_cast<double>(samples), minimumWorkers,
        median(LastJoin), GetPercentile(parts[LastJoin], 0.95));
    std::fflush(stdout);
}

// CpuDotProductのJobGraph経路と同じ区画・縮約順で、Graphだけを再利用する比較用の実装。
class ReusableDot
{
public:
    ReusableDot(Raven::JobSystem& jobs, const std::vector<double>& left, const std::vector<double>& right)
        : m_Executor(jobs)
        , m_Partials(std::min(left.size(), jobs.GetWorkerCount()))
        , m_Graph(BuildGraph(left, right))
    {
    }

    double Run()
    {
        Finish(m_Executor.Execute(m_Graph));
        return m_Sum;
    }

private:
    Raven::CompiledJobGraph BuildGraph(const std::vector<double>& left, const std::vector<double>& right)
    {
        Raven::JobGraphBuilder builder;
        const auto reduction = builder.AddJob("DotReduction", [this]
        {
            m_Sum = std::accumulate(m_Partials.begin(), m_Partials.end(), 0.0);
        }).GetValue();
        const auto baseSize = left.size() / m_Partials.size();
        const auto remainder = left.size() % m_Partials.size();
        std::size_t begin = 0;
        for (std::size_t index = 0; index < m_Partials.size(); ++index)
        {
            const auto end = begin + baseSize + (index < remainder ? 1u : 0u);
            const auto partial = builder.AddJob("DotPartial", [this, &left, &right, begin, end, index]
            {
                double sum = 0.0;
                for (std::size_t element = begin; element < end; ++element)
                {
                    sum += left[element] * right[element];
                }
                m_Partials[index] = sum;
            }).GetValue();
            Check(builder.AddDependency(partial, reduction).HasValue(), "dot dependency");
            begin = end;
        }
        return std::move(builder).Compile().GetValue();
    }

    Raven::JobGraphExecutor m_Executor;
    std::vector<double> m_Partials;
    double m_Sum = 0.0;
    Raven::CompiledJobGraph m_Graph;
};

void MeasureDot(Raven::JobSystem& jobs, std::size_t count)
{
    std::vector<double> left(count);
    std::vector<double> right(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        left[index] = 1.0 + static_cast<double>(index % 97) * 0.01;
        right[index] = 1.0 - static_cast<double>(index % 89) * 0.02;
    }
    Numerical::DotWorkspace workspace;
    ReusableDot reusable(jobs, left, right);
    const auto runMode = [&](std::size_t mode)
    {
        switch (mode)
        {
        case 0:
            return Numerical::DotProduct(left, right, { Numerical::CpuExecutionMode::Serial, nullptr }, workspace);
        case 1:
            return Numerical::DotProduct(left, right, { Numerical::CpuExecutionMode::Jobs, &jobs }, workspace);
        case 2:
            return Numerical::DotProduct(left, right, { Numerical::CpuExecutionMode::JobGraph, &jobs }, workspace);
        default:
            return reusable.Run();
        }
    };
    constexpr std::size_t modeCount = 4;
    constexpr std::size_t samples = 100;
    constexpr std::size_t warmup = 5;
    constexpr std::array<const char*, modeCount> names{ "serial", "jobs", "jobgraph", "reuse" };
    std::array<std::vector<double>, modeCount> times;
    const double expected = runMode(1);
    for (std::size_t sample = 0; sample < samples + warmup; ++sample)
    {
        for (std::size_t order = 0; order < modeCount; ++order)
        {
            const auto mode = (sample + order) % modeCount;
            const auto started = Clock::now();
            const double result = runMode(mode);
            const double elapsed = ToMicroseconds(Clock::now() - started);
            // 直列は区画ごとに縮約しないため、丸めが異なる。並列の3経路はビット単位で一致する。
            Check(mode == 0 || result == expected, "dot result");
            if (sample >= warmup)
            {
                times[mode].push_back(elapsed);
            }
        }
    }
    std::printf("dot N=%zu workers=%zu\n", count, jobs.GetWorkerCount());
    for (std::size_t mode = 0; mode < modeCount; ++mode)
    {
        const auto allocations = CountAllocations([&] { static_cast<void>(runMode(mode)); });
        std::printf("  %-8s median_us=%.2f p95_us=%.2f alloc=%zu bytes=%zu\n", names[mode],
            GetPercentile(times[mode], 0.5), GetPercentile(times[mode], 0.95), allocations.m_Count, allocations.m_Bytes);
    }
    std::fflush(stdout);
}

void WriteSnapshot(Raven::JobSystem& jobs, const Shape& shape, const std::string& prefix)
{
    Workload workload{ shape, 4000, std::vector<std::uint64_t>(shape.m_Parents.size()) };
    Raven::JobGraphBuilder builder;
    RegisterGraph(builder, workload);
    auto graph = std::move(builder).Compile().GetValue();
    const auto run = Raven::JobGraphExecutor(jobs).Execute(graph, { true });
    Finish(run);
    const auto profile = run.GetValue().GetProfile().GetValue();
    std::ofstream dot(prefix + ".dot", std::ios::binary);
    dot << Raven::ToDot(profile);
    std::ofstream json(prefix + ".json", std::ios::binary);
    json << Raven::ToJson(profile);
    dot.close();
    json.close();
    Check(dot.good() && json.good(), "snapshot output");
}
}

// 引数: [--pin-stride=N] [Worker数（既定4）] [DOT / JSONの出力先（拡張子なし、省略時は出力しない）]
// --pin-stride=Nは、i番目のWorkerを論理CPU i * Nへ固定する。省略時は固定しない。
int main(int argumentCount, char** pArguments)
{
    try
    {
        constexpr std::string_view pinOption = "--pin-stride=";
        std::size_t pinStride = 0;
        if (argumentCount > 1 && std::string_view(pArguments[1]).starts_with(pinOption) == true)
        {
            pinStride = std::stoul(pArguments[1] + pinOption.size());
            Check(pinStride > 0, "pin stride");
            --argumentCount;
            ++pArguments;
        }
        const std::size_t workers = argumentCount > 1 ? std::stoul(pArguments[1]) : 4u;
        Raven::JobSystem jobs(workers);
        std::printf("logical_processors=%u pin_stride=%zu\n", std::thread::hardware_concurrency(), pinStride);
        if (pinStride > 0)
        {
            PinWorkers(jobs, pinStride);
        }
        for (const auto& shape : CreateShapes(256))
        {
            MeasureShape(jobs, shape, "micro", 0, 200);
            MeasureShape(jobs, shape, "medium", 4000, 100);
            MeasureShape(jobs, shape, "large", 40000, 40);
            MeasureShape(jobs, shape, "uneven", 4000, 60, true);
        }
        for (const std::size_t count : { 4u, 1024u, 65536u, 1048576u })
        {
            MeasureDot(jobs, count);
        }
        if (argumentCount > 2)
        {
            WriteSnapshot(jobs, CreateShapes(16)[2], pArguments[2]);
        }
        Check(jobs.Stop(), "stop");
        std::puts("JobGraphBenchmarks passed");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
