#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

#include <functional>

namespace Raven::ph::numerical
{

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

    // 共有領域があると粗側と細側の更新結果を同時に返せない。
    const std::less<const double*> before;
    if (before(coarse.data(), fine.data() + fine.size()) && before(fine.data(), coarse.data() + coarse.size()))
    {
        return std::nullopt;
    }
    return AMRPatch(firstCoarseCell, firstCoarseCell + fine.size() / 2);
}

std::size_t AMRPatch::GetFirstCoarseCell() const { return m_FirstCoarseCell; }
std::size_t AMRPatch::GetPastCoarseCell() const { return m_PastCoarseCell; }

} // namespace Raven::ph::numerical
