#pragma once

#include "Raven/Physics/Numerical/Boundary/GridBoundary.h"
#include "Raven/Physics/Numerical/Grid/FieldView.h"

namespace Raven::ph::numerical
{

using ScalarGridView = FieldView<const double>;
using VectorGridView = std::array<ScalarGridView, 3>;

// 配置と添字を検証してから、内部セル・境界の各ステンシルへ委譲する。
// MAC のセル値から面の正軸微分（下端では外向きと逆符号）を求める。
// 係数は利用側が面ごとに与える。Flux は係数を掛けず指定値をそのまま使用する。
std::optional<double> Gradient(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridBoundary& boundary, GridAxis axis, GridIndex face, double faceCoefficient = 1.0);

std::optional<double> Divergence(const GridGeometry& geometry, const VectorGridView& faces, GridIndex cell);

// Yee の辺中心から面中心への回転。面の接線を構成する4辺を使用する。
std::optional<double> CurlEdgesToFace(const GridGeometry& geometry, const VectorGridView& edges,
    GridAxis axis, GridIndex face);

// MAC の面中心から辺中心への回転。必要な4面が領域に含まれる内部辺が対象。
std::optional<double> CurlFacesToEdge(const GridGeometry& geometry, const VectorGridView& faces,
    GridAxis axis, GridIndex edge);

// 隣接面の Gradient を Divergence と同じ差分で合成する。
std::optional<double> Laplacian(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridBoundary& boundary, GridIndex cell);

} // namespace Raven::ph::numerical
