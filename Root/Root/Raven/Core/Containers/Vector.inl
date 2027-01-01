#pragma once

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>

namespace Raven
{

template<typename T>
Vector<T>::Vector(Allocator& allocator) noexcept
    : m_pAllocator(&allocator)
{
}

// 委譲先のコンストラクタが完了していれば、以降で例外が発生してもデストラクタが領域を解放します。
template<typename T>
Vector<T>::Vector(Allocator& allocator, std::initializer_list<T> values)
    : Vector(allocator)
{
    reserve(values.size());
    std::uninitialized_copy(values.begin(), values.end(), m_pData);
    m_pEnd = m_pData + values.size();
}

template<typename T>
Vector<T>::Vector(const Vector& other)
    : Vector(*other.m_pAllocator)
{
    reserve(other.size());
    m_pEnd = std::uninitialized_copy(other.m_pData, other.m_pEnd, m_pData);
}

// 移動元のAllocatorは維持し、移動後も空のVectorとして再利用できるようにします。
template<typename T>
Vector<T>::Vector(Vector&& other) noexcept
    : m_pAllocator(other.m_pAllocator),
      m_pData(std::exchange(other.m_pData, nullptr)),
      m_pEnd(std::exchange(other.m_pEnd, nullptr)),
      m_pCapacityEnd(std::exchange(other.m_pCapacityEnd, nullptr))
{
}

template<typename T>
Vector<T>& Vector<T>::operator=(const Vector& other)
{
    if (this == &other)
    {
        return *this;
    }
    const size_type newSize = other.size();
    if (newSize > capacity())
    {
        // 複製が完了してから切り替え、確保やcopyの失敗時に現在の内容を維持します。
        Vector temporary(*m_pAllocator);
        temporary.reserve(newSize);
        temporary.m_pEnd = std::uninitialized_copy(other.m_pData, other.m_pEnd, temporary.m_pData);
        Swap(temporary);
        return *this;
    }

    // 容量が足りる場合は、既存の領域と構築済み要素を再利用します。
    const size_type oldSize = size();
    if (newSize > oldSize)
    {
        std::copy(other.m_pData, other.m_pData + oldSize, m_pData);
        std::uninitialized_copy(other.m_pData + oldSize, other.m_pEnd, m_pEnd);
    }
    else
    {
        std::copy(other.m_pData, other.m_pEnd, m_pData);
        std::destroy(m_pData + newSize, m_pEnd);
    }
    m_pEnd = m_pData + newSize;
    return *this;
}

template<typename T>
Vector<T>& Vector<T>::operator=(Vector&& other)
{
    if (this == &other)
    {
        return *this;
    }
    // otherが自身の要素のメンバーである場合（nodes = std::move(nodes[0].children)）に備え、
    // 内容をtemporaryへ移し終えてから、現在の要素を破棄します。
    if (m_pAllocator == other.m_pAllocator)
    {
        Vector temporary(std::move(other));
        Swap(temporary);
        return *this;
    }

    Vector temporary(*m_pAllocator);
    temporary.reserve(other.size());
    temporary.m_pEnd = std::uninitialized_move(other.m_pData, other.m_pEnd, temporary.m_pData);
    other.clear();
    Swap(temporary);
    return *this;
}

template<typename T>
Vector<T>::~Vector()
{
    clear();
    if (m_pData != nullptr)
    {
        m_pAllocator->Deallocate(m_pData);
    }
}

template<typename T>
typename Vector<T>::size_type Vector<T>::size() const noexcept
{
    return static_cast<size_type>(m_pEnd - m_pData);
}

template<typename T>
typename Vector<T>::size_type Vector<T>::capacity() const noexcept
{
    return static_cast<size_type>(m_pCapacityEnd - m_pData);
}

template<typename T>
bool Vector<T>::empty() const noexcept
{
    return m_pData == m_pEnd;
}

template<typename T>
T* Vector<T>::data() noexcept
{
    return m_pData;
}

template<typename T>
const T* Vector<T>::data() const noexcept
{
    return m_pData;
}

template<typename T>
T& Vector<T>::operator[](size_type index) noexcept
{
    assert(index < size());
    return m_pData[index];
}

template<typename T>
const T& Vector<T>::operator[](size_type index) const noexcept
{
    assert(index < size());
    return m_pData[index];
}

template<typename T>
T& Vector<T>::front() noexcept
{
    assert(empty() == false);
    return m_pData[0];
}

template<typename T>
const T& Vector<T>::front() const noexcept
{
    assert(empty() == false);
    return m_pData[0];
}

template<typename T>
T& Vector<T>::back() noexcept
{
    assert(empty() == false);
    return *(m_pEnd - 1);
}

template<typename T>
const T& Vector<T>::back() const noexcept
{
    assert(empty() == false);
    return *(m_pEnd - 1);
}

template<typename T>
typename Vector<T>::iterator Vector<T>::begin() noexcept
{
    return m_pData;
}

template<typename T>
typename Vector<T>::const_iterator Vector<T>::begin() const noexcept
{
    return m_pData;
}

template<typename T>
typename Vector<T>::const_iterator Vector<T>::cbegin() const noexcept
{
    return m_pData;
}

template<typename T>
typename Vector<T>::iterator Vector<T>::end() noexcept
{
    return m_pEnd;
}

template<typename T>
typename Vector<T>::const_iterator Vector<T>::end() const noexcept
{
    return m_pEnd;
}

template<typename T>
typename Vector<T>::const_iterator Vector<T>::cend() const noexcept
{
    return m_pEnd;
}

template<typename T>
void Vector<T>::clear() noexcept
{
    std::destroy(m_pData, m_pEnd);
    m_pEnd = m_pData;
}

template<typename T>
void Vector<T>::reserve(size_type capacity)
{
    if (capacity <= this->capacity())
    {
        return;
    }
    if (capacity > MaximumSize())
    {
        throw std::length_error("Vector capacity overflow");
    }
    Reallocate(capacity, size(), 0, [](T*) noexcept {});
}

template<typename T>
void Vector<T>::resize(size_type count)
{
    const size_type oldSize = size();
    if (count <= oldSize)
    {
        std::destroy(m_pData + count, m_pEnd);
        m_pEnd = m_pData + count;
        return;
    }

    const size_type addedCount = count - oldSize;
    if (count > capacity())
    {
        Reallocate(GrowthCapacity(count), oldSize, addedCount, [addedCount](T* pGap)
        {
            std::uninitialized_value_construct_n(pGap, addedCount);
        });
        return;
    }
    m_pEnd = std::uninitialized_value_construct_n(m_pEnd, addedCount);
}

template<typename T>
void Vector<T>::resize(size_type count, const T& value)
{
    const size_type oldSize = size();
    if (count <= oldSize)
    {
        std::destroy(m_pData + count, m_pEnd);
        m_pEnd = m_pData + count;
        return;
    }

    const size_type addedCount = count - oldSize;
    if (count > capacity())
    {
        Reallocate(GrowthCapacity(count), oldSize, addedCount, [addedCount, &value](T* pGap)
        {
            std::uninitialized_fill_n(pGap, addedCount, value);
        });
        return;
    }
    m_pEnd = std::uninitialized_fill_n(m_pEnd, addedCount, value);
}

template<typename T>
void Vector<T>::push_back(const T& value)
{
    emplace_back(value);
}

template<typename T>
void Vector<T>::push_back(T&& value)
{
    emplace_back(std::move(value));
}

template<typename T>
template<typename... Args>
T& Vector<T>::emplace_back(Args&&... args)
{
    if (m_pEnd == m_pCapacityEnd)
    {
        return GrowAndEmplaceBack(std::forward<Args>(args)...);
    }
    T* pElement = ::new (static_cast<void*>(m_pEnd)) T(std::forward<Args>(args)...);
    ++m_pEnd;
    return *pElement;
}

template<typename T>
void Vector<T>::pop_back()
{
    assert(empty() == false);
    --m_pEnd;
    std::destroy_at(m_pEnd);
}

template<typename T>
typename Vector<T>::iterator Vector<T>::insert(const_iterator position, const T& value)
{
    return emplace(position, value);
}

template<typename T>
typename Vector<T>::iterator Vector<T>::insert(const_iterator position, T&& value)
{
    return emplace(position, std::move(value));
}

template<typename T>
template<typename... Args>
typename Vector<T>::iterator Vector<T>::emplace(const_iterator position, Args&&... args)
{
    assert(position >= cbegin() && position <= cend());
    const size_type index = static_cast<size_type>(position - cbegin());
    if (position == m_pEnd)
    {
        return std::addressof(emplace_back(std::forward<Args>(args)...));
    }
    if (m_pEnd == m_pCapacityEnd)
    {
        Reallocate(GrowthCapacity(size() + 1), index, 1, [&](T* pGap)
        {
            ::new (static_cast<void*>(pGap)) T(std::forward<Args>(args)...);
        });
        return m_pData + index;
    }

    // 引数が移動対象の既存要素を参照している場合に備え、要素をずらす前に値を確定します。
    T pending(std::forward<Args>(args)...);
    T* pPosition = m_pData + index;
    T* pEnd = m_pEnd;
    // 末尾の構築直後に終端を更新し、以降の代入が失敗しても全要素を破棄対象に含めます。
    ::new (static_cast<void*>(pEnd)) T(std::move(*(pEnd - 1)));
    ++m_pEnd;
    std::move_backward(pPosition, pEnd - 1, pEnd);
    *pPosition = std::move(pending);
    return pPosition;
}

template<typename T>
typename Vector<T>::iterator Vector<T>::erase(const_iterator position)
{
    assert(position >= cbegin() && position < cend());
    return erase(position, position + 1);
}

template<typename T>
typename Vector<T>::iterator Vector<T>::erase(const_iterator first, const_iterator last)
{
    assert(first >= cbegin() && first <= last && last <= cend());
    T* pFirst = m_pData + (first - cbegin());
    if (first == last)
    {
        // 空範囲では要素の自己move代入を避けるため、何もせずに返します。
        return pFirst;
    }
    T* pLast = m_pData + (last - cbegin());
    T* pNewEnd = std::move(pLast, m_pEnd, pFirst);
    std::destroy(pNewEnd, m_pEnd);
    m_pEnd = pNewEnd;
    return pFirst;
}

template<typename T>
Allocator* Vector<T>::GetAllocator() const noexcept
{
    return m_pAllocator;
}

template<typename T>
constexpr typename Vector<T>::size_type Vector<T>::MaximumSize() noexcept
{
    // Iteratorの差をptrdiff_tで表せる範囲に制限します。
    return static_cast<size_type>((std::numeric_limits<std::ptrdiff_t>::max)()) / sizeof(T);
}

template<typename T>
typename Vector<T>::size_type Vector<T>::GrowthCapacity(size_type required) const
{
    if (required > MaximumSize())
    {
        throw std::length_error("Vector capacity overflow");
    }
    // 倍増により、末尾への追加を償却O(1)に保ちます。
    const size_type currentCapacity = capacity();
    const size_type doubled = currentCapacity > MaximumSize() / 2 ? MaximumSize() : currentCapacity * 2;
    const size_type minimum = (std::min)(MinimumGrowthCapacity, MaximumSize());
    return (std::max)((std::max)(doubled, required), minimum);
}

template<typename T>
void Vector<T>::Swap(Vector& other) noexcept
{
    std::swap(m_pAllocator, other.m_pAllocator);
    std::swap(m_pData, other.m_pData);
    std::swap(m_pEnd, other.m_pEnd);
    std::swap(m_pCapacityEnd, other.m_pCapacityEnd);
}

template<typename T>
void Vector<T>::Relocate(T* pSource, size_type count, T* pDestination)
{
    if constexpr (std::is_trivially_copyable_v<T>)
    {
        // 空のVectorではnullptrになり得るため、memcpyを呼びません。
        if (count != 0)
        {
            std::memcpy(static_cast<void*>(pDestination), static_cast<const void*>(pSource), count * sizeof(T));
        }
    }
    else if constexpr (std::is_nothrow_move_constructible_v<T> || std::is_copy_constructible_v<T> == false)
    {
        std::uninitialized_move_n(pSource, count, pDestination);
    }
    else
    {
        // moveが例外を送出し得る型はcopyし、失敗時に元の要素を維持します。
        std::uninitialized_copy_n(pSource, count, pDestination);
    }
}

template<typename T>
template<typename ConstructGap>
void Vector<T>::Reallocate(
    size_type newCapacity, size_type gapIndex, size_type gapCount, ConstructGap&& constructGap)
{
    void* pMemory = m_pAllocator->Allocate(newCapacity * sizeof(T), alignof(T));
    if (pMemory == nullptr)
    {
        throw std::bad_alloc{};
    }

    T* pNewData = static_cast<T*>(pMemory);
    T* pGap = pNewData + gapIndex;
    const size_type oldSize = size();
    bool isGapConstructed = false;
    bool isPrefixRelocated = false;
    try
    {
        constructGap(pGap);
        isGapConstructed = true;
        Relocate(m_pData, gapIndex, pNewData);
        isPrefixRelocated = true;
        Relocate(m_pData + gapIndex, oldSize - gapIndex, pGap + gapCount);
    }
    catch (...)
    {
        // Relocateは途中で失敗した範囲を自身で破棄するため、完了済みの範囲だけを破棄します。
        if (isPrefixRelocated)
        {
            std::destroy_n(pNewData, gapIndex);
        }
        if (isGapConstructed)
        {
            std::destroy_n(pGap, gapCount);
        }
        m_pAllocator->Deallocate(pMemory);
        throw;
    }

    // すべての構築が成功してから旧領域を破棄し、新しい領域へ切り替えます。
    std::destroy(m_pData, m_pEnd);
    if (m_pData != nullptr)
    {
        m_pAllocator->Deallocate(m_pData);
    }
    m_pData = pNewData;
    m_pEnd = pNewData + oldSize + gapCount;
    m_pCapacityEnd = pNewData + newCapacity;
}

template<typename T>
template<typename... Args>
T& Vector<T>::GrowAndEmplaceBack(Args&&... args)
{
    Reallocate(GrowthCapacity(size() + 1), size(), 1, [&](T* pGap)
    {
        ::new (static_cast<void*>(pGap)) T(std::forward<Args>(args)...);
    });
    return *(m_pEnd - 1);
}

} // namespace Raven
