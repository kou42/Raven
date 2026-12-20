#pragma once
// Computational Science ロードマップ Phase 5（Continuum）のテスト共通部品です（CM03 の ContinuumAssemblyTests と CM04 の
// ContinuumElasticityTests で共有）。判定の計数、格子の四面体メッシュ生成、材料の作成、疎行列の積、要素変位の取り出し、製造解（CM04 (b)。CA01 でも使用）を提供します。
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <numbers>
#include <span>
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

inline constexpr double Pi = std::numbers::pi;

// (b) 製造解 u = sin(πx) sin(πy) sin(πz)·(1, 1, 1)。f = −div σ(u) = −(μΔu + (λ + μ)∇(∇·u)) を解析的に与えます。
inline MathDVec3 ManufacturedDisplacement(const MathDVec3& point)
{
    const double value = std::sin(Pi * point.x) * std::sin(Pi * point.y) * std::sin(Pi * point.z);
    return {value, value, value};
}

inline MathDVec3 ManufacturedForce(const Continuum::LinearElasticMaterial& material, const MathDVec3& point)
{
    const std::array<double, 3> s{std::sin(Pi * point.x), std::sin(Pi * point.y), std::sin(Pi * point.z)};
    const std::array<double, 3> c{std::cos(Pi * point.x), std::cos(Pi * point.y), std::cos(Pi * point.z)};
    const double product = s[0] * s[1] * s[2];
    const double lambda = material.m_Lambda;
    const double mu = material.m_Mu;
    std::array<double, 3> force{};
    for (std::size_t j = 0; j < 3; ++j)
    {
        // Δu_j = −3π² s、∂_j(∇·u) = Σ_k ∂_j∂_k s = −π² s + π² Σ_{k≠j} cos(πx_j) cos(πx_k) sin(πx_l)（l は残りの軸）。
        double mixed = 0.0;
        for (std::size_t k = 0; k < 3; ++k)
        {
            if (k != j)
            {
                const std::size_t l = 3 - j - k;
                mixed += c[j] * c[k] * s[l];
            }
        }
        force[j] = 3.0 * Pi * Pi * mu * product + (lambda + mu) * Pi * Pi * product - (lambda + mu) * Pi * Pi * mixed;
    }
    return {force[0], force[1], force[2]};
}

// CA05: 全長（3n）の作用を持つ演算子（CSR の SparseMatrix または LinearElasticStiffnessOperator）から、拘束されていない自由度だけの
// K_ff の作用を作ります。拘束自由度を 0 にした全長ベクトルへ広げて掛け、自由自由度を取り出します（MatrixFreeOperator を満たします）。
template<class TOperator>
class FreeDofOperator
{
public:
    FreeDofOperator(const TOperator& op, std::vector<std::size_t> freeDofs)
        : m_pOperator(&op), m_FreeDofs(std::move(freeDofs)), m_Full(op.GetSize(), 0.0), m_Product(op.GetSize(), 0.0)
    {
    }

    std::size_t GetSize() const
    {
        return m_FreeDofs.size();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        std::fill(m_Full.begin(), m_Full.end(), 0.0);
        for (std::size_t i = 0; i < m_FreeDofs.size(); ++i)
        {
            m_Full[m_FreeDofs[i]] = input[i];
        }
        if (m_pOperator->Apply(m_Full, m_Product) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < m_FreeDofs.size(); ++i)
        {
            output[i] = m_Product[m_FreeDofs[i]];
        }
        return true;
    }

private:
    const TOperator* m_pOperator;
    std::vector<std::size_t> m_FreeDofs;
    // Apply は const の契約なので、作業用の全長ベクトルは mutable にします（同時に複数の Apply を呼ばない前提）。
    mutable std::vector<double> m_Full;
    mutable std::vector<double> m_Product;
};
}
