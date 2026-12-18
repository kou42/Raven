#pragma once
// Computational Science ロードマップ Phase 4（DEC）のテスト共通部品です（DE02〜DE04 のテストと計測、DA01〜DA07 のテストで共有）。
// 座標付きの三角形メッシュの生成、HalfEdgeMesh・DecComplex2D の構築、既存 DifferentialTriangleMesh への変換を行います。
#include "Raven/Geometry/DEC/DecPoisson.h"
#include "Raven/Math/DifferentialGeometry/TriangleMesh.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <vector>

namespace DecTest
{
using MathDVec3 = Raven::math::DVec3;

inline int g_FailureCount = 0;

inline void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

struct SurfaceMesh
{
    std::vector<MathDVec3> m_Positions;
    std::vector<std::array<std::uint32_t, 3>> m_Triangles;
    // 境界頂点（Dirichlet 条件を与える頂点）。
    std::vector<std::uint32_t> m_Boundary;
};

// [0, 1]² を n × n の正方形セルに分け、各セルを対角線で 2 つの直角二等辺三角形にします（z = 0、+z から見て反時計回り）。
inline SurfaceMesh MakeSquare(std::uint32_t n)
{
    SurfaceMesh mesh;
    for (std::uint32_t j = 0; j <= n; ++j)
    {
        for (std::uint32_t i = 0; i <= n; ++i)
        {
            mesh.m_Positions.push_back({static_cast<double>(i) / n, static_cast<double>(j) / n, 0.0});
            if (i == 0 || j == 0 || i == n || j == n)
            {
                mesh.m_Boundary.push_back(j * (n + 1) + i);
            }
        }
    }
    for (std::uint32_t j = 0; j < n; ++j)
    {
        for (std::uint32_t i = 0; i < n; ++i)
        {
            const std::uint32_t a = j * (n + 1) + i;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + n + 1;
            const std::uint32_t d = c + 1;
            mesh.m_Triangles.push_back({a, b, d});
            mesh.m_Triangles.push_back({a, d, c});
        }
    }
    return mesh;
}

// 単位球の上半分（z ≥ 0）。正八面体の上側 4 面をそれぞれ n² 個の三角形に分割し、頂点を球面へ射影します。
// 境界は赤道（z = 0）で、外側から見て反時計回りです。
inline SurfaceMesh MakeHemisphere(std::uint32_t n)
{
    SurfaceMesh mesh;
    // 分割前の格子点は n 倍すると整数座標になるので、それをキーに面どうしで共有する頂点を同一視します。
    std::map<std::array<int, 3>, std::uint32_t> ids;
    const std::array<std::array<int, 3>, 4> lower{{{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}}};
    const std::array<int, 3> pole{0, 0, 1};
    auto vertex = [&](const std::array<int, 3>& a, const std::array<int, 3>& b, std::uint32_t i, std::uint32_t j)
    {
        std::array<int, 3> key{};
        const int k = static_cast<int>(n - i - j);
        for (int axis = 0; axis < 3; ++axis)
        {
            key[axis] = a[axis] * k + b[axis] * static_cast<int>(i) + pole[axis] * static_cast<int>(j);
        }
        const auto [position, inserted] = ids.try_emplace(key, static_cast<std::uint32_t>(mesh.m_Positions.size()));
        if (inserted == true)
        {
            const MathDVec3 p{static_cast<double>(key[0]), static_cast<double>(key[1]), static_cast<double>(key[2])};
            mesh.m_Positions.push_back(p / p.Length());
            if (key[2] == 0)
            {
                mesh.m_Boundary.push_back(position->second);
            }
        }
        return position->second;
    };
    for (std::size_t face = 0; face < 4; ++face)
    {
        const auto& a = lower[face];
        const auto& b = lower[(face + 1) % 4];
        for (std::uint32_t j = 0; j < n; ++j)
        {
            for (std::uint32_t i = 0; i + j < n; ++i)
            {
                // 面 (a, b, pole) の格子。P(i, j) = a + (b − a)·i/n + (pole − a)·j/n。
                mesh.m_Triangles.push_back({vertex(a, b, i, j), vertex(a, b, i + 1, j), vertex(a, b, i, j + 1)});
                if (i + j + 1 < n)
                {
                    mesh.m_Triangles.push_back({vertex(a, b, i + 1, j), vertex(a, b, i + 1, j + 1), vertex(a, b, i, j + 1)});
                }
            }
        }
    }
    return mesh;
}

// 外向き反時計回りの正八面体（全面が正三角形）。
inline SurfaceMesh MakeOctahedron()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    mesh.m_Triangles = {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
    return mesh;
}

// 以下 3 つは DA01・DA02 のテストで共有します。
// 平面の正三角形だけからなる菱形のパッチ（(n + 1)² 頂点、2n² 面、+z から見て反時計回り）。
// 格子点 (i, j) の位置は i·(1, 0) + j·(1/2, √3/2) です。
inline SurfaceMesh MakeEquilateralPatch(std::uint32_t n)
{
    SurfaceMesh mesh;
    const double height = std::sqrt(3.0) / 2.0;
    for (std::uint32_t j = 0; j <= n; ++j)
    {
        for (std::uint32_t i = 0; i <= n; ++i)
        {
            mesh.m_Positions.push_back({static_cast<double>(i) + 0.5 * static_cast<double>(j), height * static_cast<double>(j), 0.0});
        }
    }
    for (std::uint32_t j = 0; j < n; ++j)
    {
        for (std::uint32_t i = 0; i < n; ++i)
        {
            const std::uint32_t a = j * (n + 1) + i;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + n + 1;
            const std::uint32_t d = c + 1;
            mesh.m_Triangles.push_back({a, b, c});
            mesh.m_Triangles.push_back({b, d, c});
        }
    }
    return mesh;
}

// DE03 の 1 次関数再現と同じ、内部頂点を平面内でずらした正方形（鈍角の面を含み得る）。
inline SurfaceMesh MakePerturbedSquare(std::uint32_t n)
{
    SurfaceMesh mesh = MakeSquare(n);
    std::uint32_t moved = 0;
    for (MathDVec3& p : mesh.m_Positions)
    {
        if (p.x > 0.0 && p.x < 1.0 && p.y > 0.0 && p.y < 1.0)
        {
            p.x += 0.02 * std::sin(17.0 * static_cast<double>(moved));
            p.y += 0.02 * std::cos(11.0 * static_cast<double>(moved));
            ++moved;
        }
    }
    return mesh;
}

// 共有辺の両側の対角が約 157.4° の 2 枚（DE02 の TestNonPositiveStar1 と同じ構成）。
inline SurfaceMesh MakeObtusePair()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {2, 0, 0}, {1, 0.2, 0}, {1, -0.2, 0}};
    mesh.m_Triangles = {{0, 1, 2}, {1, 0, 3}};
    return mesh;
}

