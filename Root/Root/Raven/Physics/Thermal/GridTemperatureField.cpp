#include "Raven/Physics/Thermal/GridTemperatureField.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace Raven::ph
{
namespace
{
bool Nonnegative(double value)
{
    return std::isfinite(value) && value >= 0.0;
}
}

bool AdvanceAMRThermalConduction1D(numerical::AMRHierarchy1D& temperature, double volumetricHeatCapacity,
    double conductivity, double dt)
{
    if (Nonnegative(volumetricHeatCapacity) == false || volumetricHeatCapacity == 0.0 ||
        Nonnegative(conductivity) == false)
    {
        return false;
    }
    for (const auto& level : temperature.GetLevels())
    {
        if (std::ranges::all_of(level.m_Values, Nonnegative) == false)
        {
            return false;
        }
    }

    // 一様な容積熱容量で熱収支を割ると、温度は熱拡散率 k / C_v で進む。
    return temperature.Advance(conductivity / volumetricHeatCapacity, dt).has_value();
}

std::optional<GridTemperatureField> GridTemperatureField::Create(const DenseSDFGrid& grid,
    double volumetricHeatCapacity, double conductivity, std::span<const double> temperatureKelvin)
{
    const auto count = grid.GetVoxelCount();
    const double volume = static_cast<double>(grid.Spacing.x) * grid.Spacing.y * grid.Spacing.z;
    const double capacity = volume * volumetricHeatCapacity;
    if (count == 0 || count != temperatureKelvin.size() || Nonnegative(capacity) == false || capacity == 0.0 ||
        Nonnegative(conductivity) == false)
    {
        return std::nullopt;
    }
    for (const double temperature : temperatureKelvin)
    {
        if (Nonnegative(temperature) == false || temperature > std::numeric_limits<float>::max() ||
            std::isfinite(temperature * capacity) == false)
        {
            return std::nullopt;
        }
    }

    GridTemperatureField field;
    field.m_Grid = grid;
    field.m_Geometry = grid.TryGetNumericalGeometry();
    if (field.m_Geometry.has_value())
    {
        field.m_CellLayout = numerical::GridLayout::Create(*field.m_Geometry, numerical::GridPlacement::CellCentered);
    }
    field.m_CellVolume = volume;
    field.m_CellHeatCapacity = capacity;
    field.m_Conductivity = conductivity;
    field.m_Temperature.assign(temperatureKelvin.begin(), temperatureKelvin.end());
    return field;
}

std::optional<std::size_t> GridTemperatureField::FindCell(const math::Vec3& position) const
{
    if (m_Temperature.empty())
    {
        return std::nullopt;
    }
    if (m_CellLayout.has_value())
    {
        const auto gridPosition = m_Geometry->WorldToGrid({ position.x, position.y, position.z });
        const auto& extent = m_CellLayout->GetExtent();
        numerical::GridIndex cell{};
        for (std::size_t axis = 0; axis < cell.size(); ++axis)
        {
            // 既存の熱場と同じ逆変換・切り捨てを使い、境界上の粒子熱源の所属を維持する。
            if (Nonnegative(gridPosition[axis]) == false || gridPosition[axis] >= extent[axis])
            {
                return std::nullopt;
            }
            cell[axis] = static_cast<std::uint32_t>(gridPosition[axis]);
        }
        return m_CellLayout->FindIndex(cell);
    }

    // 端のセル中心を数値格子で区別できない既存格子でも、従来の熱場の参照を維持する。
    std::size_t index = 0;
    std::size_t stride = 1;
    for (int axis = 0; axis < 3; ++axis)
    {
        const double cell = (static_cast<double>(position[axis]) - m_Grid.Origin[axis]) / m_Grid.Spacing[axis];
        if (Nonnegative(cell) == false || cell >= m_Grid.Size[axis])
        {
            return std::nullopt;
        }
        index += static_cast<std::size_t>(cell) * stride;
        stride *= m_Grid.Size[axis];
    }
    return index;
}

float GridTemperatureField::Evaluate(const math::Vec3& position) const
{
    const auto index = FindCell(position);
    return index.has_value() ? static_cast<float>(m_Temperature[*index]) : 0.0f;
}

float GridTemperatureField::EvaluateInfluence(const math::Vec3& position) const
{
    return FindCell(position).has_value() ? 1.0f : 0.0f;
}

const DenseSDFGrid& GridTemperatureField::GetGrid() const { return m_Grid; }
std::span<const double> GridTemperatureField::GetTemperatures() const { return m_Temperature; }
double GridTemperatureField::GetTotalEnergy() const
{
    return std::accumulate(m_Temperature.begin(), m_Temperature.end(), 0.0) * m_CellHeatCapacity;
}

GridHeatStatus GridTemperatureField::Step(double dt, std::span<const math::Vec3> positiveFaceVelocity,
    std::span<const double> heatDensity, std::span<const GridHeatParticle> particles)
{
    const std::size_t count = m_Temperature.size();
    if (count == 0 || Nonnegative(dt) == false || dt == 0.0 ||
        (positiveFaceVelocity.empty() == false && positiveFaceVelocity.size() != count) ||
        (heatDensity.empty() == false && heatDensity.size() != count))
    {
        return GridHeatStatus::InvalidInput;
    }

    const numerical::GridIndex extent{ m_Grid.Size[0], m_Grid.Size[1], m_Grid.Size[2] };
    const numerical::GridPosition spacing{ m_Grid.Spacing.x, m_Grid.Spacing.y, m_Grid.Spacing.z };
    numerical::GridPosition diffusion{};
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] > 1)
        {
            // 面の熱コンダクタンスをセル熱容量で割り、1ステップの無次元係数にする。
            const double width = spacing[axis];
            diffusion[axis] = dt * (m_Conductivity * (m_CellVolume / width)) / (width * m_CellHeatCapacity);
        }
    }
    auto transport = numerical::ComputeClosedGridTransport(extent, spacing, dt, diffusion, m_Temperature,
        positiveFaceVelocity);
    if (transport.m_Status == numerical::GridTransportStatus::UnstableStep)
    {
        return GridHeatStatus::UnstableStep;
    }
    if (transport.m_Status != numerical::GridTransportStatus::Advanced)
    {
        return GridHeatStatus::InvalidInput;
    }

    auto& change = transport.m_Change;
    for (std::size_t cell = 0; cell < heatDensity.size(); ++cell)
    {
        if (Nonnegative(heatDensity[cell]) == false)
        {
            return GridHeatStatus::InvalidInput;
        }
        change[cell] += dt * heatDensity[cell] * (m_CellVolume / m_CellHeatCapacity);
    }

    for (const auto& particle : particles)
    {
        if (Nonnegative(particle.Watts) == false)
        {
            return GridHeatStatus::InvalidInput;
        }
        const auto cell = FindCell(particle.Position);
        if (cell.has_value())
        {
            change[*cell] += dt * particle.Watts / m_CellHeatCapacity;
        }
    }
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        change[cell] += m_Temperature[cell];
        // 差し引きの丸め誤差だけで絶対零度を下回ることを防ぐ。
        if (change[cell] < 0.0 && change[cell] >= -4.0 * std::numeric_limits<double>::epsilon() * m_Temperature[cell])
        {
            change[cell] = 0.0;
        }
        if (Nonnegative(change[cell]) == false || change[cell] > std::numeric_limits<float>::max() ||
            std::isfinite(change[cell] * m_CellHeatCapacity) == false)
        {
            return GridHeatStatus::InvalidInput;
        }
    }
    m_Temperature.swap(change);
    return GridHeatStatus::Advanced;
}

