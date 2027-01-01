#pragma once

#include "Raven/Core/Memory/Allocator.h"
#include "Raven/Physics/Solver/PhysicsMeasurement.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>

namespace Raven
{
namespace ph
{

// ============================================================================
// Solver Temporary Allocation Statistics
// ============================================================================
// Solver内部で「そのStep中だけ必要なSTLコンテナ」が要求した一時メモリを
// Before / After比較するための統計です。
//
// 重要:
// - AllocationCount / AllocationBytes はSTL allocator::allocate()が実際に呼ばれた回数とbytesです。
// - DeallocationCount / DeallocationBytes はallocator::deallocate()側を同様に数えます。
// - ActiveBytes は現在生存中の一時確保量です。
// - PeakActiveBytes は1 Reset区間内で同時に生存した最大量です。
// - Backing Allocatorを設定した場合、Reset()時にArenaも同時にResetします。
//
// std::vector::capacity()から推定する方式では、unordered_mapのNode確保やBucket確保を
// 正確に追えません。そのため、STL Allocator境界で要求bytesを直接計測します。
struct SolverTemporaryAllocationStatistics
{
    SolverTemporaryAllocationStatistics() noexcept = default;

    explicit SolverTemporaryAllocationStatistics(Allocator* backingAllocator) noexcept
        : m_BackingAllocator(backingAllocator)
    {
    }

    uint64_t AllocationCount = 0u;
    uint64_t AllocationBytes = 0u;
    uint64_t DeallocationCount = 0u;
    uint64_t DeallocationBytes = 0u;
    uint64_t ActiveBytes = 0u;
    uint64_t PeakActiveBytes = 0u;

    // Phase ③ではSoftBodySolverが所有するFrameAllocatorをここへ登録します。
    // SolverTemporaryAllocator<T>は明示的なBackingが渡されなかった場合、この値を継承します。
    // これにより既存の各STLコンテナ生成コードを変えずにHeap / FrameAllocatorを切り替えられます。
    void SetBackingAllocator(Allocator* allocator) noexcept
    {
        m_BackingAllocator = allocator;
    }

    [[nodiscard]] Allocator* GetBackingAllocator() const noexcept
    {
        return m_BackingAllocator;
    }

    // Allocation内訳の調査時だけCounter更新を有効にします。
    // Backing Allocatorの選択やResetには影響せず、falseではallocate/deallocateごとの整数更新と
    // Profiler Counter送信だけを省略します。Gameplayの通常経路ではfalseを使用します。
    void SetCollectionEnabled(bool enabled) noexcept
    {
        m_CollectionEnabled = enabled;
    }

    [[nodiscard]] bool IsCollectionEnabled() const noexcept
    {
        return m_CollectionEnabled;
    }

    [[nodiscard]] std::size_t GetBackingCapacity() const noexcept
    {
        if (m_BackingAllocator == nullptr)
        {
            return 0u;
        }

        return m_BackingAllocator->GetCapacity();
    }

    [[nodiscard]] std::size_t GetBackingUsedMemory() const noexcept
    {
        if (m_BackingAllocator == nullptr)
        {
            return 0u;
        }

        return m_BackingAllocator->GetUsedMemory();
    }

    [[nodiscard]] std::size_t GetBackingPeakUsedMemory() const noexcept
    {
        if (m_BackingAllocator == nullptr)
        {
            return 0u;
        }

        return m_BackingAllocator->GetPeakUsedMemory();
    }

    [[nodiscard]] std::size_t GetBackingAllocationCount() const noexcept
    {
        if (m_BackingAllocator == nullptr)
        {
            return 0u;
        }

        return m_BackingAllocator->GetAllocationCount();
    }

