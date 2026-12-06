#pragma once

#include "Raven/Physics/Numerical/Linear/LinearSolver.h"
#include "Raven/Physics/Numerical/Operators/GridDifferential.h"

namespace Raven::ph::numerical
{

class SparseTileGrid;

class PoissonOperator final : public LinearOperator
{
public:
    // 面係数は正かつ有限。周期面の両端は同一係数を指定する。
    // Dirichlet がない場合は、原点側のセル (0,0,0) の基準値が必要。
    // 係数と境界値は構築時に取り込み、ビューの参照は保持しない。
    static std::optional<PoissonOperator> Create(const GridGeometry& geometry, const VectorGridView& faceCoefficients,
        const GridBoundary& boundary, std::optional<double> referenceValue = std::nullopt);

    std::size_t GetSize() const override;
    bool Apply(std::span<const double> input, std::span<double> output) const override;
    bool GetDiagonal(std::span<double> output) const override;
    bool IsSymmetricPositiveDefinite() const override;

    // 体積ソースに境界項を加える。定数零空間がある場合は、適合条件を満たす
    // 丸め誤差レベルの平均だけを除去し、基準セルの列消去を右辺に反映する。
    std::optional<std::vector<double>> PrepareRhs(std::span<const double> source,
        double compatibilityTolerance = 1e-12) const;

private:
    friend class GeometricMultigrid;
    friend class GPUGridPoisson;
    explicit PoissonOperator(const GridLayout& cells, std::optional<double> referenceValue);
    std::size_t PositiveNeighbor(std::size_t cell, std::size_t axis) const;

    GridLayout m_Cells;
    std::optional<double> m_ReferenceValue;
    std::vector<std::array<double, 3>> m_PositiveWeights;
    std::vector<double> m_DirichletDiagonal;
    std::vector<double> m_Diagonal;
    std::vector<double> m_BoundaryRhs;
};

// ゼロ背景を固定した -Laplacian。生成時のアクティブタイルと接続を所有する。
class SparsePoissonOperator final
{
public:
    static std::optional<SparsePoissonOperator> Create(const SparseTileGrid& grid, const GridPosition& spacing);

    // ベクトルはこのタイル順で、各タイルの内部セルは X 最速。
    std::span<const GridIndex> GetActiveTiles() const;
    std::size_t GetSize() const;
    bool Apply(std::span<const double> input, std::span<double> output) const;
    bool GetDiagonal(std::span<double> output) const;
    bool IsSymmetricPositiveDefinite() const;

private:
    using NeighborOffsets = std::array<std::array<std::size_t, 2>, 3>;
    SparsePoissonOperator() = default;

    std::vector<GridIndex> m_ActiveTiles;
    // 各軸の下側・上側タイルの先頭セル。接続がなければ GetSize()。
    std::vector<NeighborOffsets> m_NeighborOffsets;
    GridPosition m_Weights{};
    double m_Diagonal = 0.0;
};

} // namespace Raven::ph::numerical
