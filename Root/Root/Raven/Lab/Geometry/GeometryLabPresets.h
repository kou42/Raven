#pragma once

#include "Raven/Lab/Core/LabCommand.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace Raven::lab
{

enum class GeometryLabPreset
{
    // 105 x 68 mのピッチに2チーム、22点を置きます。
    Pitch,
    Rectangle,
    Collinear,
    Cocircular,
    Duplicates
};

inline constexpr std::array<GeometryLabPreset, 5> GeometryLabPresets
{
    GeometryLabPreset::Pitch,
    GeometryLabPreset::Rectangle,
    GeometryLabPreset::Collinear,
    GeometryLabPreset::Cocircular,
    GeometryLabPreset::Duplicates
};

const char* ToString(GeometryLabPreset preset);

// 点には1からの仮のIDを付けます。Sessionへ読み込むときに新しいIDへ置き換わります。
LabInput CreateGeometryLabPreset(GeometryLabPreset preset);

// 領域の中に一様な乱数で点を置きます。種と領域が同じなら、環境によらず同じ点になります。
// 点数は上限までに制限します。
LabInput CreateRandomGeometryLabInput(const LabRegion& region, std::size_t pointCount, std::uint64_t seed);

}
