#include "Raven/Physics/Debug/ConservationDebugReport.h"

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"

#include <iomanip>
#include <sstream>

namespace Raven::ph
{
namespace
{
using Coverage = conservation::Coverage;
using Quantity = conservation::ConservedQuantity;
using Term = conservation::EnergyTerm;
using Validity = conservation::ConservationValidity;
using Verdict = conservation::ConservationVerdict;

constexpr int ValuePrecision = 6;

const char* GetQuantityName(Quantity quantity)
{
    switch (quantity)
    {
    case Quantity::Mass:
        return "Mass";
    case Quantity::LinearMomentum:
        return "LinearMomentum";
    case Quantity::AngularMomentum:
        return "AngularMomentum";
    case Quantity::Energy:
        return "Energy";
    case Quantity::ElectricCharge:
        return "ElectricCharge";
    }
    return "Unknown";
}

const char* GetTermName(Term term)
{
    switch (term)
    {
    case Term::Total:
        return "";
    case Term::Kinetic:
        return ".Kinetic";
    case Term::Potential:
        return ".Potential";
    case Term::Field:
        return ".Field";
    case Term::Thermal:
        return ".Thermal";
    }
    return ".Unknown";
}

const char* GetValidityName(Validity validity)
{
    switch (validity)
    {
    case Validity::Missing:
        return "Missing";
    case Validity::Valid:
        return "Valid";
    case Validity::InvalidInput:
        return "InvalidInput";
    case Validity::IncompatibleContext:
        return "IncompatibleContext";
    case Validity::NonFinite:
        return "NonFinite";
    case Validity::ArithmeticOverflow:
        return "ArithmeticOverflow";
    }
    return "Unknown";
}

const char* GetCoverageName(Coverage coverage)
{
    switch (coverage)
    {
    case Coverage::Missing:
        return "Missing";
    case Coverage::Complete:
        return "Complete";
    case Coverage::Partial:
        return "Partial";
    case Coverage::Unsupported:
        return "Unsupported";
    case Coverage::Failed:
        return "Failed";
    }
    return "Unknown";
}

void Write(std::ostream& stream, const std::optional<conservation::ObservationValue>& value)
{
    if (value.has_value() == false)
    {
        stream << '-';
        return;
    }
    if (const auto* pScalar = std::get_if<double>(&*value))
    {
        stream << *pScalar;
        return;
    }
    const auto& vector = std::get<conservation::ConservationVector3>(*value);
    stream << '(' << vector.m_X << ", " << vector.m_Y << ", " << vector.m_Z << ')';
}

void Write(std::ostream& stream, const std::optional<double>& value)
{
    if (value.has_value())
    {
        stream << *value;
        return;
    }
    stream << '-';
}

void AddCounter(const char* pName, double value)
{
    CPUProfiler::Get().AddCounter(pName, value);
    RAVEN_COUNTER(pName, value);
}

const char* GetNormCounterName(Quantity quantity)
{
    switch (quantity)
    {
    case Quantity::Mass:
        return "Physics.Conservation.System.Mass.Norm";
    case Quantity::LinearMomentum:
        return "Physics.Conservation.System.LinearMomentum.Norm";
    case Quantity::AngularMomentum:
        return "Physics.Conservation.System.AngularMomentum.Norm";
    case Quantity::Energy:
        return "Physics.Conservation.System.ThermalEnergy.Norm";
    default:
        return nullptr;
    }
}
}

const char* GetMonitorDomainName(MonitorDomain domain)
{
    switch (domain)
    {
    case MonitorDomain::System:
        return "System";
    case MonitorDomain::RigidBody:
        return "RigidBody";
    case MonitorDomain::Fluid:
        return "Fluid";
    case MonitorDomain::SoftBody:
        return "SoftBody";
    case MonitorDomain::ThermalBody:
        return "ThermalBody";
    case MonitorDomain::ThermalGrid:
        return "ThermalGrid";
    case MonitorDomain::Electromagnetism:
        return "Electromagnetism";
    case MonitorDomain::Astro:
        return "Astro";
    case MonitorDomain::Continuum:
        return "Continuum";
    }
    return "Unknown";
}

const char* GetMonitorReasonName(MonitorReason reason)
{
    switch (reason)
    {
    case MonitorReason::None:
        return "None";
    case MonitorReason::InvalidDeltaTime:
        return "InvalidDeltaTime";
    case MonitorReason::InputTransform:
        return "InputTransform";
    case MonitorReason::OutputTransform:
        return "OutputTransform";
    case MonitorReason::InterruptedStep:
        return "InterruptedStep";
    case MonitorReason::CapacityExceeded:
        return "CapacityExceeded";
    case MonitorReason::MissingOwner:
        return "MissingOwner";
    case MonitorReason::ObservationFailed:
        return "ObservationFailed";
    case MonitorReason::UnmeasuredInput:
        return "UnmeasuredInput";
    case MonitorReason::UnrecordedContact:
        return "UnrecordedContact";
    case MonitorReason::ExchangeLogInUse:
        return "ExchangeLogInUse";
    case MonitorReason::ExchangeIncomplete:
        return "ExchangeIncomplete";
    case MonitorReason::IncompatibleEvaluation:
        return "IncompatibleEvaluation";
    case MonitorReason::ModelNotCovered:
        return "ModelNotCovered";
    }
    return "Unknown";
}

const char* GetConservationVerdictName(Verdict verdict)
{
    switch (verdict)
    {
    case Verdict::NotEvaluated:
        return "NotEvaluated";
    case Verdict::Pass:
        return "Pass";
    case Verdict::Fail:
        return "Fail";
    }
    return "Unknown";
}

std::string FormatConservationReport(const ConservationMonitorReport& report)
{
    std::ostringstream stream;
    stream << std::setprecision(ValuePrecision) << "Conservation " << GetConservationVerdictName(report.m_Verdict)
        << " run=" << report.m_Before.m_RunId << " epoch=" << report.m_Before.m_Epoch
        << " tick=" << report.m_Before.m_Context.m_Tick << "->" << report.m_After.m_Context.m_Tick
        << " time=" << report.m_Before.m_Context.m_TimeSeconds << "->" << report.m_After.m_Context.m_TimeSeconds << " s"
        << " records=" << report.m_LedgerRecords << " dropped=" << report.m_DroppedExchanges
        << " reason=" << GetMonitorReasonName(report.m_Reason);
    return stream.str();
}

std::string FormatConservationRow(const ConservationMonitorRow& row)
{
    const auto info = conservation::GetConservedQuantityInfo(row.m_Quantity);
    std::ostringstream stream;
    stream << std::setprecision(ValuePrecision) << GetMonitorDomainName(row.m_Domain) << '#' << row.m_OwnerId << ' '
        << GetQuantityName(row.m_Quantity) << GetTermName(row.m_Term) << " ["
        << (info.has_value() ? info->m_SIUnit : std::string_view{"?"}) << "] before=";
    Write(stream, row.m_Before);
    stream << " after=";
    Write(stream, row.m_After);
    stream << " net=";
    Write(stream, row.m_Net);
    stream << " norm=";
    Write(stream, row.m_Norm);
    stream << " threshold=";
    Write(stream, row.m_Threshold);
    stream << " validity=" << GetValidityName(row.m_Validity) << " coverage=" << GetCoverageName(row.m_Coverage)
        << " verdict=" << GetConservationVerdictName(row.m_Verdict) << " reason=" << GetMonitorReasonName(row.m_Reason);
    return stream.str();
}

void RecordConservationCounters(const ConservationMonitorReport& report)
{
    double passed = 0.0;
    double failed = 0.0;
    double notEvaluated = 0.0;
    for (const auto& row : report.m_Rows)
    {
        if (row.m_IsJudged == false)
        {
            continue;
        }
        passed += row.m_Verdict == Verdict::Pass ? 1.0 : 0.0;
        failed += row.m_Verdict == Verdict::Fail ? 1.0 : 0.0;
        notEvaluated += row.m_Verdict == Verdict::NotEvaluated ? 1.0 : 0.0;
        const auto* pName = GetNormCounterName(row.m_Quantity);
        if (row.m_Domain == MonitorDomain::System && row.m_Verdict != Verdict::NotEvaluated
            && row.m_Norm.has_value() && pName != nullptr)
        {
            AddCounter(pName, *row.m_Norm);
        }
    }
    AddCounter("Physics.Conservation.Passed", passed);
    AddCounter("Physics.Conservation.Failed", failed);
    AddCounter("Physics.Conservation.NotEvaluated", notEvaluated);
    AddCounter("Physics.Conservation.LedgerRecords", static_cast<double>(report.m_LedgerRecords));
    AddCounter("Physics.Conservation.DroppedExchanges", static_cast<double>(report.m_DroppedExchanges));
}
}
