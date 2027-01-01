#include "Raven/Core/Memory/Tests/MemoryAllocatorSelfTests.h"

#include "Raven/Core/Memory/FrameAllocator.h"
#include "Raven/Core/Memory/FreeListAllocator.h"
#include "Raven/Core/Memory/HeapAllocator.h"
#include "Raven/Core/Memory/LinearAllocator.h"
#include "Raven/Core/Memory/MemoryTracker.h"
#include "Raven/Core/Memory/PoolAllocator.h"
#include "Raven/Core/Memory/STLAllocatorAdapter.h"
#include "Raven/Core/Containers/Vector.h"
#include "Raven/Core/Containers/SmallVector.h"
#include "Raven/Core/Containers/FixedVector.h"
#include "Raven/Core/Containers/Span.h"
#include "Raven/Core/Containers/Array.h"
#include "Raven/Core/Containers/RingBuffer.h"
#include "Raven/Core/Containers/BitSet.h"
#include "Raven/Core/Containers/HandlePool.h"
#include "Raven/Core/Containers/PoolOwnedHandle.h"
#include "Raven/Core/Containers/WeakHandle.h"
#include "Raven/Core/Containers/IntrusivePtr.h"
#include "Raven/Core/Containers/UniquePtr.h"
#include "Raven/Core/Containers/SparseSet.h"

#include <cassert>
#include <algorithm>
#include <deque>
#include <iterator>
#include <type_traits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <unordered_set>
#include <vector>

namespace Raven::tests
{

namespace
{

bool IsAligned(const void* memory, std::size_t alignment)
{
    if (memory == nullptr || alignment == 0)
    {
        return false;
    }

    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(memory);
    return (address % alignment) == 0;
}

// 非trivial要素の生存数とcopy/moveを観測します。
struct VectorLifecycleValue
{
    static inline int live = 0;
    static inline int copies = 0;
    static inline int moves = 0;

    int value = 0;
    VectorLifecycleValue() { ++live; }
    explicit VectorLifecycleValue(int number) : value(number) { ++live; }
    VectorLifecycleValue(const VectorLifecycleValue& other) : value(other.value)
    {
        ++live;
        ++copies;
    }
    VectorLifecycleValue(VectorLifecycleValue&& other) noexcept : value(other.value)
    {
        ++live;
        ++moves;
    }
    ~VectorLifecycleValue() { --live; }
};

// 構築失敗時にContainer側のsizeとFree Listが更新されないことを確認します。
struct ThrowingConstructionValue
{
    static inline int live = 0;
    static inline bool throwNext = false;

    int value = 0;

    explicit ThrowingConstructionValue(int number = 0) : value(number)
    {
        if (throwNext)
        {
            throwNext = false;
            throw std::runtime_error("requested construction failure");
        }
        ++live;
    }

    ThrowingConstructionValue(const ThrowingConstructionValue&) = delete;
    ThrowingConstructionValue& operator=(const ThrowingConstructionValue&) = delete;
    ~ThrowingConstructionValue() noexcept { --live; }
};

// RingBufferのmove構築途中で例外を発生させ、構築済みの移動先だけが破棄されることを確認します。
struct ThrowingMoveValue
{
    static inline int live = 0;
    static inline int movesBeforeThrow = (std::numeric_limits<int>::max)();

    int value = 0;

    explicit ThrowingMoveValue(int number = 0) : value(number) { ++live; }
    ThrowingMoveValue(const ThrowingMoveValue&) = delete;
    ThrowingMoveValue& operator=(const ThrowingMoveValue&) = delete;
    ThrowingMoveValue(ThrowingMoveValue&& other) : value(other.value)
    {
        if (movesBeforeThrow == 0)
        {
            throw std::runtime_error("requested move failure");
        }
        --movesBeforeThrow;
        other.value = -1;
        ++live;
    }
    ~ThrowingMoveValue() noexcept { --live; }
};

// コピー中の例外で SmallVector の再配置が巻き戻されることを検証します。
// move が noexcept でないため、std::move_if_noexcept はコピーを選びます。
struct ThrowingCopyContainerValue
{
    static inline int live = 0;
    static inline int copiesBeforeThrow = (std::numeric_limits<int>::max)();
    int value = 0;

    explicit ThrowingCopyContainerValue(int number = 0) : value(number) { ++live; }
    ThrowingCopyContainerValue(const ThrowingCopyContainerValue& other) : value(other.value)
    {
        if (copiesBeforeThrow == 0)
        {
            throw std::runtime_error("requested copy failure");
        }
        --copiesBeforeThrow;
        ++live;
    }
    ThrowingCopyContainerValue(ThrowingCopyContainerValue&& other) noexcept(false) : value(other.value)
    {
        ++live;
    }
    ThrowingCopyContainerValue& operator=(const ThrowingCopyContainerValue&) = default;
    ~ThrowingCopyContainerValue() noexcept { --live; }
};

// 明示的にallocation失敗させ、Vectorの要素と容量が変化しないことを検証します。
class FailingVectorAllocator final : public Allocator
{
public:
    explicit FailingVectorAllocator(Allocator& backing) : m_Backing(backing) {}

    void* Allocate(std::size_t size, std::size_t alignment) override
    {
        if (m_Reject || size > m_MaximumSize)
        {
            return nullptr;
        }
        return m_Backing.Allocate(size, alignment);
    }
    void Deallocate(void* memory) override { m_Backing.Deallocate(memory); }
    void Reset() override { m_Backing.Reset(); }
    std::size_t GetCapacity() const override { return m_Backing.GetCapacity(); }
    std::size_t GetUsedMemory() const override { return m_Backing.GetUsedMemory(); }
    std::size_t GetPeakUsedMemory() const override { return m_Backing.GetPeakUsedMemory(); }
    std::size_t GetAllocationCount() const override { return m_Backing.GetAllocationCount(); }
    void SetReject(bool reject) { m_Reject = reject; }
    void SetMaximumSize(std::size_t size) { m_MaximumSize = size; }

private:
    Allocator& m_Backing;
    bool m_Reject = false;
    std::size_t m_MaximumSize = (std::numeric_limits<std::size_t>::max)();
};

// IntrusivePtrの最終Releaseでデストラクタが一度だけ呼ばれることを検証します。
struct IntrusiveLifecycleValue final : IntrusiveRefCounted
{
    static inline int destroyed = 0;
    int value = 0;

    explicit IntrusiveLifecycleValue(int initial) : value(initial) {}
    ~IntrusiveLifecycleValue() override
    {
        ++destroyed;
    }
};

// 所有Objectのメンバーから所有権をmoveする経路を検証するための連結Nodeです。
// 自身の不完全型は保持できないため、基底型のポインタでつなぎます。
struct UniqueNodeBase
{
    virtual ~UniqueNodeBase() = default;
};

struct UniqueNode final : UniqueNodeBase
{
    UniquePtr<UniqueNodeBase> next;
};

struct IntrusiveNodeBase : IntrusiveRefCounted
{
};

struct IntrusiveNode final : IntrusiveNodeBase
{
    IntrusivePtr<IntrusiveNodeBase> next;
};

// 派生型から基底型への変換で、先頭以外の基底でもポインタが正しく調整されることを確認します。
struct IntrusiveOtherBase
{
    virtual ~IntrusiveOtherBase() = default;
    int otherValue = 3;
};

struct IntrusiveMultipleDerived final : IntrusiveOtherBase, IntrusiveNodeBase
{
    static inline int destroyed = 0;
    ~IntrusiveMultipleDerived() override
    {
        ++destroyed;
    }
};

// 不完全型のままUniquePtrをメンバーに持てることを、pImpl形式と自己参照で確認します。
struct IncompleteImplementation;

class IncompleteOwner
{
public:
    explicit IncompleteOwner(Allocator& allocator);
    ~IncompleteOwner();
    int GetValue() const;

private:
    UniquePtr<IncompleteImplementation> m_Implementation;
};

struct IncompleteImplementation
{
    int value = 42;
};

IncompleteOwner::IncompleteOwner(Allocator& allocator)
    : m_Implementation(MakeUnique<IncompleteImplementation>(allocator))
{
}

IncompleteOwner::~IncompleteOwner() = default;

int IncompleteOwner::GetValue() const
{
    return m_Implementation->value;
}

struct SelfReferencingNode
{
    UniquePtr<SelfReferencingNode> next;
    int value = 0;

    explicit SelfReferencingNode(int number) : value(number) {}
};

// 要素自身が同じ型のVectorを持つ木構造です。不完全型での宣言と、子からのmove代入を検証します。
struct VectorTreeNode
{
    int value = 0;
    Vector<VectorTreeNode> children;

    VectorTreeNode(int number, Allocator& allocator) : value(number), children(allocator) {}
};

struct PoolNode
{
    std::unique_ptr<PoolOwnedHandle<PoolNode>> next;
    int value = 0;

    explicit PoolNode(int number) : value(number) {}
};

// コンストラクタ内で同じPoolへ要素を追加し、必要なら続けて例外を送出します。
struct ReentrantPoolValue
{
    PoolHandle child;
    int value = 0;

