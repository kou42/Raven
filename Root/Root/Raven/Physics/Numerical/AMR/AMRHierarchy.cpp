#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"

#include "Raven/Physics/Numerical/AMR/AMRFluxRegister.h"
#include "Raven/Physics/Numerical/AMR/AMRPatch.h"
#include "Raven/Physics/Numerical/AMR/AMRTransfer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph::numerical
{
namespace
{
struct ParentBoundary
{
    // 2回の子ステップが同じ親時刻の境界値を読む。
    double m_Left;
    double m_Right;
};

struct IntegratedFlux
{
    double m_Left = 0.0;
    double m_Right = 0.0;
};

bool IsFinite(std::span<const double> values)
{
    return std::ranges::all_of(values, [](double value) { return std::isfinite(value); });
}

bool IsInteriorRange(const std::vector<double>& parent, std::size_t first, std::size_t count)
{
    // 左右の親セルを子の境界値として残し、細セル数の計算にも余裕を持たせる。
    return first > 0 && first < parent.size() && count > 0 &&
        count < parent.size() - first && count <= parent.max_size() / 2;
}

bool SynchronizeLevels(std::span<AMRLevel1D> levels)
{
    // 深いパッチの平均を先に反映し、最粗階層まで整合した値を伝える。
    for (std::size_t count = levels.size(); count > 1; --count)
    {
        const auto& child = levels[count - 1];
        auto& parent = levels[count - 2].m_Values;
        const auto covered = std::span(parent).subspan(child.m_FirstParentCell, child.m_Values.size() / 2);
        if (RestrictAMR1D(child.m_Values, covered) == false)
        {
            return false;
        }
    }
    return true;
}

std::optional<IntegratedFlux> AdvanceLevel(std::span<AMRLevel1D> levels,
    std::span<AMRLevelAdvance1D> diagnostics, double width, double diffusivity, double dt,
    std::optional<ParentBoundary> boundary)
{
    auto& current = levels.front().m_Values;
    auto next = current;
    const AMRLevel1D* pChild = levels.size() > 1 ? &levels[1] : nullptr;
    const auto first = pChild != nullptr ? pChild->m_FirstParentCell : 0;
    const auto past = pChild != nullptr ? first + pChild->m_Values.size() / 2 : 0;
    const double weight = ((dt * diffusivity) / width) / width;

    for (std::size_t cell = 0; cell + 1 < current.size(); ++cell)
    {
        if (pChild == nullptr || cell + 1 < first || cell >= past)
        {
            const double change = weight * (current[cell] - current[cell + 1]);
            next[cell] -= change;
            next[cell + 1] += change;
        }
    }

    IntegratedFlux flux;
    if (boundary.has_value())
    {
        // 細セル中心から親セル中心までは細幅の1.5倍。積分流束の符号は正軸方向。
        const double flow = ((dt * diffusivity) / width) * (2.0 / 3.0);
        flux.m_Left = flow * (boundary->m_Left - current.front());
        flux.m_Right = flow * (current.back() - boundary->m_Right);
        next.front() += flux.m_Left / width;
        next.back() -= flux.m_Right / width;
    }

    if (pChild != nullptr)
    {
        const ParentBoundary childBoundary{ current[first - 1], current[past] };
        AMRFluxRegister fluxRegister;
        for (int substep = 0; substep < 2; ++substep)
        {
            const auto childFlux = AdvanceLevel(levels.subspan(1), diagnostics.subspan(1),
                width * 0.5, diffusivity, dt * 0.5, childBoundary);
            if (childFlux.has_value() == false ||
                fluxRegister.Accumulate(first - 1, AMRInterfaceSide::Lower, childFlux->m_Left) == false ||
                fluxRegister.Accumulate(past, AMRInterfaceSide::Upper, childFlux->m_Right) == false)
            {
                return std::nullopt;
            }
        }
        // 子がさらに細かいパッチと同期してから、親の被覆セルに平均を戻す。
        if (fluxRegister.Reflux(next, width) == false ||
            RestrictAMR1D(pChild->m_Values, std::span(next).subspan(first, past - first)) == false)
        {
            return std::nullopt;
        }
    }

    auto& diagnostic = diagnostics.front();
    diagnostic.m_LeftFlux += flux.m_Left;
    diagnostic.m_RightFlux += flux.m_Right;
    if (IsFinite(next) == false || std::isfinite(diagnostic.m_LeftFlux) == false ||
        std::isfinite(diagnostic.m_RightFlux) == false)
    {
        return std::nullopt;
    }
    ++diagnostic.m_Substeps;
    current = std::move(next);
    return flux;
}
} // namespace

AMRHierarchy1D::AMRHierarchy1D(std::span<const AMRLevel1D> levels, double rootWidth)
    : m_Levels(levels.begin(), levels.end()), m_RootWidth(rootWidth)
{
}

std::optional<AMRHierarchy1D> AMRHierarchy1D::Create(std::span<const AMRLevel1D> levels, double rootWidth)
{
    if (levels.empty() || levels.size() > std::numeric_limits<std::size_t>::digits ||
        levels.front().m_FirstParentCell != 0 || std::isfinite(rootWidth) == false || rootWidth <= 0.0)
    {
        return std::nullopt;
    }
    double width = rootWidth;
    for (std::size_t level = 0; level < levels.size(); ++level)
    {
        const auto& child = levels[level];
        if (child.m_Values.empty() || IsFinite(child.m_Values) == false || width == 0.0)
        {
            return std::nullopt;
        }
        if (level > 0)
        {
            const auto& parent = levels[level - 1].m_Values;
            const auto first = child.m_FirstParentCell;
            const auto patch = AMRPatch::Create(parent, child.m_Values, first);
            // 左右の親セルは粗細界面の境界値を提供し、親の外側面を子が覆うのを防ぐ。
            if (patch.has_value() == false || first == 0 || patch->GetPastCoarseCell() == parent.size())
            {
                return std::nullopt;
            }
        }
        width *= 0.5;
    }

    AMRHierarchy1D hierarchy(levels, rootWidth);
    if (SynchronizeLevels(hierarchy.m_Levels) == false)
    {
        return std::nullopt;
    }
    return hierarchy;
}

bool AMRHierarchy1D::RefineFinest(std::size_t firstParentCell, std::size_t parentCellCount)
{
    if (m_Levels.empty() || m_Levels.size() >= std::numeric_limits<std::size_t>::digits)
    {
        return false;
    }
    double childWidth = m_RootWidth;
    for (std::size_t level = 0; level < m_Levels.size(); ++level)
    {
        childWidth *= 0.5;
    }
    const auto& parent = m_Levels.back().m_Values;
    if (childWidth == 0.0 || IsInteriorRange(parent, firstParentCell, parentCellCount) == false)
    {
        return false;
    }

    AMRLevel1D child{ firstParentCell, std::vector<double>(2 * parentCellCount) };
    if (ProlongateAMR1D(std::span(parent).subspan(firstParentCell, parentCellCount), child.m_Values) == false)
    {
        return false;
    }
    auto next = m_Levels;
    next.push_back(std::move(child));
    if (SynchronizeLevels(next) == false)
    {
        return false;
    }
    m_Levels = std::move(next);
    return true;
}

bool AMRHierarchy1D::CoarsenFinest()
{
    if (m_Levels.size() <= 1)
    {
        return false;
    }

    auto next = m_Levels;
    // 細格子の最新値を親に伝えてから削除し、同じ時刻の粗格子として再公開する。
    if (SynchronizeLevels(next) == false)
    {
        return false;
    }
    next.pop_back();
    m_Levels = std::move(next);
    return true;
}

bool AMRHierarchy1D::RegridFinest(std::size_t firstParentCell, std::size_t parentCellCount)
{
    if (m_Levels.size() < 2)
    {
        return false;
    }
    const auto& parent = m_Levels[m_Levels.size() - 2].m_Values;
    if (IsInteriorRange(parent, firstParentCell, parentCellCount) == false)
    {
        return false;
    }
    const auto& current = m_Levels.back();
    const auto oldFirst = current.m_FirstParentCell;
    const auto oldCount = current.m_Values.size() / 2;
    if (firstParentCell == oldFirst && parentCellCount == oldCount)
    {
        return true;
    }

    auto next = m_Levels;
    auto& nextParent = next[next.size() - 2].m_Values;
    // 消える範囲を含め、新パッチの初期化には同期済みの親セル値を使う。
    if (RestrictAMR1D(current.m_Values, std::span(nextParent).subspan(oldFirst, oldCount)) == false)
    {
        return false;
    }

    AMRLevel1D replacement{ firstParentCell, std::vector<double>(2 * parentCellCount) };
    const auto fillNew = [&](std::size_t begin, std::size_t end)
    {
        const auto count = end - begin;
        return count == 0 || ProlongateAMR1D(std::span(nextParent).subspan(begin, count),
            std::span(replacement.m_Values).subspan(2 * (begin - firstParentCell), 2 * count));
    };

    const auto newPast = firstParentCell + parentCellCount;
    const auto overlapFirst = std::max(oldFirst, firstParentCell);
    const auto overlapPast = std::min(oldFirst + oldCount, newPast);
    if (overlapFirst < overlapPast)
    {
        if (fillNew(firstParentCell, overlapFirst) == false || fillNew(overlapPast, newPast) == false)
        {
            return false;
        }
        // 位置が同じ細セルには平均化や補間を掛けず、進化済みの細部を保持する。
        std::copy_n(current.m_Values.begin() + 2 * (overlapFirst - oldFirst), 2 * (overlapPast - overlapFirst),
            replacement.m_Values.begin() + 2 * (overlapFirst - firstParentCell));
    }
    else if (fillNew(firstParentCell, newPast) == false)
    {
        return false;
    }

    next.back() = std::move(replacement);
    if (SynchronizeLevels(next) == false)
    {
        return false;
    }
    m_Levels = std::move(next);
    return true;
}

bool AMRHierarchy1D::RegridByGradient(std::size_t parentLevel, double refineThreshold, double coarsenThreshold)
{
    if (parentLevel >= m_Levels.size() || m_Levels.size() - parentLevel > 2 ||
        std::isfinite(refineThreshold) == false || std::isfinite(coarsenThreshold) == false ||
        coarsenThreshold < 0.0 || refineThreshold <= coarsenThreshold)
    {
        return false;
    }

    const bool hasChild = parentLevel + 1 < m_Levels.size();
    const auto& parent = m_Levels[parentLevel].m_Values;
    const double width = std::ldexp(m_RootWidth, -static_cast<int>(parentLevel));
    const auto firstCovered = hasChild ? m_Levels.back().m_FirstParentCell : 0;
    const auto pastCovered = hasChild ? firstCovered + m_Levels.back().m_Values.size() / 2 : 0;
    auto first = parent.size();
    std::size_t past = 0;
    // 親の外側1セルは細分化できない。印を付けた全セルを1枚の連続パッチで覆う。
    for (std::size_t cell = 1; cell + 1 < parent.size(); ++cell)
    {
        const double slope = std::max(std::abs(parent[cell] - parent[cell - 1]),
            std::abs(parent[cell + 1] - parent[cell])) / width;
        if (std::isfinite(slope) == false)
        {
            return false;
        }
        const double threshold = cell >= firstCovered && cell < pastCovered ? coarsenThreshold : refineThreshold;
        if (slope > threshold)
        {
            first = std::min(first, cell);
            past = cell + 1;
        }
    }
    if (first >= past)
    {
        return hasChild == false || CoarsenFinest();
    }
    return hasChild ? RegridFinest(first, past - first) : RefineFinest(first, past - first);
}

std::span<const AMRLevel1D> AMRHierarchy1D::GetLevels() const { return m_Levels; }
double AMRHierarchy1D::GetTime() const { return m_Time; }

std::optional<std::vector<AMRLevelAdvance1D>> AMRHierarchy1D::Advance(double diffusivity, double dt)
{
    const double nextTime = m_Time + dt;
    if (m_Levels.empty() || std::isfinite(diffusivity) == false || diffusivity < 0.0 ||
        std::isfinite(nextTime) == false || nextTime <= m_Time)
    {
        return std::nullopt;
    }

    double levelDt = dt;
    double width = m_RootWidth;
    for (std::size_t level = 0; level < m_Levels.size(); ++level)
    {
        const double weight = ((levelDt * diffusivity) / width) / width;
        if (levelDt <= 0.0 || std::isfinite(weight) == false || 2.0 * weight > 1.0)
        {
            return std::nullopt;
        }
        levelDt *= 0.5;
        width *= 0.5;
    }

    auto nextLevels = m_Levels;
    std::vector<AMRLevelAdvance1D> diagnostics(m_Levels.size());
    if (AdvanceLevel(nextLevels, diagnostics, m_RootWidth, diffusivity, dt, std::nullopt).has_value() == false)
    {
        return std::nullopt;
    }
    m_Levels = std::move(nextLevels);
    m_Time = nextTime;
    return diagnostics;
}

} // namespace Raven::ph::numerical
