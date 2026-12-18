// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA04 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA04）。
// codifferential δ1・δ2 と 1-form の Hodge Laplacian Δ1 について、⋆ 内積での随伴、Δ1 d0 = d0 Δ0、弱形式の対称性と
// 正半定値性、閉曲面での核の次元 = 1 次の Betti 数、⋆1 ≤ 0・⋆0 ≤ 0 などの失敗を確かめます。
// 判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/DEC/DecHodgeLaplacian.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA04 開始時に固定）。
// - 随伴・交換関係: 比べる量の大きさ（各項の絶対値の和の最大）に対する相対誤差 1e−12。
// - 核の次元: 弱形式 W の完全ピボット消去で、ピボットの絶対値が max|W| の 1e−10 倍以下になったら打ち切り、残りを核とする。
//   （トーラス 16×8 の固有値は核 2 個が 1e−15 程度、次が 3.9e−2 で、閾値はその間にあります。）
constexpr double RelativeTolerance = 1e-12;
constexpr double RankTolerance = 1e-10;

using EntryMap = std::map<std::pair<std::size_t, std::size_t>, double>;

// 座標付きのトーラス（大半径 R、小半径 r、周方向 n 個 × 断面方向 m 個の頂点）。断面方向の格子を周方向に 1 段進むごとに
// 半分ずらし、各セルを 2 枚の三角形 (a, b, c)、(c, b, d) にします。n は偶数（1 周で m/2 ではなく n/2 段ずれるため、
// 継ぎ目で頂点番号を n/2 だけずらしてつなぎます）。同じ頂点数の直交格子は台形のセルの対角線で ⋆1 = 0 になるので使いません。
SurfaceMesh MakeTorus(std::uint32_t n, std::uint32_t m, double majorRadius, double minorRadius)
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

// 対称行列 W（密）の数値的な階数。完全ピボットのガウス消去で、ピボットが tolerance·max|W| 以下になったら止めます。
std::size_t NumericalRank(const EntryMap& entries, std::size_t size)
{
    std::vector<double> matrix(size * size, 0.0);
    double largest = 0.0;
    for (const auto& [key, value] : entries)
    {
        matrix[key.first * size + key.second] = value;
        largest = std::max(largest, std::abs(value));
    }
    std::vector<std::size_t> rows(size);
    std::vector<std::size_t> columns(size);
    for (std::size_t k = 0; k < size; ++k)
    {
        rows[k] = k;
        columns[k] = k;
    }
    for (std::size_t step = 0; step < size; ++step)
    {
        std::size_t pivotRow = step;
        std::size_t pivotColumn = step;
        double pivot = 0.0;
        for (std::size_t r = step; r < size; ++r)
        {
            for (std::size_t c = step; c < size; ++c)
            {
                const double value = std::abs(matrix[rows[r] * size + columns[c]]);
                if (value > pivot)
                {
                    pivot = value;
                    pivotRow = r;
                    pivotColumn = c;
                }
            }
        }
        if (pivot <= RankTolerance * largest)
        {
            return step;
        }
        std::swap(rows[step], rows[pivotRow]);
        std::swap(columns[step], columns[pivotColumn]);
        const double diagonal = matrix[rows[step] * size + columns[step]];
        for (std::size_t r = step + 1; r < size; ++r)
        {
            const double factor = matrix[rows[r] * size + columns[step]] / diagonal;
            if (factor == 0.0)
            {
                continue;
            }
            for (std::size_t c = step; c < size; ++c)
            {
                matrix[rows[r] * size + columns[c]] -= factor * matrix[rows[step] * size + columns[c]];
            }
        }
    }
    return size;
}

struct NamedMesh
{
    const char* m_Name = "";
    SurfaceMesh m_Mesh;
    // 閉曲面なら 1 次の Betti 数、境界があれば −1（核の次元は記録のみ）。
    int m_FirstBetti = -1;
};

