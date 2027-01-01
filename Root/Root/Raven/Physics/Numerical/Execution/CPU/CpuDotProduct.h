#pragma once

#include "Raven/Physics/PhysicsBuildConfig.h"

#include <future>
#include <span>
#include <vector>

namespace Raven
{
class JobSystem;
}

namespace Raven::ph::numerical
{

enum class CpuExecutionMode { Serial, Simd, Jobs, JobGraph };

struct CpuExecution
{
    CpuExecutionMode m_Mode = CpuExecutionMode::Serial;
    // Jobs と JobGraph は呼び出し側のプールを同期呼出し中だけ借用する。
    // 同じプールのワーカーからの呼出し、null、Jobs 無効構成では直列に戻す。
    JobSystem* m_pJobs = nullptr;
};

class DotWorkspace
{
    friend double DotProduct(std::span<const double>, std::span<const double>, const CpuExecution&, DotWorkspace&);

    // Future の格納容量を再利用する。Workspace は同時共有不可。
    std::vector<std::shared_future<double>> m_Pending;
    std::vector<double> m_PartialSums;
};

// 指定モードの実体がこのビルド・CPUで利用可能か。false でも DotProduct は Serial へ戻る。
bool IsCpuExecutionModeAvailable(CpuExecutionMode mode) noexcept;

// 入力は呼び出し中に変更しない。並列経路は全範囲の完了後に戻る。長さが異なる場合は NaN。
// JobGraph は選択式の比較用経路。Jobs と同じ区画順で部分和を加算する。
double DotProduct(std::span<const double> left, std::span<const double> right,
    const CpuExecution& execution, DotWorkspace& workspace);

} // namespace Raven::ph::numerical
