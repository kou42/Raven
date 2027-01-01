#include "Raven/Physics/PhysicsConservationMonitor.h"

#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Physics/Fluid/FluidConservation.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Physics/Thermal/GridTemperatureField.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Physics/Thermal/ThermalConservation.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Raven::ph
{
namespace
{
using Coverage = conservation::Coverage;
using Domain = MonitorDomain;
using MathDVec3 = math::DVec3;
using Phase = conservation::ObservationPhase;
using Quantity = conservation::ConservedQuantity;
using Reason = MonitorReason;
using Snapshot = conservation::ConservationSnapshot;
using Term = conservation::EnergyTerm;
using Validity = conservation::ConservationValidity;
using Value = conservation::ObservationValue;
using Vector = conservation::ConservationVector3;
using Verdict = conservation::ConservationVerdict;

// 状態をfloatで持つDomainの許容値。交換の記録の試験と同じ値を使う。
constexpr conservation::ConservationTolerance SingleTolerance{1e-6, 2e-5};
constexpr conservation::ConservationTolerance DoubleTolerance{1e-12, 1e-12};
// floatの温度の2 ulp相当。熱交換の記録の試験と同じで、熱容量と温度の積に掛ける。
constexpr double BodyHeatTolerance = 2.4e-7;
constexpr std::size_t ContributionsPerParticle = 4;
constexpr std::size_t MaximumRowsPerSource = 9;
constexpr std::size_t MaximumSystemRows = 4;
constexpr std::size_t ProducerCapacity = 6;
constexpr std::size_t MaximumOwners = 1024;
constexpr double ThermalReferenceKelvin = 0.0;
constexpr std::uint64_t ReservoirId = 1;
constexpr std::uint64_t FluidProducer = 1;
constexpr std::uint64_t SoftProducer = 2;
constexpr std::uint64_t ThermalProducer = 3;
constexpr std::uint64_t GridProducer = 4;
constexpr std::array MechanicalQuantities{Quantity::Mass, Quantity::LinearMomentum, Quantity::AngularMomentum};
constexpr std::array AllQuantities{Quantity::Mass, Quantity::LinearMomentum, Quantity::AngularMomentum,
    Quantity::Energy, Quantity::ElectricCharge};
constexpr std::array EnergyTerms{Term::Kinetic, Term::Potential, Term::Field, Term::Thermal};

bool IsThermal(Domain domain)
{
    return domain == Domain::ThermalBody || domain == Domain::ThermalGrid;
}

bool IsMechanical(Domain domain)
{
    return domain == Domain::RigidBody || domain == Domain::Fluid || domain == Domain::SoftBody;
}

MathDVec3 ToDouble(const math::Vec3& value)
{
    return {value.x, value.y, value.z};
}

MathDVec3 ToDouble(Vector value)
{
    return {value.m_X, value.m_Y, value.m_Z};
}

bool IsVector(Quantity quantity)
{
    return conservation::GetConservedQuantityInfo(quantity)->m_Kind == conservation::ConservationValueKind::Vector;
}

Value MakeZero(Quantity quantity)
{
    if (IsVector(quantity))
    {
        return Vector{};
    }
    return 0.0;
}

bool IsMeasured(const conservation::ConservationQuantityCoverage& value)
{
    return value.m_Coverage == Coverage::Complete && value.m_Validity == Validity::Valid;
}

Reason ToReason(ExchangeReportError error)
{
    switch (error)
    {
    case ExchangeReportError::None:
        return Reason::None;
    case ExchangeReportError::CapacityExceeded:
        return Reason::CapacityExceeded;
    case ExchangeReportError::StaleOwner:
        return Reason::MissingOwner;
    default:
        return Reason::ExchangeIncomplete;
    }
}

Reason ToReason(conservation::BudgetError error)
{
    using Error = conservation::BudgetError;
    switch (error)
    {
    case Error::None:
        return Reason::None;
    case Error::IncompleteSnapshot:
        return Reason::ObservationFailed;
    case Error::IncompleteExchange:
    case Error::InvalidExchange:
        return Reason::ExchangeIncomplete;
    default:
        return Reason::IncompatibleEvaluation;
    }
}

struct MotionScale
{
    double m_Linear = 0.0;
    double m_Angular = 0.0;
};

template <typename TParticle, typename TMass, typename TPosition>
MotionScale MeasureParticleScale(std::span<const TParticle> particles, Vector origin, TMass getMass,
    TPosition getPosition)
{
    MotionScale scale;
    const auto center = ToDouble(origin);
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        const double momentum = getMass(i) * ToDouble(particles[i].Velocity).Length();
        scale.m_Linear += momentum;
        scale.m_Angular += (getPosition(i) - center).Length() * momentum;
    }
    return scale;
}

MotionScale MeasureRigidScale(const RigidBodyObservation& observation, Vector origin)
{
    const auto& linear = *observation.m_Snapshot.Find(Quantity::LinearMomentum);
    const auto& angular = *observation.m_Snapshot.Find(Quantity::AngularMomentum);
    if (IsMeasured(linear) == false || IsMeasured(angular) == false || observation.m_Center.has_value() == false)
    {
        return {};
    }
    const auto momentum = ToDouble(std::get<Vector>(linear.m_Value));
    const auto arm = ToDouble(*observation.m_Center) - ToDouble(origin);
    const auto spin = ToDouble(std::get<Vector>(angular.m_Value)) - MathDVec3::Cross(arm, momentum);
    return {momentum.Length(), arm.Length() * momentum.Length() + spin.Length()};
}

// 前後の観測と、区間中に受け取った量を比べる。netがなければ交換は未計測。
conservation::BudgetResult EvaluateNet(const Snapshot& before, const Snapshot& after, Quantity quantity,
    const std::optional<Value>& net, double scale, conservation::ConservationTolerance tolerance)
{
    conservation::BudgetExchange exchange;
    exchange.m_Before = before.GetStamp();
    exchange.m_After = after.GetStamp();
    exchange.m_Quantity = quantity;
    exchange.m_DefinitionId = before.Find(quantity)->m_DefinitionId;
    exchange.m_MembershipGeneration = before.GetMembershipGeneration();
    const conservation::ConservationMeasurement<Value> zero{MakeZero(quantity), Validity::Valid};
    if (net.has_value())
    {
        exchange.m_In = {*net, Validity::Valid};
    }
    exchange.m_Source = zero;
    exchange.m_Out = zero;
    exchange.m_Sink = zero;
    return conservation::EvaluateBudget({before, after, exchange, scale}, tolerance);
}

ConservationMonitorRow MakeRow(Domain domain, std::uint64_t ownerId, Quantity quantity, Term term,
    const conservation::ConservationQuantityCoverage& before, const conservation::ConservationQuantityCoverage& after)
{
    ConservationMonitorRow row;
    row.m_Domain = domain;
    row.m_OwnerId = ownerId;
    row.m_Quantity = quantity;
    row.m_Term = term;
    if (before.m_Validity == Validity::Valid)
    {
        row.m_Before = before.m_Value;
    }
    if (after.m_Validity == Validity::Valid)
    {
        row.m_After = after.m_Value;
    }
    // 前後のうち悪い方を表示し、片側の欠落を隠さない。
    const auto& worse = IsMeasured(before) ? after : before;
    row.m_Coverage = worse.m_Coverage;
    row.m_Validity = worse.m_Validity;
    return row;
}

void AddInformation(Domain domain, std::uint64_t ownerId, Quantity quantity, Term term,
    const conservation::ConservationQuantityCoverage& before, const conservation::ConservationQuantityCoverage& after,
    ConservationMonitorReport& report)
{
    if (before.m_Expected == 0 && after.m_Expected == 0)
    {
        return;
    }
    auto row = MakeRow(domain, ownerId, quantity, term, before, after);
    row.m_Reason = Reason::ModelNotCovered;
    report.m_Rows.push_back(row);
}

void AddJudged(ConservationMonitorRow row, const conservation::BudgetResult& budget, Reason reason,
    ConservationMonitorReport& report)
{
    row.m_IsJudged = true;
    row.m_Net = budget.m_NetExchange;
    row.m_Norm = budget.m_Norm;
    row.m_Threshold = budget.m_Threshold;
    // 未計測の入力や記録の欠落があれば、残差が小さくても合格にしない。
    row.m_Reason = reason != Reason::None ? reason : ToReason(budget.m_Error);
    if (row.m_Reason == Reason::None)
    {
        row.m_Verdict = budget.m_Verdict;
    }
    report.m_Rows.push_back(row);
}

Verdict CombineVerdicts(std::span<const ConservationMonitorRow> rows)
{
    bool hasJudged = false;
    bool isEvaluated = true;
    for (const auto& row : rows)
    {
        if (row.m_IsJudged == false)
        {
            continue;
        }
        if (row.m_Verdict == Verdict::Fail)
        {
            return Verdict::Fail;
        }
        hasJudged = true;
        isEvaluated = isEvaluated && row.m_Verdict == Verdict::Pass;
    }
    return hasJudged && isEvaluated ? Verdict::Pass : Verdict::NotEvaluated;
}
}

