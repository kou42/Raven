#pragma once
#include <utility>

namespace Raven::ph::continuum
{
template<class TValue>
ContinuumResult<TValue>::ContinuumResult(const TValue& value) : m_Storage(std::in_place_index<0>, value)
{
}

template<class TValue>
ContinuumResult<TValue>::ContinuumResult(TValue&& value) : m_Storage(std::in_place_index<0>, std::move(value))
{
}

template<class TValue>
ContinuumResult<TValue>::ContinuumResult(ContinuumFailure failure) : m_Storage(std::in_place_index<1>, failure.m_Error)
{
}

template<class TValue>
bool ContinuumResult<TValue>::HasValue() const noexcept
{
    return m_Storage.index() == 0;
}

template<class TValue>
ContinuumResult<TValue>::operator bool() const noexcept
{
    return HasValue();
}

template<class TValue>
TValue& ContinuumResult<TValue>::operator*() & noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue& ContinuumResult<TValue>::operator*() const& noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
TValue&& ContinuumResult<TValue>::operator*() && noexcept
{
    return std::move(*std::get_if<0>(&m_Storage));
}

template<class TValue>
TValue* ContinuumResult<TValue>::operator->() noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue* ContinuumResult<TValue>::operator->() const noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
const ContinuumError& ContinuumResult<TValue>::GetError() const noexcept
{
    return *std::get_if<1>(&m_Storage);
}
}
