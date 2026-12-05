#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"

namespace Raven::ph::numerical
{

struct UpwindWeights
{
    double m_FromCell;
    double m_FromNeighbor;
};

// signedFlow は dt * speed / spacing。diffusion は1ステップの無次元係数。
UpwindWeights ComputeUpwindWeights(double signedFlow, double diffusion);

// 一つの面の輸送量を差し引き・加算し、両セルに同じ輸送量を適用する。
void AccumulateConservativeFlux(UpwindWeights weights, double cellValue, double neighborValue,
    double& cellChange, double& neighborChange);

// 検証済みの dt・セル幅を使い、格子座標で出発点へ遡る。非有限の出発点は失敗とする。
std::optional<GridPosition> TraceSemiLagrangianDeparture(GridPosition position, const GridPosition& velocity,
    const GridPosition& spacing, double dt);

} // namespace Raven::ph::numerical
