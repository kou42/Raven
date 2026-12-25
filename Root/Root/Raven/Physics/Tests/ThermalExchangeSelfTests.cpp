#include "Raven/Physics/Tests/ThermalExchangeSelfTests.h"

#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Coupling/ThermalExchange.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Thermal/ThermalConservation.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Ledger = conservation::ConservationLedger;
using Validity = conservation::ConservationValidity;
using Error = ExchangeReportError;

constexpr conservation::ConservationTolerance Tolerance{1e-12, 1e-12};
constexpr double BodyTolerance = 2.4e-7; // floatの温度の2 ulp相当。熱容量と温度の積に掛ける。
constexpr std::uint64_t FirstOwner = 101;
constexpr std::uint64_t Producer = 301;
constexpr std::uint64_t Reservoir = 401;
constexpr float DeltaTime = 0.5f;

conservation::LedgerInterval MakeInterval()
{
    conservation::ConservationObservationStamp before;
    before.m_Context.m_Scope = {1, 2, conservation::ConservationBoundary::Open};
    before.m_Context.m_FrameId = 3;
    before.m_RunId = 4;
    before.m_Epoch = 5;
    auto after = before;
    after.m_Context.m_Tick = 1;
    after.m_Context.m_TimeSeconds = DeltaTime;
    after.m_StateGeneration = 1;
    after.m_Phase = conservation::ObservationPhase::After;
    return {before, after, 1, 1};
}

struct Recording
{
    Ledger m_Ledger{{256, 4, 4}};
    ExchangeReport m_Report;

    const conservation::LedgerQuantity* Find() const
    {
        return m_Ledger.Find(Quantity::Energy);
    }

    std::optional<double> FindOwner(std::uint64_t owner) const
    {
        const auto* pTotal = m_Ledger.FindOwner(owner, Quantity::Energy);
        if (pTotal == nullptr || pTotal->m_Actual.m_Validity != Validity::Valid)
        {
            return std::nullopt;
        }
        return std::get<double>(pTotal->m_Actual.m_Value);
    }
};

template <typename TRecord>
Recording RecordInterval(std::span<const conservation::LedgerOwner> owners, std::uint64_t substeps,
    std::uint64_t expectedStep, TRecord record)
{
    Recording recording;
    const auto interval = MakeInterval();
    const conservation::ExpectedProducer producer{Producer, expectedStep, substeps, Quantity::Energy, ThermalExchangeDefinition};
    if (recording.m_Ledger.BeginInterval(interval, owners, {&producer, 1}) == conservation::LedgerError::None)
    {
        recording.m_Report = record(ExchangeTarget{recording.m_Ledger, interval, Producer, expectedStep, Reservoir});
        recording.m_Ledger.SealInterval({&recording.m_Report.m_Completion, 1});
    }
    return recording;
}

Recording RecordBodies(const ThermalBodyExchangeLog& log, std::span<const ThermalBody> bodies, std::uint64_t expectedStep = 1)
{
    std::vector<conservation::LedgerOwner> owners;
    std::vector<ThermalBodyExchangeOwner> selected;
    for (std::size_t i = 0; i < bodies.size(); ++i)
    {
        owners.push_back({FirstOwner + i, 1});
        selected.push_back({&bodies[i], FirstOwner + i, 1});
    }
    return RecordInterval(owners, log.m_Substeps, expectedStep, [&](const ExchangeTarget& target)
    {
        return RecordThermalBodyExchange(log, selected, target);
    });
}

Recording RecordGrid(const GridThermalExchangeLog& log, std::uint64_t substeps, std::uint64_t expectedStep = 1)
{
    const conservation::LedgerOwner owner{FirstOwner, 1};
    return RecordInterval({&owner, 1}, substeps, expectedStep, [&](const ExchangeTarget& target)
    {
        return RecordGridThermalExchange(log, owner, target);
    });
}

bool Near(std::optional<double> actual, double reference, double tolerance)
{
    return actual.has_value() && std::isfinite(*actual) && std::abs(*actual - reference) <= tolerance;
}

