#pragma once

#include "Raven/Experiment/Contracts/Action.h"
#include "Raven/Experiment/Contracts/StepResult.h"

namespace Raven::experiment
{
struct EnvironmentStep
{
    StepResult m_Result;
    Action m_RequestedAction;
    Action m_AppliedAction;
};

class Environment
{
public:
    virtual ~Environment() = default;
    virtual const ExperimentSchema& GetSchema() const noexcept = 0;
    virtual double GetFixedDeltaSeconds() const noexcept = 0;
    // 作業メモリの見積もり。呼び出し側が保持する履歴は含まない。
    virtual std::size_t GetWorkingBytes() const noexcept = 0;
    // 失敗時は環境状態を維持する。成功時のみ観測と状態を確定する。
    virtual ExperimentStatus Reset(std::uint64_t seed, Observation& initial) = 0;
    virtual EnvironmentStep Step(const Action& requested) = 0;
};
}
