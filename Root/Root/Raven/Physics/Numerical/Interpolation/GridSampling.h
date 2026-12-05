#pragma once

#include "Raven/Physics/Numerical/Grid/FieldView.h"

namespace Raven::ph::numerical
{

// position は格子座標。配置のサンプルオフセットを引いてから補間する。
// periods の 0 は端点クランプ、正値は格子サンプル数で指定する周期長。
std::optional<double> SampleGridTrilinear(const FieldView<const double>& view,
    const GridPosition& position, const GridIndex& periods);

} // namespace Raven::ph::numerical
