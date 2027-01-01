#pragma once

#include "Raven/Experiment/Contracts/ExperimentStatus.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Raven::experiment
{
enum class DType
{
    Float64
};

struct FeatureSpec
{
    std::string m_Name;
    std::string m_Unit;
    std::string m_Frame;
    std::uint32_t m_Dimension = 1;
    DType m_DType = DType::Float64;
    double m_Minimum = 0;
    double m_Maximum = 0;
    // falseなら範囲の検査を行わない。観測だけで使用でき、m_Minimumとm_Maximumは0のままにする。
    // 無限大を範囲として許可すると、設定の誤りと意図した範囲なしを区別できないため、別の値で明示する。
    bool m_IsBounded = true;
    bool operator==(const FeatureSpec&) const = default;
};

struct ActionSpec : FeatureSpec
{
    bool operator==(const ActionSpec&) const = default;
};

struct ExperimentSchema
{
    static constexpr std::uint64_t s_Version = 1;
    // 範囲のない観測を含むschemaの版。以前の実装は範囲を必須としているため、誤って読み取らないよう版を分ける。
    static constexpr std::uint64_t s_UnboundedVersion = 2;
    static constexpr std::size_t s_MaxDimension = 1024;
    static constexpr std::size_t s_MaxLabelBytes = 128;

    // 範囲のない観測を含む場合だけs_UnboundedVersion、それ以外はs_Versionにする。
    std::uint64_t m_Version = s_Version;
    std::vector<FeatureSpec> m_Features;
    std::vector<ActionSpec> m_Actions;

    ExperimentStatus Validate() const;
    bool operator==(const ExperimentSchema&) const = default;
};
}
