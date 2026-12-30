#pragma once

#include "Raven/AI/Core/Policy.h"
#include "Raven/AI/Core/PolicySchema.h"
#include "Raven/AI/Model/MlpModel.h"

#include <memory>
#include <optional>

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
    // Binaryはlogitが0より大きい場合に1とします。欠測のある観測は拒否します。
    [[nodiscard]] PolicyResult Evaluate(const experiment::Observation& observation);

    // 次のEvaluateから使う重みへ交換します。失敗した場合は現在の重みを使い続けます。
    [[nodiscard]] AiStatus ReplaceWeights(std::shared_ptr<const MlpWeights> weights);

private:
    MlpPolicy() = default;

    PolicySchema m_Schema;
    std::shared_ptr<const MlpWeights> m_Weights;
    MlpInferenceScratch m_Scratch;
    BatchMatrix<double> m_Output;
};
}