double GridTolerance(double energy)
{
    return Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(energy);
}

ThermalBody MakeBody(float temperature, float heatCapacity)
{
    ThermalBody body;
    body.Temperature = temperature;
    body.Mass = 1.0f;
    body.Material.SpecificHeatCapacity = heatCapacity;
    return body;
}

double GetTolerance(const ThermalBody& body, std::size_t substeps)
{
    return BodyTolerance * body.GetHeatCapacity() * std::max(body.Temperature, 1.0f) * static_cast<double>(substeps);
}

// 交換記録とは別に、PSI06Cの観測で状態量を求める。
double ObserveBody(const ThermalBody& body)
{
    conservation::ConservationCollector collector(1);
    const ThermalBodySource source{{1, 1, 1, 1, 1}, body};
    const auto result = ObserveThermalEnergy({1, 0.0, {}, {&source, 1}}, MakeInterval().m_Before, collector);
    return std::get<double>(result.m_Snapshot.FindEnergyTerm(conservation::EnergyTerm::Thermal)->m_Value);
}

bool TestBodyPair()
{
    ThermalBodyExchangeLog log(128, 256);
    std::array bodies{MakeBody(400.0f, 50.0f), MakeBody(300.0f, 100.0f)};
    ThermalWorld world;
    world.SetExchangeLog(&log);
    const bool isRegistered = world.RegisterBody(bodies[0]) && world.RegisterBody(bodies[1])
        && world.RegisterContact({&bodies[0], &bodies[1], 2.0f});
    world.Step(DeltaTime);
    const auto single = RecordBodies(log, bodies);
    const auto* pSingle = single.Find();
    // 1 substepの熱量は G ΔT dt = 2 × 100 × 0.5 J。
    const bool isSinglePassed = pSingle != nullptr && single.m_Report.m_Error == Error::None && log.m_Substeps == 1
        && Near(single.FindOwner(FirstOwner), -100.0, GetTolerance(bodies[0], 1))
        && Near(single.FindOwner(FirstOwner + 1), 100.0, GetTolerance(bodies[1], 1))
        && pSingle->m_InternalMismatch <= GetTolerance(bodies[0], 1) + GetTolerance(bodies[1], 1);

    // 3物体と環境の間で、複数の境界と相転移を同時に扱う。記録の有無で結果は変わらない。
    const auto run = [](std::array<ThermalBody, 3>& network, ThermalBodyExchangeLog* pLog)
    {
        ThermalWorld networkWorld;
        networkWorld.SetExchangeLog(pLog);
        bool hasRegistered = true;
        for (auto& body : network)
        {
            hasRegistered = networkWorld.RegisterBody(body) && hasRegistered;
        }
        hasRegistered = networkWorld.RegisterContact({&network[0], &network[1], 300.0f})
            && networkWorld.RegisterContact({&network[1], &network[2], 200.0f})
            && networkWorld.RegisterEnvironmentContact({&network[0], 500.0f, 10.0f, 5.0f})
            && networkWorld.RegisterRadiationContact({&network[0], 800.0f, 0.9f, 0.1f}) && hasRegistered;
        networkWorld.Step(DeltaTime);
        return hasRegistered;
    };
    std::array<ThermalBody, 3> logged{MakeBody(400.0f, 50.0f), MakeBody(300.0f, 100.0f), MakeBody(270.0f, 80.0f)};
    logged[2].LatentHeatOfFusion = 20000.0f;
    auto plain = logged;
    const auto initial = logged;
    ThermalBodyExchangeLog networkLog(256, 256);
    if (run(logged, &networkLog) == false || run(plain, nullptr) == false)
    {
        return false;
    }
    const auto recording = RecordBodies(networkLog, logged);
    const auto* pEnergy = recording.Find();
    if (pEnergy == nullptr || recording.m_Report.m_Error != Error::None)
    {
        return false;
    }
    bool isNetworkPassed = networkLog.m_Substeps > 1 && logged[2].MeltFraction > 0.0f && logged[2].MeltFraction < 1.0f;
    double tolerance = 0.0;
    double change = 0.0;
    for (std::size_t i = 0; i < logged.size(); ++i)
    {
        const double expected = ObserveBody(logged[i]) - ObserveBody(initial[i]);
        const double bodyTolerance = GetTolerance(logged[i], networkLog.m_Substeps)
            + BodyTolerance * logged[i].GetLatentHeatCapacity() * static_cast<double>(networkLog.m_Substeps);
        tolerance += 2.0 * bodyTolerance;
        change += expected;
        isNetworkPassed = isNetworkPassed && Near(recording.FindOwner(FirstOwner + i), expected, bodyTolerance)
            && logged[i].Temperature == plain[i].Temperature && logged[i].MeltFraction == plain[i].MeltFraction;
    }
    std::cout << "[ThermalExchange] network substeps=" << networkLog.m_Substeps
        << " mismatch=" << pEnergy->m_InternalMismatch << " gross=" << pEnergy->m_InternalGross << '\n';
    return isRegistered && isSinglePassed && isNetworkPassed && pEnergy->m_InternalMismatch <= tolerance
        && pEnergy->m_ExternalNet.m_Validity == Validity::Valid
        && Near(std::get<double>(pEnergy->m_ExternalNet.m_Value), change, tolerance);
}