bool GridCombustionModel::Predict(std::span<const double> temperature, std::span<const double> fuel,
    double dt, std::vector<double>& remainingFuel, std::vector<double>& heatDensity) const
{
    if (&remainingFuel == &heatDensity || temperature.size() != fuel.size() || Nonnegative(dt) == false ||
        dt == 0.0 || Nonnegative(IgnitionKelvin) == false || Nonnegative(ConsumptionPerSecond) == false ||
        Nonnegative(HeatPerMass) == false)
    {
        return false;
    }
    std::vector<double> remaining(fuel.size());
    std::vector<double> heat(fuel.size());
    for (std::size_t cell = 0; cell < fuel.size(); ++cell)
    {
        if (Nonnegative(fuel[cell]) == false || Nonnegative(temperature[cell]) == false)
        {
            return false;
        }
        const double consumed = temperature[cell] >= IgnitionKelvin
            ? std::min(fuel[cell], dt * ConsumptionPerSecond) : 0.0;
        remaining[cell] = fuel[cell] - consumed;
        heat[cell] = (consumed / dt) * HeatPerMass;
        if (Nonnegative(heat[cell]) == false)
        {
            return false;
        }
    }
    remainingFuel = std::move(remaining);
    heatDensity = std::move(heat);
    return true;
}

} // namespace Raven::ph
