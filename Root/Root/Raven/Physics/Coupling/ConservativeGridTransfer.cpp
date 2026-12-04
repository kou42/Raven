#include "Raven/Physics/Coupling/ConservativeGridTransfer.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph
{
namespace
{
struct Overlap
{
    std::size_t m_SourceIndex;
    double m_TargetFraction;
};
}

std::optional<std::vector<double>> TransferGridDensity(const DenseSDFGrid& source, std::span<const double> density,
    const DenseSDFGrid& target)
{
    const auto sourceCount = source.GetVoxelCount();
    const auto targetCount = target.GetVoxelCount();
    if (sourceCount == 0 || targetCount == 0 || sourceCount != density.size() ||
        std::all_of(density.begin(), density.end(), [](double value) { return std::isfinite(value); }) == false)
    {
        return std::nullopt;
    }
    if (source.Origin == target.Origin && source.Spacing == target.Spacing && source.Size == target.Size)
    {
        return std::vector<double>(density.begin(), density.end());
    }

    std::array<std::vector<std::vector<Overlap>>, 3> overlaps;
    for (int axis = 0; axis < 3; ++axis)
    {
        const double sourceWidth = source.Spacing[axis];
        const double targetWidth = target.Spacing[axis];
        const double offset = static_cast<double>(target.Origin[axis]) - source.Origin[axis];
        const double sourceEnd = sourceWidth * source.Size[axis];
        auto& intervals = overlaps[axis];
        intervals.resize(target.Size[axis]);
        for (std::size_t i = 0; i < intervals.size(); ++i)
        {
            const double begin = std::clamp(offset + i * targetWidth, 0.0, sourceEnd);
            const double end = std::clamp(offset + (i + 1) * targetWidth, 0.0, sourceEnd);
            const auto first = static_cast<std::size_t>(std::floor(begin / sourceWidth));
            const auto past = std::min<std::size_t>(source.Size[axis],
                static_cast<std::size_t>(std::ceil(end / sourceWidth)));
            for (std::size_t j = first; j < past; ++j)
            {
                const double overlap = std::min(end, (j + 1) * sourceWidth) - std::max(begin, j * sourceWidth);
                if (overlap > 0.0)
                {
                    intervals[i].push_back({ j, overlap / targetWidth });
                }
            }
        }
    }

    std::vector<double> result(targetCount);
    std::size_t targetIndex = 0;
    for (const auto& z : overlaps[2])
    {
        for (const auto& y : overlaps[1])
        {
            for (const auto& x : overlaps[0])
            {
                double value = 0.0;
                for (const auto& sampleZ : z)
                {
                    for (const auto& sampleY : y)
                    {
                        const auto row = source.Size[0] * (sampleY.m_SourceIndex + source.Size[1] * sampleZ.m_SourceIndex);
                        for (const auto& sampleX : x)
                        {
                            // 3 軸の重なり割合の積で、未被覆セルはゼロ密度のままにする。
                            value += density[row + sampleX.m_SourceIndex] * (sampleX.m_TargetFraction *
                                sampleY.m_TargetFraction * sampleZ.m_TargetFraction);
                        }
                    }
                }
                if (std::isfinite(value) == false)
                {
                    return std::nullopt;
                }
                result[targetIndex++] = value;
            }
        }
    }
    return result;
}

} // namespace Raven::ph
