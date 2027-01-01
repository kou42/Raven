#pragma once

#include "Raven/AI/Core/PolicySchema.h"
#include "Raven/Experiment/Contracts/Action.h"

namespace Raven::ai
{
// 要求した行動と、実際に環境へ渡す行動を分けて保持します。
// 記録には両方を残せるため、制限後の行動をモデルの出力や教師データと取り違えません。
struct ValidatedAction
{
    experiment::Action m_Requested;
    // 失敗した場合は中立の行動です。schemaが無効な場合は個数も決まらないため空です。
    experiment::Action m_Applied;
    experiment::ExperimentStatus m_Status = experiment::ExperimentStatus::InvalidInput;
    // 範囲または長さの制限で値を変えた場合にtrueです。
    bool m_WasLimited = false;
};

// 0に最も近い、範囲内の行動です。Categoricalはschemaで指定した選択肢を使います。schemaはValidateがSuccessであることが前提です。
[[nodiscard]] experiment::Action CreateNeutralAction(const PolicySchema& schema);

// 範囲を超えた連続値は制限して成功とし、m_WasLimitedで通知します。
// 個数の違い、非有限値、0と1以外のBinary、存在しないCategoricalの番号はモデルか接続の誤りなので、制限せずに失敗とします。
[[nodiscard]] ValidatedAction ValidateAction(const PolicySchema& schema, const experiment::Action& requested);
}
