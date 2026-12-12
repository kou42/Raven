#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <functional>
#include <span>
#include <vector>

namespace Raven::geometry
{
struct PoissonOptions
{
    double m_MinDistance = 0.1;
    std::uint64_t m_Seed = 0;
    std::size_t m_Attempts = 30;
    std::size_t m_MaxGridCells = 1u << 24;
};

struct PoissonSamples2D
{
    std::vector<math::DVec2> m_Points;
    std::size_t m_GridCells = 0;
};

struct PoissonSamples3D
{
    std::vector<math::DVec3> m_Points;
    std::size_t m_GridCells = 0;
};

// 原点から extent 未満の直方体全体を生成し、任意の領域判定で切り取る。
// 判定は同期的に呼び、保持しない。狭い領域では成功時にも空になり得る。
[[nodiscard]] GeometryResult<PoissonSamples2D> SamplePoissonDisk2D(const math::DVec2& extent, const PoissonOptions& options,
                                                                   const std::function<bool(const math::DVec2&)>& contains = {});
[[nodiscard]] GeometryResult<PoissonSamples3D> SamplePoissonDisk3D(const math::DVec3& extent, const PoissonOptions& options,
                                                                   const std::function<bool(const math::DVec3&)>& contains = {});

using Density2D = std::function<double(const math::DVec2&)>;
enum class CvtMethod
{
    Lloyd,
    LBFGS
};
enum class CvtStop
{
    Converged,
    IterationLimit,
    LineSearchFailed
};

struct CvtOptions
{
    CvtMethod m_Method = CvtMethod::Lloyd;
    std::size_t m_MaxIterations = 100;
    double m_GradientTolerance = 1e-8;
    // 空なら全点可動。非零の点はセル構築に参加するが、位置を変えない。
    std::vector<std::uint8_t> m_Fixed;
    Density2D m_Density;
};

struct CvtEvaluation
{
    double m_Energy = 0;
    std::vector<double> m_Mass;
    std::vector<math::DVec2> m_Centroids;
    std::vector<math::DVec2> m_Gradient;
};

struct CvtResult
{
    std::vector<math::DVec2> m_Sites;
    // 初期値と各受理ステップのエネルギー。反復回数は要素数 - 1。
    std::vector<double> m_Energies;
    CvtStop m_Stop = CvtStop::IterationLimit;
};

// region は反時計回りの凸多角形。密度は正の有限値、未指定なら一様。
// 空セルの重心は現在位置とし、質量と勾配を 0 にする。
[[nodiscard]] GeometryResult<CvtEvaluation> EvaluateCvt2D(std::span<const math::DVec2> sites, std::span<const math::DVec2> region,
                                                          const Density2D& density = {});
[[nodiscard]] GeometryResult<CvtResult> OptimizeCvt2D(std::span<const math::DVec2> sites, std::span<const math::DVec2> region,
                                                      const CvtOptions& options = {});
}
