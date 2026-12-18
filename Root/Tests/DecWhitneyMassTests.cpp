// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA03 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA03）。
// Whitney/Galerkin 質量行列（BuildWhitneyMass）について、求積による独立な参照値との一致、M0 の行和 = ⋆0、
// d0ᵀ M1 d0 = 既存 DifferentialTriangleMesh の K、対称正定値性、一定の 1-form の再現、失敗入力を確かめ、
// 対角 Hodge star ⋆1 との差を記録します。判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/DEC/DecWhitneyMass.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA03 開始時に固定）: 行列・二次形式の比較は、比べる量の最大値に対する相対誤差 1e−12（DE02 と同じ）。
// 正定値性は小規模メッシュの密な Cholesky 分解のピボットがすべて正であること。
constexpr double RelativeTolerance = 1e-12;

using EntryMap = std::map<std::pair<std::size_t, std::size_t>, double>;

double MaxAbs(const EntryMap& entries)
{
    double value = 0.0;
    for (const auto& item : entries)
    {
        value = std::max(value, std::abs(item.second));
    }
    return value;
}

// a と b の差の最大値を、a・b の最大成分に対する比で返します（片方にしかない成分は 0 と比べます）。
double RelativeDifference(const EntryMap& a, const EntryMap& b)
{
    double difference = 0.0;
    for (const auto& [key, value] : a)
    {
        const auto other = b.find(key);
        difference = std::max(difference, std::abs(value - (other == b.end() ? 0.0 : other->second)));
    }
    for (const auto& [key, value] : b)
    {
        if (a.find(key) == a.end())
        {
            difference = std::max(difference, std::abs(value));
        }
    }
    const double scale = std::max(MaxAbs(a), MaxAbs(b));
    return scale > 0.0 ? difference / scale : difference;
}

// 求積による独立な参照値です。三角形の辺の中点 3 点の求積（重み 面積 / 3）は 2 次多項式に対して厳密で、
// λ_p λ_q と Whitney 形式どうしの内積（λ の 2 次式 × 定数の勾配）を厳密に積分します。勾配は ∇λ_p = n̂ × (p_r − p_q) / (2·面積)
// （(p, q, r) は面の頂点順に巡回）で直接求め、BuildWhitneyMass の cot による式とは別の経路で計算します。
struct Reference
{
    EntryMap m_Mass0;
    EntryMap m_Mass1;
};

Reference BuildReference(const SurfaceMesh& mesh, const Geo::DecComplex2D& complex)
{
    Reference reference;
    // 頂点の組 → 辺番号と、その辺の始点。
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> edgeOf;
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        edgeOf[{std::min(decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value), std::max(decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value)}] = edge;
    }
    for (const auto& triangle : mesh.m_Triangles)
    {
        const std::array<MathDVec3, 3> p{mesh.m_Positions[triangle[0]], mesh.m_Positions[triangle[1]], mesh.m_Positions[triangle[2]]};
        const MathDVec3 normal = MathDVec3::Cross(p[1] - p[0], p[2] - p[0]);
        const double area = normal.Length() * 0.5;
        const MathDVec3 unit = normal / normal.Length();
        std::array<MathDVec3, 3> gradient;
        for (std::size_t q = 0; q < 3; ++q)
        {
            gradient[q] = MathDVec3::Cross(unit, p[(q + 2) % 3] - p[(q + 1) % 3]) / (2.0 * area);
        }
        // 求積点 m（辺 (m, m+1) の中点）での λ。
        std::array<std::array<double, 3>, 3> lambda{};
        for (std::size_t point = 0; point < 3; ++point)
        {
            lambda[point][point] = 0.5;
            lambda[point][(point + 1) % 3] = 0.5;
        }
        for (std::size_t q = 0; q < 3; ++q)
        {
            for (std::size_t r = 0; r < 3; ++r)
            {
                double value = 0.0;
                for (std::size_t point = 0; point < 3; ++point)
                {
                    value += lambda[point][q] * lambda[point][r] * area / 3.0;
                }
                reference.m_Mass0[{triangle[q], triangle[r]}] += value;
            }
        }
        // 面の 3 辺（DecComplex2D の向き）と、その始点・終点の局所番号。
        std::array<std::uint32_t, 3> edges{};
        std::array<std::array<std::size_t, 2>, 3> ends{};
        for (std::size_t local = 0; local < 3; ++local)
        {
            const std::uint32_t u = triangle[local];
            const std::uint32_t v = triangle[(local + 1) % 3];
            edges[local] = edgeOf.at({std::min(u, v), std::max(u, v)});
            const Geo::DecEdge& decEdge = complex.GetEdge(Geo::EdgeIndex{edges[local]});
            const std::size_t origin = decEdge.m_Origin.m_Value == u ? local : (local + 1) % 3;
            ends[local] = {origin, origin == local ? (local + 1) % 3 : local};
        }
        for (std::size_t e = 0; e < 3; ++e)
        {
            for (std::size_t f = 0; f < 3; ++f)
            {
                double value = 0.0;
                for (std::size_t point = 0; point < 3; ++point)
                {
                    const auto whitney = [&](std::size_t edge)
                    {
                        const std::size_t i = ends[edge][0];
                        const std::size_t j = ends[edge][1];
                        return gradient[j] * lambda[point][i] - gradient[i] * lambda[point][j];
                    };
                    value += MathDVec3::Dot(whitney(e), whitney(f)) * area / 3.0;
                }
                reference.m_Mass1[{edges[e], edges[f]}] += value;
            }
        }
    }
    return reference;
}

