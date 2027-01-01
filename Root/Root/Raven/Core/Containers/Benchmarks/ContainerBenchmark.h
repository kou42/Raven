#pragma once

#include "Raven/Core/Containers/Array.h"
#include "Raven/Core/Containers/FixedVector.h"
#include "Raven/Core/Containers/SmallVector.h"
#include "Raven/Core/Containers/Vector.h"
#include "Raven/Core/Memory/HeapAllocator.h"
#include "Raven/Core/Memory/STLAllocatorAdapter.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Raven::benchmarks
{
namespace container_benchmark_detail
{
constexpr std::size_t InlineCount = 16;
constexpr std::size_t OverflowCount = 64;
constexpr std::size_t WarmupCount = 3;
constexpr std::size_t SampleCount = 9;
constexpr std::size_t FixedIterationCount = 100000;
constexpr std::size_t OverflowIterationCount = 10000;
// Vector比較では、件数によらず1計測あたりの総要素数をほぼ一定に保ちます。
constexpr std::size_t VectorElementsPerSample = 400000;
constexpr std::size_t VectorEditCount = 64;

#ifdef _MSC_VER
#define RAVEN_CONTAINER_BENCH_NOINLINE __declspec(noinline)
#else
#define RAVEN_CONTAINER_BENCH_NOINLINE __attribute__((noinline))
#endif

class CountingHeapAllocator final : public Allocator
{
public:
    void* Allocate(std::size_t size, std::size_t alignment) override
    {
        void* memory = m_Heap.Allocate(size, alignment);
        if (memory != nullptr)
        {
            ++m_TotalAllocationCount;
        }
        return memory;
    }

    void Deallocate(void* memory) override
    {
        if (memory != nullptr)
        {
            ++m_TotalDeallocationCount;
        }
        m_Heap.Deallocate(memory);
    }

    void Reset() override { m_Heap.Reset(); }
    [[nodiscard]] std::size_t GetCapacity() const override { return m_Heap.GetCapacity(); }
    [[nodiscard]] std::size_t GetUsedMemory() const override { return m_Heap.GetUsedMemory(); }
    [[nodiscard]] std::size_t GetPeakUsedMemory() const override { return m_Heap.GetPeakUsedMemory(); }
    [[nodiscard]] std::size_t GetAllocationCount() const override { return m_Heap.GetAllocationCount(); }
    [[nodiscard]] std::size_t GetTotalAllocationCount() const noexcept { return m_TotalAllocationCount; }
    [[nodiscard]] std::size_t GetTotalDeallocationCount() const noexcept { return m_TotalDeallocationCount; }

private:
    HeapAllocator m_Heap;
    std::size_t m_TotalAllocationCount = 0;
    std::size_t m_TotalDeallocationCount = 0;
};

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t ConsumeRange(
    const std::uint64_t* values,
    std::size_t count)
{
    std::uint64_t checksum = 0;
    for (std::size_t index = 0; index < count; ++index)
    {
        checksum += values[index];
    }
    return checksum;
}

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t RunStandardArrayWrite(std::uint64_t seed)
{
    std::array<std::uint64_t, InlineCount> values{};
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        values[index] = seed + index;
    }
    return ConsumeRange(values.data(), values.size());
}

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t RunArrayWrite(std::uint64_t seed)
{
    Array<std::uint64_t, InlineCount> values;
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        values[index] = seed + index;
    }
    return ConsumeRange(values.data(), values.size());
}

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t RunFixedVectorAppend(std::uint64_t seed)
{
    FixedVector<std::uint64_t, InlineCount> values;
    for (std::size_t index = 0; index < InlineCount; ++index)
    {
        values.emplace_back(seed + index);
    }
    return ConsumeRange(values.data(), values.size());
}

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t RunSmallVectorInlineAppend(
    CountingHeapAllocator& allocator,
    std::uint64_t seed)
{
    SmallVector<std::uint64_t, InlineCount> values(allocator);
    for (std::size_t index = 0; index < InlineCount; ++index)
    {
        values.emplace_back(seed + index);
    }
    return ConsumeRange(values.data(), values.size());
}