std::optional<GridThermalCoupling> MakeGrid(const DenseSDFGrid& grid)
{
    const std::vector<double> initial(grid.GetVoxelCount(), 300.0);
    auto field = GridTemperatureField::Create(grid, 2.0, 0.05, initial);
    if (field.has_value() == false)
    {
        return std::nullopt;
    }
    return GridThermalCoupling(std::move(*field));
}

const DenseSDFGrid TargetGrid{{0.5f, 0.5f, 0.0f}, {0.5f, 0.5f, 1.0f}, {4, 4, 2}};

// 全体の発熱は (2 + 4 + 6 + 8) W/m³ × 2 m³ = 40 W。温度Gridと重なる範囲では27 W。
std::shared_ptr<ElectromagneticPotentialResult> MakeJouleSource()
{
    auto source = std::make_shared<ElectromagneticPotentialResult>();
    source->Grid = {{}, {1.0f, 1.0f, 2.0f}, {2, 2, 1}};
    source->JouleHeat = {2.0, 4.0, 6.0, 8.0};
    return source;
}

bool TestJouleHeat()
{
    constexpr std::uint32_t Substeps = 4;
    const auto run = [](GridThermalExchangeLog* pLog)
    {
        auto coupling = MakeGrid(TargetGrid);
        if (coupling.has_value() && coupling->SetJouleHeating(MakeJouleSource()))
        {
            coupling->SetExchangeLog(pLog);
            coupling->StepScheduled(DeltaTime, Substeps, {1, DeltaTime});
        }
        return coupling;
    };
    GridThermalExchangeLog log(16);
    const auto logged = run(&log);
    const auto plain = run(nullptr);
    if (logged.has_value() == false || plain.has_value() == false || log.GetSamples().size() != Substeps)
    {
        return false;
    }
    double supplied = 0.0;
    for (const auto& sample : log.GetSamples())
    {
        supplied += sample.m_JouleSupplied;
    }
    const auto recording = RecordGrid(log, Substeps);
    const double energy = logged->GetField().GetTotalEnergy();
    std::cout << "[ThermalExchange] joule supplied=" << supplied << " accepted="
        << recording.FindOwner(FirstOwner).value_or(-1.0) << '\n';
    return Near(supplied, 40.0 * DeltaTime, GridTolerance(energy))
        && Near(recording.FindOwner(FirstOwner), 27.0 * DeltaTime, Substeps * GridTolerance(energy))
        && recording.m_Report.m_Records == Substeps && recording.Find()->m_Coverage == conservation::Coverage::Complete
        && Near(std::get<double>(recording.Find()->m_Source.m_Value), 27.0 * DeltaTime, Substeps * GridTolerance(energy))
        && std::ranges::equal(logged->GetField().GetTemperatures(), plain->GetField().GetTemperatures());
}