    // ========================================================================
    // FrameAllocator Capacity Recommendation
    // ========================================================================
    // ④の最終調整では現在の4 MiBを感覚で縮めず、実測Lifetime Peakを基準に容量を決めます。
    // 推奨値は「Lifetime Peak + 25% headroom」を4 KiB境界へ切り上げた値です。
    //
    // 25%は一時的な候補数増加やunordered_map rehashによる揺れを吸収するための初期安全率です。
    // 実際のゲームシーンでさらに大きな変動が確認された場合は、この値を固定仕様とせず再調整します。
    [[nodiscard]] std::size_t GetRecommendedBackingCapacity() const noexcept
    {
        constexpr std::size_t CapacityQuantum = 4u * 1024u;
        const std::size_t lifetimePeak = GetBackingPeakUsedMemory();
        if (lifetimePeak == 0u)
        {
            return 0u;
        }

        // ceil(peak * 1.25) を整数演算で求めます。
        // overflow時に小さい推奨値へ巻き戻らないようmaxへsaturateします。
        const std::size_t extraHeadroom = (lifetimePeak + 3u) / 4u;
        if (lifetimePeak > std::numeric_limits<std::size_t>::max() - extraHeadroom)
        {
            return std::numeric_limits<std::size_t>::max();
        }

        const std::size_t targetCapacity = lifetimePeak + extraHeadroom;
        const std::size_t remainder = targetCapacity % CapacityQuantum;
        if (remainder == 0u)
        {
            return targetCapacity;
        }

        const std::size_t roundUp = CapacityQuantum - remainder;
        if (targetCapacity > std::numeric_limits<std::size_t>::max() - roundUp)
        {
            return std::numeric_limits<std::size_t>::max();
        }

        return targetCapacity + roundUp;
    }

