#pragma once
#include <utility>

namespace Raven::graph
{
template<class TValue>
GraphResult<TValue>::GraphResult(const TValue& value) : m_Storage(std::in_place_index<0>, value)
{
}

template<class TValue>
GraphResult<TValue>::GraphResult(TValue&& value) : m_Storage(std::in_place_index<0>, std::move(value))
{
}

template<class TValue>
GraphResult<TValue>::GraphResult(GraphFailure failure) : m_Storage(std::in_place_index<1>, failure.m_Error)
{
}

template<class TValue>
bool GraphResult<TValue>::HasValue() const noexcept
{
    return m_Storage.index() == 0;
}

template<class TValue>
GraphResult<TValue>::operator bool() const noexcept
{
    return HasValue();
}

template<class TValue>
TValue& GraphResult<TValue>::operator*() & noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue& GraphResult<TValue>::operator*() const& noexcept
{
    return *std::get_if<0>(&m_Storage);
}

template<class TValue>
TValue&& GraphResult<TValue>::operator*() && noexcept
{
    return std::move(*std::get_if<0>(&m_Storage));
}

template<class TValue>
TValue* GraphResult<TValue>::operator->() noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
const TValue* GraphResult<TValue>::operator->() const noexcept
{
    return std::get_if<0>(&m_Storage);
}

template<class TValue>
GraphStatus GraphResult<TValue>::GetStatus() const noexcept
{
    if (HasValue() == true)
    {
        return GraphStatus::Success;
    }
    return GetError().m_Status;
}

template<class TValue>
const GraphError& GraphResult<TValue>::GetError() const noexcept
{
    return *std::get_if<1>(&m_Storage);
}

inline GraphResult<void>::GraphResult(GraphFailure failure) noexcept : m_Error(failure.m_Error)
{
}

inline bool GraphResult<void>::HasValue() const noexcept
{
    return m_Error.has_value() == false;
}

inline GraphResult<void>::operator bool() const noexcept
{
    return HasValue();
}

inline GraphStatus GraphResult<void>::GetStatus() const noexcept
{
    if (HasValue() == true)
    {
        return GraphStatus::Success;
    }
    return m_Error->m_Status;
}

inline const GraphError& GraphResult<void>::GetError() const noexcept
{
    return *m_Error;
}
}
