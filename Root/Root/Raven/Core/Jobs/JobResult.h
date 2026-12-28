#pragma once

#include "Raven/Core/Jobs/JobTypes.h"
#include "Raven/Graph/Core/GraphResult.h"

#include <optional>
#include <variant>

namespace Raven
{

struct JobError
{
    JobErrorCode m_Code;
    std::optional<graph::GraphError> m_GraphError{};
};

// 失敗時に値を生成しない。誤った側の取得はstd::bad_variant_accessで検出する。
template<typename TValue>
class [[nodiscard]] JobResult
{
public:
    JobResult(TValue value);
    JobResult(JobError error);

    bool HasValue() const noexcept;
    TValue& GetValue() &;
    const TValue& GetValue() const&;
    TValue GetValue() &&;
    const JobError& GetError() const&;
    const JobError& GetError() const&& = delete;

private:
    std::variant<TValue, JobError> m_Storage;
};

template<>
class [[nodiscard]] JobResult<void>
{
public:
    JobResult() = default;
    JobResult(JobError error);

    bool HasValue() const noexcept;
    const JobError& GetError() const&;
    const JobError& GetError() const&& = delete;

private:
    std::variant<std::monostate, JobError> m_Storage;
};

} // namespace Raven

#include "Raven/Core/Jobs/JobResult.inl"