struct NamedMesh
{
    const char* m_Name = "";
    SurfaceMesh m_Mesh;
    bool m_IsPlanar = false;
};

// 固定 seed の乱数で頂点をずらした 3 次元の 3×3 格子（面の向きは保ったまま z も動かします）。
SurfaceMesh MakeRandomSurface()
{
    SurfaceMesh mesh = MakeSquare(3);
    std::mt19937 random(20261218);
    std::uniform_real_distribution<double> offset(-0.08, 0.08);
    for (MathDVec3& p : mesh.m_Positions)
    {
        p.x += offset(random);
        p.y += offset(random);
        p.z += 2.0 * offset(random);
    }
    return mesh;
}

std::vector<NamedMesh> MakeMeshes()
{
    std::vector<NamedMesh> meshes;
    meshes.push_back({"square 8", MakeSquare(8), true});
    meshes.push_back({"perturbed square 8", MakePerturbedSquare(8), true});
    meshes.push_back({"equilateral patch 6", MakeEquilateralPatch(6), true});
    meshes.push_back({"obtuse pair", MakeObtusePair(), true});
    meshes.push_back({"random surface 3", MakeRandomSurface(), false});
    meshes.push_back({"octahedron", MakeOctahedron(), false});
    meshes.push_back({"hemisphere 4", MakeHemisphere(4), false});
    meshes.push_back({"hemisphere 16", MakeHemisphere(16), false});
    return meshes;
}

// 密な Cholesky 分解で対称正定値性を確かめ、最小のピボットを返します（正でないピボットが出たら NaN）。
double MinimumCholeskyPivot(const EntryMap& entries, std::size_t size)
{
    std::vector<double> matrix(size * size, 0.0);
    for (const auto& [key, value] : entries)
    {
        matrix[key.first * size + key.second] = value;
    }
    double minimum = std::numeric_limits<double>::infinity();
    for (std::size_t column = 0; column < size; ++column)
    {
        double pivot = matrix[column * size + column];
        for (std::size_t k = 0; k < column; ++k)
        {
            pivot -= matrix[column * size + k] * matrix[column * size + k];
        }
        if (pivot <= 0.0)
        {
            return std::numeric_limits<double>::quiet_NaN();
        }
        minimum = std::min(minimum, pivot);
        const double root = std::sqrt(pivot);
        matrix[column * size + column] = root;
        for (std::size_t row = column + 1; row < size; ++row)
        {
            double value = matrix[row * size + column];
            for (std::size_t k = 0; k < column; ++k)
            {
                value -= matrix[row * size + k] * matrix[column * size + k];
            }
            matrix[row * size + column] = value / root;
        }
    }
    return minimum;
}

