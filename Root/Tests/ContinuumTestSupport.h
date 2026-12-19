#pragma once
// Computational Science ロードマップ Phase 5（Continuum）のテスト共通部品です（CM03 の ContinuumAssemblyTests と CM04 の
// ContinuumElasticityTests で共有）。判定の計数、格子の四面体メッシュ生成、材料の作成、疎行列の積、要素変位の取り出しを行います。
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// テストでは using namespace を使わず、名前空間エイリアスと別名宣言で修飾します（AGENTS.md 3 章）。
namespace ContinuumTest
{
namespace Continuum = Raven::ph::continuum;
using MathDVec3 = Raven::math::DVec3;
using MathSparseMatrix = Raven::math::SparseMatrix<double>;
using ContinuumTetCell = Raven::ph::continuum::TetCell;

inline int g_FailureCount = 0;

inline void Check(bool condition, const std::string& name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name.c_str());
        ++g_FailureCount;
    }
}

struct TetMeshData
{
    std::vector<MathDVec3> m_Points;
    std::vector<ContinuumTetCell> m_Cells;
};

inline double SignedVolume6(const MathDVec3& a, const MathDVec3& b, const MathDVec3& c, const MathDVec3& d)
{
    return MathDVec3::Dot(b - a, MathDVec3::Cross(c - a, d - a));
}

// 格子 n0 × n1 × n2（辺長 h）の直方体を、各立方体の対角線を共有する 6 個の四面体に分けます（Freudenthal 分割。DecTestSupport.h の
// MakeGridSolid と同じ分割）。各セルは体積が正になるよう頂点順を整えます。
inline TetMeshData MakeBox(std::uint32_t n0, std::uint32_t n1, std::uint32_t n2, double h)
{
    TetMeshData mesh;
    auto index = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) { return (k * (n1 + 1) + j) * (n0 + 1) + i; };
    for (std::uint32_t k = 0; k <= n2; ++k)
    {
        for (std::uint32_t j = 0; j <= n1; ++j)
        {
            for (std::uint32_t i = 0; i <= n0; ++i)
            {
                mesh.m_Points.push_back({h * i, h * j, h * k});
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
                for (const auto& order : permutations)
                {
                    std::array<std::uint32_t, 3> offset{0, 0, 0};
                    ContinuumTetCell cell{};
                    cell[0] = index(i, j, k);
                    for (std::size_t step = 0; step < 3; ++step)
                    {
                        offset[order[step]] = 1;
                        cell[step + 1] = index(i + offset[0], j + offset[1], k + offset[2]);
                    }
                    if (SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) < 0.0)
                    {
                        std::swap(cell[2], cell[3]);
                    }
                    mesh.m_Cells.push_back(cell);
                }
            }
        }
    }
    return mesh;
}

inline bool IsOnBoxBoundary(const MathDVec3& point, const MathDVec3& extent)
{
    constexpr double tolerance = 1e-12;
    return point.x <= tolerance || point.y <= tolerance || point.z <= tolerance || point.x >= extent.x - tolerance ||
           point.y >= extent.y - tolerance || point.z >= extent.z - tolerance;
}

inline Continuum::LinearElasticMaterial MakeMaterial(double youngsModulus, double poissonRatio)
{
    const auto material = Continuum::MakeLinearElasticMaterial(youngsModulus, poissonRatio);
    Check(material.HasValue(), "precondition: material");
    return material.HasValue() ? *material : Continuum::LinearElasticMaterial{};
}


inline std::vector<double> Multiply(const MathSparseMatrix& matrix, const std::vector<double>& vector)
{
    std::vector<double> result(matrix.GetSize(), 0.0);
    const bool isApplied = matrix.Apply(vector, result);
    Check(isApplied, "precondition: sparse apply");
    return result;
}

inline double MaxAbs(const std::vector<double>& values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

// 全セルで同じ変位場を要素ごとに取り出し、要素のひずみ・応力を求めます。
inline std::array<double, 12> GatherElementDisplacement(const std::vector<double>& displacement, const ContinuumTetCell& cell)
{
    std::array<double, 12> result{};
    for (std::size_t corner = 0; corner < 4; ++corner)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            result[3 * corner + axis] = displacement[3 * static_cast<std::size_t>(cell[corner]) + axis];
        }
    }
    return result;
}
}
