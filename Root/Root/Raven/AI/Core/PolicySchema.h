#pragma once

#include "Raven/Experiment/Contracts/ExperimentSchema.h"

#include <cstddef>
#include <vector>

namespace Raven::ai
{
// ActionSpecの値の意味です。範囲だけでは区別できない規則を補います。
enum class ActionKind
{
    // 各成分が独立した連続値。
    Continuous,
    // 移動方向のように、全成分をまとめた長さが1以内のベクトル。
    UnitVector,
    // 0または1。モデルの出力ではlogitを使う。
    Binary
};

// 実験の共通schemaに、Actionの意味を加えたものです。観測と行動の値はexperimentの型をそのまま使います。
struct PolicySchema
{
    experiment::ExperimentSchema m_Schema;
    // m_Schema.m_Actionsと同じ順序・同じ個数です。Binaryは連続値の後にまとめます。
    // モデルの出力を、先頭が連続値、残りがlogitという1つの並びで扱うためです。
    std::vector<ActionKind> m_ActionKinds;

    [[nodiscard]] experiment::ExperimentStatus Validate() const;

    // 以下はValidateがSuccessのschemaで使います。
    [[nodiscard]] std::size_t GetObservationDimension() const;
    [[nodiscard]] std::size_t GetActionDimension() const;
    // ContinuousとUnitVectorの成分数です。
    [[nodiscard]] std::size_t GetContinuousDimension() const;

    bool operator==(const PolicySchema&) const = default;
};
}