PhysicsConservationMonitor::PhysicsConservationMonitor(const ConservationMonitorSettings& settings)
    : m_Settings(settings)
    , m_Collector(std::max(settings.m_MaximumContributions, MaximumOwners * MechanicalQuantities.size()))
    // 運動量と角運動量は、1回の適用につき1件ずつ記録する。
    , m_Ledger({2 * (settings.m_FluidExchanges + settings.m_SoftExchanges) + settings.m_ThermalExchanges,
        MaximumOwners, ProducerCapacity})
    , m_FluidLog(settings.m_FluidExchanges)
    , m_SoftLog(settings.m_SoftExchanges)
{
    m_Settings.m_SamplingInterval = std::max(settings.m_SamplingInterval, 1u);
    m_Settings.m_HistoryCapacity = std::max<std::size_t>(settings.m_HistoryCapacity, 1);
    m_History.resize(m_Settings.m_HistoryCapacity);
}

std::optional<std::uint64_t> PhysicsConservationMonitor::Add(Source source)
{
    if (m_IsPending || m_Sources.size() >= MaximumOwners)
    {
        return std::nullopt;
    }
    source.m_OwnerId = m_Sources.size() + 1;
    m_Sources.push_back(std::move(source));
    // 採取中に確保しないよう、登録時に必要な件数を用意する。
    const auto count = m_Sources.size();
    m_LedgerOwners.reserve(count);
    m_FluidOwners.reserve(count);
    m_SoftOwners.reserve(count);
    m_RigidOwners.reserve(count);
    m_ThermalOwners.reserve(count);
    m_SelectedBodies.reserve(count);
    m_Expected.reserve(count * MechanicalQuantities.size());
    m_Contributions.reserve(count * MechanicalQuantities.size());
    for (auto& report : m_History)
    {
        report.m_Rows.reserve(count * MaximumRowsPerSource + MaximumSystemRows);
    }
    StartEpoch();
    return m_Sources.back().m_OwnerId;
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddRigidBody(const RigidBodyMonitorSource& source)
{
    const bool isKnown = std::ranges::any_of(m_Sources, [&](const Source& current)
    {
        return current.m_Domain == Domain::RigidBody && current.m_Entity == source.m_Entity;
    });
    if (source.m_Entity.IsValid() == false || isKnown)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = Domain::RigidBody;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = SingleTolerance;
    value.m_Entity = source.m_Entity;
    return Add(std::move(value));
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddFluid(const FluidMonitorSource& source)
{
    const bool isKnown = std::ranges::any_of(m_Sources, [&](const Source& current)
    {
        return current.m_pParticles == source.m_pParticles;
    });
    if (source.m_pParticles == nullptr || isKnown)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = Domain::Fluid;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = SingleTolerance;
    value.m_pParticles = source.m_pParticles;
    return Add(std::move(value));
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddSoftBody(
    const Scene& scene, const SoftBodyMonitorSource& source)
{
    const bool isKnown = std::ranges::any_of(m_Sources, [&](const Source& current)
    {
        return current.m_pSolver == source.m_pSolver;
    });
    if (source.m_pSolver == nullptr || isKnown || scene.IsEntityAlive(source.m_Entity) == false)
    {
        return std::nullopt;
    }
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(source.m_Entity.m_Index);
    if (pTransform == nullptr)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = Domain::SoftBody;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = SingleTolerance;
    value.m_Entity = source.m_Entity;
    value.m_pSolver = source.m_pSolver;
    value.m_Frame = source.m_Frame;
    value.m_FramePosition = pTransform->Position;
    value.m_FrameRotation = pTransform->Rotation;
    value.m_Masses = source.m_Masses;
    return Add(std::move(value));
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddThermalBody(const ThermalBodyMonitorSource& source)
{
    const bool isKnown = std::ranges::any_of(m_Sources, [&](const Source& current)
    {
        return current.m_Domain == Domain::ThermalBody && current.m_Entity == source.m_Entity;
    });
    if (source.m_Entity.IsValid() == false || isKnown)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = Domain::ThermalBody;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = DoubleTolerance;
    value.m_Entity = source.m_Entity;
    return Add(std::move(value));
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddThermalGrid(const ThermalGridMonitorSource& source)
{
    // 記録は格子を区別しないため、対象は1つに限る。
    const bool hasGrid = std::ranges::any_of(m_Sources, [](const Source& current)
    {
        return current.m_Domain == Domain::ThermalGrid;
    });
    if (source.m_pField == nullptr || hasGrid)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = Domain::ThermalGrid;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = DoubleTolerance;
    value.m_pField = source.m_pField;
    value.m_VolumetricHeatCapacity = source.m_VolumetricHeatCapacity;
    return Add(std::move(value));
}

std::optional<std::uint64_t> PhysicsConservationMonitor::AddObservation(const ObservationMonitorSource& source)
{
    const bool hasExchange = source.m_Domain == Domain::System || IsMechanical(source.m_Domain)
        || IsThermal(source.m_Domain);
    if (source.m_Observe == nullptr || hasExchange)
    {
        return std::nullopt;
    }
    Source value;
    value.m_Domain = source.m_Domain;
    value.m_ExternalInput = source.m_ExternalInput;
    value.m_Tolerance = source.m_Tolerance;
    value.m_Observe = source.m_Observe;
    value.m_Judged = source.m_Judged;
    return Add(std::move(value));
}

void PhysicsConservationMonitor::SetThermalLogs(
    const ThermalBodyExchangeLog* pBodies, const GridThermalExchangeLog* pGrid)
{
    m_pThermalLog = pBodies;
    m_pGridLog = pGrid;
}

bool PhysicsConservationMonitor::Clear()
{
    if (m_IsPending)
    {
        return false;
    }
    m_Sources.clear();
    StartEpoch();
    return true;
}

void PhysicsConservationMonitor::StartEpoch()
{
    ++m_Epoch;
    m_Next = 0;
    m_Count = 0;
    m_StepsUntilSample = 0;
    m_Statistics = {};
}

const ConservationMonitorReport* PhysicsConservationMonitor::GetReport(const Scene& scene, std::size_t age) const
{
    const bool isAlive = std::ranges::all_of(m_Sources, [&](const Source& source)
    {
        return source.m_Entity.IsValid() == false || scene.IsEntityAlive(source.m_Entity);
    });
    if (age >= m_Count || isAlive == false)
    {
        return nullptr;
    }
    return &m_History[(m_Next + m_History.size() - 1 - age) % m_History.size()];
}

const ConservationMonitorStatistics& PhysicsConservationMonitor::GetStatistics() const
{
    return m_Statistics;
}

const ConservationMonitorSettings& PhysicsConservationMonitor::GetSettings() const
{
    return m_Settings;
}

ConservationMonitorReport& PhysicsConservationMonitor::NextReport()
{
    auto& report = m_History[m_Next];
    m_Next = (m_Next + 1) % m_History.size();
    if (m_Count < m_History.size())
    {
        ++m_Count;
    }
    else
    {
        ++m_Statistics.m_Discarded;
    }
    report.m_Before = m_Before;
    report.m_After = m_After;
    report.m_Reason = Reason::None;
    report.m_Verdict = Verdict::NotEvaluated;
    report.m_LedgerRecords = 0;
    report.m_DroppedExchanges = 0;
    report.m_Rows.clear();
    return report;
}

conservation::ConservationObservationStamp PhysicsConservationMonitor::MakeStamp(
    std::uint64_t tick, double seconds, Phase phase) const
{
    conservation::ConservationObservationStamp stamp;
    // 選択の外との交換があり得るため、閉鎖系とは仮定しない。epochが選択集合を表す。
    stamp.m_Context.m_Scope = {m_Settings.m_RunId, m_Epoch, conservation::ConservationBoundary::Open};
    stamp.m_Context.m_FrameId = m_Settings.m_RunId;
    stamp.m_Context.m_AngularMomentumOrigin = m_Settings.m_Origin;
    stamp.m_Context.m_Tick = tick;
    stamp.m_Context.m_TimeSeconds = seconds;
    stamp.m_RunId = m_Settings.m_RunId;
    stamp.m_Epoch = m_Epoch;
    stamp.m_StateGeneration = tick;
    stamp.m_Phase = phase;
    return stamp;
}

Snapshot PhysicsConservationMonitor::Observe(Scene& scene, Source& source,
    const conservation::ConservationObservationStamp& stamp)
{
    const auto origin = m_Settings.m_Origin;
    const auto fail = [&](Reason reason)
    {
        // 最初の原因を残す。
        if (source.m_Reason == Reason::None)
        {
            source.m_Reason = reason;
        }
        return m_Collector.Collect({stamp, m_Epoch, {}, {}, {}}, {});
    };
    const auto addScale = [&](const MotionScale& scale)
    {
        source.m_LinearScale = std::max(source.m_LinearScale, scale.m_Linear);
        source.m_AngularScale = std::max(source.m_AngularScale, scale.m_Angular);
    };
    if (source.m_Entity.IsValid() && scene.IsEntityAlive(source.m_Entity) == false)
    {
        return fail(Reason::MissingOwner);
    }

    switch (source.m_Domain)
    {
    case Domain::RigidBody:
    {
        const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(source.m_Entity.m_Index);
        if (pBody != nullptr && (pBody->UseGravity || pBody->LinearDamping != 0.0f || pBody->AngularDamping != 0.0f))
        {
            // 宣言と剛体の設定が食い違う場合は、設定を優先する。
            source.m_Reason = source.m_Reason == Reason::None ? Reason::UnmeasuredInput : source.m_Reason;
        }
        const auto observation = ObserveRigidBody(scene, Entity(source.m_Entity, &scene), stamp, m_Epoch, m_Collector);
        addScale(MeasureRigidScale(observation, origin));
        return observation.m_Snapshot;
    }
    case Domain::Fluid:
    {
        const std::span<const FluidParticle> particles = *source.m_pParticles;
        // 上限を超える集計は始めない。観測の時間とメモリを登録時の見積もり以内に保つ。
        if (particles.size() * ContributionsPerParticle > m_Settings.m_MaximumContributions)
        {
            return fail(Reason::CapacityExceeded);
        }
        addScale(MeasureParticleScale(particles, origin,
            [&](std::size_t i) { return static_cast<double>(particles[i].Mass); },
            [&](std::size_t i) { return ToDouble(particles[i].Position); }));
        return ObserveFluidParticles({source.m_OwnerId, m_Epoch, m_Epoch, particles, {}}, stamp, m_Collector).m_Snapshot;
    }
    case Domain::SoftBody:
    {
        const std::span<const SoftBodyParticle> particles = source.m_pSolver->GetParticles();
        if (particles.size() * ContributionsPerParticle > m_Settings.m_MaximumContributions)
        {
            return fail(Reason::CapacityExceeded);
        }
        const auto* pTransform = scene.TryGetComponent<TransformComponent>(source.m_Entity.m_Index);
        if (pTransform == nullptr || pTransform->Position != source.m_FramePosition
            || pTransform->Rotation != source.m_FrameRotation || source.m_Masses.size() != particles.size())
        {
            return fail(Reason::IncompatibleEvaluation);
        }
        const auto orientation = source.m_Frame.m_Orientation;
        const auto position = ToDouble(source.m_Frame.m_Position);
        addScale(MeasureParticleScale(particles, origin,
            [&](std::size_t i) { return source.m_Masses[i].value_or(0.0); },
            [&](std::size_t i) { return orientation.Rotate(ToDouble(particles[i].Position)) + position; }));
        return ObserveSoftBodyParticles({source.m_OwnerId, m_Epoch, m_Epoch, particles, source.m_Masses,
            source.m_Frame}, stamp, m_Collector).m_Snapshot;
    }
    case Domain::ThermalBody:
    {
        const auto* pBody = scene.TryGetComponent<ThermalBodyComponent>(source.m_Entity.m_Index);
        if (pBody == nullptr)
        {
            return fail(Reason::MissingOwner);
        }
        const double latentHeat = pBody->Body.GetLatentHeatCapacity();
        source.m_HeatScale = std::max(source.m_HeatScale, latentHeat
            + pBody->Body.GetHeatCapacity() * static_cast<double>(std::max(pBody->Body.Temperature, 1.0f)));
        const ThermalBodySource body{{source.m_OwnerId, m_Epoch, source.m_OwnerId, m_Epoch, m_Epoch}, pBody->Body};
        return ObserveThermalEnergy({m_Epoch, ThermalReferenceKelvin, {}, {&body, 1}}, stamp, m_Collector).m_Snapshot;
    }
    case Domain::ThermalGrid:
    {
        const ThermalGridSource grid{{source.m_OwnerId, m_Epoch, source.m_OwnerId, m_Epoch, m_Epoch},
            *source.m_pField, source.m_VolumetricHeatCapacity, {}};
        return ObserveThermalEnergy({m_Epoch, ThermalReferenceKelvin, {&grid, 1}, {}}, stamp, m_Collector).m_Snapshot;
    }
    default:
        return source.m_Observe(stamp, m_Collector);
    }
}

void PhysicsConservationMonitor::CheckInterval(Source& source) const
{
    if (source.m_Reason != Reason::None || source.m_Observe != nullptr)
    {
        return;
    }
    // 合計では1件にまとめるため、粒子の増減と慣性モデルの変更を所有者ごとに確認する。
    for (const auto quantity : AllQuantities)
    {
        const auto& before = *source.m_Before.Find(quantity);
        const auto& after = *source.m_After.Find(quantity);
        if (before.m_Expected != after.m_Expected || before.m_DefinitionId != after.m_DefinitionId)
        {
            source.m_Reason = Reason::IncompatibleEvaluation;
        }
    }
}

bool PhysicsConservationMonitor::BeginStep(
    Scene& scene, PhysicsSimulationWorld& world, std::uint64_t tick, double seconds)
{
    if (m_IsPending)
    {
        // 再入したstepの端点を結び付けない。
        AbortStep(world);
        NextReport().m_Reason = Reason::InterruptedStep;
    }
    ++m_Statistics.m_Steps;
    if (m_StepsUntilSample > 0)
    {
        --m_StepsUntilSample;
        return false;
    }
    m_StepsUntilSample = m_Settings.m_SamplingInterval - 1;
    ++m_Statistics.m_Samples;

    m_IsPending = true;
    m_Before = MakeStamp(tick, seconds, Phase::Before);
    m_After = m_Before;
    for (auto& source : m_Sources)
    {
        source.m_LinearScale = 0.0;
        source.m_AngularScale = 0.0;
        source.m_HeatScale = 0.0;
        source.m_Reason = Reason::None;
        source.m_ContactReason = Reason::None;
        source.m_Before = Observe(scene, source, m_Before);
    }
    m_ThermalStep = m_pThermalLog != nullptr ? m_pThermalLog->m_Heats.GetStep() : 0;
    m_GridStep = m_pGridLog != nullptr ? m_pGridLog->GetStep() : 0;
    // 利用者が設定した記録は置き換えない。
    m_HasAttachedLogs = world.GetFluidWorld().GetExchangeLog() == nullptr
        && world.GetSoftRigidBodyExchangeLog() == nullptr;
    if (m_HasAttachedLogs)
    {
        world.GetFluidWorld().SetExchangeLog(&m_FluidLog);
        world.SetSoftRigidBodyExchangeLog(&m_SoftLog);
    }
    return true;
}

void PhysicsConservationMonitor::DetachLogs(PhysicsSimulationWorld& world)
{
    // step中に利用者が設定し直した記録は外さない。
    if (world.GetFluidWorld().GetExchangeLog() == &m_FluidLog)
    {
        world.GetFluidWorld().SetExchangeLog(nullptr);
    }
    if (world.GetSoftRigidBodyExchangeLog() == &m_SoftLog)
    {
        world.SetSoftRigidBodyExchangeLog(nullptr);
    }
}

void PhysicsConservationMonitor::AbortStep(PhysicsSimulationWorld& world)
{
    DetachLogs(world);
    m_IsPending = false;
}

void PhysicsConservationMonitor::RejectInput(Reason reason)
{
    // 進まなかったstepは採取の間隔に数えず、理由だけを残す。
    auto& report = NextReport();
    report.m_Before = {};
    report.m_After = {};
    report.m_Reason = reason;
}

void PhysicsConservationMonitor::FinishStep(
    Scene& scene, PhysicsSimulationWorld& world, std::uint64_t tick, double seconds, bool isTransformValid)
{
    if (m_IsPending == false)
    {
        return;
    }
    DetachLogs(world);
    if (isTransformValid == false)
    {
        // 確定していない姿勢から、stepの後の値を作らない。
        NextReport().m_Reason = Reason::OutputTransform;
        m_IsPending = false;
        return;
    }
    m_After = MakeStamp(tick, seconds, Phase::After);
    for (auto& source : m_Sources)
    {
        source.m_After = Observe(scene, source, m_After);
        CheckInterval(source);
    }
    FindUnrecordedContacts(scene);
    RecordExchanges(scene);

    auto& report = NextReport();
    report.m_LedgerRecords = m_Ledger.GetRecordCount();
    report.m_DroppedExchanges = m_HasAttachedLogs ? m_FluidLog.GetDroppedCount() + m_SoftLog.GetDroppedCount() : 0;
    EvaluateSystem(false, report);
    EvaluateSystem(true, report);
    for (const auto& source : m_Sources)
    {
        if (source.m_Observe != nullptr)
        {
            EvaluateObservationSource(source, report);
        }
        else
        {
            EvaluateExchangeSource(source, report);
        }
    }
    report.m_Verdict = CombineVerdicts(report.m_Rows);
    m_IsPending = false;
}

void PhysicsConservationMonitor::AddUnrecordedContact(EntityHandle a, EntityHandle b)
{
    std::size_t count = 0;
    for (const auto entity : {a, b})
    {
        const auto found = std::ranges::lower_bound(m_SelectedBodies, entity.Value(), {}, &SelectedBody::m_EntityValue);
        if (found != m_SelectedBodies.end() && found->m_EntityValue == entity.Value())
        {
            m_Sources[found->m_SourceIndex].m_ContactReason = Reason::UnrecordedContact;
            ++count;
        }
    }
    // 両方を選択していれば系の内部で相殺する。片方だけなら外から力積を受けている。
    m_HasExternalContact = m_HasExternalContact || count == 1;
}

void PhysicsConservationMonitor::FindUnrecordedContacts(const Scene& scene)
{
    m_HasExternalContact = false;
    m_SelectedBodies.clear();
    for (std::size_t i = 0; i < m_Sources.size(); ++i)
    {
        if (m_Sources[i].m_Domain == Domain::RigidBody)
        {
            m_SelectedBodies.push_back({m_Sources[i].m_Entity.Value(), i});
        }
    }
    std::ranges::sort(m_SelectedBodies, {}, &SelectedBody::m_EntityValue);
    const auto& physics = scene.GetPhysicsWorld();
    for (const auto& contact : physics.GetContactManifolds())
    {
        if (contact.IsTrigger == false && contact.PointCount > 0)
        {
            AddUnrecordedContact(contact.A.GetHandle(), contact.B.GetHandle());
        }
    }
    for (const auto& joint : physics.GetJointVelocityConstraints())
    {
        AddUnrecordedContact(joint.Parent.GetHandle(), joint.Child.GetHandle());
    }
}

void PhysicsConservationMonitor::RecordExchanges(const Scene& scene)
{
    m_LedgerOwners.clear();
    m_FluidOwners.clear();
    m_SoftOwners.clear();
    m_RigidOwners.clear();
    m_ThermalOwners.clear();
    std::optional<conservation::LedgerOwner> grid;
    for (const auto& source : m_Sources)
    {
        conservation::LedgerOwner owner{source.m_OwnerId, m_Epoch};
        switch (source.m_Domain)
        {
        case Domain::RigidBody:
            owner.m_Generation = GetExchangeOwnerGeneration(ToExchangeBodyId(source.m_Entity));
            m_RigidOwners.push_back({ToExchangeBodyId(source.m_Entity), source.m_OwnerId});
            break;
        case Domain::Fluid:
            m_FluidOwners.push_back({*source.m_pParticles, source.m_OwnerId, m_Epoch});
            break;
        case Domain::SoftBody:
            m_SoftOwners.push_back({source.m_pSolver, source.m_OwnerId, m_Epoch});
            break;
        case Domain::ThermalBody:
            // 登録の作り直しでアドレスが変わるため、記録と同じstepの中で求める。
            if (scene.IsEntityAlive(source.m_Entity))
            {
                if (const auto* pBody = scene.TryGetComponent<ThermalBodyComponent>(source.m_Entity.m_Index))
                {
                    m_ThermalOwners.push_back({&pBody->Body, source.m_OwnerId, m_Epoch});
                }
            }
            break;
        case Domain::ThermalGrid:
            grid = owner;
            break;
        default:
            continue;
        }
        m_LedgerOwners.push_back(owner);
    }

    std::array<conservation::ExpectedProducer, ProducerCapacity> producers;
    std::array<conservation::ProducerCompletion, ProducerCapacity> completions;
    std::size_t producerCount = 0;
    std::size_t completionCount = 0;
    if (m_HasAttachedLogs)
    {
        for (const auto quantity : {Quantity::LinearMomentum, Quantity::AngularMomentum})
        {
            producers[producerCount++] = {FluidProducer, m_FluidLog.GetStep(), 1, quantity, MomentumExchangeDefinition};
            producers[producerCount++] = {SoftProducer, m_SoftLog.GetStep(), 1, quantity, MomentumExchangeDefinition};
        }
    }
    const bool hasThermalLog = m_ThermalOwners.empty() == false && m_pThermalLog != nullptr;
    const bool hasGridLog = grid.has_value() && m_pGridLog != nullptr;
    if (hasThermalLog)
    {
        producers[producerCount++] = {ThermalProducer, m_ThermalStep + 1, m_pThermalLog->m_Substeps, Quantity::Energy,
            ThermalExchangeDefinition};
    }
    if (hasGridLog)
    {
        producers[producerCount++] = {GridProducer, m_GridStep + 1,
            std::max<std::size_t>(m_pGridLog->GetSamples().size(), 1), Quantity::Energy, ThermalExchangeDefinition};
    }
    m_MomentumError = m_HasAttachedLogs ? ExchangeReportError::None : ExchangeReportError::IncompleteStep;
    m_ThermalError = (m_ThermalOwners.empty() || hasThermalLog) && (grid.has_value() == false || hasGridLog)
        ? ExchangeReportError::None : ExchangeReportError::IncompleteStep;

    const conservation::LedgerInterval interval{m_Before, m_After, ++m_IntervalId, m_Epoch};
    if (m_Ledger.BeginInterval(interval, m_LedgerOwners, {producers.data(), producerCount})
        != conservation::LedgerError::None)
    {
        m_Ledger.Reset();
        m_MomentumError = ExchangeReportError::LedgerRejected;
        m_ThermalError = ExchangeReportError::LedgerRejected;
        return;
    }
    const auto complete = [&](const ExchangeReport& report, ExchangeReportError& error)
    {
        completions[completionCount++] = report.m_Completion;
        if (error == ExchangeReportError::None)
        {
            error = report.m_Error;
        }
    };
    if (m_HasAttachedLogs)
    {
        complete(RecordFluidRigidBodyExchange(m_FluidLog, m_FluidOwners, m_RigidOwners,
            {m_Ledger, interval, FluidProducer, m_FluidLog.GetStep(), ReservoirId}), m_MomentumError);
        complete(RecordSoftRigidBodyExchange(m_SoftLog, m_SoftOwners, m_RigidOwners,
            {m_Ledger, interval, SoftProducer, m_SoftLog.GetStep(), ReservoirId}), m_MomentumError);
    }
    if (hasThermalLog)
    {
        complete(RecordThermalBodyExchange(*m_pThermalLog, m_ThermalOwners,
            {m_Ledger, interval, ThermalProducer, m_ThermalStep + 1, ReservoirId}), m_ThermalError);
    }
    if (hasGridLog)
    {
        complete(RecordGridThermalExchange(*m_pGridLog, *grid,
            {m_Ledger, interval, GridProducer, m_GridStep + 1, ReservoirId}), m_ThermalError);
    }
    if (m_Ledger.SealInterval({completions.data(), completionCount}) != conservation::LedgerError::None)
    {
        m_Ledger.Reset();
        m_MomentumError = ExchangeReportError::LedgerRejected;
        m_ThermalError = ExchangeReportError::LedgerRejected;
    }
}

MonitorReason PhysicsConservationMonitor::GetExchangeReason(bool isThermal) const
{
    if (isThermal)
    {
        return ToReason(m_ThermalError);
    }
    return m_HasAttachedLogs ? ToReason(m_MomentumError) : Reason::ExchangeLogInUse;
}

Snapshot PhysicsConservationMonitor::Combine(std::span<const Source> sources, bool isThermal, bool isBefore)
{
    m_Expected.clear();
    m_Contributions.clear();
    const auto& stamp = isBefore ? m_Before : m_After;
    const auto add = [&](const Source& source, Quantity quantity, std::uint64_t definition,
        const conservation::ConservationQuantityCoverage& value)
    {
        const conservation::ExpectedContribution key{{source.m_OwnerId, source.m_OwnerId, quantity, Term::Total},
            m_Epoch, m_Epoch, definition};
        m_Expected.push_back(key);
        const auto validity = IsMeasured(value) ? Validity::Valid : Validity::Missing;
        m_Contributions.push_back({key, stamp, value.m_Value, validity});
    };
    for (const auto& source : sources)
    {
        const auto& snapshot = isBefore ? source.m_Before : source.m_After;
        if (isThermal && IsThermal(source.m_Domain))
        {
            add(source, Quantity::Energy, ThermalExchangeDefinition, *snapshot.FindEnergyTerm(Term::Thermal));
        }
        else if (isThermal == false && IsMechanical(source.m_Domain))
        {
            for (const auto quantity : MechanicalQuantities)
            {
                add(source, quantity, MomentumExchangeDefinition, *snapshot.Find(quantity));
            }
        }
    }
    return m_Collector.Collect({stamp, m_Epoch, m_Expected, {}, {}}, m_Contributions);
}

conservation::ConservationTolerance PhysicsConservationMonitor::GetTolerance(const Source& source) const
{
    auto tolerance = source.m_Tolerance;
    if (source.m_Domain == Domain::ThermalBody && m_pThermalLog != nullptr)
    {
        // 温度の丸めはsubstepごとに生じる。交換量が小さくても下回らない。
        tolerance.m_Absolute += BodyHeatTolerance * source.m_HeatScale * static_cast<double>(m_pThermalLog->m_Substeps);
    }
    return tolerance;
}

void PhysicsConservationMonitor::EvaluateSystem(bool isThermal, ConservationMonitorReport& report)
{
    conservation::ConservationTolerance tolerance{};
    Reason reason = Reason::None;
    double linearScale = 0.0;
    double angularScale = 0.0;
    bool hasSource = false;
    for (const auto& source : m_Sources)
    {
        if (isThermal ? IsThermal(source.m_Domain) == false : IsMechanical(source.m_Domain) == false)
        {
            continue;
        }
        hasSource = true;
        const auto current = GetTolerance(source);
        // 熱の絶対値は物体ごとの丸めの上限なので、合計では足し合わせる。
        tolerance.m_Absolute = isThermal ? tolerance.m_Absolute + current.m_Absolute
            : std::max(tolerance.m_Absolute, current.m_Absolute);
        tolerance.m_Relative = std::max(tolerance.m_Relative, current.m_Relative);
        linearScale += source.m_LinearScale;
        angularScale += source.m_AngularScale;
        if (reason == Reason::None)
        {
            const bool isUnmeasured = source.m_ExternalInput == MonitorExternalInput::Unmeasured;
            reason = isUnmeasured && source.m_Reason == Reason::None ? Reason::UnmeasuredInput : source.m_Reason;
        }
    }
    if (hasSource == false)
    {
        return;
    }
    const auto before = Combine(m_Sources, isThermal, true);
    const auto after = Combine(m_Sources, isThermal, false);
    const auto evaluate = [&](Quantity quantity, double scale)
    {
        const auto row = MakeRow(Domain::System, 0, quantity, Term::Total, *before.Find(quantity), *after.Find(quantity));
        if (quantity == Quantity::Mass)
        {
            // Couplingは質量を移さない。
            AddJudged(row, EvaluateNet(before, after, quantity, MakeZero(quantity), 0.0, tolerance), reason, report);
            return;
        }
        auto exchangeReason = reason != Reason::None ? reason : GetExchangeReason(isThermal);
        if (exchangeReason == Reason::None && isThermal == false && m_HasExternalContact)
        {
            exchangeReason = Reason::UnrecordedContact;
        }
        auto evaluation = conservation::EvaluateLedger(m_Ledger, quantity, before, after, scale, tolerance);
        if (exchangeReason == Reason::None && evaluation.m_Internal == Verdict::NotEvaluated)
        {
            exchangeReason = Reason::ExchangeIncomplete;
        }
        // 全体の残差が小さくても、内部の交換が一致しなければ不合格とする。
        evaluation.m_Budget.m_Verdict = evaluation.m_Overall;
        AddJudged(row, evaluation.m_Budget, exchangeReason, report);
    };
    if (isThermal)
    {
        evaluate(Quantity::Energy, 0.0);
        return;
    }
    evaluate(Quantity::Mass, 0.0);
    evaluate(Quantity::LinearMomentum, linearScale);
    evaluate(Quantity::AngularMomentum, angularScale);
}

void PhysicsConservationMonitor::EvaluateExchangeSource(const Source& source, ConservationMonitorReport& report)
{
    const bool isThermal = IsThermal(source.m_Domain);
    const auto before = Combine({&source, 1}, isThermal, true);
    const auto after = Combine({&source, 1}, isThermal, false);
    const bool isUnmeasured = source.m_ExternalInput == MonitorExternalInput::Unmeasured;
    const auto reason = isUnmeasured && source.m_Reason == Reason::None ? Reason::UnmeasuredInput : source.m_Reason;
    const auto evaluate = [&](Quantity quantity, double scale)
    {
        const auto row = MakeRow(source.m_Domain, source.m_OwnerId, quantity, isThermal ? Term::Thermal : Term::Total,
            *before.Find(quantity), *after.Find(quantity));
        std::optional<Value> net;
        auto exchangeReason = reason;
        if (quantity == Quantity::Mass)
        {
            net = MakeZero(quantity);
        }
        else
        {
            exchangeReason = exchangeReason != Reason::None ? exchangeReason : source.m_ContactReason;
            exchangeReason = exchangeReason != Reason::None ? exchangeReason : GetExchangeReason(isThermal);
            const auto* pTotal = m_Ledger.FindOwner(source.m_OwnerId, quantity);
            const auto* pLedger = m_Ledger.Find(quantity);
            if (pTotal != nullptr && pTotal->m_Actual.m_Validity == Validity::Valid)
            {
                net = pTotal->m_Actual.m_Value;
            }
            else if (pTotal == nullptr && pLedger != nullptr && pLedger->m_Coverage == Coverage::Complete)
            {
                // すべての報告が揃い、この所有者の記録だけがない場合は、交換がなかったと確定できる。
                net = MakeZero(quantity);
            }
        }
        AddJudged(row, EvaluateNet(before, after, quantity, net, scale, GetTolerance(source)), exchangeReason, report);
    };
    if (isThermal)
    {
        evaluate(Quantity::Energy, 0.0);
        return;
    }
    evaluate(Quantity::Mass, 0.0);
    evaluate(Quantity::LinearMomentum, source.m_LinearScale);
    evaluate(Quantity::AngularMomentum, source.m_AngularScale);
    AddInformation(source.m_Domain, source.m_OwnerId, Quantity::Energy, Term::Kinetic,
        *source.m_Before.FindEnergyTerm(Term::Kinetic), *source.m_After.FindEnergyTerm(Term::Kinetic), report);
}

void PhysicsConservationMonitor::EvaluateObservationSource(
    const Source& source, ConservationMonitorReport& report) const
{
    const auto reason = source.m_ExternalInput == MonitorExternalInput::Unmeasured && source.m_Reason == Reason::None
        ? Reason::UnmeasuredInput : source.m_Reason;
    for (const auto quantity : AllQuantities)
    {
        const auto& before = *source.m_Before.Find(quantity);
        const auto& after = *source.m_After.Find(quantity);
        if (std::ranges::find(source.m_Judged, quantity) != source.m_Judged.end())
        {
            AddJudged(MakeRow(source.m_Domain, source.m_OwnerId, quantity, Term::Total, before, after),
                EvaluateNet(source.m_Before, source.m_After, quantity, MakeZero(quantity), 0.0, source.m_Tolerance),
                reason, report);
        }
        else if (quantity != Quantity::Energy)
        {
            AddInformation(source.m_Domain, source.m_OwnerId, quantity, Term::Total, before, after, report);
        }
    }
    for (const auto term : EnergyTerms)
    {
        AddInformation(source.m_Domain, source.m_OwnerId, Quantity::Energy, term,
            *source.m_Before.FindEnergyTerm(term), *source.m_After.FindEnergyTerm(term), report);
    }
}
}