bool TestOutsideHeat()
{
    // 領域外の熱源は格子に入らない。複数の熱源は、合計が温度の変化と一致するので個別に採用できる。
    constexpr std::uint32_t Substeps = 2;
    auto coupling = MakeGrid(TargetGrid);
    if (coupling.has_value() == false)
    {
        return false;
    }
    const std::array particles{GridHeatParticle{TargetGrid.GetCellCenter(1, 1, 1), 6.0},
        GridHeatParticle{{100.0f, 0.0f, 0.0f}, 10.0}};
    const std::vector<double> fuel(TargetGrid.GetVoxelCount(), 1.0);
    GridThermalExchangeLog log(8);
    coupling->SetExchangeLog(&log);
    coupling->SetParticles(particles);
    if (coupling->SetJouleHeating(MakeJouleSource()) == false
        || coupling->SetCombustion({100.0, 0.125, 8.0}, fuel) == false)
    {
        return false;
    }
    const double before = coupling->GetField().GetTotalEnergy();
    coupling->Step(DeltaTime);
    coupling->StepScheduled(DeltaTime, Substeps, {1, DeltaTime});
    const double change = coupling->GetField().GetTotalEnergy() - before;
    const auto recording = RecordGrid(log, Substeps, 2);
    // 燃焼は 0.125 kg/(m³ s) × 8 J/kg × 8 m³ = 8 W。
    const double expected = (27.0 + 8.0 + 6.0) * DeltaTime;
    const auto& sample = log.GetSamples()[0];
    const bool isGridPassed = recording.m_Report.m_Records == 3 * Substeps
        && Near(recording.FindOwner(FirstOwner), expected, Substeps * GridTolerance(before + change))
        && Near(change, 2.0 * expected, 2.0 * Substeps * GridTolerance(before + change))
        && Near(sample.m_ParticleSupplied, 16.0 * DeltaTime / Substeps, Tolerance.m_Absolute)
        && Near(sample.m_ParticleAccepted, 6.0 * DeltaTime / Substeps, Tolerance.m_Absolute);

    // 選択していない物体は、環境と同じく系の外側になる。
    ThermalBodyExchangeLog bodyLog(8, 8);
    std::array bodies{MakeBody(400.0f, 50.0f), MakeBody(300.0f, 100.0f)};
    ThermalWorld world;
    world.SetExchangeLog(&bodyLog);
    world.RegisterBody(bodies[0]);
    world.RegisterBody(bodies[1]);
    world.RegisterContact({&bodies[0], &bodies[1], 2.0f});
    world.RegisterEnvironmentContact({&bodies[1], 280.0f, 1.0f, 1.0f});
    world.Step(DeltaTime);
    const auto partial = RecordBodies(bodyLog, std::span(bodies).first(1));
    const auto* pPartial = partial.Find();
    return isGridPassed && pPartial != nullptr && partial.m_Report.m_Records == 1 && pPartial->m_InternalGross == 0.0
        && Near(std::get<double>(pPartial->m_ExternalNet.m_Value), -100.0, GetTolerance(bodies[0], 1));
}

