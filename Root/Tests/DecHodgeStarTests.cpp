// Computational Science ロードマップ Phase 4（DEC）DE02 のテストです（Raven_DEC_DE00_Baseline.md §8 DE02）。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
// 既存 Math の DifferentialTriangleMesh（ヘッダーのみ）を独立参照に使います。判定は Check で数えるため Release でも有効です。
#include "DecTestSupport.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 許容値（DE02 開始時に固定）。組立順が異なるため完全一致は要求せず、行列の最大成分に対する相対誤差で比べます。
constexpr double MatrixTolerance = 1e-12;

double MaxAbs(const std::map<std::pair<std::size_t, std::size_t>, double>& entries)
{
    double value = 0.0;
    for (const auto& item : entries)
    {
        value = std::max(value, std::abs(item.second));
    }
    return value;
}

// d0ᵀ ⋆1 d0 と ⋆0 が DifferentialTriangleMesh の K と集中質量に一致し、L が対称で L·1 = 0 であることを確かめます。
void CompareWithDdg(const char* name, const SurfaceMesh& mesh)
{
    const DecMesh dec = BuildDec(mesh);
    const auto ddg = BuildDdg(mesh);
    Check(dec.m_Complex.has_value() && ddg.has_value(), name);
    if (dec.m_Complex.has_value() == false || ddg.has_value() == false)
    {
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    Check(star.HasValue(), name);
    if (star.HasValue() == false)
    {
        return;
    }
    auto laplacian = Geo::BuildDecLaplacian0(*dec.m_Complex, *star);
    Check(laplacian.HasValue(), name);
    if (laplacian.HasValue() == false)
    {
        return;
    }
    const auto dec0 = ToMap(*laplacian);
    const auto stiffness = ToMap(ddg->GetStiffness());
    const double scale = std::max(MaxAbs(dec0), MaxAbs(stiffness));
    double difference = 0.0;
    for (const auto& [position, value] : dec0)
    {
        const auto other = stiffness.find(position);
        difference = std::max(difference, std::abs(value - (other == stiffness.end() ? 0.0 : other->second)));
    }
    for (const auto& [position, value] : stiffness)
    {
        if (dec0.contains(position) == false)
        {
            difference = std::max(difference, std::abs(value));
        }
    }
    const bool isStiffnessEqual = difference <= MatrixTolerance * scale;

    const auto mass = ddg->GetMassDiagonal();
    double massScale = 0.0;
    double massDifference = 0.0;
    for (std::size_t vertex = 0; vertex < mass.size(); ++vertex)
    {
        massScale = std::max(massScale, std::abs(mass[vertex]));
        massDifference = std::max(massDifference, std::abs(mass[vertex] - star->m_Star0[vertex]));
    }
    const bool isMassEqual = mass.size() == star->m_Star0.size() && massDifference <= MatrixTolerance * massScale;

    bool isSymmetric = true;
    for (const auto& [position, value] : dec0)
    {
        const auto transposed = dec0.find({position.second, position.first});
        isSymmetric = isSymmetric && transposed != dec0.end() && transposed->second == value;
    }
    std::vector<double> ones(mesh.m_Positions.size(), 1.0);
    std::vector<double> image(mesh.m_Positions.size());
    bool isNullConstant = laplacian->Apply(ones, image);
    for (double value : image)
    {
        isNullConstant = isNullConstant && std::abs(value) <= MatrixTolerance * scale;
    }
    // ⋆2 は 1/面積、⋆0 の総和は全面積（各面の面積を 3 頂点に 1/3 ずつ配るため）。
    double totalFromStar2 = 0.0;
    for (double value : star->m_Star2)
    {
        totalFromStar2 += 1.0 / value;
    }
    double totalFromStar0 = 0.0;
    for (double value : star->m_Star0)
    {
        totalFromStar0 += value;
    }
    const bool isAreaConsistent = std::abs(totalFromStar0 - totalFromStar2) <= 1e-12 * totalFromStar2;
    if (isStiffnessEqual == false || isMassEqual == false)
    {
        std::printf("  %s: stiffness difference %.3e (scale %.3e), mass difference %.3e\n", name, difference, scale, massDifference);
    }
    Check(isStiffnessEqual, "d0^T star1 d0 equals DifferentialTriangleMesh stiffness");
    Check(isMassEqual, "star0 equals DifferentialTriangleMesh lumped mass");
    Check(isSymmetric, "DEC Laplacian is exactly symmetric");
    Check(isNullConstant, "constant is in the null space of the DEC Laplacian");
    Check(isAreaConsistent, "sum of star0 equals total area");
}

SurfaceMesh Jitter(SurfaceMesh mesh, double amount, std::uint32_t seed)
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<double> distribution(-amount, amount);
    for (MathDVec3& p : mesh.m_Positions)
    {
        if (p.x > 0.0 && p.x < 1.0 && p.y > 0.0 && p.y < 1.0)
        {
            p.x += distribution(random);
            p.y += distribution(random);
            p.z = distribution(random);
        }
    }
    return mesh;
}

