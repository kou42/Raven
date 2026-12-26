#include "Raven/Physics/Numerical/NumericalConservation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace Raven::ph::numerical
{
namespace
{
using ConservationValidity = conservation::ConservationValidity;
using ConservationVerdict = conservation::ConservationVerdict;

// 桁落ちを抑えるため、Neumaier の補償付き加算を使います。
class CompensatedSum
{
public:
    void Add(double value)
    {
        const double next = m_Sum + value;
        if (std::abs(m_Sum) >= std::abs(value))
        {
            m_Correction += (m_Sum - next) + value;
        }
        else
        {
            m_Correction += (value - next) + m_Sum;
        }
        m_Sum = next;
    }

    double Get() const
    {
        return m_Sum + m_Correction;
    }

private:
    double m_Sum = 0.0;
    double m_Correction = 0.0;
};

struct TotalAccumulator
{
    void Add(double value, double volume)
    {
        const double amount = value * volume;
        m_Total.Add(amount);
        m_AbsoluteTotal.Add(std::abs(amount));
    }

    NumericalTotalResult GetResult() const
    {
        const double total = m_Total.Get();
        const double absoluteTotal = m_AbsoluteTotal.Get();
        if (std::isfinite(total) == false || std::isfinite(absoluteTotal) == false)
        {
            return {NumericalTotalStatus::NonFinite, 0.0, 0.0};
        }
        return {NumericalTotalStatus::Evaluated, total, absoluteTotal};
    }

    CompensatedSum m_Total;
    CompensatedSum m_AbsoluteTotal;
};

bool IsPositiveFinite(double value)
{
    return std::isfinite(value) && value > 0.0;
}

bool AreFinite(std::span<const double> values)
{
    return std::ranges::all_of(values, [](double value) { return std::isfinite(value); });
}

std::optional<std::size_t> CountCells(const AMRIndex3D& extent)
{
    std::size_t count = 1;
    for (const std::size_t size : extent)
    {
        if (size == 0 || count > std::numeric_limits<std::size_t>::max() / size)
        {
            return std::nullopt;
        }
        count *= size;
    }
    return count;
}

// 半開区間の直方体です。
struct CellBox
{
    AMRIndex3D m_First{};
    AMRIndex3D m_Past{};
};

std::optional<CellBox> Intersect(const CellBox& a, const CellBox& b)
{
    CellBox result;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        result.m_First[axis] = std::max(a.m_First[axis], b.m_First[axis]);
        result.m_Past[axis] = std::min(a.m_Past[axis], b.m_Past[axis]);
        if (result.m_First[axis] >= result.m_Past[axis])
        {
            return std::nullopt;
        }
    }
    return result;
}

std::size_t CountCells(const CellBox& box)
{
    return (box.m_Past[0] - box.m_First[0]) * (box.m_Past[1] - box.m_First[1]) * (box.m_Past[2] - box.m_First[2]);
}

struct PatchState
{
    CellBox m_Box;
    std::vector<bool> m_IsCovered;
};
}

NumericalTotalResult ComputeGridTotal(std::span<const double> values, std::span<const double> volumes)
{
    if (values.empty() || values.size() != volumes.size() || AreFinite(values) == false
        || std::ranges::all_of(volumes, IsPositiveFinite) == false)
    {
        return {};
    }
    TotalAccumulator accumulator;
    for (std::size_t cell = 0; cell < values.size(); ++cell)
    {
        accumulator.Add(values[cell], volumes[cell]);
    }
    return accumulator.GetResult();
}

NumericalTotalResult ComputeGridTotal(std::span<const double> values, double cellVolume)
{
    if (values.empty() || AreFinite(values) == false || IsPositiveFinite(cellVolume) == false)
    {
        return {};
    }
    TotalAccumulator accumulator;
    for (const double value : values)
    {
        accumulator.Add(value, cellVolume);
    }
    return accumulator.GetResult();
}

