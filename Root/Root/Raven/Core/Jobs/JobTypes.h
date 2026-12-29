#pragma once

#include <cstddef>
#include <cstdint>

namespace Raven
{

// 添字は同じBuilderの同じ構築世代でだけ有効。
struct JobGraphNodeHandle
{
    std::uint64_t m_GraphId = 0;
    std::uint64_t m_Generation = 0;
    std::size_t m_Index = 0;
};

enum class JobErrorCode
{
    InvalidHandle,
    InvalidCallable,
    SelfDependency,
    DuplicateDependency,
    CycleDetected,
    ResourceFailure,
    InvalidGraph,
    ConsumedBuilder,
    RejectedStopping,
    InvalidWorkerContext,
    NotReady,
    AlreadyRunning,
    ProfileNotCollected
};

} // namespace Raven
