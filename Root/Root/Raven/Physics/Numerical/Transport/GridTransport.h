#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Math/MathVector.h"

#include <span>
#include <vector>

namespace Raven::ph::numerical
{

enum class GridTransportStatus { InvalidInput, UnstableStep, Advanced };

struct GridTransportResult
{
    GridTransportStatus m_Status = GridTransportStatus::InvalidInput;
    std::vector<double> m_Change;
};

// セル配列は X 最速。速度は各セルの正軸面 [長さ/時間]、空 span は静止を表す。
// diffusion は各軸の1ステップあたりの無次元拡散係数。外周面は不透過で、入力対象外。
// 戻り値は輸送による増減量のみ。流出係数合計が1を超える場合、増減量を公開しない。
// 面を一度だけ処理し、上流移流と拡散を組み合わせた輸送量を逆符号で配る。
GridTransportResult ComputeClosedGridTransport(GridIndex extent, GridPosition spacing, double dt,
    GridPosition diffusion, std::span<const double> values, std::span<const math::Vec3> positiveFaceVelocity);

} // namespace Raven::ph::numerical
