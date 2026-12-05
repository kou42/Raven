#pragma once

#include "Raven/Physics/Numerical/Grid/GridLayout.h"

namespace Raven::ph::numerical::stencil
{

// 呼び出し側が配置、範囲、バッファの寿命を検証してから渡す非所有参照。
struct GridSamples
{
    const double* m_pData = nullptr;
    GridStrides m_Strides{};

    template <bool IsContiguous = false>
    std::size_t Offset(const GridIndex& index) const;

    double Read(const GridIndex& index) const { return m_pData[Offset(index)]; }
};

template <typename TSamples>
double Difference(const TSamples& values, const GridIndex& lower, const GridIndex& upper, double spacing);

template <typename TSamples>
double GradientInterior(const TSamples& cells, std::size_t axis, GridIndex face, double spacing);

template <typename TSamples>
double Divergence(const std::array<TSamples, 3>& faces, GridIndex cell, const GridPosition& spacing);

template <GridPlacement Input, typename TSamples>
double Curl(const TSamples& firstValues, const TSamples& secondValues, GridIndex index,
    std::size_t first, std::size_t second, const GridPosition& spacing);

template <bool IsContiguous, typename TSamples>
double LaplacianInterior(const TSamples& cells, GridIndex cell, const GridPosition& spacing);

} // namespace Raven::ph::numerical::stencil

#include "Raven/Physics/Numerical/Operators/Stencil/GridDifferentialStencil.inl"
