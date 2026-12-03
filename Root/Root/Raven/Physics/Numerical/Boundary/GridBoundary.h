#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"

namespace Raven::ph::numerical
{

enum class GridBoundaryType { Dirichlet, Neumann, Periodic, Flux };

struct GridBoundaryCondition
{
    GridBoundaryType m_Type = GridBoundaryType::Neumann;
    // Dirichlet は面の値、Neumann は外向き微分、Flux は外向き係数付き流束。
    // Periodic に値は不要。同一軸の両端を指定する。
    double m_Value = 0.0;
};

struct GridAxisBoundary
{
    GridBoundaryCondition m_Lower;
    GridBoundaryCondition m_Upper;
};

using GridBoundary = std::array<GridAxisBoundary, 3>;

} // namespace Raven::ph::numerical