// 座標付きのトーラス（DA04 のテストから移動し、DA04・DA05 で共有）（大半径 R、小半径 r、周方向 n 個 × 断面方向 m 個の頂点）。断面方向の格子を周方向に 1 段進むごとに
// 半分ずらし、各セルを 2 枚の三角形 (a, b, c)、(c, b, d) にします。n は偶数（1 周で m/2 ではなく n/2 段ずれるため、
// 継ぎ目で頂点番号を n/2 だけずらしてつなぎます）。同じ頂点数の直交格子は台形のセルの対角線で ⋆1 = 0 になるので使いません。
inline SurfaceMesh MakeTorus(std::uint32_t n, std::uint32_t m, double majorRadius, double minorRadius)
{
    SurfaceMesh mesh;
    const double pi = std::numbers::pi;
    for (std::uint32_t i = 0; i < n; ++i)
    {
        for (std::uint32_t j = 0; j < m; ++j)
        {
            const double u = 2.0 * pi * static_cast<double>(i) / static_cast<double>(n);
            const double v = 2.0 * pi * (static_cast<double>(j) + 0.5 * static_cast<double>(i)) / static_cast<double>(m);
            const double ring = majorRadius + minorRadius * std::cos(v);
            mesh.m_Positions.push_back({ring * std::cos(u), ring * std::sin(u), minorRadius * std::sin(v)});
        }
    }
    auto index = [&](std::uint32_t i, std::uint32_t j)
    {
        if (i >= n)
        {
            i -= n;
            j += n / 2;
        }
        return i * m + (j % m);
    };
    for (std::uint32_t i = 0; i < n; ++i)
    {
        for (std::uint32_t j = 0; j < m; ++j)
        {
            const std::uint32_t a = index(i, j);
            const std::uint32_t b = index(i + 1, j);
            const std::uint32_t c = index(i, j + 1);
            const std::uint32_t d = index(i + 1, j + 1);
            mesh.m_Triangles.push_back({a, b, c});
            mesh.m_Triangles.push_back({c, b, d});
        }
    }
    return mesh;
}