    ReentrantPoolValue(HandlePool<ReentrantPoolValue>* pPool, int number, bool shouldThrow = false)
        : value(number)
    {
        if (pPool != nullptr)
        {
            child = pPool->emplace(nullptr, number + 100);
        }
        if (shouldThrow)
        {
            throw std::runtime_error("requested reentrant construction failure");
        }
    }
};

} // namespace

void RunMemoryAllocatorSelfTests()
{
    // 所有Objectのメンバーからのmove代入で、解放済みのメンバーを読まないことを確認します。
    {
        HeapAllocator nodeAllocator;
        const auto makeNode = [&nodeAllocator]()
        {
            void* pMemory = nodeAllocator.Allocate(sizeof(UniqueNode), alignof(UniqueNode));
            assert(pMemory != nullptr);
            return UniquePtr<UniqueNodeBase>(new (pMemory) UniqueNode(), nodeAllocator);
        };
        UniquePtr<UniqueNodeBase> head = makeNode();
        auto* pHeadNode = static_cast<UniqueNode*>(head.get());
        pHeadNode->next = makeNode();
        const UniqueNodeBase* pSecond = pHeadNode->next.get();
        head = std::move(pHeadNode->next);
        assert(head.get() == pSecond);
        assert(nodeAllocator.GetAllocationCount() == 1);
        head.reset();
        assert(nodeAllocator.GetAllocationCount() == 0);

        IntrusivePtr<IntrusiveNodeBase> intrusiveHead(new IntrusiveNode());
        auto* pIntrusiveNode = static_cast<IntrusiveNode*>(intrusiveHead.get());
        pIntrusiveNode->next = IntrusivePtr<IntrusiveNodeBase>(new IntrusiveNode());
        const IntrusiveNodeBase* pIntrusiveSecond = pIntrusiveNode->next.get();
        intrusiveHead = std::move(pIntrusiveNode->next);
        assert(intrusiveHead.get() == pIntrusiveSecond);
        assert(intrusiveHead->GetRefCount() == 1);

        auto nodePool = std::make_shared<HandlePool<PoolNode>>();
        auto pooledHead = PoolOwnedHandle<PoolNode>::Create(nodePool, 1);
        pooledHead->next = std::make_unique<PoolOwnedHandle<PoolNode>>(
            PoolOwnedHandle<PoolNode>::Create(nodePool, 2));
        pooledHead = std::move(*pooledHead->next);
        assert(pooledHead->value == 2);
        assert(nodePool->size() == 1);
    }

    // 不完全型で宣言したUniquePtrが、完全型になった後に正しく破棄されることを確認します。
    {
        HeapAllocator incompleteAllocator;
        {
            IncompleteOwner owner(incompleteAllocator);
            assert(owner.GetValue() == 42);
            assert(incompleteAllocator.GetAllocationCount() == 1);
        }
        assert(incompleteAllocator.GetAllocationCount() == 0);

        auto head = MakeUnique<SelfReferencingNode>(incompleteAllocator, 1);
        head->next = MakeUnique<SelfReferencingNode>(incompleteAllocator, 2);
        head = std::move(head->next);
        assert(head->value == 2);
        assert(incompleteAllocator.GetAllocationCount() == 1);
        head.reset();
        assert(incompleteAllocator.GetAllocationCount() == 0);
    }

    // IntrusivePtrの変換は派生型から基底型だけを許可し、参照数を共有します。
    {
        using DerivedPtr = IntrusivePtr<IntrusiveMultipleDerived>;
        using BasePtr = IntrusivePtr<IntrusiveNodeBase>;
        static_assert(std::is_convertible_v<DerivedPtr, BasePtr>);
        static_assert(std::is_convertible_v<DerivedPtr, IntrusivePtr<const IntrusiveMultipleDerived>>);
        static_assert(std::is_constructible_v<DerivedPtr, BasePtr> == false);
        static_assert(std::is_constructible_v<BasePtr, IntrusivePtr<const IntrusiveNodeBase>> == false);
        static_assert(std::is_constructible_v<BasePtr, IntrusivePtr<IntrusiveLifecycleValue>> == false);

        IntrusiveMultipleDerived::destroyed = 0;
        DerivedPtr derived = MakeIntrusive<IntrusiveMultipleDerived>();
        BasePtr copied = derived;
        assert(copied.get() == static_cast<IntrusiveNodeBase*>(derived.get()));
        assert(derived->GetRefCount() == 2);

        BasePtr moved = std::move(derived);
        assert(derived.get() == nullptr);
        assert(moved->GetRefCount() == 2);

        BasePtr emptyBase = DerivedPtr();
        assert(emptyBase.get() == nullptr);

        // 変換代入では、代入先が保持していた参照を解放します。
        copied = MakeIntrusive<IntrusiveMultipleDerived>();
        assert(moved->GetRefCount() == 1);
        assert(copied->GetRefCount() == 1);
        moved.reset();
        assert(IntrusiveMultipleDerived::destroyed == 1);
        copied.reset();
        assert(IntrusiveMultipleDerived::destroyed == 2);
    }

    // コンストラクタから同じPoolへemplaceしても、再利用Slotが重複しないことを確認します。
    {
        HandlePool<ReentrantPoolValue> pool;
        const PoolHandle released = pool.emplace(nullptr, 1);
        assert(pool.erase(released));
        const PoolHandle outer = pool.emplace(&pool, 7);
        const PoolHandle inner = pool.get(outer)->child;
        assert(outer.index != inner.index);
        assert(pool.size() == 2);
        assert(pool.get(outer)->value == 7);
        assert(pool.get(inner)->value == 107);

        // 外側の構築だけが失敗した場合、内側の要素を維持し、外側のSlotを再利用できます。
        assert(pool.erase(outer));
        bool constructionFailed = false;
        try
        {
            pool.emplace(&pool, 8, true);
        }
        catch (const std::runtime_error&)
        {
            constructionFailed = true;
        }
        assert(constructionFailed);
        assert(pool.size() == 2);
        const std::size_t capacity = pool.capacity();
        const PoolHandle reused = pool.emplace(nullptr, 9);
        assert(reused.index == outer.index);
        assert(pool.capacity() == capacity);
        assert(pool.get(reused)->value == 9);
    }

    // Phase 8-4: Pool所有権、Move、Slot再利用、resetのRAII動作を確認します。
    {
        auto pool = std::make_shared<HandlePool<int>>();
        auto owner = PoolOwnedHandle<int>::Create(pool, 12);
        const PoolHandle firstHandle = owner.handle();
        assert(pool->size() == 1);
        assert(*owner == 12);

        auto moved = std::move(owner);
        assert(owner.get() == nullptr);
        assert(moved.get() != nullptr);

        // 外部erase後にSlotが再利用されても、古いOwnerは新しい要素を消しません。
        assert(pool->erase(firstHandle));
        const PoolHandle reused = pool->emplace(99);
        assert(reused.index == firstHandle.index);
        assert(reused.generation != firstHandle.generation);
        moved.reset();
        assert(pool->contains(reused));
        assert(*pool->get(reused) == 99);
        assert(pool->erase(reused));

        auto another = PoolOwnedHandle<int>::Create(pool, 33);
        pool.reset();
        // OwnerがPoolを保持するため、外側のshared_ptr破棄後も安全にアクセスできます。
        assert(*another == 33);
        another.reset();
        assert(another.get() == nullptr);
    }

    // Phase 8-3: erase / Slot再利用 / Pool破棄後にWeakHandleが失効することを確認します。
    {
        WeakHandle<int> weak;
        assert(weak.expired());

        {
            HandlePool<int> pool;
            auto first = pool.emplace(42);
            weak = pool.weak(first);
            assert(weak.expired() == false);
            assert(*weak.get() == 42);

            assert(pool.erase(first));
            assert(weak.get() == nullptr);

            auto second = pool.emplace(7);
            assert(second.index == first.index);
            assert(second.generation != first.generation);
            assert(weak.expired());
            auto current = pool.weak(second);
            assert(*current.get() == 7);

            pool.clear();
            assert(current.expired());
        }

        // Pool本体が解放された後も、WeakHandleの照会は安全に失効を返します。
        assert(weak.get() == nullptr);
    }

    // Phase 8-2: copy/move/swap/resetの参照数と最終破棄を確認します。
    {
        IntrusiveLifecycleValue::destroyed = 0;
        auto first = MakeIntrusive<IntrusiveLifecycleValue>(42);
        assert(first->GetRefCount() == 1);
        assert(first->value == 42);

        IntrusivePtr<IntrusiveLifecycleValue> second(first);
        assert(first->GetRefCount() == 2);
        IntrusivePtr<IntrusiveLifecycleValue> third(std::move(second));
        assert(second.get() == nullptr);
        assert(third->GetRefCount() == 2);

        IntrusivePtr<IntrusiveLifecycleValue> fourth;
        fourth = third;
        assert(first->GetRefCount() == 3);
        fourth = fourth;
        assert(first->GetRefCount() == 3);

        IntrusivePtr<IntrusiveLifecycleValue> empty;
        fourth.swap(empty);
        assert(fourth.get() == nullptr);
        assert(empty->GetRefCount() == 3);

        third.reset();
        assert(first->GetRefCount() == 2);
        empty.reset();
        assert(first->GetRefCount() == 1);
        assert(IntrusiveLifecycleValue::destroyed == 0);

        first.reset();
        assert(IntrusiveLifecycleValue::destroyed == 1);
    }

    // Phase 8-1: Allocator-aware ownershipと例外時の確保領域回収。
    {
        HeapAllocator ownerAllocator;
        static_assert(std::is_copy_constructible_v<UniquePtr<int>> == false);
        static_assert(std::is_move_constructible_v<UniquePtr<int>>);
        auto value = MakeUnique<int>(ownerAllocator, 42);
        assert(*value == 42);
        assert(ownerAllocator.GetAllocationCount() == 1);
        UniquePtr<int> moved(std::move(value));
        assert(value.get() == nullptr);
        assert(moved.get() != nullptr);
        moved.reset();
        assert(ownerAllocator.GetAllocationCount() == 0);

        // 空状態・自己move・swap・release後の手動解放を確認します。
        UniquePtr<int> empty;
        assert(empty.get() == nullptr);
        assert(empty.GetAllocator() == nullptr);
        auto left = MakeUnique<int>(ownerAllocator, 10);
        auto right = MakeUnique<int>(ownerAllocator, 20);
        left.swap(right);
        assert(*left == 20);
        assert(*right == 10);
        left = std::move(left);
        assert(*left == 20);

        Allocator* originalAllocator = left.GetAllocator();
        int* released = left.release();
        assert(left.get() == nullptr);
        assert(left.GetAllocator() == nullptr);
        assert(*released == 20);
        // intはtrivial destructorなので、release後は元Allocatorへの解放だけで十分です。
        originalAllocator->Deallocate(released);
        right.reset();
        assert(ownerAllocator.GetAllocationCount() == 0);

        auto first = MakeUnique<ThrowingConstructionValue>(ownerAllocator, 7);
        assert(ThrowingConstructionValue::live == 1);
        auto second = MakeUnique<ThrowingConstructionValue>(ownerAllocator, 8);
        first = std::move(second);
        assert(ThrowingConstructionValue::live == 1);
        assert(ownerAllocator.GetAllocationCount() == 1);
        first.reset();
        assert(ThrowingConstructionValue::live == 0);

        ThrowingConstructionValue::throwNext = true;
        bool constructionFailed = false;
        try { auto unused = MakeUnique<ThrowingConstructionValue>(ownerAllocator, 9); }
        catch (const std::runtime_error&) { constructionFailed = true; }
        assert(constructionFailed);
        assert(ownerAllocator.GetAllocationCount() == 0);

        FailingVectorAllocator failing(ownerAllocator);
        failing.SetReject(true);
        bool allocationFailed = false;
        try { auto unused = MakeUnique<int>(failing, 1); }
        catch (const std::bad_alloc&) { allocationFailed = true; }
        assert(allocationFailed);
        assert(ownerAllocator.GetAllocationCount() == 0);
    }

    // ========================================================================
    // 1. LinearAllocator: 基本確保 / alignment / Reset
    // ========================================================================
    alignas(64) std::byte linearBuffer[256]{};
    LinearAllocator linearAllocator(linearBuffer, sizeof(linearBuffer));

    void* first = linearAllocator.Allocate(13, 8);
    void* second = linearAllocator.Allocate(17, 32);

    assert(first != nullptr);
    assert(second != nullptr);
    assert(IsAligned(first, 8));
    assert(IsAligned(second, 32));
    assert(linearAllocator.GetAllocationCount() == 2);
    assert(linearAllocator.GetUsedMemory() > 0);

    const std::size_t peakBeforeReset = linearAllocator.GetPeakUsedMemory();
    assert(peakBeforeReset == linearAllocator.GetUsedMemory());

    linearAllocator.Reset();
    assert(linearAllocator.GetUsedMemory() == 0);
    assert(linearAllocator.GetAllocationCount() == 0);

    // High Water MarkはReset後も維持し、必要容量の診断に使用します。
    assert(linearAllocator.GetPeakUsedMemory() == peakBeforeReset);

    // ========================================================================
    // 2. 不正入力 / 容量超過
    // ========================================================================
    assert(linearAllocator.Allocate(0, 8) == nullptr);
    assert(linearAllocator.Allocate(8, 3) == nullptr);
    assert(linearAllocator.Allocate(sizeof(linearBuffer) + 1, 1) == nullptr);

    // ========================================================================
    // 3. FrameAllocator: フレーム境界で一括再利用
    // ========================================================================
    FrameAllocator frameAllocator(512);

    void* frameMemory = frameAllocator.Allocate(64, 16);
    assert(frameMemory != nullptr);
    assert(IsAligned(frameMemory, 16));
    assert(frameAllocator.GetUsedMemory() >= 64);
    assert(frameAllocator.GetAllocationCount() == 1);

    const std::size_t framePeak = frameAllocator.GetPeakUsedMemory();
    frameAllocator.ResetFrame();

    assert(frameAllocator.GetUsedMemory() == 0);
    assert(frameAllocator.GetAllocationCount() == 0);
    assert(frameAllocator.GetPeakUsedMemory() == framePeak);

    // ========================================================================
    // 4. HeapAllocator: 個別解放、alignment、統計、異常入力
    // ========================================================================
    HeapAllocator heapAllocator;
    void* heapFirst = heapAllocator.Allocate(13, 8);
    void* heapSecond = heapAllocator.Allocate(64, 64);
    assert(heapFirst != nullptr);
    assert(heapSecond != nullptr);
    assert(IsAligned(heapFirst, 8));
    assert(IsAligned(heapSecond, 64));
    assert(heapAllocator.GetUsedMemory() == 77);
    assert(heapAllocator.GetAllocationCount() == 2);
    assert(heapAllocator.GetPeakUsedMemory() == 77);

    heapAllocator.Deallocate(heapFirst);
    assert(heapAllocator.GetUsedMemory() == 64);
    assert(heapAllocator.GetAllocationCount() == 1);
    heapAllocator.Deallocate(nullptr);
    assert(heapAllocator.Allocate(0, 8) == nullptr);
    assert(heapAllocator.Allocate(8, 3) == nullptr);
    assert(heapAllocator.Allocate(8, 0) == nullptr);
    assert(heapAllocator.Allocate((std::numeric_limits<std::size_t>::max)(), 16) == nullptr);
    assert(heapAllocator.GetAllocationCount() == 1);
    heapAllocator.Reset();
    assert(heapAllocator.GetUsedMemory() == 0);
    assert(heapAllocator.GetAllocationCount() == 0);
    assert(heapAllocator.GetPeakUsedMemory() == 77);

    // ========================================================================
    // 5. FreeListAllocator: split / coalescing / alignment / exhaustion
    // ========================================================================
    FreeListAllocator freeList(1024);
    assert(freeList.GetCapacity() == 1024);
    assert(freeList.GetFreeBlockCount() == 1);
    void* freeA = freeList.Allocate(80, 16);
    void* freeB = freeList.Allocate(96, 64);
    void* freeC = freeList.Allocate(64, 32);
    assert(freeA != nullptr);
    assert(freeB != nullptr);
    assert(freeC != nullptr);
    assert(IsAligned(freeB, 64));
    assert(IsAligned(freeC, 32));
    assert(freeList.GetAllocationCount() == 3);
    assert(freeList.Allocate(0, 8) == nullptr);
    assert(freeList.Allocate(8, 3) == nullptr);
    assert(freeList.Allocate(2048, 8) == nullptr);

    freeList.Deallocate(freeB);
    freeList.Deallocate(freeA);
    freeList.Deallocate(freeC);
    assert(freeList.GetAllocationCount() == 0);
    assert(freeList.GetUsedMemory() == 0);
    assert(freeList.GetFreeBlockCount() == 1);
    assert(freeList.GetLargestFreeBlock() == freeList.GetCapacity());
    const std::size_t freeListPeak = freeList.GetPeakUsedMemory();
    freeList.Reset();
    assert(freeList.GetPeakUsedMemory() == freeListPeak);

    // ========================================================================
    // 6. PoolAllocator: alignment / exhaustion / reuse / statistics
    // ========================================================================
    PoolAllocator pool(24, 64, 3);
    assert(pool.GetSlotCount() == 3);
    assert(pool.GetAvailableSlotCount() == 3);
    void* poolA = pool.Allocate(24, 64);
    void* poolB = pool.Allocate(16, 32);
    void* poolC = pool.Allocate(24, 64);
    assert(poolA != nullptr);
    assert(poolB != nullptr);
    assert(poolC != nullptr);
    assert(IsAligned(poolA, 64));
    assert(IsAligned(poolB, 32));
    assert(pool.GetAllocationCount() == 3);
    assert(pool.GetUsedMemory() == pool.GetCapacity());
    assert(pool.Allocate(8, 8) == nullptr);
    assert(pool.Allocate(25, 8) == nullptr);
    assert(pool.Allocate(8, 3) == nullptr);
    pool.Deallocate(poolB);
    assert(pool.GetAvailableSlotCount() == 1);
    void* poolReused = pool.Allocate(16, 16);
    assert(poolReused == poolB);
    const std::size_t poolPeak = pool.GetPeakUsedMemory();
    pool.Reset();
    assert(pool.GetAllocationCount() == 0);
    assert(pool.GetAvailableSlotCount() == 3);
    assert(pool.GetPeakUsedMemory() == poolPeak);
    PoolAllocator invalidPool(32, 3, 4);
    assert(invalidPool.GetCapacity() == 0);
    assert(invalidPool.Allocate(8, 8) == nullptr);

    // ========================================================================
    // 7. MemoryTracker: Tag別集計、個別解放、Reset、リーク一覧
    // ========================================================================
    MemoryTracker& tracker = MemoryTracker::Get();
    const std::size_t initialLeaks = tracker.GetLeakCount();
    {
        HeapAllocator trackedHeap;
        TrackedAllocator tracked(trackedHeap, MemoryTag::Physics, "HeapAllocator");
        void* trackedA = tracked.AllocateAt(48, 16, __FILE__, __LINE__);
        void* trackedB = tracked.Allocate(64, 32);
        assert(trackedA != nullptr);
        assert(trackedB != nullptr);
        assert(tracker.GetStatistics(MemoryTag::Physics).currentBytes >= 112);
        assert(tracker.GetLeakCount() == initialLeaks + 2);
        tracked.Deallocate(trackedA);
        assert(tracker.GetLeakCount() == initialLeaks + 1);
        tracked.Reset();
        assert(tracker.GetLeakCount() == initialLeaks);
    }

    // ========================================================================
    // 8. Raven::Vector: Allocator連携 / growth / copy / move / Iterator
    // ========================================================================
    HeapAllocator vectorHeap;
    {
        Vector<int> numbers(vectorHeap);
        assert(numbers.empty());
        assert(numbers.size() == 0);
        assert(numbers.GetAllocator() == &vectorHeap);
        numbers.reserve(2);
        numbers.push_back(3);
        numbers.emplace_back(7);
        numbers.push_back(11);
        assert(numbers.size() == 3);
        assert(numbers.capacity() >= 3);
        assert(numbers.front() == 3);
        assert(numbers.back() == 11);
        int sum = 0;
        for (int value : numbers)
        {
            sum += value;
        }
        assert(sum == 21);
        Vector<int> copied(numbers);
        assert(copied.size() == 3);
        Vector<int> moved(std::move(copied));
        assert(moved.size() == 3);
        moved.pop_back();
        moved.resize(4, 42);
        assert(moved[2] == 42);
        assert(moved[3] == 42);
        moved.clear();
        assert(moved.empty());

        Vector<std::unique_ptr<int>> owned(vectorHeap);
        owned.emplace_back(std::make_unique<int>(99));
        owned.push_back(std::make_unique<int>(100));
        assert(*owned[0] == 99);
        assert(*owned[1] == 100);

        // insert / emplace / eraseは順序を維持し、次の位置を返します。
        Vector<int> edited(vectorHeap, { 1, 2, 4 });
        const int three = 3;
        auto position = edited.insert(edited.cbegin() + 2, three);
        assert(*position == 3);
        position = edited.emplace(edited.cend(), 5);
        assert(*position == 5);
        position = edited.insert(edited.cbegin(), 0);
        assert(*position == 0);
        assert(edited.size() == 6);
        for (int index = 0; index < 6; ++index)
        {
            assert(edited[static_cast<std::size_t>(index)] == index);
        }
        // 再確保を伴う位置で要素自身を挿入しても、正しい値を複製します。
        while (edited.size() < edited.capacity())
        {
            edited.push_back(9);
        }
        edited.insert(edited.cbegin(), edited.back());
        assert(edited.front() == edited.back());
        position = edited.erase(edited.cbegin());
        assert(*position == 0);
        position = edited.erase(edited.cbegin() + 1, edited.cbegin() + 3);
        assert(*position == 3);
        assert(edited[0] == 0);
        position = edited.erase(edited.cend() - 1);
        assert(position == edited.end());
        owned.insert(owned.cbegin(), std::make_unique<int>(98));
        assert(*owned[0] == 98 && *owned[2] == 100);
        owned.erase(owned.cbegin() + 1);
        assert(owned.size() == 2 && *owned[1] == 100);

        // 代入は代入先のAllocatorを維持し、同じAllocatorのmoveだけが領域を移譲します。
        HeapAllocator otherHeap;
        {
            Vector<int> source(vectorHeap, { 1, 2, 3 });
            Vector<int> sameAllocator(vectorHeap, { 9 });
            Vector<int> otherAllocator(otherHeap, { 8 });
            sameAllocator = source;
            assert(sameAllocator.size() == 3 && sameAllocator[2] == 3);
            assert(source.size() == 3);
            Vector<int>& alias = sameAllocator;
            sameAllocator = alias;
            assert(sameAllocator.size() == 3 && sameAllocator[0] == 1);

            otherAllocator = source;
            assert(otherAllocator.GetAllocator() == &otherHeap);
            assert(otherAllocator.size() == 3 && otherAllocator[1] == 2);

            const int* pSourceData = source.data();
            sameAllocator = std::move(source);
            assert(sameAllocator.data() == pSourceData);
            assert(source.empty());

            Vector<std::unique_ptr<int>> otherOwned(otherHeap);
            otherOwned = std::move(owned);
            assert(otherOwned.GetAllocator() == &otherHeap);
            assert(otherOwned.size() == 2 && *otherOwned[0] == 98);
        }
        assert(otherHeap.GetAllocationCount() == 0);

        struct alignas(64) AlignedValue { int value = 0; };
        Vector<AlignedValue> aligned(vectorHeap);
        aligned.emplace_back();
        assert(IsAligned(aligned.data(), 64));

        Vector<int> emptyCopy(numbers);
        assert(emptyCopy.size() == numbers.size());
        bool overflowCaught = false;
        try
        {
            numbers.reserve((std::numeric_limits<std::size_t>::max)());
        }
        catch (const std::length_error&)
        {
            overflowCaught = true;
        }
        catch (const std::bad_alloc&)
        {
            overflowCaught = true;
        }
        assert(overflowCaught);
    }
    assert(vectorHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 9. Raven::Vector: non-trivial lifetime / growth / allocation failure
    // ========================================================================
    static_assert(std::is_move_constructible_v<Vector<std::unique_ptr<int>>>);
    VectorLifecycleValue::live = 0;
    VectorLifecycleValue::copies = 0;
    VectorLifecycleValue::moves = 0;
    {
        Vector<VectorLifecycleValue> lifecycle(vectorHeap);
        lifecycle.reserve(2);
        lifecycle.emplace_back(1);
        lifecycle.emplace_back(2);
        assert(VectorLifecycleValue::live == 2);
        const std::size_t originalCapacity = lifecycle.capacity();
        lifecycle.emplace_back(3);
        assert(lifecycle.capacity() > originalCapacity);
        assert(VectorLifecycleValue::live == 3);
        assert(lifecycle[0].value == 1 && lifecycle[2].value == 3);
        assert(VectorLifecycleValue::moves >= 2);
        {
            Vector<VectorLifecycleValue> copy(lifecycle);
            assert(VectorLifecycleValue::live == 6);
            assert(VectorLifecycleValue::copies >= 3);
        }
        assert(VectorLifecycleValue::live == 3);
        lifecycle.pop_back();
        assert(VectorLifecycleValue::live == 2);
        lifecycle.clear();
        assert(VectorLifecycleValue::live == 0);
    }
    assert(VectorLifecycleValue::live == 0);
    {
        FailingVectorAllocator failing(vectorHeap);
        Vector<int> checked(failing);
        checked.reserve(2);
        checked.push_back(5);
        checked.push_back(9);
        const std::size_t beforeCapacity = checked.capacity();
        const int* beforeData = checked.data();
        failing.SetReject(true);
        bool allocationFailed = false;
        try
        {
            checked.reserve(beforeCapacity + 1);
        }
        catch (const std::bad_alloc&)
        {
            allocationFailed = true;
        }
        assert(allocationFailed);
        assert(checked.size() == 2);
        assert(checked.capacity() == beforeCapacity);
        assert(checked.data() == beforeData);
        assert(checked[0] == 5 && checked[1] == 9);
        assert(std::distance(checked.cbegin(), checked.cend()) == 2);
        failing.SetReject(false);
        checked.emplace_back(13);
        assert(checked.back() == 13);
    }
    assert(vectorHeap.GetAllocationCount() == 0);

    // 再配置・挿入・resize中のcopy失敗で、既存要素・領域・生存数が変化しないことを確認します。
    {
        ThrowingCopyContainerValue::live = 0;
        {
            Vector<ThrowingCopyContainerValue> checked(vectorHeap);
            checked.reserve(3);
            checked.emplace_back(1);
            checked.emplace_back(2);
            checked.emplace_back(3);
            const auto verifyFailure = [&checked](int copiesBeforeThrow, auto operation)
            {
                const ThrowingCopyContainerValue* pBefore = checked.data();
                const int liveBefore = ThrowingCopyContainerValue::live;
                ThrowingCopyContainerValue::copiesBeforeThrow = copiesBeforeThrow;
                bool hasFailed = false;
                try
                {
                    operation();
                }
                catch (const std::runtime_error&)
                {
                    hasFailed = true;
                }
                ThrowingCopyContainerValue::copiesBeforeThrow = (std::numeric_limits<int>::max)();
                assert(hasFailed);
                assert(checked.data() == pBefore);
                assert(checked.size() == 3 && checked.capacity() == 3);
                assert(checked[0].value == 1 && checked[1].value == 2 && checked[2].value == 3);
                assert(ThrowingCopyContainerValue::live == liveBefore);
            };
            verifyFailure(0, [&checked]() { checked.emplace_back(4); });
            verifyFailure(2, [&checked]() { checked.emplace_back(4); });
            verifyFailure(2, [&checked]() { checked.reserve(8); });
            // 途中への挿入は、前半だけ移した後の失敗も確認します。
            verifyFailure(0, [&checked]() { checked.emplace(checked.cbegin() + 1, 4); });
            verifyFailure(2, [&checked]() { checked.emplace(checked.cbegin() + 1, 4); });
            verifyFailure(1, [&checked]() { checked.resize(6, checked[0]); });
            verifyFailure(4, [&checked]() { checked.resize(6, checked[0]); });
            verifyFailure(1, [&checked]() { Vector<ThrowingCopyContainerValue> copy(checked); });

            checked.resize(6, checked[1]);
            assert(checked.size() == 6 && checked[2].value == 3 && checked[5].value == 2);
            assert(ThrowingCopyContainerValue::live == 6);
        }
        assert(ThrowingCopyContainerValue::live == 0);
    }

    // move-onlyでmoveが例外を送出し得る型は内容を保証しませんが、リークや二重破棄は起こしません。
    {
        ThrowingMoveValue::live = 0;
        {
            Vector<ThrowingMoveValue> checked(vectorHeap);
            checked.reserve(2);
            checked.emplace_back(1);
            checked.emplace_back(2);
            ThrowingMoveValue::movesBeforeThrow = 1;
            bool hasFailed = false;
            try
            {
                checked.emplace_back(3);
            }
            catch (const std::runtime_error&)
            {
                hasFailed = true;
            }
            ThrowingMoveValue::movesBeforeThrow = (std::numeric_limits<int>::max)();
            assert(hasFailed);
            assert(checked.size() == 2);
            assert(ThrowingMoveValue::live == 2);
        }
        assert(ThrowingMoveValue::live == 0);
    }

    // 自身の要素が持つVectorを代入しても、移動元を先に破棄しないことを確認します。
    {
        HeapAllocator childHeap;
        Vector<VectorTreeNode> nodes(vectorHeap);
        nodes.emplace_back(1, vectorHeap);
        nodes[0].children.emplace_back(2, childHeap);
        nodes[0].children[0].children.emplace_back(3, childHeap);
        nodes = std::move(nodes[0].children);
        assert(nodes.size() == 1 && nodes[0].value == 2);
        // 子だけが異なるAllocatorを使う場合も、代入先のAllocatorへ移します。
        nodes = std::move(nodes[0].children);
        assert(nodes.GetAllocator() == &vectorHeap);
        assert(nodes.size() == 1 && nodes[0].value == 3);
        nodes.clear();
        assert(childHeap.GetAllocationCount() == 0);
    }

    // 決定的なランダム操作をstd::vectorにも適用し、内容・順序・戻り位置を照合します。
    {
        const auto compareWithStandard = [&vectorHeap](auto makeValue)
        {
            using Value = decltype(makeValue(0u));
            Vector<Value> values(vectorHeap);
            std::vector<Value> reference;
            std::uint32_t state = 0x2545f491u;
            const auto next = [&state]()
            {
                state = state * 1664525u + 1013904223u;
                return state >> 8u;
            };
            for (int operation = 0; operation < 8000; ++operation)
            {
                const std::size_t index = next() % (reference.size() + 1);
                const Value value = makeValue(next());
                std::ptrdiff_t position = 0;
                std::ptrdiff_t expected = 0;
                switch (next() % 9u)
                {
                case 0:
                case 1:
                    values.push_back(value);
                    reference.push_back(value);
                    break;
                case 2:
                case 3:
                    position = values.insert(values.cbegin() + index, value) - values.begin();
                    expected = reference.insert(reference.cbegin() + index, value) - reference.begin();
                    break;
                case 4:
                    // 既存要素自身を挿入し、要素の移動と再確保の両方で値を確認します。
                    if (reference.empty() == false)
                    {
                        const std::size_t source = next() % reference.size();
                        values.insert(values.cbegin() + index, values[source]);
                        reference.insert(reference.cbegin() + index, reference[source]);
                    }
                    break;
                case 5:
                    if (index < reference.size())
                    {
                        position = values.erase(values.cbegin() + index) - values.begin();
                        expected = reference.erase(reference.cbegin() + index) - reference.begin();
                    }
                    break;
                case 6:
                {
                    const std::size_t last = index + next() % (reference.size() - index + 1) / 4;
                    position = values.erase(values.cbegin() + index, values.cbegin() + last) - values.begin();
                    expected = reference.erase(reference.cbegin() + index, reference.cbegin() + last)
                        - reference.begin();
                    break;
                }
                case 7:
                {
                    const std::size_t count = next() % 64u;
                    values.resize(count, value);
                    reference.resize(count, value);
                    break;
                }
                default:
                {
                    Vector<Value> copied(vectorHeap);
                    copied.resize(next() % 48u);
                    copied = values;
                    values = std::move(copied);
                    break;
                }
                }
                assert(position == expected);
                assert(values.size() == reference.size());
                assert(std::equal(values.begin(), values.end(), reference.begin()));
            }
        };
        compareWithStandard([](std::uint32_t number) { return number; });
        compareWithStandard([](std::uint32_t number)
        {
            // 短い文字列と、別途確保される長い文字列の両方を混在させます。
            return std::string(number % 48u, static_cast<char>('a' + number % 26u));
        });
    }
    assert(vectorHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 10. SmallVector: inline / overflow / move / destruction / alignment
    // ========================================================================
    HeapAllocator smallHeap;
    {
        SmallVector<int, 2> small(smallHeap);
        assert(small.capacity() == 2);
        assert(small.UsingInlineStorage());
        assert(smallHeap.GetAllocationCount() == 0);
        small.emplace_back(10);
        small.push_back(20);
        assert(smallHeap.GetAllocationCount() == 0);
        small.push_back(30);
        assert(small.UsingInlineStorage() == false);
        assert(smallHeap.GetAllocationCount() == 1);
        assert(small[0] == 10 && small[1] == 20 && small[2] == 30);
        SmallVector<int, 2> moved(std::move(small));
        assert(moved.size() == 3);
        assert(moved.back() == 30);
        assert(small.empty());
        assert(small.UsingInlineStorage());
        moved.pop_back();
        assert(moved.size() == 2);
    }
    assert(smallHeap.GetAllocationCount() == 0);
    {
        SmallVector<std::unique_ptr<int>, 2> owned(smallHeap);
        owned.emplace_back(std::make_unique<int>(1));
        owned.emplace_back(std::make_unique<int>(2));
        SmallVector<std::unique_ptr<int>, 2> inlineMoved(std::move(owned));
        assert(inlineMoved.size() == 2);
        assert(*inlineMoved[0] == 1);
        inlineMoved.emplace_back(std::make_unique<int>(3));
        assert(*inlineMoved[2] == 3);
    }
    assert(smallHeap.GetAllocationCount() == 0);
    {
        struct alignas(64) AlignedSmall { int value = 0; };
        SmallVector<AlignedSmall, 1> aligned(smallHeap);
        aligned.emplace_back();
        assert(IsAligned(aligned.data(), 64));
        aligned.emplace_back();
        assert(IsAligned(aligned.data(), 64));
    }
    assert(smallHeap.GetAllocationCount() == 0);
    {
        FailingVectorAllocator failing(smallHeap);
        SmallVector<int, 2> checked(failing);
        checked.push_back(4);
        checked.push_back(8);
        failing.SetReject(true);
        bool failed = false;
        try
        {
            checked.emplace_back(12);
        }
        catch (const std::bad_alloc&)
        {
            failed = true;
        }
        assert(failed);
        assert(checked.size() == 2);
        assert(checked.UsingInlineStorage());
        assert(checked[0] == 4 && checked[1] == 8);
    }
    assert(smallHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 10b. SmallVector: move-only / Allocator失敗 / アラインメント回帰
    // ========================================================================
    {
        FailingVectorAllocator failing(smallHeap);
        SmallVector<std::unique_ptr<int>, 1> checked(failing);
        checked.emplace_back(std::make_unique<int>(7));
        const auto* originalData = checked.data();
        const auto originalCapacity = checked.capacity();
        failing.SetReject(true);
        bool failed = false;
        try
        {
            checked.emplace_back(std::make_unique<int>(9));
        }
        catch (const std::bad_alloc&)
        {
            failed = true;
        }
        assert(failed);
        // pending は破棄され、旧領域の所有要素は移動されていません。
        assert(checked.UsingInlineStorage());
        assert(checked.data() == originalData);
        assert(checked.capacity() == originalCapacity);
        assert(checked.size() == 1 && *checked.front() == 7);
        assert(smallHeap.GetAllocationCount() == 0);
        failing.SetReject(false);
        checked.emplace_back(std::make_unique<int>(9));
        assert(checked.size() == 2);
        assert(*checked[0] == 7 && *checked[1] == 9);
        assert(checked.UsingInlineStorage() == false);
        assert(smallHeap.GetAllocationCount() == 1);
        SmallVector<std::unique_ptr<int>, 1> moved(std::move(checked));
        assert(checked.empty() && checked.UsingInlineStorage());
        assert(moved.GetAllocator() == &failing);
        assert(moved.size() == 2 && *moved.back() == 9);
        assert(smallHeap.GetAllocationCount() == 1);
    }
    assert(smallHeap.GetAllocationCount() == 0);
    {
        struct alignas(128) OverAlignedValue
        {
            int value = 0;
            explicit OverAlignedValue(int number = 0) : value(number) {}
        };
        SmallVector<OverAlignedValue, 1> aligned(smallHeap);
        aligned.emplace_back(11);
        assert(IsAligned(aligned.data(), alignof(OverAlignedValue)));
        aligned.emplace_back(22);
        assert(aligned.UsingInlineStorage() == false);
        assert(IsAligned(aligned.data(), alignof(OverAlignedValue)));
        assert(aligned.front().value == 11 && aligned.back().value == 22);
        const auto allocationCount = smallHeap.GetAllocationCount();
        aligned.reserve(8);
        assert(aligned.capacity() >= 8);
        assert(IsAligned(aligned.data(), alignof(OverAlignedValue)));
        assert(aligned[0].value == 11 && aligned[1].value == 22);
        assert(smallHeap.GetAllocationCount() == allocationCount);
    }
    assert(smallHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 11. FixedVector: no allocation / overflow / lifetime / alignment
    // ========================================================================
    const std::size_t heapAllocationsBeforeFixed = smallHeap.GetAllocationCount();
    {
        FixedVector<int, 2> fixed;
        assert(fixed.empty());
        assert(fixed.capacity() == 2);
        assert(fixed.try_push_back(3));
        assert(fixed.try_emplace_back(7) != nullptr);
        assert(fixed.full());
        assert(fixed.try_push_back(11) == false);
        assert(fixed.size() == 2);
        bool overflowRejected = false;
        try
        {
            fixed.emplace_back(11);
        }
        catch (const std::length_error&)
        {
            overflowRejected = true;
        }
        assert(overflowRejected);
        assert(fixed.front() == 3 && fixed.back() == 7);
        FixedVector<int, 2> moved(std::move(fixed));
        assert(moved.size() == 2);
        assert(fixed.empty());
        moved.pop_back();
        assert(moved.size() == 1);
        moved.clear();
        assert(moved.empty());
    }
    assert(smallHeap.GetAllocationCount() == heapAllocationsBeforeFixed);
    {
        FixedVector<VectorLifecycleValue, 3> lifecycle;
        lifecycle.emplace_back(1);
        lifecycle.emplace_back(2);
        assert(VectorLifecycleValue::live == 2);
        lifecycle.clear();
        assert(VectorLifecycleValue::live == 0);
    }
    {
        struct alignas(64) AlignedFixed { int value = 0; };
        FixedVector<AlignedFixed, 2> aligned;
        aligned.emplace_back();
        assert(IsAligned(aligned.data(), 64));
    }
    {
        FixedVector<std::unique_ptr<int>, 2> owned;
        owned.emplace_back(std::make_unique<int>(4));
        owned.emplace_back(std::make_unique<int>(8));
        assert(*owned[1] == 8);
    }

    // ========================================================================
    // 10a. SmallVector: 拡張時の追加要素コピー失敗は既存領域を維持
    // ========================================================================
    {
        ThrowingCopyContainerValue::live = 0;
        ThrowingCopyContainerValue::copiesBeforeThrow = (std::numeric_limits<int>::max)();
        SmallVector<ThrowingCopyContainerValue, 1> checked(smallHeap);
        checked.emplace_back(10);
        const auto* beforeData = checked.data();
        const auto beforeCapacity = checked.capacity();
        // pending のコピーで例外を発生させ、Grow がロールバックすることを確認します。
        ThrowingCopyContainerValue::copiesBeforeThrow = 0;
        bool failed = false;
        try
        {
            checked.emplace_back(20);
        }
        catch (const std::runtime_error&)
        {
            failed = true;
        }
        assert(failed);
        assert(checked.size() == 1);
        assert(checked.capacity() == beforeCapacity);
        assert(checked.data() == beforeData);
        assert(checked.front().value == 10);
        assert(ThrowingCopyContainerValue::live == 1);
        assert(smallHeap.GetAllocationCount() == 0);
        ThrowingCopyContainerValue::copiesBeforeThrow = (std::numeric_limits<int>::max)();
        checked.emplace_back(20);
        assert(checked.size() == 2 && checked.back().value == 20);
    }
    assert(ThrowingCopyContainerValue::live == 0);
    assert(smallHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 11a. FixedVector / SmallVector: 構築失敗・再配置失敗時の保証
    // ========================================================================
    static_assert(std::is_copy_constructible_v<FixedVector<int, 2>> == false);
    static_assert(std::is_copy_constructible_v<SmallVector<int, 2>> == false);
    {
        ThrowingConstructionValue::live = 0;
        FixedVector<ThrowingConstructionValue, 2> checked;
        checked.emplace_back(10);
        ThrowingConstructionValue::throwNext = true;
        bool failed = false;
        try
        {
            checked.emplace_back(20);
        }
        catch (const std::runtime_error&)
        {
            failed = true;
        }
        assert(failed);
        assert(checked.size() == 1 && checked.front().value == 10);
        assert(ThrowingConstructionValue::live == 1);
        checked.emplace_back(30);
        assert(checked.full());
        assert(checked.try_emplace_back(40) == nullptr);
        assert(checked.size() == 2);
    }
    assert(ThrowingConstructionValue::live == 0);
    {
        ThrowingMoveValue::live = 0;
        ThrowingMoveValue::movesBeforeThrow = (std::numeric_limits<int>::max)();
        FixedVector<ThrowingMoveValue, 3> source;
        source.emplace_back(1);
        source.emplace_back(2);
        ThrowingMoveValue::movesBeforeThrow = 1;
        bool failed = false;
        try
        {
            FixedVector<ThrowingMoveValue, 3> moved(std::move(source));
            (void)moved;
        }
        catch (const std::runtime_error&)
        {
            failed = true;
        }
        assert(failed);
        // 例外時も移動元の要素は破棄されず、移動先の構築済み要素は解放されます。
        assert(source.size() == 2);
        assert(ThrowingMoveValue::live == 2);
    }
    assert(ThrowingMoveValue::live == 0);
    {
        ThrowingCopyContainerValue::live = 0;
        ThrowingCopyContainerValue::copiesBeforeThrow = (std::numeric_limits<int>::max)();
        SmallVector<ThrowingCopyContainerValue, 2> checked(smallHeap);
        checked.emplace_back(1);
        checked.emplace_back(2);
        const auto originalData = checked.data();
        const auto originalCapacity = checked.capacity();
        ThrowingCopyContainerValue::copiesBeforeThrow = 1;
        bool failed = false;
        try
        {
            checked.reserve(3);
        }
        catch (const std::runtime_error&)
        {
            failed = true;
        }
        assert(failed);
        assert(checked.data() == originalData);
        assert(checked.capacity() == originalCapacity);
        assert(checked.size() == 2);
        assert(checked[0].value == 1 && checked[1].value == 2);
        assert(ThrowingCopyContainerValue::live == 2);
        assert(smallHeap.GetAllocationCount() == 0);
        ThrowingCopyContainerValue::copiesBeforeThrow = (std::numeric_limits<int>::max)();
        checked.reserve(3);
        assert(checked.UsingInlineStorage() == false);
        assert(checked.cend() - checked.cbegin() == 2);
        const SmallVector<ThrowingCopyContainerValue, 2>& constChecked = checked;
        assert(constChecked.cbegin() == constChecked.begin());
        assert(checked.GetAllocator() == &smallHeap);
    }
    assert(ThrowingCopyContainerValue::live == 0);
    assert(smallHeap.GetAllocationCount() == 0);

    // ========================================================================
    // 12. Span: 非所有View / const / 空領域 / subspan / Vector連携
    // ========================================================================
    static_assert(std::is_constructible_v<Span<const int>, const std::vector<int>&>);
    static_assert(std::is_constructible_v<Span<const int>, Span<int>&>);
    static_assert(std::is_constructible_v<Span<const int>, std::vector<int>&&> == false,
        "Temporary containers must not bind to Span");
    Span<int> emptySpan;
    assert(emptySpan.empty());
    assert(emptySpan.begin() == emptySpan.end());
    Span<int> nullSpan(nullptr, 0);
    assert(nullSpan.data() == nullptr);
    assert(nullSpan.begin() == nullSpan.end());
    int rawValues[] = { 2, 4, 6, 8 };
    Span<int> rawSpan(rawValues);
    assert(rawSpan.size() == 4);
    rawSpan[1] = 5;
    assert(rawValues[1] == 5);
    Span<const int> readOnlySpan(rawValues);
    assert(readOnlySpan[1] == 5);
    const auto middle = rawSpan.subspan(1, 2);
    assert(middle.size() == 2 && middle[0] == 5 && middle[1] == 6);
    assert(rawSpan.subspan(rawSpan.size(), 0).empty());
    {
        Vector<int> owned(vectorHeap);
        owned.push_back(12);
        owned.push_back(24);
        Span<int> view(owned);
        assert(view.data() == owned.data());
        assert(view[1] == 24);
        const Vector<int>& constOwned = owned;
        Span<const int> constView(constOwned);
        assert(constView[0] == 12);
        // 再確保するとViewは無効になるため、ここでは要素を追加しません。
    }

    // ========================================================================
    // 13. Array: 固定長領域 / Span連携 / 範囲検査
    // ========================================================================
    // Phase 2: Array の共通 API と const iterator の整合を確認します。
    static_assert(std::is_same_v<decltype(std::declval<Array<int, 3>&>().begin()), int*>);
    static_assert(std::is_same_v<decltype(std::declval<const Array<int, 3>&>().end()), const int*>);
    constexpr Array<int, 3> apiArray{ 1, 2, 3 };
    static_assert(apiArray.max_size() == 3);
    static_assert(apiArray.front() == 1 && apiArray.back() == 3);
    static_assert(apiArray.cend() - apiArray.cbegin() == 3);
    Array<int, 3> array{ 1, 2, 3 };
    assert(array.max_size() == 3);
    assert(array.front() == 1 && array.back() == 3);
    assert(array.cbegin() == array.begin());
    assert(array.cend() == array.end());
    assert(array.size() == 3);
    array.fill(9);
    assert(array[0] == 9 && array[2] == 9);
    Span<int> arrayView(array);
    arrayView[1] = 7;
    assert(array[1] == 7);
    const Array<int, 3>& constArray = array;
    Span<const int> constArrayView(constArray);
    assert(constArrayView[1] == 7);
    // Array のゼロ容量・constexpr・イテレータ契約を検証します。
    constexpr Array<int, 3> constexprArray{ 1, 2, 3 };
    static_assert(constexprArray.size() == 3);
    static_assert(constexprArray[1] == 2);
    static_assert(constexprArray.end() - constexprArray.begin() == 3);
    Array<int, 0> zeroArray;
    assert(zeroArray.empty());
    assert(zeroArray.size() == 0);
    assert(zeroArray.max_size() == 0);
    assert(zeroArray.cbegin() == zeroArray.cend());
    assert(zeroArray.data() == nullptr);
    assert(zeroArray.begin() == zeroArray.end());
    bool zeroOutOfRange = false;
    try
    {
        (void)zeroArray.at(0);
    }
    catch (const std::out_of_range&)
    {
        zeroOutOfRange = true;
    }
    assert(zeroOutOfRange);
    struct alignas(64) AlignedArrayValue { int value = 0; };
    Array<AlignedArrayValue, 2> alignedArray;
    assert(IsAligned(alignedArray.data(), 64));
    {
        Array<VectorLifecycleValue, 2> lifecycleArray;
        assert(VectorLifecycleValue::live == 2);
        lifecycleArray[0].value = 42;
        Array<VectorLifecycleValue, 2> copiedLifecycleArray(lifecycleArray);
        assert(copiedLifecycleArray[0].value == 42);
        assert(VectorLifecycleValue::live == 4);
    }
    assert(VectorLifecycleValue::live == 0);
    Array<std::unique_ptr<int>, 2> moveOnlyArray;
    moveOnlyArray[0] = std::make_unique<int>(11);
    moveOnlyArray[1] = std::make_unique<int>(22);
    assert(*moveOnlyArray[0] == 11 && *moveOnlyArray[1] == 22);
    const Array<std::unique_ptr<int>, 2>& constMoveOnlyArray = moveOnlyArray;
    assert(*constMoveOnlyArray[1] == 22);
    bool arrayLengthMismatch = false;
    try
    {
        Array<int, 3> mismatched{ 1, 2 };
        (void)mismatched;
    }
    catch (const std::length_error&)
    {
        arrayLengthMismatch = true;
    }
    assert(arrayLengthMismatch);
    bool arrayOutOfRange = false;
    try
    {
        (void)array.at(3);
    }
    catch (const std::out_of_range&)
    {
        arrayOutOfRange = true;
    }
    assert(arrayOutOfRange);

    // ========================================================================
    // 14. RingBuffer: FIFO / wrap / full / move-only / lifetime
    // ========================================================================
    {
        RingBuffer<int, 3> queue;
        assert(queue.empty());
        queue.push_back(1);
        queue.push_back(2);
        queue.push_back(3);
        assert(queue.full());
        assert(queue.try_push_back(4) == false);
        bool ringOverflow = false;
        try
        {
            queue.emplace_back(4);
        }
        catch (const std::length_error&)
        {
            ringOverflow = true;
        }
        assert(ringOverflow);
        queue.pop_front();
        queue.push_back(4);
        assert(queue[0] == 2 && queue[1] == 3 && queue[2] == 4);
        assert(queue.front() == 2 && queue.back() == 4);
        RingBuffer<int, 3> moved(std::move(queue));
        assert(queue.empty());
        assert(moved.size() == 3 && moved[2] == 4);
        moved.clear();
        assert(moved.empty());
    }
    {
        VectorLifecycleValue::live = 0;
        RingBuffer<VectorLifecycleValue, 2> lifecycle;
        lifecycle.emplace_back(10);
        lifecycle.emplace_back(20);
        assert(VectorLifecycleValue::live == 2);
        lifecycle.pop_front();
        assert(VectorLifecycleValue::live == 1);
        lifecycle.emplace_back(30);
        assert(lifecycle[0].value == 20 && lifecycle[1].value == 30);
        lifecycle.clear();
        assert(VectorLifecycleValue::live == 0);
    }
    {
        RingBuffer<std::unique_ptr<int>, 2> owned;
        owned.emplace_back(std::make_unique<int>(7));
        owned.emplace_back(std::make_unique<int>(9));
        assert(*owned.front() == 7);
        owned.pop_front();
        owned.emplace_back(std::make_unique<int>(11));
        assert(*owned.back() == 11);
    }
    {
        struct alignas(64) AlignedRing { int value = 0; };
        RingBuffer<AlignedRing, 2> aligned;
        aligned.emplace_back();
        assert(IsAligned(&aligned.front(), 64));
    }
    {
        RingBuffer<int, 1> single;
        single.push_back(1);
        assert(single.full() && single.front() == 1 && single.back() == 1);
        single.pop_front();
        single.push_back(2);
        assert(single.size() == 1 && single[0] == 2);
    }
    {
        ThrowingConstructionValue::live = 0;
        RingBuffer<ThrowingConstructionValue, 2> checked;
        checked.emplace_back(1);
        ThrowingConstructionValue::throwNext = true;
        bool constructionFailed = false;
        try
        {
            checked.emplace_back(2);
        }
        catch (const std::runtime_error&)
        {
            constructionFailed = true;
        }
        assert(constructionFailed);
        assert(checked.size() == 1 && checked.front().value == 1);
        assert(ThrowingConstructionValue::live == 1);
        checked.clear();
        assert(ThrowingConstructionValue::live == 0);
    }
    {
        ThrowingMoveValue::live = 0;
        ThrowingMoveValue::movesBeforeThrow = (std::numeric_limits<int>::max)();
        RingBuffer<ThrowingMoveValue, 3> source;
        source.emplace_back(1);
        source.emplace_back(2);
        source.emplace_back(3);
        ThrowingMoveValue::movesBeforeThrow = 1;
        bool moveFailed = false;
        try
        {
            RingBuffer<ThrowingMoveValue, 3> moved(std::move(source));
            (void)moved;
        }
        catch (const std::runtime_error&)
        {
            moveFailed = true;
        }
        assert(moveFailed);
        // 移動元の要素は一部がmove済みでも全Slotが生存し、移動先の構築済み要素は破棄されます。
        assert(source.size() == 3);
        assert(ThrowingMoveValue::live == 3);
        source.clear();
        assert(ThrowingMoveValue::live == 0);
    }
    {
        RingBuffer<int, 17> queue;
        std::deque<int> reference;
        std::uint32_t state = 0x8f3a5c17u;
        for (int operation = 0; operation < 5000; ++operation)
        {
            state = state * 1664525u + 1013904223u;
            if ((state & 1u) != 0u && reference.size() < queue.capacity())
            {
                const int value = static_cast<int>(state & 0x7fffu);
                assert(queue.try_push_back(value));
                reference.push_back(value);
            }
            else if (reference.empty() == false)
            {
                assert(queue.front() == reference.front());
                queue.pop_front();
                reference.pop_front();
            }
            assert(queue.size() == reference.size());
            for (std::size_t index = 0; index < reference.size(); ++index)
            {
                assert(queue[index] == reference[index]);
            }
        }
    }

    // ========================================================================
    // 15. BitSet: 境界bit / 全bit操作 / 余剰bit / 0bit
    // ========================================================================
    {
        BitSet<130> bits;
        assert(bits.size() == 130 && bits.none());
        bits.set(0).set(63).set(64).set(129);
        assert(bits.count() == 4);
        assert(bits.test(63) && bits.test(64) && bits[129]);
        bits.reset(63);
        bits.flip(64);
        assert(bits.count() == 2);
        bits.set();
        assert(bits.all() && bits.count() == 130);
        bits.flip();
        assert(bits.none());
        bits.flip(129);
        assert(bits.count() == 1);
        bits.reset();
        assert(bits.none());
        bool invalidBit = false;
        try
        {
            (void)bits.test(130);
        }
        catch (const std::out_of_range&)
        {
            invalidBit = true;
        }
        assert(invalidBit);
    }
    {
        BitSet<64> exactWord;
        exactWord.set();
        assert(exactWord.all() && exactWord.count() == 64);
        BitSet<1> oneBit;
        oneBit.set();
        assert(oneBit.all() && oneBit.count() == 1);
        BitSet<0> zeroBits;
        assert(zeroBits.empty() && zeroBits.none() && zeroBits.all());
        zeroBits.set().flip().reset();
        assert(zeroBits.count() == 0);
    }
    {
        BitSet<63> belowWord;
        BitSet<65> aboveWord;
        BitSet<128> twoWords;
        belowWord.set();
        aboveWord.set();
        twoWords.set();
        assert(belowWord.all() && belowWord.count() == 63);
        assert(aboveWord.all() && aboveWord.count() == 65);
        assert(twoWords.all() && twoWords.count() == 128);
        belowWord.flip(62);
        aboveWord.flip(64);
        twoWords.flip(127);
        assert(belowWord.count() == 62 && belowWord.all() == false);
        assert(aboveWord.count() == 64 && aboveWord.all() == false);
        assert(twoWords.count() == 127 && twoWords.all() == false);
        bool invalidMutation = false;
        try
        {
            aboveWord.flip(65);
        }
        catch (const std::out_of_range&)
        {
            invalidMutation = true;
        }
        assert(invalidMutation);
    }

    // ========================================================================
    // 16. HandlePool: 世代管理 / Slot再利用 / アドレス安定性 / move-only
    // ========================================================================
    {
        HandlePool<std::unique_ptr<int>> handlePool;
        const auto firstHandle = handlePool.emplace(std::make_unique<int>(10));
        auto* firstAddress = handlePool.get(firstHandle);
        assert(firstAddress != nullptr && **firstAddress == 10);
        for (int index = 0; index < 32; ++index)
        {
            handlePool.emplace(std::make_unique<int>(index));
        }
        assert(handlePool.get(firstHandle) == firstAddress);
        assert(handlePool.erase(firstHandle));
        assert(handlePool.get(firstHandle) == nullptr);
        assert(handlePool.erase(firstHandle) == false);
        const auto reused = handlePool.emplace(std::make_unique<int>(99));
        assert(reused.index == firstHandle.index);
        assert(reused.generation != firstHandle.generation);
        assert(handlePool.get(firstHandle) == nullptr && **handlePool.get(reused) == 99);
        const HandlePool<std::unique_ptr<int>>& constPool = handlePool;
        assert(constPool.contains(reused));
        handlePool.clear();
        assert(handlePool.empty() && handlePool.get(reused) == nullptr);
        const auto afterClear = handlePool.emplace(std::make_unique<int>(7));
        assert(handlePool.contains(afterClear));
        assert(handlePool.get(reused) == nullptr);
    }
    {
        VectorLifecycleValue::live = 0;
        HandlePool<VectorLifecycleValue> lifecyclePool;
        const auto lifecycleFirst = lifecyclePool.emplace(42);
        assert(VectorLifecycleValue::live == 1);
        assert(lifecyclePool.erase(lifecycleFirst));
        assert(VectorLifecycleValue::live == 0);
        const auto lifecycleSecond = lifecyclePool.emplace(64);
        assert(VectorLifecycleValue::live == 1);
        assert(lifecyclePool.get(lifecycleFirst) == nullptr && lifecyclePool.get(lifecycleSecond)->value == 64);
        lifecyclePool.clear();
        assert(VectorLifecycleValue::live == 0);
    }
    {
        struct alignas(64) AlignedHandle { int value = 0; };
        HandlePool<AlignedHandle> alignedPool;
        const auto handle = alignedPool.emplace();
        assert(IsAligned(alignedPool.get(handle), 64));
    }
    {
        ThrowingConstructionValue::live = 0;
        HandlePool<ThrowingConstructionValue> throwingPool;
        ThrowingConstructionValue::throwNext = true;
        bool firstConstructionFailed = false;
        try
        {
            (void)throwingPool.emplace(1);
        }
        catch (const std::runtime_error&)
        {
            firstConstructionFailed = true;
        }
        assert(firstConstructionFailed && throwingPool.empty() && throwingPool.capacity() == 0);

        const auto throwingFirst = throwingPool.emplace(2);
        assert(throwingPool.erase(throwingFirst));
        const std::size_t capacityBeforeFailure = throwingPool.capacity();
        ThrowingConstructionValue::throwNext = true;
        bool reusedConstructionFailed = false;
        try
        {
            (void)throwingPool.emplace(3);
        }
        catch (const std::runtime_error&)
        {
            reusedConstructionFailed = true;
        }
        assert(reusedConstructionFailed && throwingPool.empty());
        assert(throwingPool.capacity() == capacityBeforeFailure);
        const auto reused = throwingPool.emplace(4);
        assert(reused.index == throwingFirst.index);
        assert(throwingPool.get(reused)->value == 4);
        throwingPool.clear();
        assert(ThrowingConstructionValue::live == 0);
    }
    {
        HandlePool<int> stablePool;
        std::vector<HandlePool<int>::Handle> handles;
        handles.reserve(4096);
        const auto stable = stablePool.emplace(1234);
        int* stableAddress = stablePool.get(stable);
        for (int value = 0; value < 4096; ++value)
        {
            handles.push_back(stablePool.emplace(value));
        }
        assert(stablePool.get(stable) == stableAddress && *stableAddress == 1234);
        for (std::size_t index = 0; index < handles.size(); index += 2)
        {
            assert(stablePool.erase(handles[index]));
        }
        for (std::size_t index = 0; index < handles.size(); ++index)
        {
            assert(stablePool.contains(handles[index]) == (index % 2 != 0));
        }
    }

    // ========================================================================
    // 17. SparseSet: 重複拒否 / swap-erase / 疎なID / 再挿入
    // ========================================================================
    HeapAllocator sparseHeap;
    {
        SparseSet ids(sparseHeap);
        assert(ids.empty());
        ids.reserve(8, 128);
        assert(ids.insert(4));
        assert(ids.insert(100));
        assert(ids.insert(7));
        assert(ids.insert(4) == false);
        assert(ids.size() == 3);
        assert(ids.contains(100) && ids.contains(7));
        assert(ids.erase(4));
        assert(ids.contains(4) == false);
        assert(ids.contains(7) && ids.contains(100));
        assert(ids.size() == 2);
        assert(ids.erase(4) == false);
        assert(ids.insert(4));
        std::size_t visited = 0;
        for (std::uint32_t id : ids)
        {
            assert(ids.contains(id));
            ++visited;
        }
        assert(visited == ids.size());
        ids.clear();
        assert(ids.empty() && ids.contains(100) == false);
        assert(ids.insert(100));
        assert(ids[0] == 100);
    }
    {
        SparseSet ids(sparseHeap);
        const std::uint32_t maximumId = (std::numeric_limits<std::uint32_t>::max)();
        assert(ids.insert(maximumId));
        assert(ids.contains(maximumId));
        assert(ids.erase(maximumId));
        assert(ids.contains(maximumId) == false);
    }
    {
        SparseSet ids(sparseHeap);
        std::unordered_set<std::uint32_t> reference;
        std::uint32_t state = 0x61c88647u;
        for (int operation = 0; operation < 20000; ++operation)
        {
            state = state * 1664525u + 1013904223u;
            const std::uint32_t id = (state >> 8u) % 4096u;
            if ((state & 1u) != 0u)
            {
                assert(ids.insert(id) == reference.insert(id).second);
            }
            else
            {
                assert(ids.erase(id) == (reference.erase(id) != 0));
            }
            assert(ids.size() == reference.size());
            for (std::uint32_t storedId : ids)
            {
                assert(reference.count(storedId) == 1);
                assert(ids.contains(storedId));
            }
        }
        for (std::uint32_t id = 0; id < 4096u; ++id)
        {
            assert(ids.contains(id) == (reference.count(id) != 0));
        }
    }

    {
        // 密な配列とPageの両方が、指定したAllocatorから確保・解放されることを確認します。
        HeapAllocator firstHeap;
        HeapAllocator secondHeap;
        {
            SparseSet first(firstHeap);
            assert(first.GetAllocator() == &firstHeap);
            assert(first.insert(5));
            assert(first.insert(100000));
            // 密な配列、Pageポインタ配列、2つのPageで少なくとも4件です。
            // MSVCのDebug構成ではstd::vectorの検査用領域も同じAllocatorから確保されます。
            assert(firstHeap.GetAllocationCount() >= 4);

            SparseSet moved(std::move(first));
            assert(moved.size() == 2 && moved.contains(100000));
            assert(first.empty() && first.contains(5) == false);
            assert(first.insert(6));

            first = std::move(moved);
            assert(first.size() == 2 && first.contains(5) && first.contains(6) == false);
            assert(moved.empty() && moved.contains(5) == false);

            // 異なるAllocator間では代入先のAllocatorへ内容を作り直します。
            FailingVectorAllocator failing(secondHeap);
            SparseSet target(failing);
            assert(target.insert(7));
            // MSVCのDebug構成はnoexceptのvectorコンストラクタ内でも小さな確保を行うため、
            // 全確保ではなく2KiB以上あるPageの確保だけを失敗させます。
            constexpr std::size_t MaximumSizeWithoutPage = 1024;
            failing.SetMaximumSize(MaximumSizeWithoutPage);
            bool assignmentFailed = false;
            try
            {
                target = std::move(first);
            }
            catch (const std::bad_alloc&)
            {
                assignmentFailed = true;
            }
            assert(assignmentFailed);
            assert(target.size() == 1 && target.contains(7));
            assert(first.size() == 2 && first.contains(100000));

            failing.SetMaximumSize((std::numeric_limits<std::size_t>::max)());
            target = std::move(first);
            assert(target.GetAllocator() == &failing);
            assert(target.size() == 2 && target[0] == 5 && target[1] == 100000);
            assert(target.contains(7) == false);
            assert(first.empty());
            assert(first.insert(8) && first.contains(8));

            // Page確保に失敗しても登録内容は変化しません。
            failing.SetMaximumSize(MaximumSizeWithoutPage);
            bool insertionFailed = false;
            try
            {
                static_cast<void>(target.insert(900000));
            }
            catch (const std::bad_alloc&)
            {
                insertionFailed = true;
            }
            failing.SetMaximumSize((std::numeric_limits<std::size_t>::max)());
            assert(insertionFailed);
            assert(target.size() == 2 && target.contains(900000) == false);
        }
        assert(firstHeap.GetAllocationCount() == 0);
        assert(secondHeap.GetAllocationCount() == 0);
    }

    // ========================================================================
    // 18. STLAllocatorAdapter: std::vectorの確保元をFrameAllocatorへ差し替える
    // ========================================================================
    // vector自身の寿命よりframeAllocatorの寿命が長いことが前提です。
    // vector破棄時のdeallocate()はFrameAllocatorではno-opであり、最終的な再利用は
    // ResetFrame()が担当します。
    using IntAllocator = STLAllocatorAdapter<int>;
    std::vector<int, IntAllocator> values{ IntAllocator(frameAllocator) };

    values.reserve(32);
    for (int value = 0; value < 32; ++value)
    {
        values.push_back(value * 2);
    }

    assert(values.size() == 32);
    assert(values.front() == 0);
    assert(values.back() == 62);
    assert(frameAllocator.GetAllocationCount() > 0);
    assert(frameAllocator.GetUsedMemory() > 0);

    // vectorが生存している間にResetFrame()してはいけません。
    // 実運用では一時Containerのscope終了後、フレーム境界でResetFrame()を呼びます。
}

} // namespace Raven::tests

#ifdef RAVEN_MEMORY_SELF_TEST_STANDALONE
// GPU・Window・外部描画依存を起動せず、Allocator/Containerだけを検証する入口です。
// 通常のVisual Studioプロジェクトではmacroを定義しないため、既存mainとは競合しません。
int main()
{
    Raven::tests::RunMemoryAllocatorSelfTests();
    return 0;
}
#endif