    // ========================================================================
    // Phase ④ Before / After Profiler Counters
    // ========================================================================
    // 理想の送信タイミングは「対象Solver Stepが終了し、Step-local Containerがすべて破棄された直後」です。
    // この時点ならCPU Scopeと同じProfiler Frameへallocation/deallocationの完成値を送れます。
    //
    // ただしSoftBodySolverをDeformer以外から直接呼ぶ経路もあるため、Reset()では未送信の前Step値だけを
    // 救済送信します。通常のDeformer経路ではStep直後に送信済みとなり、次Step開始時には二重送信しません。
    //
    // AllocationCountは「STLからAllocatorへ来た要求回数」であり、Heap allocation回数そのものではありません。
    // FrameAllocator適用後もvector growやunordered_map node生成ではallocate()要求が発生するため、
    // HeapAllocationCount / FrameAllocationCountを別Counterとして出し、実確保元を明確に分離します。
    void SubmitProfilerCounters() const
    {
        // 同じStepのCounterを複数箇所から送ってもProfilerへ重複登録しないためのGuardです。
        // DeformerのStep直後送信とReset()のFallback送信を両立させるために必要です。
        if (m_ProfilerCountersSubmitted)
        {
            return;
        }
        m_ProfilerCountersSubmitted = true;

        if (m_CollectionEnabled == false)
        {
            return;
        }

        if (measurement::IsCpuProfilingEnabled() == false)
        {
            return;
        }

        // 未使用Stepでは0値Counterを大量に追加しません。
        // SoftBody停止中や自己衝突無効時のProfiler表示を不要に埋めないための条件です。
        if (AllocationCount == 0u
            && AllocationBytes == 0u
            && GetBackingUsedMemory() == 0u)
        {
            return;
        }

        const bool frameAllocatorEnabled = m_BackingAllocator != nullptr;
        const double allocationCount = static_cast<double>(AllocationCount);
        const double allocationBytes = static_cast<double>(AllocationBytes);
        const double deallocationCount = static_cast<double>(DeallocationCount);
        const double deallocationBytes = static_cast<double>(DeallocationBytes);
        const double peakActiveBytes = static_cast<double>(PeakActiveBytes);

        const double backingCapacityBytes = static_cast<double>(GetBackingCapacity());
        const double backingStepUsedBytes = static_cast<double>(GetBackingUsedMemory());
        const double backingLifetimePeakBytes = static_cast<double>(GetBackingPeakUsedMemory());
        const double backingAllocationCount = static_cast<double>(GetBackingAllocationCount());
        const double recommendedCapacityBytes = static_cast<double>(GetRecommendedBackingCapacity());

        // Linear / FrameAllocatorはStep中に個別解放しないため、Step終了直後のUsedMemoryが
        // そのStepでArenaから消費した最大量と一致します。LifetimePeakは過去Stepを含む最大値です。
        const double frameUtilization = backingCapacityBytes > 0.0
            ? backingStepUsedBytes / backingCapacityBytes
            : 0.0;
        const double lifetimePeakUtilization = backingCapacityBytes > 0.0
            ? backingLifetimePeakBytes / backingCapacityBytes
            : 0.0;
        const double frameHeadroomBytes = backingCapacityBytes > backingLifetimePeakBytes
            ? backingCapacityBytes - backingLifetimePeakBytes
            : 0.0;

        const double heapAllocationCount = frameAllocatorEnabled
            ? 0.0
            : allocationCount;
        const double heapAllocationBytes = frameAllocatorEnabled
            ? 0.0
            : allocationBytes;
        const double frameAllocationCount = frameAllocatorEnabled
            ? backingAllocationCount
            : 0.0;

        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.RequestAllocationCount",
            allocationCount);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.RequestAllocationBytes",
            allocationBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.RequestDeallocationCount",
            deallocationCount);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.RequestDeallocationBytes",
            deallocationBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.PeakActiveBytes",
            peakActiveBytes);

        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.HeapAllocationCount",
            heapAllocationCount);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.HeapAllocationBytes",
            heapAllocationBytes);

        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameAllocatorEnabled",
            frameAllocatorEnabled ? 1.0 : 0.0);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameAllocationCount",
            frameAllocationCount);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameStepUsedBytes",
            backingStepUsedBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameLifetimePeakBytes",
            backingLifetimePeakBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameCapacityBytes",
            backingCapacityBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameUtilization",
            frameUtilization);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameLifetimePeakUtilization",
            lifetimePeakUtilization);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameHeadroomBytes",
            frameHeadroomBytes);
        measurement::AddCpuCounter(
            "Physics.Solver.TemporaryAllocation.FrameRecommendedCapacityBytes",
            recommendedCapacityBytes);
    }

    void Reset()
    {
        // 通常経路では対象Step直後にSubmit済みです。
        // Solverを直接使用する経路でSubmitされなかった場合だけ、Arenaを巻き戻す前に前Step値を救済します。
        // これにより同一Frame送信を優先しつつ、既存の直接呼び出し経路でCounterを失いません。
        if (m_ProfilerCountersSubmitted == false)
        {
            SubmitProfilerCounters();
        }

        // Frame/Linear系Allocatorでは前Stepの一時領域を次Step開始時に一括再利用します。
        // Reset()はStep開始時に呼ばれるため、前StepのローカルContainerは既に破棄済みです。
        // したがってContainer生存中にArenaを巻き戻す危険はありません。
        if (m_BackingAllocator != nullptr)
        {
            m_BackingAllocator->Reset();
        }

        AllocationCount = 0u;
        AllocationBytes = 0u;
        DeallocationCount = 0u;
        DeallocationBytes = 0u;
        ActiveBytes = 0u;
        PeakActiveBytes = 0u;
        m_ProfilerCountersSubmitted = false;
    }

    void RecordAllocation(std::size_t bytes)
    {
        if (m_CollectionEnabled == false)
        {
            return;
        }

        const uint64_t byteCount = static_cast<uint64_t>(bytes);
        ++AllocationCount;
        AllocationBytes += byteCount;
        ActiveBytes += byteCount;
        PeakActiveBytes = std::max(PeakActiveBytes, ActiveBytes);
    }

    void RecordDeallocation(std::size_t bytes)
    {
        if (m_CollectionEnabled == false)
        {
            return;
        }

        const uint64_t byteCount = static_cast<uint64_t>(bytes);
        ++DeallocationCount;
        DeallocationBytes += byteCount;

        // Counter自体が計測対象Solverを壊してはいけないため、異常時でもunsigned underflowを
        // 起こさないよう0へclampします。通常はallocate/deallocateの対応により十分な値があります。
        ActiveBytes = (ActiveBytes >= byteCount)
            ? ActiveBytes - byteCount
            : 0u;
    }

private:
    // Profiler送信は観測処理なのでconst Getter経由から呼べるようmutableにします。
    // 物理状態やAllocation値そのものは変更せず、「このStepを送信済みか」だけを記録します。
    mutable bool m_ProfilerCountersSubmitted = false;

    // 単体Allocatorテストとの互換性のためStatistics単体ではtrueを既定値にします。
    // SoftBodySolverはStep開始時にSolverSettingsのopt-in値を明示設定します。
    bool m_CollectionEnabled = true;

    // 所有権は持ちません。SoftBodySolverなど呼び出し側がBacking Allocatorを所有します。
    Allocator* m_BackingAllocator = nullptr;
};