RAVEN_CONTAINER_BENCH_NOINLINE inline std::uint64_t RunSmallVectorOverflowAppend(
    CountingHeapAllocator& allocator,
    std::uint64_t seed)
{
    SmallVector<std::uint64_t, InlineCount> values(allocator);
    for (std::size_t index = 0; index < OverflowCount; ++index)
    {
        values.emplace_back(seed + index);
    }
    return ConsumeRange(values.data(), values.size());
}

inline double Median(std::vector<double>& samples)
{
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

template<typename Operation>
double MeasureOperation(
    std::size_t iterationCount,
    Operation&& operation,
    std::uint64_t& checksum)
{
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    samples.reserve(SampleCount);

    for (std::size_t sample = 0; sample < WarmupCount + SampleCount; ++sample)
    {
        std::uint64_t localChecksum = 0;
        const auto start = Clock::now();
        for (std::size_t iteration = 0; iteration < iterationCount; ++iteration)
        {
            localChecksum += operation(static_cast<std::uint64_t>(iteration));
        }
        const auto end = Clock::now();
        checksum += localChecksum;

        if (sample >= WarmupCount)
        {
            const double nanoseconds =
                std::chrono::duration<double, std::nano>(end - start).count();
            samples.push_back(nanoseconds / static_cast<double>(iterationCount));
        }
    }
    return Median(samples);
}

template<typename Container>
double MeasureTraversal(
    const Container& values,
    std::size_t iterationCount,
    std::uint64_t& checksum)
{
    return MeasureOperation(
        iterationCount,
        [&values](std::uint64_t iteration)
        {
            return ConsumeRange(values.data(), values.size()) + (iteration & 1u);
        },
        checksum);
}

template<typename Container>
void PrintLayout(const char* name, const Container& values)
{
    const auto address = reinterpret_cast<std::uintptr_t>(values.data());
    const bool dataAligned = (address % alignof(typename Container::value_type)) == 0;
    std::cout << "[Container Benchmark] layout=" << name
        << " sizeof=" << sizeof(Container)
        << " alignof=" << alignof(Container)
        << " value_alignment=" << alignof(typename Container::value_type)
        << " data_aligned=" << (dataAligned ? "true" : "false") << '\n';
}

template<typename T>
T MakeVectorValue(std::uint64_t seed)
{
    if constexpr (std::is_same_v<T, std::string>)
    {
        // 短い文字列の最適化に収まらない長さにし、moveとcopyの差を観測できるようにします。
        return std::string(40, static_cast<char>('a' + seed % 26u));
    }
    else
    {
        return static_cast<T>(seed);
    }
}

template<typename T>
std::uint64_t ReadVectorValue(const T& value)
{
    if constexpr (std::is_same_v<T, std::string>)
    {
        return static_cast<unsigned char>(value[0]);
    }
    else
    {
        return static_cast<std::uint64_t>(value);
    }
}

// Raven::Vectorと、同じAllocatorへ接続したstd::vectorを同一の操作で計測します。
template<typename Container, typename MakeContainer>
void RunVectorScenarios(
    const char* containerName,
    const char* typeName,
    std::size_t count,
    MakeContainer&& makeContainer,
    std::uint64_t& checksum)
{
    using Value = typename Container::value_type;
    const std::size_t iterationCount = (std::max)(VectorElementsPerSample / count, std::size_t{ 1 });
    const Value sample = MakeVectorValue<Value>(7);

    const auto print = [containerName, typeName, count](const char* scenario, double nanoseconds)
    {
        std::cout << "[Vector Benchmark] container=" << containerName
            << " type=" << typeName
            << " count=" << count
            << " scenario=" << scenario
            << " median_ns_per_element=" << nanoseconds / static_cast<double>(count) << '\n';
    };

    print("growth-append", MeasureOperation(iterationCount, [&](std::uint64_t)
    {
        Container values = makeContainer();
        for (std::size_t index = 0; index < count; ++index)
        {
            values.push_back(sample);
        }
        return ReadVectorValue(values.back());
    }, checksum));

    print("reserved-append", MeasureOperation(iterationCount, [&](std::uint64_t)
    {
        Container values = makeContainer();
        values.reserve(count);
        for (std::size_t index = 0; index < count; ++index)
        {
            values.push_back(sample);
        }
        return ReadVectorValue(values.back());
    }, checksum));

    Container source = makeContainer();
    for (std::size_t index = 0; index < count; ++index)
    {
        source.push_back(MakeVectorValue<Value>(index));
    }

    print("traverse", MeasureOperation(iterationCount, [&source](std::uint64_t iteration)
    {
        std::uint64_t sum = iteration;
        for (const Value& value : source)
        {
            sum += ReadVectorValue(value);
        }
        return sum;
    }, checksum));

    print("copy-construct", MeasureOperation(iterationCount, [&source](std::uint64_t)
    {
        Container copied(source);
        return ReadVectorValue(copied.back());
    }, checksum));

    Container assigned = makeContainer();
    assigned.reserve(count);
    print("copy-assign-reuse", MeasureOperation(iterationCount, [&source, &assigned](std::uint64_t)
    {
        assigned = source;
        return ReadVectorValue(assigned.back());
    }, checksum));

    // 中央への挿入と削除を同数行い、要素数を一定に保ちます。countではなく操作1組あたりの時間です。
    source.reserve(count + 1);
    const double editNanoseconds = MeasureOperation(
        (std::max)(iterationCount / VectorEditCount, std::size_t{ 1 }),
        [&source, &sample, count](std::uint64_t)
        {
            for (std::size_t index = 0; index < VectorEditCount; ++index)
            {
                source.insert(source.cbegin() + static_cast<std::ptrdiff_t>(count / 2), sample);
                source.erase(source.cbegin() + static_cast<std::ptrdiff_t>(count / 2));
            }
            return ReadVectorValue(source[count / 2]);
        },
        checksum);
    std::cout << "[Vector Benchmark] container=" << containerName
        << " type=" << typeName
        << " count=" << count
        << " scenario=middle-insert-erase"
        << " median_ns_per_pair=" << editNanoseconds / static_cast<double>(VectorEditCount) << '\n';
}

template<typename T>
void RunVectorComparison(const char* typeName, std::uint64_t& checksum)
{
    using StandardVector = std::vector<T, STLAllocatorAdapter<T>>;
    for (const std::size_t count : { std::size_t{ 16 }, std::size_t{ 256 }, std::size_t{ 4096 } })
    {
        HeapAllocator standardAllocator;
        RunVectorScenarios<StandardVector>("std::vector", typeName, count, [&standardAllocator]()
        {
            return StandardVector(STLAllocatorAdapter<T>(standardAllocator));
        }, checksum);

        HeapAllocator ravenAllocator;
        RunVectorScenarios<Vector<T>>("Raven::Vector", typeName, count, [&ravenAllocator]()
        {
            return Vector<T>(ravenAllocator);
        }, checksum);
    }
}

inline void PrintTiming(const char* scenario, std::size_t count, double nanoseconds)
{
    std::cout << "[Container Benchmark] scenario=" << scenario
        << " count=" << count
        << " median_ns_per_iteration=" << nanoseconds << '\n';
}

#undef RAVEN_CONTAINER_BENCH_NOINLINE
} // namespace container_benchmark_detail

