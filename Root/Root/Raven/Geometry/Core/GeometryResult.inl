#pragma once
#include <utility>

namespace Raven::geometry
{
template<class TValue>
GeometryResult<TValue>::GeometryResult(const TValue& value) : m_Storage(std::in_place_index<0>, value)
{
}

template<class TValue>
GeometryResult<TValue>::GeometryResult(TValue&& value) : m_Storage(std::in_place_index<0>, std::move(value))
{
}

template<class TValue>
GeometryResult<TValue>::GeometryResult(GeometryFailure failure) : m_Storage(std::in_place_index<1>, failure.m_Error)
{
}

template<class TValue>
bool GeometryResult<TValue>::HasValue() const noexcept
{
    return m_Storage.index() == 0;
}

template<class TValue>
GeometryResult<TValue>::operator bool() const noexcept
{
    return HasValue();
}

template<class TValue>
TValue& GeometryResult<TValue>::operator*() & noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue& GeometryResult<TValue>::operator*() const& noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
TValue&& GeometryResult<TValue>::operator*() && noexcept
{
    return std::move(*std::get_if<0>(&m_Storage));
}

template<class TValue>
TValue* GeometryResult<TValue>::operator->() noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue* GeometryResult<TValue>::operator->() const noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
const GeometryError& GeometryResult<TValue>::GetError() const noexcept
{
    return *std::get_if<1>(&m_Storage);
}

inline GeometryResult<void>::GeometryResult(GeometryFailure failure) noexcept : m_Error(failure.m_Error)
{
}

inline bool GeometryResult<void>::HasValue() const noexcept
{
    return m_Error.has_value() == false;
}

inline GeometryResult<void>::operator bool() const noexcept
{
    return HasValue();
}

inline const GeometryError& GeometryResult<void>::GetError() const noexcept
{
    return *m_Error;
}
}
