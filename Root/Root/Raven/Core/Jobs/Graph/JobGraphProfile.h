#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Raven
{

enum class JobGraphNodeStatus { Completed, Failed, Skipped };

// 時刻は受付時点（rootsの公開直前）からの経過。Skippedの頂点はWorkerを持たず、時刻は0のままにする。
struct JobGraphNodeProfile
{
    std::string m_Name;
    std::vector<std::size_t> m_Successors;
    JobGraphNodeStatus m_Status = JobGraphNodeStatus::Skipped;
    std::optional<std::size_t> m_WorkerIndex;
    std::chrono::nanoseconds m_ReadyAt{};
    std::chrono::nanoseconds m_StartedAt{};
    std::chrono::nanoseconds m_FinishedAt{};

    // 受付から全先行の終端まで。Queue待ちは含まない。
    std::chrono::nanoseconds GetDependencyWait() const noexcept;
    // 実行可能になってからWorkerが処理を呼ぶまで。
    std::chrono::nanoseconds GetQueueWait() const noexcept;
    std::chrono::nanoseconds GetExecutionTime() const noexcept;
};

// 完了したrunの複製。Graph・Pool・RunHandleの破棄後も利用できる。
struct JobGraphProfile
{
    std::uint64_t m_RunId = 0;
    std::size_t m_ArcCount = 0;
    std::size_t m_WorkerCount = 0;
    // Compileの検証と構造生成。再実行でも同じ値になる。
    std::chrono::nanoseconds m_CompileTime{};
    // Executeの開始から受付まで。実行状態の初期化とPoolのロック待ちを含む。
    std::chrono::nanoseconds m_PrepareTime{};
    // 受付から全頂点の終端まで。
    std::chrono::nanoseconds m_Makespan{};
    std::vector<JobGraphNodeProfile> m_Nodes;

    std::chrono::nanoseconds GetTotalExecutionTime() const noexcept;
    // このrunの実行時間合計 / (Makespan * Worker数)。Pool内の他の仕事は含まない。
    double GetWorkerUtilization() const noexcept;
};

// 完了後の診断用。Jobの実行中には文字列を生成しない。
// 名前はUTF-8を前提とし、引用符・バックスラッシュ・制御文字だけをエスケープする。
std::string ToDot(const JobGraphProfile& profile);
std::string ToJson(const JobGraphProfile& profile);

} // namespace Raven