inline int RunContainerBenchmark()
{
    using namespace container_benchmark_detail;

    std::cout << "[Container Benchmark] timing=median; warmups=" << WarmupCount
        << " samples=" << SampleCount
        << " fixed_iterations=" << FixedIterationCount
        << " overflow_iterations=" << OverflowIterationCount << '\n';

    std::array<std::uint64_t, InlineCount> standardArray{};
    Array<std::uint64_t, InlineCount> array;
    FixedVector<std::uint64_t, InlineCount> fixed;
    CountingHeapAllocator inlineAllocator;
    SmallVector<std::uint64_t, InlineCount> smallInline(inlineAllocator);
    for (std::size_t index = 0; index < InlineCount; ++index)
    {
        standardArray[index] = index;
        array[index] = index;
        fixed.emplace_back(index);
        smallInline.emplace_back(index);
    }

    PrintLayout("std::array<uint64,16>", standardArray);
    PrintLayout("Array<uint64,16>", array);
    PrintLayout("FixedVector<uint64,16>", fixed);
    PrintLayout("SmallVector<uint64,16>", smallInline);

    std::uint64_t checksum = 0;
    PrintTiming(
        "std-array-construct-write",
        InlineCount,
        MeasureOperation(FixedIterationCount, RunStandardArrayWrite, checksum));
    PrintTiming(
        "array-construct-write",
        InlineCount,
        MeasureOperation(FixedIterationCount, RunArrayWrite, checksum));
    PrintTiming(
        "fixed-vector-construct-append",
        InlineCount,
        MeasureOperation(FixedIterationCount, RunFixedVectorAppend, checksum));

    CountingHeapAllocator timedInlineAllocator;
    PrintTiming(
        "small-vector-inline-construct-append",
        InlineCount,
        MeasureOperation(
            FixedIterationCount,
            [&timedInlineAllocator](std::uint64_t seed)
            {
                return RunSmallVectorInlineAppend(timedInlineAllocator, seed);
            },
            checksum));

    CountingHeapAllocator timedOverflowAllocator;
    PrintTiming(
        "small-vector-overflow-construct-append",
        OverflowCount,
        MeasureOperation(
            OverflowIterationCount,
            [&timedOverflowAllocator](std::uint64_t seed)
            {
                return RunSmallVectorOverflowAppend(timedOverflowAllocator, seed);
            },
            checksum));

    PrintTiming(
        "std-array-traverse",
        InlineCount,
        MeasureTraversal(standardArray, FixedIterationCount, checksum));
    PrintTiming(
        "array-traverse",
        InlineCount,
        MeasureTraversal(array, FixedIterationCount, checksum));
    PrintTiming(
        "fixed-vector-traverse",
        InlineCount,
        MeasureTraversal(fixed, FixedIterationCount, checksum));
    PrintTiming(
        "small-vector-inline-traverse",
        InlineCount,
        MeasureTraversal(smallInline, FixedIterationCount, checksum));

    CountingHeapAllocator allocationDiagnostics;
    {
        SmallVector<std::uint64_t, InlineCount> values(allocationDiagnostics);
        for (std::size_t index = 0; index < OverflowCount; ++index)
        {
            values.emplace_back(index);
        }
        std::cout << "[Container Benchmark] scenario=small-vector-overflow-allocation"
            << " count=" << values.size()
            << " capacity=" << values.capacity()
            << " total_allocations=" << allocationDiagnostics.GetTotalAllocationCount()
            << " live_allocations=" << allocationDiagnostics.GetAllocationCount()
            << " peak_bytes=" << allocationDiagnostics.GetPeakUsedMemory() << '\n';
    }
    std::cout << "[Container Benchmark] scenario=small-vector-overflow-release"
        << " total_deallocations=" << allocationDiagnostics.GetTotalDeallocationCount()
        << " live_allocations=" << allocationDiagnostics.GetAllocationCount() << '\n';
    RunVectorComparison<std::uint64_t>("uint64", checksum);
    RunVectorComparison<std::string>("string", checksum);
    std::cout << "[Container Benchmark] checksum=" << checksum << '\n';
    return 0;
}

} // namespace Raven::benchmarks
