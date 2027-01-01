#pragma once

#include "Raven/Physics/Field/DenseSDFGrid.h"

#include <optional>
#include <span>
#include <vector>

namespace Raven::ph
{

// 同一ワールド座標の軸平行格子。重なり体積の積分値を転送先セル体積で割る。
// 出力は入力と同じ体積密度の単位。転送先の領域外にある分は受け渡さない。
std::optional<std::vector<double>> TransferGridDensity(const DenseSDFGrid& source, std::span<const double> density,
    const DenseSDFGrid& target);

} // namespace Raven::ph
