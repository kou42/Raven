// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA07 のテスト（Hodge star）です
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA07）。
// 四面体複体の対角 Hodge star について、d0ᵀ ⋆1 d0 と独立に組んだ P1 剛性の一致、⋆0 の総和 = 総体積、⋆3 = 1/体積、
// ⋆2 の角錐分割の恒等式（Σ ⋆2·面積²/3 = 総体積）、正四面体での閉形式の値、⋆ ≤ 0 の件数、失敗入力を確かめます。
// 判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp、Geometry/Core・Geometry/Topology の .cpp に加え、BuildTetMesh・BuildDelaunay3D のため
// scripts/test-windows-dec.ps1 の $homologySources をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/DEC/DecHodgeStar3D.h"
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
// 閾値（DA07 開始時に固定）: 行列・総和の比較は最大値に対する相対 1e−12。
constexpr double RelativeTolerance = 1e-12;

struct VolumeMesh
{
    const char* m_Name = "";
    Geo::TetMesh m_Mesh;
};

std::optional<Geo::TetMesh> BuildScaledGrid(std::uint32_t n, double jitter, std::mt19937& random)
{
    GridSolid solid = MakeGridSolid(n, n, n, {});
    std::uniform_real_distribution<double> distribution(-jitter, jitter);
    for (MathDVec3& point : solid.m_Points)
    {
        const bool isInterior = point[0] > 0.0 && point[0] < static_cast<double>(n) && point[1] > 0.0 &&
                                point[1] < static_cast<double>(n) && point[2] > 0.0 && point[2] < static_cast<double>(n);
        if (isInterior == true && jitter > 0.0)
        {
            point = point + MathDVec3{distribution(random), distribution(random), distribution(random)};
        }
        point = point / static_cast<double>(n);
    }
    auto mesh = Geo::BuildTetMesh(solid.m_Points, solid.m_Cells);
    if (mesh.HasValue() == false)
    {
        return std::nullopt;
    }
    return *mesh;
}

double FaceArea(const Geo::DecComplex3D& complex, const std::vector<MathDVec3>& points, std::uint32_t face)
{
    const auto& vertices = complex.GetFace(Geo::FaceIndex{face}).m_Vertices;
    const MathDVec3& p = points[vertices[0].m_Value];
    return 0.5 * MathDVec3::Cross(points[vertices[1].m_Value] - p, points[vertices[2].m_Value] - p).Length();
}

