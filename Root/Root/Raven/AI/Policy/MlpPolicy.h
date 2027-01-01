#pragma once

#include "Raven/AI/Core/Policy.h"
#include "Raven/AI/Core/PolicySchema.h"
#include "Raven/AI/Model/MlpModel.h"

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ai
{
// 学習済みの重みから行動を決めます。推論だけを行い、学習中のモデルは参照しません。
// 作業領域を所有するため、agentまたはthreadごとに1つ作ります。重みは複数の方策で共有できます。
class MlpPolicy
{
public:
    // schemaと重みの次元が一致し、重みがすべて有限な場合だけ作ります。
    [[nodiscard]] static std::optional<MlpPolicy> Create(const PolicySchema& schema, std::shared_ptr<const MlpWeights> weights,
        AiStatus& status);

    // 連続値はモデルの出力をそのまま返します。範囲の制限はActionValidatorの役割です。
    // Binaryはlogitが0より大きい場合に1とします。
    // Categoricalはlogitが最大の選択肢の番号です。同じ値なら小さい番号を選びます。欠測のある観測は拒否します。
    [[nodiscard]] PolicyResult Evaluate(const experiment::Observation& observation);

    // 選べない選択肢を除いて行動を決めます。allowedは全選択の選択肢をモデルの出力と同じ順に並べたもので、空なら制限しません。
    // 1つの選択で選べるものがない場合は失敗とします。
    [[nodiscard]] PolicyResult Evaluate(const experiment::Observation& observation, std::span<const bool> allowed);

    // 次のEvaluateから使う重みへ交換します。失敗した場合は現在の重みを使い続けます。
    [[nodiscard]] AiStatus ReplaceWeights(std::shared_ptr<const MlpWeights> weights);

private:
    MlpPolicy() = default;

    PolicySchema m_Schema;
    // 推論のたびに集計し直さないよう、schemaから求めた値を保持します。
    std::vector<std::size_t> m_CategoryCounts;
    std::shared_ptr<const MlpWeights> m_Weights;
    MlpInferenceScratch m_Scratch;
    BatchMatrix<double> m_Output;
};
}
