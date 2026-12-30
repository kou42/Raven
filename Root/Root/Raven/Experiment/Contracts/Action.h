#pragma once

#include "Raven/Experiment/Contracts/ExperimentSchema.h"

namespace Raven::experiment
{
struct Action
{
    std::vector<double> m_Values;
    ExperimentStatus Validate(const ExperimentSchema& schema) const;
    bool operator==(const Action&) const = default;
};
}