NumericalTotalResult ComputeAMRTotal(const AMRTotalDomain& domain, std::span<const AMRTotalPatch> patches)
{
    const auto rootCount = CountCells(domain.m_RootExtent);
    if (rootCount.has_value() == false || patches.empty() || std::ranges::all_of(domain.m_RootSpacing, IsPositiveFinite) == false
        || std::ranges::find(domain.m_RefinementRatio, std::size_t{0}) != domain.m_RefinementRatio.end())
    {
        return {};
    }

    std::vector<PatchState> states;
    states.reserve(patches.size());
    for (const AMRTotalPatch& patch : patches)
    {
        const auto count = CountCells(patch.m_Extent);
        if (count.has_value() == false || *count != patch.m_Values.size() || AreFinite(patch.m_Values) == false)
        {
            return {};
        }
        PatchState state;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            // 階層ごとの全領域の寸法を求め、範囲外のパッチと桁あふれを拒否します。
            std::size_t levelExtent = domain.m_RootExtent[axis];
            const std::size_t ratio = domain.m_RefinementRatio[axis];
            for (std::size_t level = 0; ratio > 1 && level < patch.m_Level; ++level)
            {
                if (levelExtent > std::numeric_limits<std::size_t>::max() / ratio)
                {
                    return {};
                }
                levelExtent *= ratio;
            }
            if (patch.m_FirstCell[axis] > levelExtent || patch.m_Extent[axis] > levelExtent - patch.m_FirstCell[axis])
            {
                return {};
            }
            state.m_Box.m_First[axis] = patch.m_FirstCell[axis];
            state.m_Box.m_Past[axis] = patch.m_FirstCell[axis] + patch.m_Extent[axis];
            if (patch.m_Level > 0 && (state.m_Box.m_First[axis] % ratio != 0 || state.m_Box.m_Past[axis] % ratio != 0))
            {
                return {};
            }
        }
        state.m_IsCovered.assign(patch.m_Values.size(), false);
        states.push_back(std::move(state));
    }

    std::size_t rootCells = 0;
    for (std::size_t index = 0; index < patches.size(); ++index)
    {
        for (std::size_t other = index + 1; other < patches.size(); ++other)
        {
            if (patches[index].m_Level == patches[other].m_Level && Intersect(states[index].m_Box, states[other].m_Box).has_value())
            {
                return {NumericalTotalStatus::Overlap, 0.0, 0.0};
            }
        }
    }
    // 重なりがないことを確認した後なので、セル数の和が領域と等しければ隙間もありません。
    for (std::size_t index = 0; index < patches.size(); ++index)
    {
        if (patches[index].m_Level == 0)
        {
            rootCells += CountCells(states[index].m_Box);
        }
    }
    if (rootCells != *rootCount)
    {
        return {NumericalTotalStatus::Hole, 0.0, 0.0};
    }

    for (std::size_t child = 0; child < patches.size(); ++child)
    {
        if (patches[child].m_Level == 0)
        {
            continue;
        }
        CellBox parentRegion;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            parentRegion.m_First[axis] = states[child].m_Box.m_First[axis] / domain.m_RefinementRatio[axis];
            parentRegion.m_Past[axis] = states[child].m_Box.m_Past[axis] / domain.m_RefinementRatio[axis];
        }
        std::size_t covered = 0;
        for (std::size_t parent = 0; parent < patches.size(); ++parent)
        {
            if (patches[parent].m_Level + 1 != patches[child].m_Level)
            {
                continue;
            }
            const auto region = Intersect(states[parent].m_Box, parentRegion);
            if (region.has_value() == false)
            {
                continue;
            }
            covered += CountCells(*region);
            const AMRIndex3D& first = states[parent].m_Box.m_First;
            const AMRIndex3D& extent = patches[parent].m_Extent;
            for (std::size_t z = region->m_First[2]; z < region->m_Past[2]; ++z)
            {
                for (std::size_t y = region->m_First[1]; y < region->m_Past[1]; ++y)
                {
                    for (std::size_t x = region->m_First[0]; x < region->m_Past[0]; ++x)
                    {
                        states[parent].m_IsCovered[((z - first[2]) * extent[1] + (y - first[1])) * extent[0] + (x - first[0])] = true;
                    }
                }
            }
        }
        if (covered != CountCells(parentRegion))
        {
            return {NumericalTotalStatus::Hole, 0.0, 0.0};
        }
    }

    TotalAccumulator accumulator;
    for (std::size_t index = 0; index < patches.size(); ++index)
    {
        double volume = 1.0;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            volume *= domain.m_RootSpacing[axis]
                / std::pow(static_cast<double>(domain.m_RefinementRatio[axis]), static_cast<double>(patches[index].m_Level));
        }
        if (IsPositiveFinite(volume) == false)
        {
            return {NumericalTotalStatus::NonFinite, 0.0, 0.0};
        }
        for (std::size_t cell = 0; cell < patches[index].m_Values.size(); ++cell)
        {
            if (states[index].m_IsCovered[cell] == false)
            {
                accumulator.Add(patches[index].m_Values[cell], volume);
            }
        }
    }
    return accumulator.GetResult();
}

