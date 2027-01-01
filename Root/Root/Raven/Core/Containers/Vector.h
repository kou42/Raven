#pragma once

#include "Raven/Core/Memory/Allocator.h"

#include <cassert>
#include <cstddef>
#include <initializer_list>
#include <type_traits>
#include <utility>

namespace Raven
{
#if defined(_MSC_VER)
#define RAVEN_VECTOR_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define RAVEN_VECTOR_NOINLINE __attribute__((noinline))
#else
#define RAVEN_VECTOR_NOINLINE
#endif

// Raven Allocatorから確保した連続領域を直接管理する可変長配列です。
// 要素の構築・再配置・破棄をすべて自前で行い、std::vectorには依存しません。
// 注意: AllocatorはVectorより長生きする必要があります。
// 代入では代入先のAllocatorを維持します。同じAllocator間のmoveは領域を移譲し、
// 異なるAllocator間のmoveは代入先のAllocatorから確保した領域へ要素を個別に移します。
//
// 例外安全性:
// - 末尾への追加 / reserve / resizeは、失敗しても既存要素を変更しません。
//   ただし、copyできずmoveが例外を送出し得る型の再配置中の失敗は除きます。
// - 途中へのinsert / eraseとcopy代入は、要素の代入が失敗すると値が一部変わる場合がありますが、
//   リークや未構築要素へのアクセスは発生しません。
template<typename T>
class Vector
{
public:
    using value_type = T;
    using size_type = std::size_t;
    using iterator = T*;
    using const_iterator = const T*;

    explicit Vector(Allocator& allocator) noexcept;

    Vector(Allocator& allocator, std::initializer_list<T> values);

    Vector(const Vector& other);
    Vector(Vector&& other) noexcept;
    Vector& operator=(const Vector& other);
    // 異なるAllocator間では確保が発生し得るため、noexceptではありません。
    Vector& operator=(Vector&& other);
    ~Vector();

    [[nodiscard]] size_type size() const noexcept;
    [[nodiscard]] size_type capacity() const noexcept;
    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] T* data() noexcept;
    [[nodiscard]] const T* data() const noexcept;

    T& operator[](size_type index) noexcept;
    const T& operator[](size_type index) const noexcept;

    T& front() noexcept;
    const T& front() const noexcept;
    T& back() noexcept;
    const T& back() const noexcept;

    iterator begin() noexcept;
    const_iterator begin() const noexcept;
    const_iterator cbegin() const noexcept;
    iterator end() noexcept;
    const_iterator end() const noexcept;
    const_iterator cend() const noexcept;

    void clear() noexcept;
    void reserve(size_type capacity);
    void resize(size_type count);
    void resize(size_type count, const T& value);
    void push_back(const T& value);
    void push_back(T&& value);

    template<typename... Args>
    T& emplace_back(Args&&... args);

    void pop_back();

    // positionの直前へ追加し、追加した要素を指すIteratorを返します。
    // 再確保時は全Iterator、それ以外でもposition以降のIteratorが無効になります。
    iterator insert(const_iterator position, const T& value);
    iterator insert(const_iterator position, T&& value);

    template<typename... Args>
    iterator emplace(const_iterator position, Args&&... args);

    // 順序を維持して削除し、削除した範囲の直後を指すIteratorを返します。
    iterator erase(const_iterator position);
    iterator erase(const_iterator first, const_iterator last);

    [[nodiscard]] Allocator* GetAllocator() const noexcept;

private:
    // 1要素ずつ追加したときに、ごく小さな再確保が連続することを避けるための最小容量です。
    static constexpr size_type MinimumGrowthCapacity = 4;

    [[nodiscard]] static constexpr size_type MaximumSize() noexcept;
    [[nodiscard]] size_type GrowthCapacity(size_type required) const;
    void Swap(Vector& other) noexcept;
    static void Relocate(T* pSource, size_type count, T* pDestination);

    // 新しい領域のgapIndexからgapCount個をconstructGapで構築し、既存要素をその前後へ移します。
    // 旧領域の解放前に構築するため、追加要素の引数が既存要素を参照していても安全です。
    // constructGapは途中で失敗した場合、自身が構築した要素を破棄してから例外を送出します。
    template<typename ConstructGap>
    void Reallocate(size_type newCapacity, size_type gapIndex, size_type gapCount, ConstructGap&& constructGap);

    // 低頻度の再確保をinline展開せず、通常の末尾追加の命令列を小さく保ちます。
    template<typename... Args>
    RAVEN_VECTOR_NOINLINE T& GrowAndEmplaceBack(Args&&... args);

    Allocator* m_pAllocator = nullptr;
    // 要素数と容量を整数で持つと、size_tと同じ型の要素への書き込みがそれらを変更し得ると
    // コンパイラに判断され、追加のたびに再読み込みが発生します。位置をポインタで持ち、これを避けます。
    T* m_pData = nullptr;
    T* m_pEnd = nullptr;
    T* m_pCapacityEnd = nullptr;
};
#undef RAVEN_VECTOR_NOINLINE

} // namespace Raven

#include "Raven/Core/Containers/Vector.inl"
