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

enum class CpuExecutionMode { Serial, Simd, Jobs };

struct CpuExecution
{
    CpuExecutionMode m_Mode = CpuExecutionMode::Serial;
    // Jobs は呼び出し側が所有するプールを借用する。同じプールのワーカーから同期呼び出ししない。
    JobSystem* m_pJobs = nullptr;
};

class DotWorkspace
{
    friend double DotProduct(std::span<const double>, std::span<const double>, const CpuExecution&, DotWorkspace&);

    // Future の格納容量を再利用する。Workspace は同時共有不可。
    std::vector<std::shared_future<double>> m_Pending;
};

// 入力は呼び出し中に変更しない。Jobs は全範囲の完了後に戻る。長さが異なる場合は NaN。
double DotProduct(std::span<const double> left, std::span<const double> right,
    const CpuExecution& execution, DotWorkspace& workspace);

} // namespace Raven::ph::numerical
