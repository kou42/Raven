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
    Binary,
    // 複数の選択肢から1つを選ぶ。値は0から始まる選択肢の番号で、範囲は[0, 選択肢の数 - 1]。
    // m_Dimensionは独立した選択の数。モデルの出力では、選択ごとに選択肢の数だけlogitを使う。
    Categorical
};

// 実験の共通schemaに、Actionの意味を加えたものです。観測と行動の値はexperimentの型をそのまま使います。
struct PolicySchema
{
    experiment::ExperimentSchema m_Schema;
    // m_Schema.m_Actionsと同じ順序・同じ個数です。連続値、Binary、Categoricalの順にまとめます。
    // モデルの出力を、先頭が連続値、残りがlogitという1つの並びで扱うためです。
    std::vector<ActionKind> m_ActionKinds;
    // Categoricalの選択ごとの、方策が失敗したときに使う選択肢の番号です。
    // 0番が「何もしない」とは限らないため、省略できません。Categoricalがなければ空です。
    std::vector<std::size_t> m_NeutralCategories;

    [[nodiscard]] experiment::ExperimentStatus Validate() const;

    // 以下はValidateがSuccessのschemaで使います。
    [[nodiscard]] std::size_t GetObservationDimension() const;
    [[nodiscard]] std::size_t GetActionDimension() const;
    // ContinuousとUnitVectorの成分数です。
    [[nodiscard]] std::size_t GetContinuousDimension() const;
    [[nodiscard]] std::size_t GetBinaryDimension() const;
    // Categoricalの選択ごとの選択肢の数です。
    [[nodiscard]] std::vector<std::size_t> GetCategoryCounts() const;
    // モデルの出力の列数です。Categoricalがある場合はGetActionDimensionより大きくなります。
    [[nodiscard]] std::size_t GetModelOutputDimension() const;

    bool operator==(const PolicySchema&) const = default;

private:
    [[nodiscard]] std::size_t GetDimension(ActionKind kind) const;
};
}