void TestMeshes()
{
    std::mt19937 random(20261218);
    std::vector<VolumeMesh> meshes;
    for (const std::uint32_t n : {1u, 4u})
    {
        auto grid = BuildScaledGrid(n, 0.0, random);
        if (grid.has_value() == true)
        {
            meshes.push_back({n == 1 ? "cube 1" : "cube 4", *grid});
        }
    }
    auto perturbed = BuildScaledGrid(4, 0.1, random);
    if (perturbed.has_value() == true)
    {
        meshes.push_back({"perturbed cube 4", *perturbed});
    }
    {
        std::uniform_real_distribution<double> distribution(0.0, 1.0);
        std::vector<MathDVec3> points;
        for (int i = 0; i < 60; ++i)
        {
            points.push_back({distribution(random), distribution(random), distribution(random)});
        }
        auto delaunay = Geo::BuildDelaunay3D(points);
        if (delaunay.HasValue() == true)
        {
            meshes.push_back({"delaunay 60 random", delaunay->m_Mesh});
        }
    }
    Check(meshes.size() == 4, "test meshes build");

    std::printf("mesh                 V     E     F     T     K gap       sum star0   star2 pyramid  star1<=0  star2<=0\n");
    for (const VolumeMesh& named : meshes)
    {
        auto complex = Geo::DecComplex3D::Build(named.m_Mesh);
        auto star = complex.HasValue() ? Geo::BuildDiagonalHodgeStar3D(*complex, named.m_Mesh.m_Points)
                                       : Geo::GeometryResult<Geo::DecHodgeStar3D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        if (star.HasValue() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        Check(star->m_Star0.size() == complex->GetVertexCount() && star->m_Star1.size() == complex->GetEdgeCount() &&
                  star->m_Star2.size() == complex->GetFaceCount() && star->m_Star3.size() == complex->GetCellCount(),
              "star lengths follow the complex");

        // 1. d0ᵀ ⋆1 d0 と独立の P1 剛性 K の一致（両方の非ゼロ成分の和集合で比較）。
        std::map<std::pair<std::size_t, std::size_t>, double> laplacian;
        for (std::uint32_t edge = 0; edge < complex->GetEdgeCount(); ++edge)
        {
            const Geo::DecEdge3D& decEdge = complex->GetEdge(Geo::EdgeIndex{edge});
            const std::size_t a = decEdge.m_Origin.m_Value;
            const std::size_t b = decEdge.m_Target.m_Value;
            const double weight = star->m_Star1[edge];
            laplacian[{a, a}] += weight;
            laplacian[{b, b}] += weight;
            laplacian[{a, b}] -= weight;
            laplacian[{b, a}] -= weight;
        }
        const auto stiffness = AssembleP1Stiffness3D(named.m_Mesh.m_Points, named.m_Mesh.m_Cells);
        double largest = 0.0;
        for (const auto& [position, value] : stiffness)
        {
            largest = std::max(largest, std::abs(value));
        }
        double gap = 0.0;
        for (const auto& [position, value] : stiffness)
        {
            const auto found = laplacian.find(position);
            gap = std::max(gap, std::abs(value - (found == laplacian.end() ? 0.0 : found->second)));
        }
        for (const auto& [position, value] : laplacian)
        {
            if (stiffness.contains(position) == false)
            {
                gap = std::max(gap, std::abs(value));
            }
        }
        Check(gap <= RelativeTolerance * largest, "d0^T star1 d0 equals the P1 stiffness");

        // 2. ⋆0 の総和 = 総体積、⋆3 = 1 / 体積。
        double star0Sum = 0.0;
        for (const double value : star->m_Star0)
        {
            star0Sum += value;
        }
        const double star0Gap = std::abs(star0Sum - named.m_Mesh.m_Volume) / named.m_Mesh.m_Volume;
        Check(star0Gap <= RelativeTolerance, "sum of star0 equals the total volume");
        bool isStar3Valid = true;
        for (std::uint32_t cell = 0; cell < complex->GetCellCount(); ++cell)
        {
            const auto& vertices = complex->GetCell(cell);
            const auto& p = named.m_Mesh.m_Points;
            const double volume = MathDVec3::Dot(p[vertices[1]] - p[vertices[0]],
                                                 MathDVec3::Cross(p[vertices[2]] - p[vertices[0]], p[vertices[3]] - p[vertices[0]])) /
                                  6.0;
            isStar3Valid = isStar3Valid && std::abs(star->m_Star3[cell] * volume - 1.0) <= RelativeTolerance;
        }
        Check(isStar3Valid, "star3 is the inverse cell volume");

        // 3. 角錐分割: 各セルを外心と 4 面で 4 つの（符号付き）角錐に分けると体積の和はセルの体積なので、
        //    Σ_f 面積_f · 双対辺長_f / 3 = Σ_f ⋆2_f · 面積_f² / 3 = 総体積。
        double pyramid = 0.0;
        for (std::uint32_t face = 0; face < complex->GetFaceCount(); ++face)
        {
            const double area = FaceArea(*complex, named.m_Mesh.m_Points, face);
            pyramid += star->m_Star2[face] * area * area / 3.0;
        }
        const double pyramidGap = std::abs(pyramid - named.m_Mesh.m_Volume) / named.m_Mesh.m_Volume;
        Check(pyramidGap <= RelativeTolerance, "star2 pyramid identity sums to the total volume");

        // 4. ⋆ ≤ 0 の件数の記録と、件数・最初の番号の整合。
        std::uint32_t nonPositive1 = 0;
        std::uint32_t nonPositive2 = 0;
        std::uint32_t first1 = std::numeric_limits<std::uint32_t>::max();
        std::uint32_t first2 = std::numeric_limits<std::uint32_t>::max();
        for (std::uint32_t edge = 0; edge < complex->GetEdgeCount(); ++edge)
        {
            if (star->m_Star1[edge] <= 0.0)
            {
                first1 = std::min(first1, edge);
                ++nonPositive1;
            }
        }
        for (std::uint32_t face = 0; face < complex->GetFaceCount(); ++face)
        {
            if (star->m_Star2[face] <= 0.0)
            {
                first2 = std::min(first2, face);
                ++nonPositive2;
            }
        }
        Check(nonPositive1 == star->m_NonPositiveStar1Count && nonPositive2 == star->m_NonPositiveStar2Count &&
                  (nonPositive1 == 0 || star->m_FirstNonPositiveStar1.m_Value == first1) &&
                  (nonPositive2 == 0 || star->m_FirstNonPositiveStar2.m_Value == first2),
              "non-positive counts and first indices are consistent");

        std::printf("%-20s %-5u %-5u %-5u %-5u %-11.3e %-11.3e %-14.3e %-9u %u\n", named.m_Name, complex->GetVertexCount(),
                    complex->GetEdgeCount(), complex->GetFaceCount(), complex->GetCellCount(), gap / largest, star0Gap, pyramidGap,
                    star->m_NonPositiveStar1Count, star->m_NonPositiveStar2Count);
    }
}

void TestRegularTetrahedron()
{
    // 辺長 a = 1 の正四面体: 二面角 θ の cos θ = 1/3、cot θ = 1/(2√2) なので、各辺の ⋆1 = a·cot θ / 6 = 1/(12√2)。
    // 外心は重心と一致し、各面までの距離は内接球の半径 a/(2√6)、面積は √3/4 なので、境界面の ⋆2 = (1/(2√6)) / (√3/4)。
    // ⋆0 = 体積/4 = (1/(6√2))/4、⋆3 = 6√2。
    Geo::TetMesh mesh;
    // (±1/2, 0, −h)、(0, ±1/2, h)、h = 1/(2√2) で、6 本の辺長はすべて 1 です。
    const double h = 1.0 / (2.0 * std::sqrt(2.0));
    mesh.m_Points = {{0.5, 0, -h}, {-0.5, 0, -h}, {0, 0.5, h}, {0, -0.5, h}};
    const auto& p = mesh.m_Points;
    Geo::TetVertices cell{0, 1, 2, 3};
    if (MathDVec3::Dot(p[1] - p[0], MathDVec3::Cross(p[2] - p[0], p[3] - p[0])) < 0.0)
    {
        std::swap(cell[2], cell[3]);
    }
    mesh.m_Cells = {cell};
    auto complex = Geo::DecComplex3D::Build(mesh);
    auto star = complex.HasValue() ? Geo::BuildDiagonalHodgeStar3D(*complex, mesh.m_Points)
                                   : Geo::GeometryResult<Geo::DecHodgeStar3D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    if (star.HasValue() == false)
    {
        Check(false, "regular tetrahedron star");
        return;
    }
    auto close = [](double value, double expected) { return std::abs(value - expected) <= RelativeTolerance * std::abs(expected); };
    const double volume = 1.0 / (6.0 * std::sqrt(2.0));
    bool isValid = true;
    for (const double value : star->m_Star0)
    {
        isValid = isValid && close(value, volume / 4.0);
    }
    for (const double value : star->m_Star1)
    {
        isValid = isValid && close(value, 1.0 / (12.0 * std::sqrt(2.0)));
    }
    for (const double value : star->m_Star2)
    {
        isValid = isValid && close(value, (1.0 / (2.0 * std::sqrt(6.0))) / (std::sqrt(3.0) / 4.0));
    }
    isValid = isValid && close(star->m_Star3[0], 1.0 / volume);
    Check(isValid, "regular tetrahedron matches closed-form star values");
}

void TestFailures()
{
    Geo::TetMesh mesh;
    mesh.m_Points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    mesh.m_Cells = {{0, 1, 2, 3}, {1, 2, 3, 4}};
    // 2 個目のセルの向きを正にします（(1,2,3,4) の体積の符号はテスト内で確認）。
    {
        const auto& p = mesh.m_Points;
        if (MathDVec3::Dot(p[2] - p[1], MathDVec3::Cross(p[3] - p[1], p[4] - p[1])) < 0.0)
        {
            std::swap(mesh.m_Cells[1][2], mesh.m_Cells[1][3]);
        }
    }
    auto complex = Geo::DecComplex3D::Build(mesh);
    if (complex.HasValue() == false)
    {
        Check(false, "failure complex");
        return;
    }
    auto valid = Geo::BuildDiagonalHodgeStar3D(*complex, mesh.m_Points);
    Check(valid.HasValue(), "two positive cells build");

    std::vector<MathDVec3> shortPoints(mesh.m_Points.begin(), mesh.m_Points.end() - 1);
    auto shortResult = Geo::BuildDiagonalHodgeStar3D(*complex, shortPoints);
    Check(shortResult.HasValue() == false && shortResult.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
              shortResult.GetError().m_Element == Geo::GeometryError::NoElement,
          "position count mismatch fails with InvalidArgument");

    std::vector<MathDVec3> nanPoints = mesh.m_Points;
    nanPoints[2][1] = std::numeric_limits<double>::quiet_NaN();
    auto nanResult = Geo::BuildDiagonalHodgeStar3D(*complex, nanPoints);
    Check(nanResult.HasValue() == false && nanResult.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput &&
              nanResult.GetError().m_Element == 2,
          "non-finite position fails with NonFiniteInput at the vertex");

    // 頂点 4 を頂点 1・2・3 の平面上に置くと 2 個目のセルの体積が 0。
    std::vector<MathDVec3> flatPoints = mesh.m_Points;
    flatPoints[4] = (flatPoints[1] + flatPoints[2] + flatPoints[3]) / 3.0;
    auto flatResult = Geo::BuildDiagonalHodgeStar3D(*complex, flatPoints);
    Check(flatResult.HasValue() == false && flatResult.GetError().m_Status == Geo::GeometryStatus::DegenerateElement &&
              flatResult.GetError().m_Element == 1,
          "flat cell fails with DegenerateElement");

    // 向きが負のセル（BuildTetMesh を通さない入力）も DegenerateElement。
    Geo::TetMesh inverted = mesh;
    std::swap(inverted.m_Cells[0][0], inverted.m_Cells[0][1]);
    auto invertedComplex = Geo::DecComplex3D::Build(inverted);
    auto invertedResult = invertedComplex.HasValue()
                              ? Geo::BuildDiagonalHodgeStar3D(*invertedComplex, inverted.m_Points)
                              : Geo::GeometryResult<Geo::DecHodgeStar3D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    Check(invertedResult.HasValue() == false && invertedResult.GetError().m_Status == Geo::GeometryStatus::DegenerateElement &&
              invertedResult.GetError().m_Element == 0,
          "negatively oriented cell fails with DegenerateElement");
}
}
}

int main()
{
    DecTest::TestMeshes();
    DecTest::TestRegularTetrahedron();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecHodgeStar3DTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecHodgeStar3DTests: all passed\n");
    return 0;
}
