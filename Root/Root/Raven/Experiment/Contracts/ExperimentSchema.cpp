#include "Raven/Experiment/Contracts/RunManifest.h"
#include "Raven/Experiment/Contracts/Action.h"
#include "Raven/Experiment/Contracts/StepResult.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace Raven::experiment
{
namespace
{
bool IsLabel(std::string_view text)
{
    return text.empty() == false && text.size() <= ExperimentSchema::s_MaxLabelBytes
        && text.find('\0') == std::string_view::npos;
}

template<class TSpec>
ExperimentStatus ValidateSpecs(const std::vector<TSpec>& specs, bool canBeUnbounded)
{
    if (specs.empty())
    {
        return ExperimentStatus::InvalidInput;
    }

    std::size_t dimension = 0;
    std::set<std::string_view> names;
    for (const auto& spec : specs)
    {
        if (spec.m_DType != DType::Float64)
        {
            return ExperimentStatus::Unsupported;
        }
        if (spec.m_Dimension > ExperimentSchema::s_MaxDimension - dimension)
        {
            return ExperimentStatus::LimitReached;
        }
        if (std::isfinite(spec.m_Minimum) == false || std::isfinite(spec.m_Maximum) == false)
        {
            return ExperimentStatus::NumericalFailure;
        }
        // 使わない範囲に値が残っていると、同じ意味のschemaが異なるものとして扱われる。
        if (spec.m_IsBounded == false && (canBeUnbounded == false || spec.m_Minimum != 0 || spec.m_Maximum != 0))
        {
            return ExperimentStatus::InvalidInput;
        }
        if (spec.m_Dimension == 0 || spec.m_Minimum > spec.m_Maximum
            || IsLabel(spec.m_Name) == false || IsLabel(spec.m_Unit) == false
            || IsLabel(spec.m_Frame) == false || names.insert(spec.m_Name).second == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        dimension += spec.m_Dimension;
    }
    return ExperimentStatus::Success;
}

template<class TSpec>
ExperimentStatus ValidateValues(const std::vector<TSpec>& specs, const std::vector<double>& values,
    const std::vector<bool>& missing)
{
    if (values.size() > ExperimentSchema::s_MaxDimension)
    {
        return ExperimentStatus::LimitReached;
    }
    if (missing.empty() == false && missing.size() != values.size())
    {
        return ExperimentStatus::InvalidInput;
    }

    std::size_t index = 0;
    bool hasMissing = false;
    for (const auto& spec : specs)
    {
        for (std::uint32_t component = 0; component < spec.m_Dimension; ++component, ++index)
        {
            if (index >= values.size())
            {
                return ExperimentStatus::InvalidInput;
            }
            if (missing.empty() == false && missing[index])
            {
                hasMissing = true;
                continue;
            }
            const double value = values[index];
            if (std::isfinite(value) == false)
            {
                return ExperimentStatus::NumericalFailure;
            }
            if (spec.m_IsBounded && (value < spec.m_Minimum || value > spec.m_Maximum))
            {
                return ExperimentStatus::InvalidInput;
            }
        }
    }
    if (index != values.size())
    {
        return ExperimentStatus::InvalidInput;
    }
    return hasMissing ? ExperimentStatus::Partial : ExperimentStatus::Success;
}
}

bool ExperimentId::IsValid() const
{
    if (m_Value.empty() || m_Value.size() > 64)
    {
        return false;
    }
    for (const char character : m_Value)
    {
        if ((character < 'a' || character > 'z') && (character < '0' || character > '9')
            && character != '_' && character != '-')
        {
            return false;
        }
    }
    return true;
}

ExperimentStatus ExperimentSchema::Validate() const
{
    const bool hasUnbounded = std::ranges::any_of(m_Features, [](const FeatureSpec& spec)
    {
        return spec.m_IsBounded == false;
    });
    if (m_Version != (hasUnbounded ? s_UnboundedVersion : s_Version))
    {
        return ExperimentStatus::Unsupported;
    }
    const auto status = ValidateSpecs(m_Features, true);
    return status == ExperimentStatus::Success ? ValidateSpecs(m_Actions, false) : status;
}

ExperimentStatus RunManifest::Validate() const
{
    if (m_MaxSteps > s_MaxSteps || m_MaxEpisodeBytes > s_MaxEpisodeBytes)
    {
        return ExperimentStatus::LimitReached;
    }
    if (std::isfinite(m_FixedDeltaSeconds) == false)
    {
        return ExperimentStatus::NumericalFailure;
    }
    if (m_RunId.IsValid() == false || IsLabel(m_Environment) == false || IsLabel(m_RandomEngine) == false
        || m_FixedDeltaSeconds <= 0 || m_MaxSteps == 0 || m_MaxEpisodeBytes == 0)
    {
        return ExperimentStatus::InvalidInput;
    }
    if (m_ReplayIdentity)
    {
        const auto& identity = *m_ReplayIdentity;
        if (IsLabel(identity.m_Implementation) == false || IsLabel(identity.m_Asset) == false
            || IsLabel(identity.m_Model) == false || IsLabel(identity.m_Execution) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
    }
    if (m_ReplayReport)
    {
        const auto& report = *m_ReplayReport;
        if (m_ReplayIdentity.has_value() == false || report.m_SourceRun.IsValid() == false
            || report.m_SourceRun == m_RunId || report.m_SourceEpisode.IsValid() == false
            || static_cast<unsigned>(report.m_Status) > static_cast<unsigned>(ExperimentStatus::Partial)
            || report.m_ComparedSteps > m_MaxSteps || report.m_FirstMismatchTick > m_MaxSteps
            || (report.m_FirstMismatchField.empty() == false && IsLabel(report.m_FirstMismatchField) == false)
            || std::isfinite(report.m_Tolerance.m_Absolute) == false || report.m_Tolerance.m_Absolute < 0
            || std::isfinite(report.m_Tolerance.m_Relative) == false || report.m_Tolerance.m_Relative < 0
            || std::isfinite(report.m_Tolerance.m_Scale) == false || report.m_Tolerance.m_Scale <= 0
            || std::isfinite(report.m_MaxAbsoluteError) == false || report.m_MaxAbsoluteError < 0)
        {
            return ExperimentStatus::InvalidInput;
        }
    }
    return m_Schema.Validate();
}

ExperimentStatus Observation::Validate(const ExperimentSchema& schema) const
{
    const auto status = schema.Validate();
    return status == ExperimentStatus::Success ? ValidateValues(schema.m_Features, m_Values, m_Missing) : status;
}

ExperimentStatus Action::Validate(const ExperimentSchema& schema) const
{
    const auto status = schema.Validate();
    return status == ExperimentStatus::Success ? ValidateValues(schema.m_Actions, m_Values, {}) : status;
}

ExperimentStatus StepResult::Validate(const ExperimentSchema& schema) const
{
    if (m_Status != ExperimentStatus::Success || (m_Terminal && m_Truncated))
    {
        return ExperimentStatus::InvalidInput;
    }
    if (std::isfinite(m_Reward) == false)
    {
        return ExperimentStatus::NumericalFailure;
    }
    return m_Observation.Validate(schema);
}
}