void TestAgainstDdg()
{
    CompareWithDdg("square 8", MakeSquare(8));
    CompareWithDdg("jittered square 8", Jitter(MakeSquare(8), 0.03, 20261217));
    CompareWithDdg("octahedron", MakeOctahedron());
    CompareWithDdg("hemisphere 4", MakeHemisphere(4));
    CompareWithDdg("hemisphere 16", MakeHemisphere(16));
}

// 解析値: 直角二等辺三角形 1 枚（脚長 1）。⋆0 = 1/6、⋆2 = 2、脚の ⋆1 = cot 45° / 2 = 0.5、斜辺の ⋆1 = cot 90° / 2 = 0。
void TestRightTriangle()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.m_Triangles = {{0, 1, 2}};
    const DecMesh dec = BuildDec(mesh);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "right triangle complex");
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    bool isValid = star.HasValue();
    if (isValid == true)
    {
        for (double value : star->m_Star0)
        {
            isValid = isValid && std::abs(value - 1.0 / 6.0) <= 1e-15;
        }
        isValid = isValid && std::abs(star->m_Star2[0] - 2.0) <= 1e-15;
        for (std::uint32_t e = 0; e < dec.m_Complex->GetEdgeCount(); ++e)
        {
            const Geo::DecEdge& edge = dec.m_Complex->GetEdge(Geo::EdgeIndex{e});
            const bool isHypotenuse = (edge.m_Origin.m_Value == 1 && edge.m_Target.m_Value == 2) ||
                                      (edge.m_Origin.m_Value == 2 && edge.m_Target.m_Value == 1);
            isValid = isValid && std::abs(star->m_Star1[e] - (isHypotenuse ? 0.0 : 0.5)) <= 1e-15;
        }
        isValid = isValid && star->m_NonPositiveStar1Count == 1;
    }
    Check(isValid, "right isosceles triangle analytic star values");
}

// 正八面体は全面が正三角形なので、全辺で ⋆1 = 2 · cot 60° / 2 = 1/√3 > 0。
void TestAcuteMesh()
{
    const SurfaceMesh mesh = MakeOctahedron();
    const DecMesh dec = BuildDec(mesh);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "octahedron complex");
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    bool isValid = star.HasValue() && star->m_NonPositiveStar1Count == 0 && star->m_FirstNonPositiveStar1.IsValid() == false;
    if (star.HasValue() == true)
    {
        for (double value : star->m_Star1)
        {
            isValid = isValid && std::abs(value - 1.0 / std::numbers::sqrt3) <= 1e-15;
        }
    }
    Check(isValid, "acute mesh has positive star1 (octahedron 1/sqrt(3))");
}