std::vector<NamedMesh> MakeMeshes()
{
    std::vector<NamedMesh> meshes;
    meshes.push_back({"octahedron", MakeOctahedron(), 0});
    meshes.push_back({"torus 16x8", MakeTorus(16, 8, 3.0, 1.0), 2});
    meshes.push_back({"torus 24x12", MakeTorus(24, 12, 3.0, 1.0), 2});
    meshes.push_back({"equilateral patch 6", MakeEquilateralPatch(6), -1});
    meshes.push_back({"hemisphere 4", MakeHemisphere(4), -1});
    meshes.push_back({"hemisphere 8", MakeHemisphere(8), -1});
    return meshes;
}

double Dot(const std::vector<double>& a, const std::vector<double>& b, const std::vector<double>& weight)
{
    double value = 0.0;
    for (std::size_t k = 0; k < a.size(); ++k)
    {
        value += a[k] * weight[k] * b[k];
    }
    return value;
}

// |a − b| を、各項の絶対値の和で測った大きさに対する比で返します。
double RelativeGap(double a, double b, double magnitude)
{
    return std::abs(a - b) / std::max(magnitude, std::numeric_limits<double>::min());
}

double AbsDot(const std::vector<double>& a, const std::vector<double>& b, const std::vector<double>& weight)
{
    double value = 0.0;
    for (std::size_t k = 0; k < a.size(); ++k)
    {
        value += std::abs(a[k] * weight[k] * b[k]);
    }
    return value;
}

std::vector<double> RandomVector(std::size_t size, std::mt19937& random)
{
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    std::vector<double> values(size);
    for (double& value : values)
    {
        value = distribution(random);
    }
    return values;
}

