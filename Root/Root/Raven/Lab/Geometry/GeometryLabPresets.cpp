#include "Raven/Lab/Geometry/GeometryLabPresets.h"

#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Math/Random/RandomEngine.h"

#include <algorithm>

namespace Raven::lab
{
namespace
{
const LabRegion PitchRegion{ math::DVec2(0.0, 0.0), math::DVec2(105.0, 68.0) };

struct PresetPoint
{
    double m_X = 0.0;
    double m_Y = 0.0;
    LabTeam m_Team = LabTeam::None;
};

// 4-4-2と4-3-3の一例です。実際の試合の記録ではありません。
constexpr std::array<PresetPoint, 22> PitchPoints
{{
    { 5.0, 34.0, LabTeam::A },
    { 21.0, 10.0, LabTeam::A },
    { 18.0, 26.0, LabTeam::A },
    { 18.5, 43.0, LabTeam::A },
    { 22.0, 58.0, LabTeam::A },
    { 40.0, 12.0, LabTeam::A },
    { 36.0, 28.0, LabTeam::A },
    { 37.0, 40.5, LabTeam::A },
    { 41.0, 55.0, LabTeam::A },
    { 52.0, 27.0, LabTeam::A },
    { 49.0, 41.0, LabTeam::A },
    { 99.0, 33.5, LabTeam::B },
    { 82.0, 57.0, LabTeam::B },
    { 86.0, 42.0, LabTeam::B },
    { 85.0, 25.0, LabTeam::B },
    { 80.0, 9.0, LabTeam::B },
    { 71.0, 34.5, LabTeam::B },
    { 65.0, 47.0, LabTeam::B },
    { 66.0, 21.0, LabTeam::B },
    { 57.0, 60.0, LabTeam::B },
    { 55.0, 34.0, LabTeam::B },
    { 58.0, 8.0, LabTeam::B }
}};
constexpr std::array<PresetPoint, 4> RectanglePoints
{{
    { -30.0, -20.0 },
    { 30.0, -20.0 },
    { 30.0, 20.0 },
    { -30.0, 20.0 }
}};
constexpr std::array<PresetPoint, 6> CollinearPoints
{{
    { -50.0, -25.0 },
    { -20.0, -10.0 },
    { -4.0, -2.0 },
    { 10.0, 5.0 },
    { 32.0, 16.0 },
    { 48.0, 24.0 }
}};
// 半径25の円周上に正確に乗る、整数座標の点です（7-24-25と15-20-25の直角三角形）。
constexpr std::array<PresetPoint, 8> CocircularPoints
{{
    { 25.0, 0.0 },
    { 15.0, 20.0 },
    { 7.0, 24.0 },
    { -15.0, 20.0 },
    { -25.0, 0.0 },
    { -7.0, -24.0 },
    { 0.0, -25.0 },
    { 20.0, -15.0 }
}};
constexpr std::array<PresetPoint, 7> DuplicatePoints
{{
    { -30.0, -15.0 },
    { 20.0, 10.0 },
    { -30.0, -15.0 },
    { 0.0, 25.0 },
    { 20.0, 10.0 },
    { 20.0, 10.0 },
    { 35.0, -25.0 }
}};

template<std::size_t Count>
LabInput CreateInput(const std::array<PresetPoint, Count>& points, const LabRegion& region)
{
    LabInput input;
    input.m_Region = region;
    for (const PresetPoint& point : points)
    {
        const LabPointId id{ input.m_Points.size() + 1u };
        input.m_Points.push_back(LabPoint{ id, math::DVec2(point.m_X, point.m_Y), point.m_Team });
    }
    return input;
}

// [0, 1)の値です。上位53bitを使うため、doubleで正確に表せます。
double NextUnit(math::Pcg32& random)
{
    return static_cast<double>(random.NextUInt64() >> 11u) * 0x1.0p-53;
}
}

const char* ToString(GeometryLabPreset preset)
{
    switch (preset)
    {
    case GeometryLabPreset::Pitch:
        return "Pitch 22";
    case GeometryLabPreset::Rectangle:
        return "Rectangle";
    case GeometryLabPreset::Collinear:
        return "Collinear";
    case GeometryLabPreset::Cocircular:
        return "Cocircular";
    case GeometryLabPreset::Duplicates:
        return "Duplicates";
    }
    return "Unknown";
}

LabInput CreateGeometryLabPreset(GeometryLabPreset preset)
{
    switch (preset)
    {
    case GeometryLabPreset::Pitch:
        return CreateInput(PitchPoints, PitchRegion);
    case GeometryLabPreset::Rectangle:
        return CreateInput(RectanglePoints, LabRegion{});
    case GeometryLabPreset::Collinear:
        return CreateInput(CollinearPoints, LabRegion{});
    case GeometryLabPreset::Cocircular:
        return CreateInput(CocircularPoints, LabRegion{});
    case GeometryLabPreset::Duplicates:
        return CreateInput(DuplicatePoints, LabRegion{});
    }
    return {};
}

LabInput CreateRandomGeometryLabInput(const LabRegion& region, std::size_t pointCount, std::uint64_t seed)
{
    LabInput input;
    input.m_Region = region;
    input.m_Seed = seed;
    math::Pcg32 random(seed);
    const std::size_t count = std::min(pointCount, LabSession::s_MaxPointCount);
    for (std::size_t index = 0u; index < count; ++index)
    {
        // 引数の評価順に依存しないように、XとYの順を文で分けます。
        const double x = region.m_Minimum.x + (region.m_Maximum.x - region.m_Minimum.x) * NextUnit(random);
        const double y = region.m_Minimum.y + (region.m_Maximum.y - region.m_Minimum.y) * NextUnit(random);
        // 丸めで上端を超えた値も領域の中に収めます。
        const math::DVec2 position(std::min(x, region.m_Maximum.x), std::min(y, region.m_Maximum.y));
        input.m_Points.push_back(LabPoint{ LabPointId{ index + 1u }, position, LabTeam::None });
    }
    return input;
}

}
