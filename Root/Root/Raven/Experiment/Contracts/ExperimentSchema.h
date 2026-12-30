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
    bool operator==(const FeatureSpec&) const = default;
};

struct ActionSpec : FeatureSpec
{
    bool operator==(const ActionSpec&) const = default;
};

struct ExperimentSchema
{
    static constexpr std::uint64_t s_Version = 1;
    static constexpr std::size_t s_MaxDimension = 1024;
    static constexpr std::size_t s_MaxLabelBytes = 128;

    std::uint64_t m_Version = s_Version;
    std::vector<FeatureSpec> m_Features;
    std::vector<ActionSpec> m_Actions;

    ExperimentStatus Validate() const;
    bool operator==(const ExperimentSchema&) const = default;
};
}