void TestMeshes()
{
    std::printf("mesh                  V     E     F     min star1   adjoint d0  adjoint d1  commute     compose     ker W  b1\n");
    std::mt19937 random(20261218);
    for (const NamedMesh& named : MakeMeshes())
    {
        const SurfaceMesh& mesh = named.m_Mesh;
        const DecMesh dec = BuildDec(mesh);
        if (dec.m_Complex.has_value() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        const Geo::DecComplex2D& complex = *dec.m_Complex;
        auto star = Geo::BuildDiagonalHodgeStar(complex, mesh.m_Positions);
        if (star.HasValue() == false || star->m_NonPositiveStar1Count != 0)
        {
            Check(false, "test mesh has positive star1");
            continue;
        }
        auto delta1 = Geo::BuildCodifferential1(complex, *star);
        auto delta2 = Geo::BuildCodifferential2(complex, *star);
        auto laplacian = Geo::BuildHodgeLaplacian1(complex, *star);
        auto laplacian0 = Geo::BuildDecLaplacian0(complex, *star);
        if (delta1.HasValue() == false || delta2.HasValue() == false || laplacian.HasValue() == false || laplacian0.HasValue() == false)
        {
            Check(false, "codifferentials and Laplacian build");
            continue;
        }
        const std::size_t vertexCount = complex.GetVertexCount();
        const std::size_t edgeCount = complex.GetEdgeCount();
        const std::size_t faceCount = complex.GetFaceCount();

        // 1. 随伴: ⟨d0 u, w⟩⋆1 = ⟨u, δ1 w⟩⋆0、⟨d1 w, σ⟩⋆2 = ⟨w, δ2 σ⟩⋆1（固定 seed の乱数ベクトル 4 組）。
        double adjoint0 = 0.0;
        double adjoint1 = 0.0;
        for (int trial = 0; trial < 4; ++trial)
        {
            const std::vector<double> u = RandomVector(vertexCount, random);
            const std::vector<double> w = RandomVector(edgeCount, random);
            const std::vector<double> sigma = RandomVector(faceCount, random);
            std::vector<double> d0u(edgeCount);
            std::vector<double> delta1w(vertexCount);
            std::vector<double> d1w(faceCount);
            std::vector<double> delta2sigma(edgeCount);
            const bool isApplied = complex.GetD0().Apply(u, d0u) && delta1->Apply(w, delta1w) && complex.GetD1().Apply(w, d1w) &&
                                   delta2->Apply(sigma, delta2sigma);
            Check(isApplied, "operators apply");
            adjoint0 = std::max(adjoint0, RelativeGap(Dot(d0u, w, star->m_Star1), Dot(u, delta1w, star->m_Star0), AbsDot(d0u, w, star->m_Star1)));
            adjoint1 = std::max(adjoint1, RelativeGap(Dot(d1w, sigma, star->m_Star2), Dot(w, delta2sigma, star->m_Star1), AbsDot(d1w, sigma, star->m_Star2)));
        }
        Check(adjoint0 <= RelativeTolerance, "delta1 is the star-adjoint of d0");
        Check(adjoint1 <= RelativeTolerance, "delta2 is the star-adjoint of d1");

        // 2. 交換関係 Δ1 d0 u = d0 Δ0 u（Δ0 = ⋆0⁻¹ L）。比較の大きさは d0 Δ0 u の最大成分。
        double commute = 0.0;
        for (int trial = 0; trial < 4; ++trial)
        {
            const std::vector<double> u = RandomVector(vertexCount, random);
            std::vector<double> d0u(edgeCount);
            std::vector<double> left(edgeCount);
            std::vector<double> lu(vertexCount);
            std::vector<double> right(edgeCount);
            bool isApplied = complex.GetD0().Apply(u, d0u) && laplacian->m_Laplacian.Apply(d0u, left) && laplacian0->Apply(u, lu);
            for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
            {
                lu[vertex] /= star->m_Star0[vertex];
            }
            isApplied = isApplied && complex.GetD0().Apply(lu, right);
            double scale = 0.0;
            double gap = 0.0;
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                scale = std::max(scale, std::abs(right[edge]));
                gap = std::max(gap, std::abs(left[edge] - right[edge]));
            }
            Check(isApplied, "commutation operators apply");
            commute = std::max(commute, gap / scale);
        }
        Check(commute <= RelativeTolerance, "Delta1 d0 = d0 Delta0");

        // 3. 弱形式 W の厳密な対称性と、Δ1 = ⋆1⁻¹ W。
        const EntryMap weak = ToMap(laplacian->m_WeakLaplacian);
        const EntryMap strong = ToMap(laplacian->m_Laplacian);
        bool isSymmetric = true;
        bool isScaled = weak.size() == strong.size();
        for (const auto& [key, value] : weak)
        {
            const auto transposed = weak.find({key.second, key.first});
            isSymmetric = isSymmetric && transposed != weak.end() && transposed->second == value;
            const auto scaled = strong.find(key);
            isScaled = isScaled && scaled != strong.end() && scaled->second == value / star->m_Star1[key.first];
        }
        Check(isSymmetric, "weak Laplacian star1 Delta1 is exactly symmetric");
        Check(isScaled, "Delta1 equals star1^-1 times the weak Laplacian");

        // 3b. 定義との一致: Δ1 ω = d0 δ1 ω + δ2 d1 ω（乱数ベクトル 4 組、比較の大きさは右辺の最大成分）。
        double composition = 0.0;
        for (int trial = 0; trial < 4; ++trial)
        {
            const std::vector<double> omega = RandomVector(edgeCount, random);
            std::vector<double> left(edgeCount);
            std::vector<double> delta1Omega(vertexCount);
            std::vector<double> exactPart(edgeCount);
            std::vector<double> d1Omega(faceCount);
            std::vector<double> coexactPart(edgeCount);
            const bool isApplied = laplacian->m_Laplacian.Apply(omega, left) && delta1->Apply(omega, delta1Omega) &&
                                   complex.GetD0().Apply(delta1Omega, exactPart) && complex.GetD1().Apply(omega, d1Omega) &&
                                   delta2->Apply(d1Omega, coexactPart);
            Check(isApplied, "composition operators apply");
            double scale = 0.0;
            double gap = 0.0;
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                const double right = exactPart[edge] + coexactPart[edge];
                scale = std::max(scale, std::abs(right));
                gap = std::max(gap, std::abs(left[edge] - right));
            }
            composition = std::max(composition, gap / scale);
        }
        Check(composition <= RelativeTolerance, "Delta1 = d0 delta1 + delta2 d1");

        // 4. 正半定値性（乱数ベクトルで ωᵀ W ω ≥ 0）と、閉曲面での核の次元 = b1。
        bool isSemidefinite = true;
        for (int trial = 0; trial < 4; ++trial)
        {
            const std::vector<double> omega = RandomVector(edgeCount, random);
            std::vector<double> weakOmega(edgeCount);
            isSemidefinite = isSemidefinite && laplacian->m_WeakLaplacian.Apply(omega, weakOmega);
            double energy = 0.0;
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                energy += omega[edge] * weakOmega[edge];
            }
            isSemidefinite = isSemidefinite && energy >= 0.0;
        }
        Check(isSemidefinite, "weak Laplacian is positive semidefinite on random vectors");
        const std::size_t kernel = edgeCount - NumericalRank(weak, edgeCount);
        if (named.m_FirstBetti >= 0)
        {
            Check(kernel == static_cast<std::size_t>(named.m_FirstBetti), "kernel dimension of Delta1 equals the first Betti number");
        }
        double minStar1 = std::numeric_limits<double>::infinity();
        for (const double value : star->m_Star1)
        {
            minStar1 = std::min(minStar1, value);
        }
        std::printf("%-21s %-5zu %-5zu %-5zu %-11.4f %-11.3e %-11.3e %-11.3e %-11.3e %-6zu %d\n", named.m_Name, vertexCount, edgeCount, faceCount,
                    minStar1, adjoint0, adjoint1, commute, composition, kernel, named.m_FirstBetti);
    }
}

