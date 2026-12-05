#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Physics/Numerical/Grid/TileView.h"

namespace Raven::ph::numerical
{

// 面 halo が準備済みのタイルに適用する。weight は検証済みの 1 / spacing²。
// output は tile の参照領域と重ならず、X 最速の内部セル順に書き込む。
void ApplyLaplacian7Point(TileView tile, const GridPosition& weight, std::span<double, TileView::SampleCount> output);

} // namespace Raven::ph::numerical
