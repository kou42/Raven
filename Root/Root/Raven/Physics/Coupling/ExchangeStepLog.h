#pragma once

#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// 各Domainの交換を記録し、保存量の台帳へ移すための共通部分。Scene、Entity、剛体には依存しない。
namespace Raven::ph
{
// 直近の1 fixed stepで適用された交換の記録。容量は構築時に確保し、超えた分は件数だけを残す。
// 記録する側は非所有で参照するため、設定を外すまで破棄しない。
template <typename TSample>
class ExchangeStepLog
{
public:
    explicit ExchangeStepLog(std::size_t capacity) : m_Capacity(capacity)
    {
        m_Samples.reserve(capacity);
    }

    void BeginStep()
    {
        m_Samples.clear();
        m_Dropped = 0;
        m_IsComplete = false;
        ++m_Step;
    }

    void Record(const TSample& sample)
    {
        if (m_Samples.size() >= m_Capacity)
        {
            ++m_Dropped;
            return;
        }
        m_Samples.push_back(sample);
    }

    void CompleteStep()
    {
        m_IsComplete = true;
    }

    std::span<const TSample> GetSamples() const
    {
        return m_Samples;
    }

    std::size_t GetDroppedCount() const
    {
        return m_Dropped;
    }

    // 1から始まる番号。複数stepを連続実行した場合の読み落としを判別できる。
    std::uint64_t GetStep() const
    {
        return m_Step;
    }

    bool IsComplete() const
    {
        return m_IsComplete;
    }

private:
    std::vector<TSample> m_Samples;
    std::size_t m_Capacity;
    std::size_t m_Dropped = 0;
    std::uint64_t m_Step = 0;
    bool m_IsComplete = false;
};

// 台帳の開始済み区間へ記録するときの共通情報。
struct ExchangeTarget
{
    conservation::ConservationLedger& m_Ledger;
    const conservation::LedgerInterval& m_Interval;
    std::uint64_t m_ProducerId = 0;
    std::uint64_t m_ExpectedStep = 0; // 観測対象のstep番号。producerの世代としても使う。
    std::uint64_t m_ReservoirId = 0; // 選択していない相手を系の外側として記録するときのID。
};

enum class ExchangeReportError { None, IncompleteStep, StaleStep, CapacityExceeded, StaleOwner, LedgerRejected };

struct ExchangeReport
{
    ExchangeReportError m_Error = ExchangeReportError::None;
    std::size_t m_Records = 0;
    // 失敗時は完了substepを0とし、台帳に欠落のある区間を評価させない。
    conservation::ProducerCompletion m_Completion;
};

// 記録に欠落がなく、対象のstepと一致することを確認する。問題があればm_Errorへ設定する。
template <typename TSample>
ExchangeReport BeginExchangeReport(const ExchangeStepLog<TSample>& log, const ExchangeTarget& target)
{
    ExchangeReport report;
    report.m_Completion = {target.m_ProducerId, target.m_ExpectedStep, 0};
    if (log.IsComplete() == false)
    {
        report.m_Error = ExchangeReportError::IncompleteStep;
    }
    else if (log.GetStep() != target.m_ExpectedStep)
    {
        report.m_Error = ExchangeReportError::StaleStep;
    }
    else if (log.GetDroppedCount() != 0)
    {
        report.m_Error = ExchangeReportError::CapacityExceeded;
    }
    return report;
}
}
