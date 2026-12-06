#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

#include <functional>

namespace Raven::ph::numerical
{

namespace
{
bool Overlaps(std::span<const double> coarse, std::span<const double> fine)
{
    // 共有領域があると粗側と細側の更新結果を同時に返せない。
    const std::less<const double*> before;
    return before(coarse.data(), fine.data() + fine.size()) && before(fine.data(), coarse.data() + coarse.size());
}

bool MatchesExtent(std::span<const double> values, AMRIndex2D extent)
{
    return extent[0] > 0 && extent[1] > 0 &&
        values.size() / extent[0] == extent[1] && values.size() % extent[0] == 0;
}
} // namespace

AMRPatch::AMRPatch(std::size_t first, std::size_t past)
    : m_FirstCoarseCell(first), m_PastCoarseCell(past)
{
}

std::optional<AMRPatch> AMRPatch::Create(std::span<const double> coarse, std::span<const double> fine,
    std::size_t firstCoarseCell)
{
    if (coarse.empty() || fine.empty() || fine.size() % 2 != 0 || firstCoarseCell > coarse.size() ||
        fine.size() / 2 > coarse.size() - firstCoarseCell)
    {
        return std::nullopt;
    }

    if (Overlaps(coarse, fine))
    {
        return std::nullopt;
    }
    return AMRPatch(firstCoarseCell, firstCoarseCell + fine.size() / 2);
}

std::size_t AMRPatch::GetFirstCoarseCell() const { return m_FirstCoarseCell; }
std::size_t AMRPatch::GetPastCoarseCell() const { return m_PastCoarseCell; }

AMRPatch2D::AMRPatch2D(AMRIndex2D first, AMRIndex2D past) : m_First(first), m_Past(past)
{
}

std::optional<AMRPatch2D> AMRPatch2D::Create(std::span<const double> coarse, AMRIndex2D coarseExtent,
    std::span<const double> fine, AMRIndex2D fineExtent, AMRIndex2D firstCoarseCell)
{
    if (MatchesExtent(coarse, coarseExtent) == false || MatchesExtent(fine, fineExtent) == false || Overlaps(coarse, fine))
    {
        return std::nullopt;
    }
    AMRIndex2D past{};
    for (std::size_t axis = 0; axis < past.size(); ++axis)
    {
        const auto coveredCount = fineExtent[axis] / 2;
        if (fineExtent[axis] % 2 != 0 || firstCoarseCell[axis] > coarseExtent[axis] ||
            coveredCount > coarseExtent[axis] - firstCoarseCell[axis])
        {
            return std::nullopt;
        }
        past[axis] = firstCoarseCell[axis] + coveredCount;
    }
    return AMRPatch2D(firstCoarseCell, past);
}

AMRIndex2D AMRPatch2D::GetPastCoarseCell() const { return m_Past; }

bool AMRPatch2D::Contains(AMRIndex2D coarseCell) const
{
    return coarseCell[0] >= m_First[0] && coarseCell[0] < m_Past[0] &&
        coarseCell[1] >= m_First[1] && coarseCell[1] < m_Past[1];
}

} // namespace Raven::ph::numerical