bool TestFailedAndStale()
{
    // 2回目のsubstepで失敗した計算は温度へ反映されない。成功した1回目の熱も記録しない。
    const DenseSDFGrid grid{{}, {1.0f, 1.0f, 1.0f}, {1, 1, 1}};
    const std::array initial{300.0};
    auto field = GridTemperatureField::Create(grid, 1.0, 0.0, initial);
    if (field.has_value() == false)
    {
        return false;
    }
    GridThermalCoupling coupling(std::move(*field));
    GridThermalExchangeLog log(4);
    coupling.SetExchangeLog(&log);
    auto source = std::make_shared<ElectromagneticPotentialResult>();
    source->Grid = grid;
    source->JouleHeat = {0.75 * (std::numeric_limits<float>::max)()};
    if (coupling.SetJouleHeating(source) == false)
    {
        return false;
    }
    coupling.StepScheduled(2.0f, 2, {1, 2.0});
    const auto failed = RecordGrid(log, 2);
    const bool isFailurePassed = coupling.GetLastStatus() == GridThermalStepStatus::InvalidInput
        && log.GetSamples().empty() && failed.m_Report.m_Error == Error::IncompleteStep
        && failed.m_Report.m_Records == 0 && failed.Find()->m_Coverage != conservation::Coverage::Complete;

    auto valid = std::make_shared<ElectromagneticPotentialResult>();
    valid->Grid = grid;
    valid->JouleHeat = {3.0};
    if (coupling.SetJouleHeating(valid) == false)
    {
        return false;
    }
    coupling.StepScheduled(2.0f, 2, {1, 2.0});
    // 適用済みのtickをもう一度要求しても、同じ熱を新しいstepとして数えない。
    coupling.StepScheduled(2.0f, 2, {1, 2.0});
    const auto retried = RecordGrid(log, 2, 2);
    const bool isRetryPassed = log.GetStep() == 2 && Near(retried.FindOwner(FirstOwner), 6.0, 2.0 * GridTolerance(306.0))
        && RecordGrid(log, 2, 3).m_Report.m_Error == Error::StaleStep;

    // 0 Kで止まると、境界ごとの熱量の合計が実際の変化と一致しない。内訳は推定しない。
    ThermalBodyExchangeLog bodyLog(4, 4);
    std::array body{MakeBody(10.0f, 50.0f)};
    ThermalWorld world;
    world.SetExchangeLog(&bodyLog);
    world.SetMaximumSubsteps(1);
    world.RegisterBody(body[0]);
    world.RegisterEnvironmentContact({&body[0], 0.0f, 100.0f, 10.0f});
    world.RegisterEnvironmentContact({&body[0], 0.0f, 100.0f, 10.0f});
    world.Step(DeltaTime);
    const auto clamped = RecordBodies(bodyLog, body);
    const bool isMissing = body[0].Temperature == 0.0f && clamped.m_Report.m_Records == 2
        && clamped.FindOwner(FirstOwner).has_value() == false;

    // 境界のないstepは、交換がなかったことを確認済みとして完了する。
    world.Clear();
    world.Step(DeltaTime);
    const auto idle = RecordBodies(bodyLog, body, 2);
    const bool isIdlePassed = idle.m_Report.m_Error == Error::None && idle.m_Report.m_Records == 0
        && idle.Find()->m_Coverage == conservation::Coverage::Complete
        && RecordBodies(bodyLog, body, 1).m_Report.m_Error == Error::StaleStep;

    ThermalBodyExchangeLog small(1, 1);
    std::array pair{MakeBody(400.0f, 50.0f), MakeBody(300.0f, 100.0f)};
    ThermalWorld smallWorld;
    smallWorld.SetExchangeLog(&small);
    smallWorld.RegisterBody(pair[0]);
    smallWorld.RegisterBody(pair[1]);
    smallWorld.RegisterContact({&pair[0], &pair[1], 2.0f});
    smallWorld.Step(DeltaTime);
    return isFailurePassed && isRetryPassed && isMissing && isIdlePassed
        && RecordBodies(small, pair).m_Report.m_Error == Error::CapacityExceeded;
}
}

bool RunThermalExchangeSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Thermal exchange self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestBodyPair(), "X-TH01 body pair");
    check(TestJouleHeat(), "X-TH02 joule heat");
    check(TestOutsideHeat(), "X-TH03 outside heat");
    check(TestFailedAndStale(), "X-TH04 failed and stale");
    if (hasPassed)
    {
        std::cout << "Thermal exchange self-tests passed (X-TH01 through X-TH04).\n";
    }
    return hasPassed;
}
}
