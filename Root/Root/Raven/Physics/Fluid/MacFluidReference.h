#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

namespace Raven::ph::numerical
{
class AMRHierarchy1D;
}

namespace Raven::ph
{

enum class MacBoundaryType { Solid, Periodic, FreeSurface };

struct MacBoundarySide
{
    MacBoundaryType m_Type = MacBoundaryType::Solid;
    // 自由表面で与える圧力インパルス dt * p / density。単位は m²/s。
    double m_PressureImpulse = 0.0;
};

struct MacAxisBoundary
{
    MacBoundarySide m_Lower;
    MacBoundarySide m_Upper;
};

using MacBoundary = std::array<MacAxisBoundary, 3>;
// 成分ごとに正軸面を保持する。各配列は GridLayout::FaceCentered の X 最速順。
using MacVelocity = std::array<std::vector<double>, 3>;

struct MacProjection
{
    MacVelocity m_Velocity;
    std::vector<double> m_PressureImpulse;
    double m_DivergenceBefore = 0.0;
    double m_DivergenceAfter = 0.0;
};

// CPU 参照実装。閉じた矩形の静止壁、対になった周期面、境界面上の自由表面に対応する。
// 固体面は法線速度ゼロ・接線自由すべり。自由表面の速度サンプルは一定外挿。
std::optional<MacProjection> ProjectMacVelocity(const numerical::GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, const numerical::LinearSolveOptions& options, numerical::LinearWorkspace& workspace);
std::optional<MacVelocity> AdvectMacVelocity(const numerical::GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, double dt);
std::optional<MacVelocity> DiffuseMacVelocity(const numerical::GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, double dt, double kinematicViscosity);

// 一次元方向に変化する接線速度 [m/s] の参照経路。物理端のせん断応力はゼロ。
bool AdvanceAMRShearDiffusion1D(numerical::AMRHierarchy1D& velocity, double kinematicViscosity, double dt);

struct SparseMacProjection
{
    // アクティブタイル順。圧力インパルスはタイル内 X 最速の連続配列。
    std::vector<numerical::SparseTileGrid::FaceTileValues> m_Velocity;
    std::vector<double> m_PressureImpulse;
    double m_DivergenceBefore = 0.0;
    double m_DivergenceAfter = 0.0;
};

// 欠損タイルと領域外の圧力インパルスはゼロ。共有面には両側で同じ面速度を渡す。
std::optional<SparseMacProjection> ProjectSparseMacVelocity(const numerical::SparseTileGrid& grid,
    const numerical::GridPosition& spacing, std::span<const numerical::SparseTileGrid::FaceTileValues> velocity,
    const numerical::LinearSolveOptions& options, numerical::LinearWorkspace& workspace);

} // namespace Raven::ph