// 直角二等辺の格子では対角線の対角が両側とも 90° なので、内部の対角線の ⋆1 は 0（セル数と同じ本数）。
// 鈍角の組（共有辺の両側の対角がともに鈍角）では共有辺の ⋆1 が負になります。
void TestNonPositiveStar1()
{
    const std::uint32_t n = 4;
    const SurfaceMesh grid = MakeSquare(n);
    const DecMesh gridDec = BuildDec(grid);
    if (gridDec.m_Complex.has_value() == true)
    {
        auto star = Geo::BuildDiagonalHodgeStar(*gridDec.m_Complex, grid.m_Positions);
        Check(star.HasValue() && star->m_NonPositiveStar1Count == n * n, "right-angle grid: diagonals have zero star1");
    }
    else
    {
        Check(false, "grid complex");
    }

    SurfaceMesh obtuse;
    obtuse.m_Positions = {{0, 0, 0}, {2, 0, 0}, {1, 0.2, 0}, {1, -0.2, 0}};
    obtuse.m_Triangles = {{0, 1, 2}, {1, 0, 3}};
    const DecMesh obtuseDec = BuildDec(obtuse);
    if (obtuseDec.m_Complex.has_value() == false)
    {
        Check(false, "obtuse complex");
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*obtuseDec.m_Complex, obtuse.m_Positions);
    bool isValid = star.HasValue() && star->m_NonPositiveStar1Count == 1 && star->m_FirstNonPositiveStar1.IsValid();
    if (isValid == true)
    {
        const Geo::DecEdge& edge = obtuseDec.m_Complex->GetEdge(star->m_FirstNonPositiveStar1);
        const bool isShared = std::min(edge.m_Origin.m_Value, edge.m_Target.m_Value) == 0 &&
                              std::max(edge.m_Origin.m_Value, edge.m_Target.m_Value) == 1;
        // 対角 θ は tan(θ/2) = 1/0.2 から θ ≈ 157.4°、⋆1 = 2 · cot θ / 2 = cot θ = (0.2² − 1) / (2 · 0.2) = −2.4。
        isValid = isShared && std::abs(star->m_Star1[star->m_FirstNonPositiveStar1.m_Value] - (-2.4)) <= 1e-12;
    }
    Check(isValid, "obtuse pair: shared edge star1 is negative (-2.4)");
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
    auto tooFew = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, std::span(square.m_Positions).first(3));
    Check(tooFew.HasValue() == false && tooFew.GetError().m_Status == Geo::GeometryStatus::InvalidArgument,
          "position count mismatch fails with InvalidArgument");

    auto nonFinite = square.m_Positions;
    nonFinite[2].y = std::numeric_limits<double>::quiet_NaN();
    auto nan = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, nonFinite);
    Check(nan.HasValue() == false && nan.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput && nan.GetError().m_Element == 2,
          "non-finite position fails with NonFiniteInput at the vertex");

    auto collinear = square.m_Positions;
    // 面 1 は (0, 3, 2)。頂点 3 を 0 と 2 を結ぶ線分上に置くと面 1 は退化し、面 0 (0, 1, 3) は退化しません。
    collinear[3] = {0.0, 0.5, 0.0};
    auto degenerate = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, collinear);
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
        auto quadStar = quadComplex.HasValue() ? Geo::BuildDiagonalHodgeStar(*quadComplex, positions)
                                               : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        Check(quadStar.HasValue() == false && quadStar.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
                  quadStar.GetError().m_Element == 0,
              "non-triangle face fails with InvalidArgument at the face");
    }
    else
    {
        Check(false, "quad half-edge mesh");
    }

    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, square.m_Positions);
    if (star.HasValue() == true)
    {
        Geo::DecHodgeStar2D shortStar = *star;
        shortStar.m_Star1.pop_back();
        auto shortLaplacian = Geo::BuildDecLaplacian0(*dec.m_Complex, shortStar);
        Geo::DecHodgeStar2D nanStar = *star;
        nanStar.m_Star1[0] = std::numeric_limits<double>::infinity();
        auto nanLaplacian = Geo::BuildDecLaplacian0(*dec.m_Complex, nanStar);
        Check(shortLaplacian.HasValue() == false && shortLaplacian.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
                  nanLaplacian.HasValue() == false && nanLaplacian.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput,
              "Laplacian rejects mismatched or non-finite star1");
    }

    // 孤立頂点の ⋆0 は 0 で、Laplacian の行も 0。
    SurfaceMesh isolated = MakeSquare(1);
    isolated.m_Positions.push_back({5, 5, 5});
    const DecMesh isolatedDec = BuildDec(isolated);
    if (isolatedDec.m_Complex.has_value() == true)
    {
        auto isolatedStar = Geo::BuildDiagonalHodgeStar(*isolatedDec.m_Complex, isolated.m_Positions);
        Check(isolatedStar.HasValue() && isolatedStar->m_Star0.back() == 0.0, "isolated vertex has zero star0");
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
    DecTest::TestAgainstDdg();
    DecTest::TestRightTriangle();
    DecTest::TestAcuteMesh();
    DecTest::TestNonPositiveStar1();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecHodgeStarTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecHodgeStarTests: all passed\n");
    return 0;
}