// ============================================================================
// Solver Temporary STL Allocator Adapter
// ============================================================================
// このクラス自身はRaven::Allocatorを継承しません。
// std::vector / std::unordered_map等が要求するSTL Allocator契約を担当し、
// 実際のメモリ確保元としてRaven::Allocatorを「利用」します。
//
// 責務を次のように分離します。
//
//   STL Container
//       -> SolverTemporaryAllocator<T>   : STL契約 + Solver Counter
//       -> Raven::Allocator              : Engine共通Allocator Interface
//       -> FrameAllocator / LinearAllocator
//
// Before計測ではBacking Allocatorを設定せず通常std::allocatorを使用します。
// Phase ③ではStatistics側へFrameAllocatorを登録し、同じコンテナ型・同じCounterのまま
// 実確保元だけをArenaへ差し替えます。
template<typename T>
class SolverTemporaryAllocator
{
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;

    template<typename U>
    struct rebind
    {
        using other = SolverTemporaryAllocator<U>;
    };

    SolverTemporaryAllocator() noexcept = default;

    explicit SolverTemporaryAllocator(
        SolverTemporaryAllocationStatistics* statistics,
        Allocator* backingAllocator = nullptr) noexcept
        : m_Statistics(statistics)
        , m_BackingAllocator(backingAllocator)
    {
        // 個々のContainer生成時にBackingを毎回渡さなくても、Statisticsへ登録された
        // Solver共通Arenaを自動継承します。明示Backingがある場合はそちらを優先します。
        if (m_BackingAllocator == nullptr && m_Statistics != nullptr)
        {
            m_BackingAllocator = m_Statistics->GetBackingAllocator();
        }
    }

    template<typename U>
    SolverTemporaryAllocator(const SolverTemporaryAllocator<U>& other) noexcept
        : m_Statistics(other.GetStatistics())
        , m_BackingAllocator(other.GetBackingAllocator())
    {
    }

    [[nodiscard]] T* allocate(std::size_t count)
    {
        if (count == 0u)
        {
            return nullptr;
        }

        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
        {
            throw std::bad_array_new_length{};
        }

        const std::size_t bytes = count * sizeof(T);
        T* memory = nullptr;

        if (m_BackingAllocator != nullptr)
        {
            void* rawMemory = m_BackingAllocator->Allocate(bytes, alignof(T));
            if (rawMemory == nullptr)
            {
                // FrameAllocator容量超過を通常Heapへ黙ってfallbackさせると、After計測で
                // 「Heap allocation 0」を保証できなくなります。容量不足は明示的に失敗させ、
                // Peak計測を基にArena容量を調整する方針とします。
                throw std::bad_alloc{};
            }

            memory = static_cast<T*>(rawMemory);
        }
        else
        {
            // Phase ② Before計測では既存実装と同じ通常Heapを使います。
            memory = std::allocator<T>{}.allocate(count);
        }

        if (m_Statistics != nullptr)
        {
            m_Statistics->RecordAllocation(bytes);
        }

        return memory;
    }

    void deallocate(T* memory, std::size_t count) noexcept
    {
        if (memory == nullptr)
        {
            return;
        }

        const std::size_t bytes = count * sizeof(T);
        if (m_Statistics != nullptr)
        {
            m_Statistics->RecordDeallocation(bytes);
        }

        if (m_BackingAllocator != nullptr)
        {
            // Frame / Linear AllocatorではDeallocate()はno-opです。
            // 個別解放の有無はBacking Allocator側の責務とし、STL Adapter側では統一して委譲します。
            m_BackingAllocator->Deallocate(memory);
        }
        else
        {
            std::allocator<T>{}.deallocate(memory, count);
        }
    }

    [[nodiscard]] SolverTemporaryAllocationStatistics* GetStatistics() const noexcept
    {
        return m_Statistics;
    }

    [[nodiscard]] Allocator* GetBackingAllocator() const noexcept
    {
        return m_BackingAllocator;
    }

    template<typename U>
    bool operator==(const SolverTemporaryAllocator<U>& rhs) const noexcept
    {
        return m_Statistics == rhs.GetStatistics()
            && m_BackingAllocator == rhs.GetBackingAllocator();
    }

    template<typename U>
    bool operator!=(const SolverTemporaryAllocator<U>& rhs) const noexcept
    {
        return (*this == rhs) == false;
    }

private:
    template<typename>
    friend class SolverTemporaryAllocator;

    SolverTemporaryAllocationStatistics* m_Statistics = nullptr;
    Allocator* m_BackingAllocator = nullptr;
};

} // namespace ph
} // namespace Raven
