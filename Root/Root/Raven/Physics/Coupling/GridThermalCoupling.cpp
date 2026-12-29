#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Coupling/ConservativeGridTransfer.h"
#include "Raven/Physics/Coupling/ThermalExchange.h"

#include "Raven/Math/MathNumeric.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Fluid/GPUGridFluid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph
{
namespace
{
bool SameGrid(const DenseSDFGrid& left, const DenseSDFGrid& right)
{
    return left.Origin == right.Origin && left.Spacing == right.Spacing && left.Size == right.Size;
}

double IntegrateDensity(const DenseSDFGrid& grid, std::span<const double> density)
{
    const double cellVolume = static_cast<double>(grid.Spacing.x) * grid.Spacing.y * grid.Spacing.z;
    return math::NeumaierSum(density) * cellVolume;
}
}

GridThermalCoupling::GridThermalCoupling(GridTemperatureField field) : m_Field(std::move(field))
{
}

std::size_t GridThermalCoupling::RuntimeState::GetAllocatedBytes() const
{
    return (m_Temperature.capacity() + m_JouleHeat.capacity() + m_Fuel.capacity()) * sizeof(double)
        + m_Particles.capacity() * sizeof(GridHeatParticle);
}

void GridThermalCoupling::CaptureRuntimeState(RuntimeState& state) const
{
    const auto temperatures = m_Field.GetTemperatures();
    state.m_Temperature.assign(temperatures.begin(), temperatures.end());
    // m_JouleHeatはm_Jouleと格子だけで決まるため、同じ熱源なら前回の写しを使います。
    if (state.m_Joule != m_Joule || state.m_JouleHeat.size() != m_JouleHeat.size())
    {
        state.m_JouleHeat = m_JouleHeat;
        state.m_Joule = m_Joule;
    }
    state.m_JouleGeneration = m_JouleGeneration;
    state.m_CPUVelocityGeneration = m_CPUVelocityGeneration;
    state.m_CPUVelocity = m_CPUVelocity;
    state.m_Particles = m_Particles;
    state.m_Combustion = m_Combustion;
    state.m_Fuel = m_Fuel;
    state.m_LastStatus = m_LastStatus;
    state.m_LastExchange = m_LastExchange;
    state.m_LastScheduledCommit = m_LastScheduledCommit;
}

void GridThermalCoupling::RestoreRuntimeState(RuntimeState& state) noexcept
{
    m_Field.SwapTemperatures(state.m_Temperature);
    m_Joule.swap(state.m_Joule);
    m_JouleHeat.swap(state.m_JouleHeat);
    m_JouleGeneration = state.m_JouleGeneration;
    m_CPUVelocityGeneration = state.m_CPUVelocityGeneration;
    m_CPUVelocity.swap(state.m_CPUVelocity);
    m_Particles.swap(state.m_Particles);
    m_Combustion = state.m_Combustion;
    m_Fuel.swap(state.m_Fuel);
    m_LastStatus = state.m_LastStatus;
    m_LastExchange = state.m_LastExchange;
    m_LastScheduledCommit = state.m_LastScheduledCommit;
}

bool GridThermalCoupling::SetJouleHeating(std::shared_ptr<const ElectromagneticPotentialResult> result)
{
    if (result == m_Joule)
    {
        return true;
    }
    std::vector<double> heat;
    if (result != nullptr)
    {
        // スナップショットが変わったときだけ W/m³ を保存型転送する。失敗時は旧入力を保持する。
        auto mapped = TransferGridDensity(result->Grid, result->JouleHeat, m_Field.GetGrid());
        if (mapped.has_value() == false || std::any_of(result->JouleHeat.begin(), result->JouleHeat.end(),
            [](double density) { return density < 0.0; }))
        {
            return false;
        }
        heat = std::move(*mapped);
    }
    m_Joule = std::move(result);
    m_JouleHeat = std::move(heat);
    ++m_JouleGeneration;
    return true;
}

void GridThermalCoupling::SetFluidVelocity(std::shared_ptr<const VectorField> field)
{
    m_CPUVelocity = std::move(field);
    ++m_CPUVelocityGeneration;
    m_GPUFluid.reset();
    m_UseGPU = false;
}

void GridThermalCoupling::SetGPUFluid(const std::shared_ptr<GPUGridFluid>& fluid)
{
    m_GPUFluid = fluid;
    m_CPUVelocity.reset();
    m_UseGPU = fluid != nullptr;
}

void GridThermalCoupling::SetParticles(std::span<const GridHeatParticle> particles)
{
    m_Particles.assign(particles.begin(), particles.end());
}

bool GridThermalCoupling::SetCombustion(GridCombustionModel model, std::span<const double> fuelDensity)
{
    std::vector<double> remaining;
    std::vector<double> heat;
    if (model.Predict(m_Field.GetTemperatures(), fuelDensity, 1.0, remaining, heat) == false)
    {
        return false;
    }
    m_Fuel = std::vector<double>(fuelDensity.begin(), fuelDensity.end());
    m_Combustion = model;
    return true;
}

void GridThermalCoupling::Step(float fixedDeltaTime)
{
    Advance(fixedDeltaTime, 1, std::nullopt);
}

void GridThermalCoupling::StepScheduled(float fixedDeltaTime, std::uint32_t substeps, GridThermalWorldStamp stamp)
{
    if (m_LastScheduledCommit.has_value() && stamp.m_Tick <= m_LastScheduledCommit->m_Tick)
    {
        return;
    }
    Advance(fixedDeltaTime, substeps, stamp);
}

void GridThermalCoupling::ResetScheduledClock()
{
    m_LastScheduledCommit.reset();
    m_LastExchange.m_World.reset();
}

void GridThermalCoupling::SetExchangeLog(GridThermalExchangeLog* pLog)
{
    m_pExchangeLog = pLog;
}

GridHeatSample GridThermalCoupling::MeasureSupply(double dt, double energyBefore,
    std::span<const double> combustionHeat) const
{
    GridHeatSample sample;
    sample.m_EnergyBefore = energyBefore;
    if (m_Joule != nullptr)
    {
        // 転送前後のGridでそれぞれ積分し、温度Gridの外にあって渡らなかった熱を差として残す。
        sample.m_JouleSupplied = dt * IntegrateDensity(m_Joule->Grid, m_Joule->JouleHeat);
        sample.m_JouleAccepted = dt * IntegrateDensity(m_Field.GetGrid(), m_JouleHeat);
    }
    sample.m_Combustion = dt * IntegrateDensity(m_Field.GetGrid(), combustionHeat);
    for (const auto& particle : m_Particles)
    {
        const double heat = dt * particle.Watts;
        sample.m_ParticleSupplied += heat;
        sample.m_ParticleAccepted += m_Field.FindCell(particle.Position).has_value() ? heat : 0.0;
    }
    return sample;
}

void GridThermalCoupling::Advance(float fixedDeltaTime, std::uint32_t substeps, std::optional<GridThermalWorldStamp> stamp)
{
    m_LastStatus = GridThermalStepStatus::InvalidInput;
    if (m_pExchangeLog != nullptr)
    {
        m_pExchangeLog->BeginStep();
    }
    const double nextTime = m_LastExchange.m_ThermalTimeSeconds + fixedDeltaTime;
    if (substeps == 0 || std::isfinite(fixedDeltaTime) == false || fixedDeltaTime <= 0.0f ||
        std::isfinite(nextTime) == false || nextTime <= m_LastExchange.m_ThermalTimeSeconds ||
        (stamp.has_value() && (stamp->m_Tick == 0 || std::isfinite(stamp->m_EndTimeSeconds) == false ||
            stamp->m_EndTimeSeconds <= 0.0 || (m_LastScheduledCommit.has_value() &&
                stamp->m_EndTimeSeconds <= m_LastScheduledCommit->m_EndTimeSeconds))))
    {
        return;
    }
    const auto& grid = m_Field.GetGrid();
    const auto count = m_Field.GetTemperatures().size();
    std::span<const math::Vec3> gpuVelocity;
    std::uint64_t generation = m_CPUVelocity != nullptr ? m_CPUVelocityGeneration : 0;
    const auto gpu = m_GPUFluid.lock();
    if (m_UseGPU)
    {
        if (gpu == nullptr || SameGrid(gpu->GetVelocityGrid(), grid) == false ||
            gpu->UpdateVelocityReadback() == false)
        {
            return;
        }
        gpuVelocity = gpu->GetCompletedVelocities();
        if (gpuVelocity.empty())
        {
            m_LastStatus = GridThermalStepStatus::WaitingForVelocity;
            return;
        }
        if (gpuVelocity.size() != count)
        {
            return;
        }
        generation = gpu->GetCompletedVelocityGeneration();
    }

    std::vector<math::Vec3> faces;
    if (gpuVelocity.empty() == false || m_CPUVelocity != nullptr)
    {
        faces.resize(count);
        const std::array<std::size_t, 3> stride{ 1, grid.Size[0],
            static_cast<std::size_t>(grid.Size[0]) * grid.Size[1] };
        for (std::size_t cell = 0; cell < count; ++cell)
        {
            const std::array coordinate{
                static_cast<std::uint32_t>(cell % grid.Size[0]),
                static_cast<std::uint32_t>((cell / stride[1]) % grid.Size[1]),
                static_cast<std::uint32_t>(cell / stride[2])
            };
            for (int axis = 0; axis < 3; ++axis)
            {
                if (coordinate[axis] + 1 == grid.Size[axis])
                {
                    continue;
                }
                if (m_CPUVelocity != nullptr)
                {
                    auto face = grid.GetCellCenter(coordinate[0], coordinate[1], coordinate[2]);
                    face[axis] += 0.5f * grid.Spacing[axis];
                    faces[cell][axis] = m_CPUVelocity->Evaluate(face)[axis];
                }
                else
                {
                    faces[cell][axis] = 0.5f * gpuVelocity[cell][axis] +
                        0.5f * gpuVelocity[cell + stride[axis]][axis];
                }
            }
        }
    }

    // サブステップ途中で失敗しても、温度と燃料は元の tick に留める。
    auto field = m_Field;
    auto fuel = m_Fuel;
    std::vector<double> remaining;
    std::vector<double> reactionHeat;
    std::vector<GridHeatSample> exchange;
    const double dt = static_cast<double>(fixedDeltaTime) / substeps;
    for (std::uint32_t step = 0; step < substeps; ++step)
    {
        std::span<const double> heat = m_JouleHeat;
        GridHeatSample sample;
        if (m_Combustion.has_value())
        {
            if (m_Combustion->Predict(field.GetTemperatures(), fuel, dt, remaining, reactionHeat) == false)
            {
                return;
            }
            if (m_pExchangeLog != nullptr)
            {
                sample = MeasureSupply(dt, field.GetTotalEnergy(), reactionHeat);
            }
            for (std::size_t cell = 0; cell < heat.size(); ++cell)
            {
                reactionHeat[cell] += heat[cell];
            }
            heat = reactionHeat;
        }
        else if (m_pExchangeLog != nullptr)
        {
            sample = MeasureSupply(dt, field.GetTotalEnergy(), {});
        }
        const auto status = field.Step(dt, faces, heat, m_Particles);
        if (status != GridHeatStatus::Advanced)
        {
            if (status == GridHeatStatus::UnstableStep)
            {
                m_LastStatus = GridThermalStepStatus::UnstableStep;
            }
            return;
        }
        if (m_Combustion.has_value())
        {
            fuel.swap(remaining);
        }
        if (m_pExchangeLog != nullptr)
        {
            sample.m_EnergyAfter = field.GetTotalEnergy();
            exchange.push_back(sample);
        }
    }

    m_Field = std::move(field);
    m_Fuel = std::move(fuel);
    const auto velocitySource = m_UseGPU ? GridThermalVelocitySource::GPUGrid :
        (m_CPUVelocity != nullptr ? GridThermalVelocitySource::CPUField : GridThermalVelocitySource::None);
    m_LastExchange = { stamp, nextTime, m_LastExchange.m_TemperatureGeneration + 1, m_JouleGeneration,
        generation, velocitySource };
    if (stamp.has_value())
    {
        m_LastScheduledCommit = stamp;
    }
    m_LastStatus = GridThermalStepStatus::Advanced;
    if (m_pExchangeLog != nullptr)
    {
        // 途中のsubstepで失敗した計算は温度へ反映されないため、確定後にまとめて渡す。
        for (const auto& sample : exchange)
        {
            m_pExchangeLog->Record(sample);
        }
        m_pExchangeLog->CompleteStep();
    }
}

std::optional<math::Vec3> GridThermalCoupling::SampleBuoyancyAcceleration(const math::Vec3& position,
    const math::Vec3& gravity, double referenceTemperature, double expansionCoefficient) const
{
    const auto cell = m_Field.FindCell(position);
    if (cell.has_value() == false || std::isfinite(referenceTemperature) == false || referenceTemperature < 0.0 ||
        std::isfinite(expansionCoefficient) == false || expansionCoefficient < 0.0)
    {
        return std::nullopt;
    }
    const double scale = -expansionCoefficient * (m_Field.GetTemperatures()[*cell] - referenceTemperature);
    math::Vec3 result{};
    for (int axis = 0; axis < 3; ++axis)
    {
        const double value = gravity[axis] * scale;
        if (std::isfinite(value) == false || std::abs(value) > (std::numeric_limits<float>::max)())
        {
            return std::nullopt;
        }
        result[axis] = static_cast<float>(value);
    }
    return result;
}

TemperatureField& GridThermalCoupling::GetEnvironmentField() { return m_Field; }
const GridTemperatureField& GridThermalCoupling::GetField() const { return m_Field; }
std::span<const double> GridThermalCoupling::GetFuelDensity() const { return m_Fuel; }
GridThermalStepStatus GridThermalCoupling::GetLastStatus() const { return m_LastStatus; }
std::uint64_t GridThermalCoupling::GetUsedVelocityGeneration() const
{
    return m_LastExchange.m_VelocitySource == GridThermalVelocitySource::GPUGrid ? m_LastExchange.m_VelocityGeneration : 0;
}
const GridThermalExchange& GridThermalCoupling::GetLastExchange() const { return m_LastExchange; }

} // namespace Raven::ph