void TestMeshes()
{
    std::printf("mesh                  V     E     nnz M0  nnz M1  ref M0     ref M1     dMd vs K   min chol M0  min chol M1  max|diag M1 - star1|/max star1\n");
    for (const NamedMesh& named : MakeMeshes())
    {
        const SurfaceMesh& mesh = named.m_Mesh;
        const DecMesh dec = BuildDec(mesh);
        const auto ddg = BuildDdg(mesh);
        if (dec.m_Complex.has_value() == false || ddg.has_value() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        auto mass = Geo::BuildWhitneyMass(*dec.m_Complex, mesh.m_Positions);
        auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
        if (mass.HasValue() == false || star.HasValue() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        const EntryMap mass0 = ToMap(mass->m_Mass0);
        const EntryMap mass1 = ToMap(mass->m_Mass1);

        // 1. 求積による参照値との一致。
        const Reference reference = BuildReference(mesh, *dec.m_Complex);
        const double reference0 = RelativeDifference(mass0, reference.m_Mass0);
        const double reference1 = RelativeDifference(mass1, reference.m_Mass1);
        Check(reference0 <= RelativeTolerance, "M0 matches the quadrature reference");
        Check(reference1 <= RelativeTolerance, "M1 matches the quadrature reference");

        // 2. 対称性（厳密）。
        bool isSymmetric = true;
        for (const EntryMap* entries : {&mass0, &mass1})
        {
            for (const auto& [key, value] : *entries)
            {
                const auto transposed = entries->find({key.second, key.first});
                isSymmetric = isSymmetric && transposed != entries->end() && transposed->second == value;
            }
        }
        Check(isSymmetric, "M0 and M1 are exactly symmetric");

        // 3. M0 の行和 = ⋆0（面積 / 3 の和）。
        std::vector<double> ones(mesh.m_Positions.size(), 1.0);
        std::vector<double> rowSum(ones.size());
        bool isRowSumValid = mass->m_Mass0.Apply(ones, rowSum);
        double maxStar0 = 0.0;
        for (const double value : star->m_Star0)
        {
            maxStar0 = std::max(maxStar0, value);
        }
        for (std::size_t vertex = 0; isRowSumValid == true && vertex < ones.size(); ++vertex)
        {
            isRowSumValid = std::abs(rowSum[vertex] - star->m_Star0[vertex]) <= RelativeTolerance * maxStar0;
        }
        Check(isRowSumValid, "row sums of M0 equal the barycentric star0");

        // 4. d0ᵀ M1 d0 = DifferentialTriangleMesh の K（列ごとに d0 e_v を作って作用させます）。
        EntryMap product;
        const std::size_t vertexCount = mesh.m_Positions.size();
        const std::size_t edgeCount = dec.m_Complex->GetEdgeCount();
        std::vector<double> unit(vertexCount, 0.0);
        std::vector<double> d0Column(edgeCount);
        std::vector<double> m1Column(edgeCount);
        std::vector<double> result(vertexCount);
        bool isApplied = true;
        for (std::size_t column = 0; column < vertexCount; ++column)
        {
            unit[column] = 1.0;
            isApplied = isApplied && dec.m_Complex->GetD0().Apply(unit, d0Column) && mass->m_Mass1.Apply(d0Column, m1Column) &&
                        dec.m_Complex->GetD0().ApplyTranspose(m1Column, result);
            unit[column] = 0.0;
            for (std::size_t row = 0; row < vertexCount; ++row)
            {
                if (result[row] != 0.0)
                {
                    product[{row, column}] = result[row];
                }
            }
        }
        const double stiffness = RelativeDifference(product, ToMap(ddg->GetStiffness()));
        Check(isApplied && stiffness <= RelativeTolerance, "d0^T M1 d0 equals the DifferentialTriangleMesh stiffness");

        // 5. 対称正定値性（小規模のみ、密な Cholesky）。
        double pivot0 = 0.0;
        double pivot1 = 0.0;
        if (vertexCount <= 100 && edgeCount <= 300)
        {
            pivot0 = MinimumCholeskyPivot(mass0, vertexCount);
            pivot1 = MinimumCholeskyPivot(mass1, edgeCount);
            Check(pivot0 > 0.0 && pivot1 > 0.0, "M0 and M1 are positive definite (dense Cholesky)");
        }

        // 6. 一定の 1-form の再現（平面のみ）: ω_e = u·(終点 − 始点) は Whitney 補間で一定の場 u になるので
        //    ωᵀ M1 ω = |u|²·総面積（交換性と、P1 が 1 次関数を再現することから）。
        if (named.m_IsPlanar == true)
        {
            const MathDVec3 field{0.3, -0.7, 0.0};
            std::vector<double> omega(edgeCount);
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                const Geo::DecEdge& decEdge = dec.m_Complex->GetEdge(Geo::EdgeIndex{static_cast<std::uint32_t>(edge)});
                omega[edge] = MathDVec3::Dot(field, mesh.m_Positions[decEdge.m_Target.m_Value] - mesh.m_Positions[decEdge.m_Origin.m_Value]);
            }
            std::vector<double> m1Omega(edgeCount);
            double energy = 0.0;
            const bool isEnergyApplied = mass->m_Mass1.Apply(omega, m1Omega);
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                energy += omega[edge] * m1Omega[edge];
            }
            double area = 0.0;
            for (const double star2 : star->m_Star2)
            {
                area += 1.0 / star2;
            }
            const double expected = MathDVec3::Dot(field, field) * area;
            Check(isEnergyApplied && std::abs(energy - expected) <= RelativeTolerance * expected,
                  "constant 1-form: omega^T M1 omega = |u|^2 area");
        }

        // 記録: 対角 ⋆1 と M1 の対角の差。
        double diagonalDifference = 0.0;
        double maxStar1 = 0.0;
        for (std::size_t edge = 0; edge < edgeCount; ++edge)
        {
            const auto diagonal = mass1.find({edge, edge});
            diagonalDifference = std::max(diagonalDifference, std::abs((diagonal == mass1.end() ? 0.0 : diagonal->second) - star->m_Star1[edge]));
            maxStar1 = std::max(maxStar1, std::abs(star->m_Star1[edge]));
        }
        std::printf("%-21s %-5zu %-5zu %-7zu %-7zu %-10.3e %-10.3e %-10.3e %-12.4e %-12.4e %.4f\n", named.m_Name, vertexCount, edgeCount,
                    mass0.size(), mass1.size(), reference0, reference1, stiffness, pivot0, pivot1, diagonalDifference / maxStar1);
    }
}

