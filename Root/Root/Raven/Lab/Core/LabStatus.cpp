#include "Raven/Lab/Core/LabStatus.h"

namespace Raven::lab
{

const char* ToString(LabStatus status)
{
    switch (status)
    {
    case LabStatus::Ready:
        return "Ready";
    case LabStatus::Running:
        return "Running";
    case LabStatus::Succeeded:
        return "Succeeded";
    case LabStatus::Partial:
        return "Partial";
    case LabStatus::InvalidInput:
        return "Invalid input";
    case LabStatus::NotConverged:
        return "Not converged";
    case LabStatus::Unsupported:
        return "Unsupported";
    case LabStatus::Cancelled:
        return "Cancelled";
    case LabStatus::Failed:
        return "Failed";
    }
    return "Unknown";
}

LabStatus ToLabStatus(experiment::ExperimentStatus status)
{
    switch (status)
    {
    case experiment::ExperimentStatus::Success:
        return LabStatus::Succeeded;
    case experiment::ExperimentStatus::Partial:
        return LabStatus::Partial;
    case experiment::ExperimentStatus::InvalidInput:
        return LabStatus::InvalidInput;
    case experiment::ExperimentStatus::Unsupported:
        return LabStatus::Unsupported;
    case experiment::ExperimentStatus::Cancelled:
        return LabStatus::Cancelled;
    case experiment::ExperimentStatus::LimitReached:
    case experiment::ExperimentStatus::StaleResult:
    case experiment::ExperimentStatus::NumericalFailure:
    case experiment::ExperimentStatus::IOFailure:
        return LabStatus::Failed;
    }
    return LabStatus::Failed;
}

}
