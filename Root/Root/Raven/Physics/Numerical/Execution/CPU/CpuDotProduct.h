#pragma once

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
    // Jobs と JobGraph は呼び出し側のプールを借用する。同じプールのワーカーから同期呼び出ししない。
    JobSystem* m_pJobs = nullptr;
};

class DotWorkspace
{
    friend double DotProduct(std::span<const double>, std::span<const double>, const CpuExecution&, DotWorkspace&);

    // Future の格納容量を再利用する。Workspace は同時共有不可。
    std::vector<std::shared_future<double>> m_Pending;
    std::vector<double> m_PartialSums;
};

// 入力は呼び出し中に変更しない。並列経路は全範囲の完了後に戻る。長さが異なる場合は NaN。
// JobGraph は選択式の比較用経路。Jobs と同じ区画順で部分和を加算する。
double DotProduct(std::span<const double> left, std::span<const double> right,
    const CpuExecution& execution, DotWorkspace& workspace);

} // namespace Raven::ph::numerical
