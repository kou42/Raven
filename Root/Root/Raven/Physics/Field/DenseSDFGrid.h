#pragma once

#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Numerical/Grid/FieldView.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace Raven::ph
{

// 熱・電磁気・SDFが共有するCPUの格子情報です。RHIの型や資源は参照しません。
struct DenseSDFGrid
{
    math::Vec3 Origin{};
    math::Vec3 Spacing{};
    // 各軸のセル数。メモリ上の並びはXが最も速く変化します。
    numerical::GridIndex Size{};

    math::Vec3 GetCellCenter(std::uint32_t x, std::uint32_t y, std::uint32_t z) const;
    std::size_t GetVoxelCount() const;
    std::optional<numerical::GridGeometry> TryGetNumericalGeometry() const;
    // CPU 側の距離配列の寿命は呼び出し側が管理する。GPU リソースの Readback は既存経路で行う。
    std::optional<numerical::FieldView<const float>> TryGetDistanceView(std::span<const float> distances) const;
    bool TryGetNormal(std::span<const float> distances, const numerical::GridIndex& cell,
        math::Vec3& normal) const;
};

} // namespace Raven::ph
