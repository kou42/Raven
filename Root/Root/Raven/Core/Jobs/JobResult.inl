#include <utility>

namespace Raven
{

template<typename TValue>
JobResult<TValue>::JobResult(TValue value)
    : m_Storage(std::move(value))
{
}

template<typename TValue>
JobResult<TValue>::JobResult(JobError error)
    : m_Storage(error)
{
}

template<typename TValue>
bool JobResult<TValue>::HasValue() const noexcept
{
    return std::holds_alternative<TValue>(m_Storage);
}

template<typename TValue>
TValue& JobResult<TValue>::GetValue() &
{
    return std::get<TValue>(m_Storage);
}

template<typename TValue>
const TValue& JobResult<TValue>::GetValue() const&
{
    return std::get<TValue>(m_Storage);
}

template<typename TValue>
TValue JobResult<TValue>::GetValue() &&
{
    return std::get<TValue>(std::move(m_Storage));
}

template<typename TValue>
const JobError& JobResult<TValue>::GetError() const&
{
    return std::get<JobError>(m_Storage);
}

inline JobResult<void>::JobResult(JobError error)
    : m_Storage(error)
{
}

inline bool JobResult<void>::HasValue() const noexcept
{
    return std::holds_alternative<std::monostate>(m_Storage);
}

inline const JobError& JobResult<void>::GetError() const&
{
    return std::get<JobError>(m_Storage);
}

} // namespace Raven
