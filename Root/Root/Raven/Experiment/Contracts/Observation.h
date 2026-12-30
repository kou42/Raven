#pragma once

#include "Raven/Experiment/Contracts/ExperimentSchema.h"

namespace Raven::experiment
{
struct Observation
{
    std::vector<double> m_Values;
    // 空なら全成分が有効。欠測位置の値は参照しない。
    std::vector<bool> m_Missing;
    ExperimentStatus Validate(const ExperimentSchema& schema) const;
    bool operator==(const Observation&) const = default;
};
}