// 直角二等辺三角形 1 枚（直角の頂点 0、脚の長さ 1、面積 1/2）の M0 は 面積/12·[[2,1,1],[1,2,1],[1,1,2]]。
void TestRightTriangleMass0()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.m_Triangles = {{0, 1, 2}};
    const DecMesh dec = BuildDec(mesh);
    auto mass = dec.m_Complex.has_value() ? Geo::BuildWhitneyMass(*dec.m_Complex, mesh.m_Positions)
                                          : Geo::GeometryResult<Geo::DecWhitneyMass2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    bool isValid = mass.HasValue();
    if (isValid == true)
    {
        const EntryMap mass0 = ToMap(mass->m_Mass0);
        for (std::size_t row = 0; row < 3; ++row)
        {
            for (std::size_t column = 0; column < 3; ++column)
            {
                const double expected = (row == column ? 2.0 : 1.0) / 24.0;
                const auto value = mass0.find({row, column});
                isValid = isValid && value != mass0.end() && std::abs(value->second - expected) <= 1e-15;
            }
        }
    }
    Check(isValid, "right isosceles triangle: M0 = (area/12)[[2,1,1],[1,2,1],[1,1,2]]");
}

void TestFailures()
{
    const SurfaceMesh square = MakeSquare(1);
    const DecMesh dec = BuildDec(square);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "square complex");
        return;
    }
    auto tooFew = Geo::BuildWhitneyMass(*dec.m_Complex, std::span(square.m_Positions).first(3));
    Check(tooFew.HasValue() == false && tooFew.GetError().m_Status == Geo::GeometryStatus::InvalidArgument,
          "position count mismatch fails with InvalidArgument");

    auto nonFinite = square.m_Positions;
    nonFinite[2].y = std::numeric_limits<double>::quiet_NaN();
    auto nan = Geo::BuildWhitneyMass(*dec.m_Complex, nonFinite);
    Check(nan.HasValue() == false && nan.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput && nan.GetError().m_Element == 2,
          "non-finite position fails with NonFiniteInput at the vertex");

    auto collinear = square.m_Positions;
    // DE02 と同じ: 面 1 (0, 3, 2) だけが退化します。
    collinear[3] = {0.0, 0.5, 0.0};
    auto degenerate = Geo::BuildWhitneyMass(*dec.m_Complex, collinear);
    Check(degenerate.HasValue() == false && degenerate.GetError().m_Status == Geo::GeometryStatus::DegenerateElement &&
              degenerate.GetError().m_Element == 1,
          "degenerate face fails with DegenerateElement at the face");

    Geo::PolygonList quad;
    quad.AddFace(std::array<std::uint32_t, 4>{0, 1, 2, 3});
    auto quadMesh = Geo::HalfEdgeMesh::Build(4, quad);
    if (quadMesh.HasValue() == true)
    {
        auto quadComplex = Geo::DecComplex2D::Build(*quadMesh);
        const std::vector<MathDVec3> positions{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
        auto quadMass = quadComplex.HasValue() ? Geo::BuildWhitneyMass(*quadComplex, positions)
                                               : Geo::GeometryResult<Geo::DecWhitneyMass2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        Check(quadMass.HasValue() == false && quadMass.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
                  quadMass.GetError().m_Element == 0,
              "non-triangle face fails with InvalidArgument at the face");
    }
    else
    {
        Check(false, "quad half-edge mesh");
    }

    // 孤立頂点の M0 の行は空です。
    SurfaceMesh isolated = MakeSquare(1);
    isolated.m_Positions.push_back({5, 5, 5});
    const DecMesh isolatedDec = BuildDec(isolated);
    if (isolatedDec.m_Complex.has_value() == true)
    {
        auto isolatedMass = Geo::BuildWhitneyMass(*isolatedDec.m_Complex, isolated.m_Positions);
        bool isEmpty = isolatedMass.HasValue();
        if (isEmpty == true)
        {
            const auto offsets = isolatedMass->m_Mass0.GetRowOffsets();
            isEmpty = offsets[4] == offsets[5];
        }
        Check(isEmpty, "isolated vertex has an empty M0 row");
    }
    else
    {
        Check(false, "isolated vertex complex");
    }
}
}
}

int main()
{
    DecTest::TestRightTriangleMass0();
    DecTest::TestMeshes();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecWhitneyMassTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecWhitneyMassTests: all passed\n");
    return 0;
}
