#include <new>
#include <stdexcept>
#include <utility>

namespace Raven
{

template<typename TFunction>
JobResult<JobGraphNodeHandle> JobGraphBuilder::AddJob(std::string_view name, TFunction&& function)
{
    if (m_IsConsumed == true)
    {
        return JobError{ JobErrorCode::ConsumedBuilder };
    }
    try
    {
        return RegisterJob(name, std::function<void()>(std::forward<TFunction>(function)));
    }
    catch (const std::bad_alloc&)
    {
        return JobError{ JobErrorCode::ResourceFailure };
    }
    catch (const std::length_error&)
    {
        return JobError{ JobErrorCode::ResourceFailure };
    }
}

} // namespace Raven
