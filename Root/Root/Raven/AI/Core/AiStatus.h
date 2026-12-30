#pragma once

#include "Raven/Experiment/Contracts/ExperimentStatus.h"

namespace Raven::ai
{
// 数値計算と学習の結果です。形状違いや入力の重なりなど、experiment::ExperimentStatusより細かい理由を区別します。
enum class AiStatus
{
    Success,
    // 空、範囲外の設定値、無効なViewなど。
    InvalidInput,
    ShapeMismatch,
    // 出力先と入力が同じ領域を参照している。
    AliasedOutput,
    // 入力にNaNまたはInfがある。出力先は変更していない。
    NonFiniteInput,
    // 入力は有限だが、計算結果が有限でない。出力先の内容は使用できない。
    NumericalFailure,
    LimitReached,
    // Forwardの後に重みが変わったなど、逆伝播に必要な途中結果が現在の状態と対応しない。
    StaleCache,
    Cancelled,
    // 上限の回数まで学習したが、目標の損失に届かなかった。
    NotConverged,
    // 検証データの損失が改善しなくなった。重みは検証損失が最小の時点へ戻している。
    Overfitting
};

[[nodiscard]] const char* ToString(AiStatus status);

// 実験の記録やPolicyの結果へ渡すときに、共通のStatusへ変換します。
[[nodiscard]] experiment::ExperimentStatus ToExperimentStatus(AiStatus status);
}
