#pragma once

#include "Raven/Core/Memory/STLAllocatorAdapter.h"

#include <cassert>
#include <cstddef>
#include <initializer_list>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace Raven
{

// Phase 3では既存のSTLAllocatorAdapterを活用し、Allocator対応と
// std::vectorの例外安全性・Iterator互換性を維持します。
// 独自Storageへの移行時もPublic APIを維持できるよう、実装型は公開しません。
// 注意: AllocatorはVectorより長生きする必要があります。
// 代入では代入先のAllocatorを維持します。同じAllocator間のmoveは領域を移譲し、
// 異なるAllocator間のmoveは代入先のAllocatorから確保した領域へ要素を個別に移します。
template<typename T>
class Vector
{
public:
    using value_type = T;
    using size_type = std::size_t;
    using iterator = typename std::vector<T, STLAllocatorAdapter<T>>::iterator;
    using const_iterator = typename std::vector<T, STLAllocatorAdapter<T>>::const_iterator;

    explicit Vector(Allocator& allocator);

    Vector(Allocator& allocator, std::initializer_list<T> values);

    Vector(const Vector&) = default;
    Vector(Vector&&) = default;
    Vector& operator=(const Vector&) = default;
    // 異なるAllocator間では確保が発生し得るため、noexceptではありません。
    Vector& operator=(Vector&&) = default;
    ~Vector() = default;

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
    std::vector<T, STLAllocatorAdapter<T>> m_Values;
};

} // namespace Raven

#include "Raven/Core/Containers/Vector.inl"
