#pragma once

#include <cstddef>
#include <exception>
#include <functional>
#include <memory>

namespace Raven
{

class JobSystem;

// 一回限りの登録単位。Poolは外部からの操作が終わるまで生存させる。
// 受付済みJobは共有状態を保持し、Groupの破棄は待機や取消を行わない。
class JobGroup
{
public:
    enum class SubmitResult
    {
        Accepted,
        Sealed,
        PoolStopping,
        InvalidCallable
    };

    enum class WaitResult
    {
        Completed,
        NotSealed,
        WorkerThread
    };

    struct Summary
    {
        std::size_t m_Accepted = 0;
        std::size_t m_Pending = 0;
        std::size_t m_Failed = 0;
        bool m_IsSealed = false;
        std::exception_ptr m_FirstFailure;
    };

    explicit JobGroup(JobSystem& jobs);
    JobGroup(const JobGroup&) = delete;
    JobGroup& operator=(const JobGroup&) = delete;

    // 複数の登録元から呼べる。確保失敗は例外として呼び出し元へ伝える。
    SubmitResult Submit(std::function<void()> function);
    void Seal();
    // 完了は全Jobの終端を示す。実行失敗はGetSummaryで明示的に取得する。
    WaitResult Wait() const;
    Summary GetSummary() const;

private:
    struct State;
    static void Run(const std::shared_ptr<State>& state, std::function<void()>& function);

    JobSystem& m_Jobs;
    const std::shared_ptr<State> m_State;
};

} // namespace Raven