NumericalTotalResult ComputeAMRTotal(std::span<const AMRLevel1D> levels, double rootWidth)
{
    constexpr std::size_t refinementRatio = 2;
    if (levels.empty() || levels.front().m_FirstParentCell != 0)
    {
        return {};
    }
    std::vector<AMRTotalPatch> patches;
    patches.reserve(levels.size());
    std::size_t first = 0;
    for (std::size_t level = 0; level < levels.size(); ++level)
    {
        if (level > 0)
        {
            const std::size_t parentCell = levels[level].m_FirstParentCell;
            if (parentCell > std::numeric_limits<std::size_t>::max() / refinementRatio - first)
            {
                return {};
            }
            first = refinementRatio * (first + parentCell);
        }
        patches.push_back({level, {first, 0, 0}, {levels[level].m_Values.size(), 1, 1}, levels[level].m_Values});
    }
    const AMRTotalDomain domain{{levels.front().m_Values.size(), 1, 1}, {rootWidth, 1.0, 1.0}, {refinementRatio, 1, 1}};
    return ComputeAMRTotal(domain, patches);
}

BoundaryExchangeResult ComputeBoundaryExchange(std::span<const BoundaryFaceFlux> faces, double dt)
{
    if (IsPositiveFinite(dt) == false)
    {
        return {};
    }
    CompensatedSum out;
    CompensatedSum in;
    for (const BoundaryFaceFlux& face : faces)
    {
        if (std::isfinite(face.m_OutwardFlux) == false || IsPositiveFinite(face.m_Area) == false)
        {
            return {};
        }
        const double amount = face.m_OutwardFlux * face.m_Area * dt;
        if (amount > 0.0)
        {
            out.Add(amount);
        }
        else
        {
            in.Add(-amount);
        }
    }
    const BoundaryExchangeResult result{NumericalTotalStatus::Evaluated, out.Get(), in.Get()};
    if (std::isfinite(result.m_Out) == false || std::isfinite(result.m_In) == false)
    {
        return {NumericalTotalStatus::NonFinite, 0.0, 0.0};
    }
    return result;
}

NumericalBalanceResult EvaluateNumericalBalance(const NumericalBalanceInput& input)
{
    const auto notEvaluated = [](NumericalBalanceReason reason)
    {
        return NumericalBalanceResult{ConservationVerdict::NotEvaluated, reason, std::nullopt, std::nullopt};
    };
    if (input.m_After.m_Completion == NumericalCompletion::Pending)
    {
        return notEvaluated(NumericalBalanceReason::ResultPending);
    }
    if (input.m_After.m_Completion == NumericalCompletion::Failed)
    {
        return notEvaluated(NumericalBalanceReason::ResultFailed);
    }
    // 世代 0 は未設定なので、両方が初期値のまま一致しても有効な結果とはみなしません。
    if (input.m_Expected.m_Generation == 0 || input.m_After.m_Stamp != input.m_Expected)
    {
        return notEvaluated(NumericalBalanceReason::StampMismatch);
    }
    if (input.m_Before.m_Status != NumericalTotalStatus::Evaluated || input.m_After.m_Total.has_value() == false
        || input.m_After.m_Total->m_Status != NumericalTotalStatus::Evaluated)
    {
        return notEvaluated(NumericalBalanceReason::MissingTotal);
    }
    const BoundaryExchangeResult& exchange = input.m_Exchange;
    if (exchange.m_Status != NumericalTotalStatus::Evaluated)
    {
        return notEvaluated(NumericalBalanceReason::InvalidExchange);
    }
    const NumericalTotalResult& after = *input.m_After.m_Total;
    const double scale = std::max({input.m_Before.m_AbsoluteTotal, after.m_AbsoluteTotal, exchange.m_In, exchange.m_Out});
    const auto threshold = conservation::EvaluateConservationThreshold(input.m_Tolerance, scale);
    if (threshold.m_Validity != ConservationValidity::Valid)
    {
        return notEvaluated(NumericalBalanceReason::InvalidTolerance);
    }
    CompensatedSum residual;
    residual.Add(after.m_Total);
    residual.Add(-input.m_Before.m_Total);
    residual.Add(-exchange.m_In);
    residual.Add(exchange.m_Out);
    const double value = residual.Get();
    if (std::isfinite(value) == false)
    {
        return notEvaluated(NumericalBalanceReason::NonFinite);
    }
    const ConservationVerdict verdict = std::abs(value) <= *threshold.m_Value ? ConservationVerdict::Pass : ConservationVerdict::Fail;
    return {verdict, NumericalBalanceReason::None, value, threshold.m_Value};
}
}
