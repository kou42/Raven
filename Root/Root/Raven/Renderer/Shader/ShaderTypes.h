#pragma once

#include <variant>

#include "Raven/Math/Math.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"

namespace Raven
{

// ============================================================================
// UniformValue
// ============================================================================
// Material::SetUniformが受け取る値の共通表現です。
using UniformValue = std::variant<
    int,
    float,
    math::Vec2,
    math::Vec3,
    math::Vec4,
    math::Mat4
>;

} // namespace Raven
