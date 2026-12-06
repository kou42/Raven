#pragma once

#include <span>

namespace Raven::ph::numerical
{

// セル平均を保存する区分線形補間。fine は 2*coarse の別領域。
bool ProlongateAMR1D(std::span<const double> coarse, std::span<double> fine);

// 各2細セルの平均を粗セルに戻す。入力と出力は別領域。失敗時は出力を保持する。
bool RestrictAMR1D(std::span<const double> fine, std::span<double> coarse);

} // namespace Raven::ph::numerical
