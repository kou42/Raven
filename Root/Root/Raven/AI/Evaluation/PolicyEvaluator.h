#pragma once

#include "Raven/AI/Core/Policy.h"
#include "Raven/AI/Policy/ActionValidator.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ai
{
// Binaryの1成分の集計です。分母が0になる指標は値を持ちません。0と未定義を区別するためです。
struct BinaryActionMetrics
{
    std::size_t m_TruePositive = 0;
    std::size_t m_FalsePositive = 0;
    std::size_t m_FalseNegative = 0;
    std::size_t m_TrueNegative = 0;

    [[nodiscard]] std::optional<double> GetPrecision() const;
    [[nodiscard]] std::optional<double> GetRecall() const;
    [[nodiscard]] std::optional<double> GetF1() const;
};

// Categoricalの1つの選択の集計です。添字は選択肢の番号です。
struct CategoricalActionMetrics
{
    // 基準の方策が選んだ回数、比較する方策が選んだ回数、両方が同じ選択肢を選んだ回数です。
    std::vector<std::size_t> m_ReferenceCounts;
    std::vector<std::size_t> m_CandidateCounts;
    std::vector<std::size_t> m_MatchCounts;

    [[nodiscard]] std::optional<double> GetAccuracy() const;
    // categoryは選択肢の数より小さい番号です。
    [[nodiscard]] std::optional<double> GetPrecision(std::size_t category) const;
    [[nodiscard]] std::optional<double> GetRecall(std::size_t category) const;
};

struct PolicyComparison
{
    // 両方の方策が成功した観測の数です。以下の誤差はこの範囲で計算します。
    std::size_t m_ComparedCount = 0;
    std::size_t m_ReferenceFailureCount = 0;
    std::size_t m_CandidateFailureCount = 0;
    // 連続値の全成分の、二乗誤差と絶対誤差の平均です。
    double m_MeanSquaredError = 0.0;
    double m_MeanAbsoluteError = 0.0;
    // Binaryの成分ごとの集計です。schemaの順序に並びます。
    std::vector<BinaryActionMetrics> m_BinaryActions;
    // Categoricalの選択ごとの集計です。schemaの順序に並びます。
    std::vector<CategoricalActionMetrics> m_CategoricalActions;
};

// 同じ観測を両方の方策へ渡し、制限後の行動を比べます。
// 環境は進めないため、目標への到達や衝突など、行動の結果は評価しません。
// schemaが無効、または観測が空の場合はstatusへ理由を書き込み、nulloptを返します。
template<Policy TReference, Policy TCandidate>
[[nodiscard]] std::optional<PolicyComparison> ComparePolicies(const PolicySchema& schema, TReference& reference,
    TCandidate& candidate, std::span<const experiment::Observation> observations, experiment::ExperimentStatus& status);

// schemaに合わせて、件数が0の集計を作ります。
[[nodiscard]] PolicyComparison CreateComparison(const PolicySchema& schema);
// 比較した1件を集計へ加えます。2つの行動はValidateActionが成功した結果であることが前提です。
void AccumulateComparison(const PolicySchema& schema, const experiment::Action& reference, const experiment::Action& candidate,
    PolicyComparison& comparison);
// 誤差の合計を平均へ変換します。すべてのAccumulateComparisonの後に1回だけ呼びます。
void FinalizeComparison(const PolicySchema& schema, PolicyComparison& comparison);
}
#include "Raven/AI/Evaluation/PolicyEvaluator.inl"