inline double Determinant(const MathDVec3& a, const MathDVec3& b, const MathDVec3& c, const MathDVec3& d)
{
    return MathDVec3::Dot(b - a, MathDVec3::Cross(c - a, d - a));
}

// DA06 のテストから移動（DA06・DA07 で共有）。格子 n0 × n1 × n2 の立方体を、各立方体の主対角線 (0,0,0)–(1,1,1) を共有する 6 個の四面体に分けます（Freudenthal 分割）。
// 隣り合う立方体で共有面の分割が一致するため、全体で整合した四面体分割になります。skip に含まれる立方体は除きます。
// 各セルは体積が正になるように頂点の順を整えます（BuildTetMesh が正の向きだけを受理するため）。
struct GridSolid
{
    std::vector<MathDVec3> m_Points;
    std::vector<Raven::geometry::TetVertices> m_Cells;
};

inline GridSolid MakeGridSolid(std::uint32_t n0, std::uint32_t n1, std::uint32_t n2, const std::set<std::array<std::uint32_t, 3>>& skip)
{
    GridSolid solid;
    auto index = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) { return (k * (n1 + 1) + j) * (n0 + 1) + i; };
    for (std::uint32_t k = 0; k <= n2; ++k)
    {
        for (std::uint32_t j = 0; j <= n1; ++j)
        {
            for (std::uint32_t i = 0; i <= n0; ++i)
            {
                solid.m_Points.push_back({static_cast<double>(i), static_cast<double>(j), static_cast<double>(k)});
            }
        }
    }
    const std::array<std::array<std::uint32_t, 3>, 6> permutations{{{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    for (std::uint32_t k = 0; k < n2; ++k)
    {
        for (std::uint32_t j = 0; j < n1; ++j)
        {
            for (std::uint32_t i = 0; i < n0; ++i)
            {
                if (skip.contains({i, j, k}) == true)
                {
                    continue;
                }
                for (const auto& order : permutations)
                {
                    std::array<std::uint32_t, 3> offset{0, 0, 0};
                    Raven::geometry::TetVertices cell{};
                    cell[0] = index(i, j, k);
                    for (std::size_t step = 0; step < 3; ++step)
                    {
                        offset[order[step]] = 1;
                        cell[step + 1] = index(i + offset[0], j + offset[1], k + offset[2]);
                    }
                    if (Determinant(solid.m_Points[cell[0]], solid.m_Points[cell[1]], solid.m_Points[cell[2]], solid.m_Points[cell[3]]) < 0.0)
                    {
                        std::swap(cell[2], cell[3]);
                    }
                    solid.m_Cells.push_back(cell);
                }
            }
        }
    }
    return solid;
}

// DA07: 四面体の P1 有限要素の剛性 K_ij = Σ_t 体積·∇λi·∇λj（疎、(行, 列) → 値）。DecHodgeStar3D とは独立に、
// 辺ベクトル u = p1−p0、v = p2−p0、w = p3−p0 の双対基底 ∇λ1 = (v×w)/det、∇λ2 = (w×u)/det、∇λ3 = (u×v)/det、
// ∇λ0 = −(∇λ1 + ∇λ2 + ∇λ3)（det = u·(v×w) = 6·体積）から組みます。
inline std::map<std::pair<std::size_t, std::size_t>, double> AssembleP1Stiffness3D(const std::vector<MathDVec3>& points,
                                                                                    const std::vector<Raven::geometry::TetVertices>& cells)
{
    std::map<std::pair<std::size_t, std::size_t>, double> stiffness;
    for (const Raven::geometry::TetVertices& cell : cells)
    {
        const MathDVec3 u = points[cell[1]] - points[cell[0]];
        const MathDVec3 v = points[cell[2]] - points[cell[0]];
        const MathDVec3 w = points[cell[3]] - points[cell[0]];
        const double determinant = MathDVec3::Dot(u, MathDVec3::Cross(v, w));
        std::array<MathDVec3, 4> gradients{};
        gradients[1] = MathDVec3::Cross(v, w) / determinant;
        gradients[2] = MathDVec3::Cross(w, u) / determinant;
        gradients[3] = MathDVec3::Cross(u, v) / determinant;
        gradients[0] = (gradients[1] + gradients[2] + gradients[3]) * -1.0;
        const double volume = determinant / 6.0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            for (std::size_t j = 0; j < 4; ++j)
            {
                stiffness[{cell[i], cell[j]}] += volume * MathDVec3::Dot(gradients[i], gradients[j]);
            }
        }
    }
    return stiffness;
}

struct DecMesh
{
    std::optional<Raven::geometry::HalfEdgeMesh> m_HalfEdge;
    std::optional<Raven::geometry::DecComplex2D> m_Complex;
};

inline DecMesh BuildDec(const SurfaceMesh& mesh)
{
    DecMesh result;
    auto halfEdge = Raven::geometry::HalfEdgeMesh::Build(static_cast<std::uint32_t>(mesh.m_Positions.size()),
                                                         Raven::geometry::PolygonList::FromTriangles(mesh.m_Triangles));
    if (halfEdge.HasValue() == false)
    {
        return result;
    }
    result.m_HalfEdge.emplace(std::move(*halfEdge));
    auto complex = Raven::geometry::DecComplex2D::Build(*result.m_HalfEdge);
    if (complex.HasValue() == true)
    {
        result.m_Complex.emplace(std::move(*complex));
    }
    return result;
}

// 既存の Math の DDG（DifferentialTriangleMesh<double>）で同じメッシュを組みます（独立参照）。
inline std::optional<Raven::math::DifferentialTriangleMesh<double>> BuildDdg(const SurfaceMesh& mesh)
{
    std::vector<Raven::math::TriangleIndices> triangles;
    for (const auto& triangle : mesh.m_Triangles)
    {
        triangles.push_back({triangle[0], triangle[1], triangle[2]});
    }
    return Raven::math::DifferentialTriangleMesh<double>::Build(mesh.m_Positions, triangles);
}

inline std::map<std::pair<std::size_t, std::size_t>, double> ToMap(const Raven::math::SparseMatrix<double>& matrix)
{
    std::map<std::pair<std::size_t, std::size_t>, double> entries;
    const auto offsets = matrix.GetRowOffsets();
    const auto columns = matrix.GetColumnIndices();
    const auto values = matrix.GetValues();
    for (std::size_t row = 0; row + 1 < offsets.size(); ++row)
    {
        for (std::size_t k = offsets[row]; k < offsets[row + 1]; ++k)
        {
            entries[{row, columns[k]}] = values[k];
        }
    }
    return entries;
}
}
