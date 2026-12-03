#pragma once

#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"

namespace Raven::ph::numerical
{

// 構築時に Poisson の離散系を複製する。Solve が作業領域を更新するため同時共有は不可。
class GeometricMultigrid
{
public:
    static std::optional<GeometricMultigrid> Create(const PoissonOperator& op);

    // rhs は PoissonOperator::PrepareRhs の結果。出力は最後に完了した V-cycle の解。
    LinearSolveResult Solve(std::span<const double> rhs, std::span<double> solution, const LinearSolveOptions& options);

private:
    GeometricMultigrid() = default;

    struct Row
    {
        std::array<double, 6> m_Weights{};
        std::array<std::uint32_t, 6> m_Neighbors{};
        double m_Shift = 0.0;
        double m_SmootherWeight = 0.0;
    };

    struct Level
    {
        GridIndex m_Extent{};
        std::vector<Row> m_Rows;
        std::vector<std::uint32_t> m_Parent;
        std::vector<double> m_Rhs;
        std::vector<double> m_Value;
        std::vector<double> m_Residual;
    };

    static Level MakeLevel(GridIndex extent);
    static double Diagonal(const Row& row);
    static double ApplyRow(const Row& row, std::span<const double> input, std::size_t cell);
    static void ComputeResidual(Level& level);
    static void Smooth(Level& level);
    bool FactorCoarsest();
    void SolveCoarsest(Level& level);
    void Cycle(std::size_t depth);

    std::vector<Level> m_Levels;
    std::vector<double> m_CoarseFactor;
};

} // namespace Raven::ph::numerical
