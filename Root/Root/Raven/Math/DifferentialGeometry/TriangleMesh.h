#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

namespace Raven::math
{
using TriangleIndices = std::array<std::size_t, 3>;

template<std::floating_point T>
struct SurfaceCurvature
{
    std::optional<T> m_Gaussian;
    std::optional<T> m_BoundaryAngleDeficit;
    std::optional<Vector<T, 3>> m_MeanCurvatureNormal;
};

template<std::floating_point T>
struct PrincipalCurvature
{
    T m_Maximum;
    T m_Minimum;
    std::optional<Vector<T, 3>> m_MaximumDirection;
    std::optional<Vector<T, 3>> m_MinimumDirection;
};

// 頂点と三角形を所有します。辺が対向する向きで共有された多様体を受け付けます。
// 重複・退化面、範囲外の添字、非有限座標、非多様体は nullopt です。孤立頂点は許容します。
template<std::floating_point T>
class DifferentialTriangleMesh
{
public:
    [[nodiscard]] static std::optional<DifferentialTriangleMesh> Build(
        std::span<const Vector<T, 3>> positions, std::span<const TriangleIndices> triangles);

    // K は正半定値の剛性行列（連続系の -Δ）、M は頂点に面積を 1/3 ずつ割り当てた集中質量です。
    [[nodiscard]] const SparseMatrix<T>& GetStiffness() const;
    [[nodiscard]] std::span<const T> GetMassDiagonal() const;

    // 内部頂点は角度欠損/面積と K·p/(2M)。境界は積分境界曲率 π-Σθ を返します。
    [[nodiscard]] std::vector<SurfaceCurvature<T>> ComputeCurvature() const;

    // 内部頂点で法線変化を最小二乗で近似します。外向きに張られた球の主曲率は正です。
    // 頂点近傍が退化していれば失敗、主曲率がほぼ等しければ方向は未定義です。
    [[nodiscard]] std::optional<PrincipalCurvature<T>> EstimatePrincipalCurvature(std::size_t vertex) const;

    // 距離は頂点座標と同じ単位で、始点のない成分は +∞ です。空または不正な始点は失敗です。
    [[nodiscard]] std::optional<std::vector<T>> EdgeDistances(std::span<const std::size_t> sources) const;

    // 成分ごとに t = timeScale·(平均辺長)^2。反復解法が収束しない場合は nullopt です。
    [[nodiscard]] std::optional<std::vector<T>> HeatDistances(
        std::span<const std::size_t> sources, T timeScale = T{1},
        const IterativeSolveOptions<T>& options = {}) const;

private:
    struct Face
    {
        TriangleIndices m_Indices;
        std::array<Vector<T, 3>, 3> m_Gradients;
        T m_Area;
    };

    struct Neighbor
    {
        std::size_t m_Vertex;
        T m_Length;
    };

    explicit DifferentialTriangleMesh(SparseMatrix<T> stiffness);
    [[nodiscard]] bool HasValidSources(std::span<const std::size_t> sources) const;

    SparseMatrix<T> m_Stiffness;
    std::vector<Vector<T, 3>> m_Positions;
    std::vector<Face> m_Faces;
    std::vector<std::vector<Neighbor>> m_Neighbors;
    std::vector<T> m_Mass;
    std::vector<T> m_AngleSums;
    std::vector<Vector<T, 3>> m_Normals;
    std::vector<bool> m_IsBoundary;
};
}

#include "Raven/Math/DifferentialGeometry/TriangleMesh.inl"