bool FailsWith(Geo::GeometryStatus status, std::uint64_t element, const Geo::GeometryError& error)
{
    return error.m_Status == status && error.m_Element == element;
}

void TestFailures()
{
    // 直角二等辺の格子（DE03 の正方形）は対角線の ⋆1 = 0。δ2・Δ1 は最小の該当辺で失敗し、δ1 は作れます。
    const SurfaceMesh square = MakeSquare(4);
    const DecMesh squareDec = BuildDec(square);
    if (squareDec.m_Complex.has_value() == false)
    {
        Check(false, "square complex");
        return;
    }
    auto squareStar = Geo::BuildDiagonalHodgeStar(*squareDec.m_Complex, square.m_Positions);
    if (squareStar.HasValue() == false)
    {
        Check(false, "square star");
        return;
    }
    const std::uint64_t firstEdge = squareStar->m_FirstNonPositiveStar1.m_Value;
    auto delta2 = Geo::BuildCodifferential2(*squareDec.m_Complex, *squareStar);
    auto laplacian = Geo::BuildHodgeLaplacian1(*squareDec.m_Complex, *squareStar);
    auto delta1 = Geo::BuildCodifferential1(*squareDec.m_Complex, *squareStar);
    Check(delta2.HasValue() == false && FailsWith(Geo::GeometryStatus::DegenerateElement, firstEdge, delta2.GetError()),
          "delta2 fails with DegenerateElement at the first non-positive star1 edge");
    Check(laplacian.HasValue() == false && FailsWith(Geo::GeometryStatus::DegenerateElement, firstEdge, laplacian.GetError()),
          "Delta1 fails with DegenerateElement at the first non-positive star1 edge");
    Check(delta1.HasValue() == true, "delta1 does not need star1 > 0");

    // ⋆0 ≤ 0（circumcentric の負の双対面積を想定し、正八面体の ⋆0 を書き換えます）。
    const SurfaceMesh octahedron = MakeOctahedron();
    const DecMesh octahedronDec = BuildDec(octahedron);
    auto octahedronStar = octahedronDec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*octahedronDec.m_Complex, octahedron.m_Positions)
                                                              : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    if (octahedronStar.HasValue() == false)
    {
        Check(false, "octahedron star");
        return;
    }
    Geo::DecHodgeStar2D negativeStar0 = *octahedronStar;
    negativeStar0.m_Star0[3] = -0.1;
    auto negativeDelta1 = Geo::BuildCodifferential1(*octahedronDec.m_Complex, negativeStar0);
    auto negativeLaplacian = Geo::BuildHodgeLaplacian1(*octahedronDec.m_Complex, negativeStar0);
    auto negativeDelta2 = Geo::BuildCodifferential2(*octahedronDec.m_Complex, negativeStar0);
    Check(negativeDelta1.HasValue() == false && FailsWith(Geo::GeometryStatus::InvalidArgument, 3, negativeDelta1.GetError()),
          "delta1 fails with InvalidArgument at a vertex with non-positive star0");
    Check(negativeLaplacian.HasValue() == false && FailsWith(Geo::GeometryStatus::InvalidArgument, 3, negativeLaplacian.GetError()),
          "Delta1 fails with InvalidArgument at a vertex with non-positive star0");
    Check(negativeDelta2.HasValue() == true, "delta2 does not need star0 > 0");
    Geo::DecHodgeStar2D zeroStar0 = *octahedronStar;
    zeroStar0.m_Star0[3] = 0.0;
    auto zeroDelta1 = Geo::BuildCodifferential1(*octahedronDec.m_Complex, zeroStar0);
    auto zeroLaplacian = Geo::BuildHodgeLaplacian1(*octahedronDec.m_Complex, zeroStar0);
    Check(zeroDelta1.HasValue() == false && FailsWith(Geo::GeometryStatus::InvalidArgument, 3, zeroDelta1.GetError()),
          "delta1 fails with InvalidArgument at a vertex with zero star0");
    Check(zeroLaplacian.HasValue() == false && FailsWith(Geo::GeometryStatus::InvalidArgument, 3, zeroLaplacian.GetError()),
          "Delta1 fails with InvalidArgument at a vertex with zero star0");

    // 長さの不一致と非有限値。
    Geo::DecHodgeStar2D shortStar = *octahedronStar;
    shortStar.m_Star2.pop_back();
    auto shortLaplacian = Geo::BuildHodgeLaplacian1(*octahedronDec.m_Complex, shortStar);
    Check(shortLaplacian.HasValue() == false &&
              FailsWith(Geo::GeometryStatus::InvalidArgument, Geo::GeometryError::NoElement, shortLaplacian.GetError()),
          "mismatched star length fails with InvalidArgument");
    Geo::DecHodgeStar2D nanStar = *octahedronStar;
    nanStar.m_Star2[0] = std::numeric_limits<double>::quiet_NaN();
    auto nanDelta2 = Geo::BuildCodifferential2(*octahedronDec.m_Complex, nanStar);
    Check(nanDelta2.HasValue() == false && FailsWith(Geo::GeometryStatus::NonFiniteInput, Geo::GeometryError::NoElement, nanDelta2.GetError()),
          "non-finite star fails with NonFiniteInput");

    // 孤立頂点（⋆0 = 0、辺なし）は失敗にせず、δ1 の行は空です。
    SurfaceMesh isolated = MakeOctahedron();
    isolated.m_Positions.push_back({5, 5, 5});
    const DecMesh isolatedDec = BuildDec(isolated);
    auto isolatedStar = isolatedDec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*isolatedDec.m_Complex, isolated.m_Positions)
                                                          : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    bool isIsolatedValid = isolatedStar.HasValue();
    if (isIsolatedValid == true)
    {
        auto isolatedDelta1 = Geo::BuildCodifferential1(*isolatedDec.m_Complex, *isolatedStar);
        auto isolatedLaplacian = Geo::BuildHodgeLaplacian1(*isolatedDec.m_Complex, *isolatedStar);
        isIsolatedValid = isolatedDelta1.HasValue() && isolatedLaplacian.HasValue();
        if (isIsolatedValid == true)
        {
            const auto offsets = isolatedDelta1->GetRowOffsets();
            isIsolatedValid = offsets[6] == offsets[7];
        }
    }
    Check(isIsolatedValid, "isolated vertex with zero star0 does not fail and has an empty delta1 row");
}
}
}

int main()
{
    DecTest::TestMeshes();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecHodgeLaplacianTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecHodgeLaplacianTests: all passed\n");
    return 0;
}
