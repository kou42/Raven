#pragma once

#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

namespace Raven::ph::numerical
{

// セル平均を保存する区分線形補間。fine は 2*coarse の別領域。
bool ProlongateAMR1D(std::span<const double> coarse, std::span<double> fine);

// 各2細セルの平均を粗セルに戻す。入力と出力は別領域。失敗時は出力を保持する。
bool RestrictAMR1D(std::span<const double> fine, std::span<double> coarse);

// 被覆粗セルに対応する4細セルの面積平均を設定する。失敗時は出力を保持する。
bool RestrictAMR2D(std::span<const double> fine, AMRIndex2D fineExtent, std::span<double> coarse,
    AMRIndex2D coarseExtent, AMRIndex2D firstCoarseCell);

// 被覆粗セルに対応する8細セルの体積平均を設定する。失敗時は出力を保持する。
bool RestrictAMR3D(std::span<const double> fine, AMRIndex3D fineExtent, std::span<double> coarse,
    AMRIndex3D coarseExtent, AMRIndex3D firstCoarseCell);

} // namespace Raven::ph::numerical
