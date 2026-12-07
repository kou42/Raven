#include "Raven/Physics/Numerical/Execution/GPUAMRGridResources.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::ph::numerical
{

std::optional<GPUAMRGridResources> GPUAMRGridResources::Prepare(const AMRHierarchy1D& hierarchy,
    RHIComputeCommandEncoder& encoder, const RHIComputeCapabilities& capabilities)
{
    using LevelRecord = std::array<std::uint32_t, 4>;
    static_assert(sizeof(LevelRecord) == 16);
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    const auto levels = hierarchy.GetLevels();
    if (encoder.CanPrepareResources() == false || levels.empty() ||
        levels.size() > capabilities.MaxStorageBufferBytes / sizeof(LevelRecord))
    {
        return std::nullopt;
    }

    constexpr auto maxIndex = std::numeric_limits<std::uint32_t>::max();
    std::vector<LevelRecord> metadata;
    metadata.reserve(levels.size());
    std::size_t cellCount = 0;
    for (const auto& level : levels)
    {
        const auto count = level.m_Values.size();
        if (level.m_FirstParentCell > maxIndex || count > maxIndex - cellCount)
        {
            return std::nullopt;
        }
        metadata.push_back({ static_cast<std::uint32_t>(level.m_FirstParentCell), static_cast<std::uint32_t>(count),
            static_cast<std::uint32_t>(cellCount), 0 });
        cellCount += count;
    }
    if (cellCount == 0 || cellCount > capabilities.MaxStorageBufferBytes / sizeof(float) ||
        cellCount > std::numeric_limits<std::size_t>::max() / sizeof(float))
    {
        return std::nullopt;
    }

    std::vector<float> values;
    values.reserve(cellCount);
    double maxMagnitude = 0.0;
    for (const auto& level : levels)
    {
        for (const double value : level.m_Values)
        {
            if (std::isfinite(value) == false || std::abs(value) > std::numeric_limits<float>::max())
            {
                return std::nullopt;
            }
            values.push_back(static_cast<float>(value));
            maxMagnitude = std::max(maxMagnitude, std::abs(value));
        }
    }

    GPUAMRGridResources result;
    result.m_Time = hierarchy.GetTime();
    result.m_EncoderIdentity = encoder.GetIdentity();
    result.m_RootCellCount = metadata.front()[1];
    result.m_FinestCellCount = metadata.back()[1];
    result.m_MaxMagnitude = maxMagnitude;
    result.m_LevelBytes = metadata.size() * sizeof(LevelRecord);
    result.m_ValueBytes = values.size() * sizeof(float);
    result.m_Levels = encoder.CreateStorageBuffer(result.m_LevelBytes, metadata.data());
    if (result.m_Levels == nullptr)
    {
        return std::nullopt;
    }
    // 二本目の確保が失敗したら、一時結果の破棄で一本目も解放する。
    result.m_Values = encoder.CreateStorageBuffer(result.m_ValueBytes, values.data());
    if (result.m_Values == nullptr)
    {
        return std::nullopt;
    }
    return result;
}

std::size_t GPUAMRGridResources::GetLevelBytes() const { return m_LevelBytes; }
std::size_t GPUAMRGridResources::GetValueBytes() const { return m_ValueBytes; }
double GPUAMRGridResources::GetTime() const { return m_Time; }
const Ref<RHIComputeResource>& GPUAMRGridResources::GetLevels() const { return m_Levels; }
const Ref<RHIComputeResource>& GPUAMRGridResources::GetValues() const { return m_Values; }

} // namespace Raven::ph::numerical
