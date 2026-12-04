#pragma once

#include <cstddef>
#include <optional>
#include <span>

namespace Raven::ph::numerical
{

struct AMRFluxIntegral1D
{
    double m_Left = 0.0;
    double m_Right = 0.0;
};

// セル平均を保存する区分線形補間。fine は 2*coarse の別領域。
bool ProlongateAMR1D(std::span<const double> coarse, std::span<double> fine);

// 閉領域・固定 2:1 パッチ。fine は firstCoarseCell から連続した粗格子を置換する。
// 粗いセルを1回、細かいセルを2回更新し、界面の正軸方向積分流束を返す。
// 覆われた coarse セルは最後に細格子平均へ同期する。失敗時は両格子を保持する。
std::optional<AMRFluxIntegral1D> AdvanceAMRDiffusion1D(std::span<double> coarse, std::span<double> fine,
    std::size_t firstCoarseCell, double coarseWidth, double diffusivity, double dt);

} // namespace Raven::ph::numerical
