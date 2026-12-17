// Computational Science ロードマップ Phase 4（DEC）DE01 のテストです（Raven_DEC_DE00_Baseline.md §8 DE01）。
// ビルド: Geometry/DEC/DecComplex.cpp、Geometry/Core と Geometry/Topology の .cpp、
//         F2 homology との照合に Geometry/Advanced/AdvancedGeometry.cpp とその依存をリンクします（scripts/test-windows-dec.ps1）。
// 判定は assert ではなく Check で数えるため、Release（NDEBUG）でも同じ検証が有効です。
#include "Raven/Geometry/Advanced/AdvancedGeometry.h"
#include "Raven/Geometry/DEC/DecComplex.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <vector>
// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace
{
int g_FailureCount = 0;

void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

struct TestMesh
{
    const char* m_Name = "";
    std::uint32_t m_VertexCount = 0;
    Geo::PolygonList m_Polygons;
    // ComputeHomology の照合を行うか（三角形のみのメッシュ）。
    bool m_IsTriangleMesh = true;
};

TestMesh MakeMesh(const char* name, std::uint32_t vertexCount, const std::vector<std::vector<std::uint32_t>>& faces)
{
    TestMesh mesh;
    mesh.m_Name = name;
    mesh.m_VertexCount = vertexCount;
    for (const auto& face : faces)
    {
        mesh.m_Polygons.AddFace(face);
        if (face.size() != 3)
        {
            mesh.m_IsTriangleMesh = false;
        }
    }
    return mesh;
}

// 格子 (columns + 1) × (rows + 1) の頂点を持つ正方形の三角形分割です（面は z 軸の正から見て反時計回り）。
// skipCell が有効ならその格子セルを抜き、穴を作ります。
TestMesh MakeGrid(const char* name, std::uint32_t columns, std::uint32_t rows, int skipCell)
{
    std::vector<std::vector<std::uint32_t>> faces;
    for (std::uint32_t j = 0; j < rows; ++j)
    {
        for (std::uint32_t i = 0; i < columns; ++i)
        {
            if (static_cast<int>(j * columns + i) == skipCell)
            {
                continue;
            }
            const std::uint32_t a = j * (columns + 1) + i;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + columns + 1;
            const std::uint32_t d = c + 1;
            faces.push_back({a, b, d});
            faces.push_back({a, d, c});
        }
    }
    return MakeMesh(name, (columns + 1) * (rows + 1), faces);
}

// 4 × 4 の周期格子（トーラス）。GeometryAdvancedTests の Betti (1, 2, 1) の検査と同じ構成です。
TestMesh MakeTorus()
{
    std::vector<std::vector<std::uint32_t>> faces;
    auto at = [](std::uint32_t x, std::uint32_t y) { return x % 4 + 4 * (y % 4); };
    for (std::uint32_t j = 0; j < 4; ++j)
    {
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            const std::uint32_t a = at(i, j);
            const std::uint32_t b = at(i + 1, j);
            const std::uint32_t c = at(i, j + 1);
            const std::uint32_t d = at(i + 1, j + 1);
            faces.push_back({a, b, d});
            faces.push_back({a, d, c});
        }
    }
    return MakeMesh("torus", 16, faces);
}

std::vector<TestMesh> MakeMeshes()
{
    std::vector<TestMesh> meshes;
    meshes.push_back(MakeMesh("triangle", 3, {{0, 1, 2}}));
    meshes.push_back(MakeGrid("square", 1, 1, -1));
    meshes.push_back(MakeMesh("quad and triangle", 5, {{0, 1, 2, 3}, {1, 4, 2}}));
    // 正八面体（外向き反時計回り）: 0 = +x、1 = −x、2 = +y、3 = −y、4 = +z、5 = −z。
    meshes.push_back(MakeMesh("octahedron", 6,
                              {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}}));
    meshes.push_back(MakeGrid("grid 3x3", 3, 3, -1));
    meshes.push_back(MakeGrid("annulus", 3, 3, 4));
    meshes.push_back(MakeTorus());
    // 孤立頂点（頂点 3）と、離れた 2 つ目の三角形を持つメッシュ。
    meshes.push_back(MakeMesh("isolated vertex and two components", 7, {{0, 1, 2}, {4, 5, 6}}));
    return meshes;
}

// CSR を (行, 列) → 値 の表にします（小さいメッシュの検査用）。
std::map<std::pair<std::size_t, std::size_t>, double> ToMap(const Raven::math::SparseMatrix<double>& matrix)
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

double Dot(std::span<const double> a, std::span<const double> b)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        sum += a[i] * b[i];
    }
    return sum;
}

// 小さい整数行列の階数（部分ピボットの消去。成分は ±1 と小さい整数なので許容値 1e−9 で十分）。
std::size_t Rank(std::vector<std::vector<double>> matrix)
{
    std::size_t rank = 0;
    const std::size_t rows = matrix.size();
    const std::size_t columns = rows == 0 ? 0 : matrix[0].size();
    for (std::size_t column = 0; column < columns && rank < rows; ++column)
    {
        std::size_t pivot = rank;
        for (std::size_t row = rank + 1; row < rows; ++row)
        {
            if (std::abs(matrix[row][column]) > std::abs(matrix[pivot][column]))
            {
                pivot = row;
            }
        }
        if (std::abs(matrix[pivot][column]) <= 1e-9)
        {
            continue;
        }
        std::swap(matrix[pivot], matrix[rank]);
        for (std::size_t row = rank + 1; row < rows; ++row)
        {
            const double factor = matrix[row][column] / matrix[rank][column];
            for (std::size_t k = column; k < columns; ++k)
            {
                matrix[row][k] -= factor * matrix[rank][k];
            }
        }
        ++rank;
    }
    return rank;
}

std::vector<std::vector<double>> ToDense(const Raven::math::SparseMatrix<double>& matrix)
{
    std::vector<std::vector<double>> dense(matrix.GetSize(), std::vector<double>(matrix.GetColumnCount(), 0.0));
    for (const auto& [position, value] : ToMap(matrix))
    {
        dense[position.first][position.second] = value;
    }
    return dense;
}

// 辺の番号・向き・境界と、半辺との対応を検査します。
void TestEdgeNumbering(const TestMesh& test, const Geo::HalfEdgeMesh& mesh, const Geo::DecComplex2D& complex)
{
    Check(complex.GetVertexCount() == mesh.GetVertexCount() && complex.GetEdgeCount() == mesh.GetEdgeCount() &&
              complex.GetFaceCount() == mesh.GetFaceCount(),
          test.m_Name);
    bool isValid = true;
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const Geo::DecEdge& edge = complex.GetEdge(Geo::EdgeIndex{e});
        const Geo::HalfEdgeIndex twin = mesh.GetTwin(edge.m_HalfEdge);
        // 代表は twin より小さく面を持ち、辺番号は代表の昇順。
        isValid = isValid && edge.m_HalfEdge < twin && mesh.IsBoundary(edge.m_HalfEdge) == false;
        isValid = isValid && (e == 0 || complex.GetEdge(Geo::EdgeIndex{e - 1}).m_HalfEdge < edge.m_HalfEdge);
        isValid = isValid && edge.m_Origin == mesh.GetOrigin(edge.m_HalfEdge) && edge.m_Target == mesh.GetTarget(edge.m_HalfEdge);
        isValid = isValid && edge.m_IsBoundary == mesh.IsBoundary(twin);
        const Geo::DecOrientedEdge forward = complex.GetHalfEdgeEdge(edge.m_HalfEdge);
        const Geo::DecOrientedEdge backward = complex.GetHalfEdgeEdge(twin);
        isValid = isValid && forward.m_Edge == Geo::EdgeIndex{e} && forward.m_Sign == 1 && backward.m_Edge == Geo::EdgeIndex{e} &&
                  backward.m_Sign == -1;
    }
    Check(isValid, "edge numbering, orientation and half-edge map");
}

// d1·d0 = 0 を、CSR の積を明示的に計算して全成分が厳密に 0 であることで確かめます。
void TestDSquaredIsZero(const Geo::DecComplex2D& complex)
{
    const auto d0 = ToMap(complex.GetD0());
    std::map<std::pair<std::size_t, std::size_t>, double> product;
    for (const auto& [position, value] : ToMap(complex.GetD1()))
    {
        for (const auto& [inner, innerValue] : d0)
        {
            if (inner.first == position.second)
            {
                product[{position.first, inner.second}] += value * innerValue;
            }
        }
    }
    Check(std::all_of(product.begin(), product.end(), [](const auto& item) { return item.second == 0.0; }), "d1 * d0 == 0");
}

// d0 の各行は (origin, −1), (target, +1)、d1 の各列は境界辺で非ゼロ 1 個、内部辺で符号が逆の 2 個です。
void TestIncidencePattern(const Geo::DecComplex2D& complex)
{
    const auto d0 = ToMap(complex.GetD0());
    bool isD0Valid = d0.size() == static_cast<std::size_t>(complex.GetEdgeCount()) * 2;
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const Geo::DecEdge& edge = complex.GetEdge(Geo::EdgeIndex{e});
        const auto origin = d0.find({e, edge.m_Origin.m_Value});
        const auto target = d0.find({e, edge.m_Target.m_Value});
        isD0Valid = isD0Valid && origin != d0.end() && origin->second == -1.0 && target != d0.end() && target->second == 1.0;
    }
    Check(isD0Valid, "d0 rows are (origin -1, target +1)");

    std::vector<std::vector<double>> columns(complex.GetEdgeCount());
    for (const auto& [position, value] : ToMap(complex.GetD1()))
    {
        columns[position.second].push_back(value);
    }
    bool isD1Valid = true;
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const auto& column = columns[e];
        if (complex.GetEdge(Geo::EdgeIndex{e}).m_IsBoundary == true)
        {
            // 境界辺の唯一の面は代表半辺の面なので +1。
            isD1Valid = isD1Valid && column.size() == 1 && column[0] == 1.0;
        }
        else
        {
            isD1Valid = isD1Valid && column.size() == 2 && column[0] + column[1] == 0.0 && std::abs(column[0]) == 1.0;
        }
    }
    Check(isD1Valid, "d1 columns: boundary 1 entry, interior 2 opposite entries");
}

// 離散 Stokes: ⟨d u, c⟩ = ⟨u, ∂ c⟩（∂ = dᵀ を ApplyTranspose で作用）。整数値なので厳密に一致します。
void TestStokes(const Geo::DecComplex2D& complex, std::mt19937& random)
{
    std::uniform_int_distribution<int> distribution(-5, 5);
    auto fill = [&](std::vector<double>& values)
    {
        for (double& value : values)
        {
            value = static_cast<double>(distribution(random));
        }
    };
    std::vector<double> u(complex.GetVertexCount());
    std::vector<double> edgeChain(complex.GetEdgeCount());
    std::vector<double> omega(complex.GetEdgeCount());
    std::vector<double> faceChain(complex.GetFaceCount());
    std::vector<double> du(complex.GetEdgeCount());
    std::vector<double> boundaryOfEdges(complex.GetVertexCount());
    std::vector<double> domega(complex.GetFaceCount());
    std::vector<double> boundaryOfFaces(complex.GetEdgeCount());
    bool isValid = true;
    for (int trial = 0; trial < 8; ++trial)
    {
        fill(u);
        fill(edgeChain);
        fill(omega);
        fill(faceChain);
        isValid = isValid && complex.GetD0().Apply(u, du) && complex.GetD0().ApplyTranspose(edgeChain, boundaryOfEdges);
        isValid = isValid && complex.GetD1().Apply(omega, domega) && complex.GetD1().ApplyTranspose(faceChain, boundaryOfFaces);
        isValid = isValid && Dot(du, edgeChain) == Dot(u, boundaryOfEdges);
        isValid = isValid && Dot(domega, faceChain) == Dot(omega, boundaryOfFaces);
    }
    Check(isValid, "discrete Stokes for d0 and d1");

    // 境界の境界は 0: 任意の面 chain σ について ∂1 ∂2 σ = 0。
    std::vector<double> boundaryOfBoundary(complex.GetVertexCount());
    fill(faceChain);
    Check(complex.GetD1().ApplyTranspose(faceChain, boundaryOfFaces) &&
              complex.GetD0().ApplyTranspose(boundaryOfFaces, boundaryOfBoundary) &&
              std::all_of(boundaryOfBoundary.begin(), boundaryOfBoundary.end(), [](double value) { return value == 0.0; }),
          "boundary of boundary is zero");
}

// 頂点の組に反対称な整数値を与えた 1-cochain ω（完全形式ではない）を作ります。
std::vector<double> MakeAntisymmetricCochain(const Geo::DecComplex2D& complex)
{
    std::vector<double> omega(complex.GetEdgeCount());
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const Geo::DecEdge& edge = complex.GetEdge(Geo::EdgeIndex{e});
        const std::uint32_t low = std::min(edge.m_Origin.m_Value, edge.m_Target.m_Value);
        const std::uint32_t high = std::max(edge.m_Origin.m_Value, edge.m_Target.m_Value);
        const double value = static_cast<double>((low * 7 + high * 13) % 11) - 5.0;
        omega[e] = edge.m_Origin.m_Value == low ? value : -value;
    }
    return omega;
}

// 全面の向きを反転すると、同じ ω の各面での周回和 d1 ω の符号が反転し、d1·d0 = 0 は保たれます。
void TestOrientationReversal(const TestMesh& test, const Geo::DecComplex2D& complex)
{
    Geo::PolygonList reversed;
    for (std::uint32_t f = 0; f < test.m_Polygons.GetFaceCount(); ++f)
    {
        const auto face = test.m_Polygons.GetFace(f);
        std::vector<std::uint32_t> vertices(face.rbegin(), face.rend());
        reversed.AddFace(vertices);
    }
    auto reversedMesh = Geo::HalfEdgeMesh::Build(test.m_VertexCount, reversed);
    Check(reversedMesh.HasValue(), "reversed mesh builds");
    if (reversedMesh.HasValue() == false)
    {
        return;
    }
    auto reversedComplex = Geo::DecComplex2D::Build(*reversedMesh);
    Check(reversedComplex.HasValue(), "reversed complex builds");
    if (reversedComplex.HasValue() == false)
    {
        return;
    }
    const auto omega = MakeAntisymmetricCochain(complex);
    const auto reversedOmega = MakeAntisymmetricCochain(*reversedComplex);
    std::vector<double> circulation(complex.GetFaceCount());
    std::vector<double> reversedCirculation(complex.GetFaceCount());
    bool isValid = complex.GetD1().Apply(omega, circulation) && reversedComplex->GetD1().Apply(reversedOmega, reversedCirculation);
    for (std::uint32_t f = 0; f < complex.GetFaceCount(); ++f)
    {
        isValid = isValid && circulation[f] == -reversedCirculation[f];
    }
    // ω が完全形式でないこと（少なくとも 1 面で周回和が 0 でない）を確認し、検査が自明にならないようにします。
    isValid = isValid && std::any_of(circulation.begin(), circulation.end(), [](double value) { return value != 0.0; });
    Check(isValid, "face circulation flips sign under orientation reversal");
    TestDSquaredIsZero(*reversedComplex);
}

// 実数上の階数から求めた Betti 数と、d0・d1 の mod 2 を ComputeHomology（F2）と照合します。
void TestAgainstF2Homology(const TestMesh& test, const Geo::DecComplex2D& complex)
{
    const std::size_t rankD0 = Rank(ToDense(complex.GetD0()));
    const std::size_t rankD1 = Rank(ToDense(complex.GetD1()));
    const std::array<std::size_t, 3> betti{complex.GetVertexCount() - rankD0, complex.GetEdgeCount() - rankD0 - rankD1,
                                           complex.GetFaceCount() - rankD1};
    if (test.m_IsTriangleMesh == false)
    {
        return;
    }

    // 三角形メッシュの頂点・辺・面をすべて同時刻 0 の単体として ComputeHomology に渡します。
    std::vector<Geo::FilteredSimplex> cells;
    for (std::uint32_t v = 0; v < complex.GetVertexCount(); ++v)
    {
        cells.push_back({{v}, 0.0});
    }
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const Geo::DecEdge& edge = complex.GetEdge(Geo::EdgeIndex{e});
        cells.push_back({{edge.m_Origin.m_Value, edge.m_Target.m_Value}, 0.0});
    }
    for (std::uint32_t f = 0; f < test.m_Polygons.GetFaceCount(); ++f)
    {
        const auto face = test.m_Polygons.GetFace(f);
        cells.push_back({{face.begin(), face.end()}, 0.0});
    }
    auto homology = Geo::ComputeHomology(cells);
    Check(homology.HasValue(), "Geo::ComputeHomology on DEC complex");
    if (homology.HasValue() == false)
    {
        return;
    }
    Check(homology->m_Betti[0] == betti[0] && homology->m_Betti[1] == betti[1] && homology->m_Betti[2] == betti[2] &&
              homology->m_Betti[3] == 0,
          "Betti numbers from real ranks match F2 homology");

    // ComputeHomology の単体（m_Order）を DEC の番号に対応付け、境界列の非ゼロ集合が |d| と一致することを確かめます。
    std::map<std::vector<std::uint32_t>, std::uint32_t> edgeIds;
    for (std::uint32_t e = 0; e < complex.GetEdgeCount(); ++e)
    {
        const Geo::DecEdge& edge = complex.GetEdge(Geo::EdgeIndex{e});
        edgeIds[{std::min(edge.m_Origin.m_Value, edge.m_Target.m_Value), std::max(edge.m_Origin.m_Value, edge.m_Target.m_Value)}] = e;
    }
    std::map<std::vector<std::uint32_t>, std::uint32_t> faceIds;
    for (std::uint32_t f = 0; f < test.m_Polygons.GetFaceCount(); ++f)
    {
        const auto face = test.m_Polygons.GetFace(f);
        std::vector<std::uint32_t> key(face.begin(), face.end());
        std::sort(key.begin(), key.end());
        faceIds[key] = f;
    }
    auto toId = [&](const std::vector<std::uint32_t>& vertices) -> std::uint32_t
    {
        if (vertices.size() == 1)
        {
            return vertices[0];
        }
        return vertices.size() == 2 ? edgeIds.at(vertices) : faceIds.at(vertices);
    };
    const auto d0 = ToMap(complex.GetD0());
    const auto d1 = ToMap(complex.GetD1());
    bool isValid = true;
    for (std::size_t column = 0; column < homology->m_Order.size(); ++column)
    {
        const auto& vertices = homology->m_Order[column].m_Vertices;
        std::set<std::uint32_t> f2;
        for (std::uint32_t row : homology->m_Boundary[column])
        {
            f2.insert(toId(homology->m_Order[row].m_Vertices));
        }
        std::set<std::uint32_t> dec;
        if (vertices.size() == 2)
        {
            const std::uint32_t edge = toId(vertices);
            for (const auto& [position, value] : d0)
            {
                if (position.first == edge && std::fmod(std::abs(value), 2.0) == 1.0)
                {
                    dec.insert(static_cast<std::uint32_t>(position.second));
                }
            }
        }
        else if (vertices.size() == 3)
        {
            const std::uint32_t face = toId(vertices);
            for (const auto& [position, value] : d1)
            {
                if (position.first == face && std::fmod(std::abs(value), 2.0) == 1.0)
                {
                    dec.insert(static_cast<std::uint32_t>(position.second));
                }
            }
        }
        isValid = isValid && f2 == dec;
    }
    Check(isValid, "d0 and d1 mod 2 match F2 boundary columns");
}

void TestOneMesh(const TestMesh& test, std::mt19937& random)
{
    auto mesh = Geo::HalfEdgeMesh::Build(test.m_VertexCount, test.m_Polygons);
    Check(mesh.HasValue(), test.m_Name);
    if (mesh.HasValue() == false)
    {
        return;
    }
    auto complex = Geo::DecComplex2D::Build(*mesh);
    Check(complex.HasValue(), test.m_Name);
    if (complex.HasValue() == false)
    {
        return;
    }
    const int before = g_FailureCount;
    TestEdgeNumbering(test, *mesh, *complex);
    TestDSquaredIsZero(*complex);
    TestIncidencePattern(*complex);
    TestStokes(*complex, random);
    TestOrientationReversal(test, *complex);
    TestAgainstF2Homology(test, *complex);
    if (g_FailureCount != before)
    {
        std::printf("  (mesh: %s)\n", test.m_Name);
    }
}

// 期待する Betti 数を、既知の位相から直接確かめます（ComputeHomology を使わない多角形メッシュも含む）。
void TestKnownBetti()
{
    struct Expected
    {
        const char* m_Name;
        std::array<std::size_t, 3> m_Betti;
    };
    const std::array<Expected, 8> expected{{{"triangle", {1, 0, 0}},
                                            {"square", {1, 0, 0}},
                                            {"quad and triangle", {1, 0, 0}},
                                            {"octahedron", {1, 0, 1}},
                                            {"grid 3x3", {1, 0, 0}},
                                            {"annulus", {1, 1, 0}},
                                            {"torus", {1, 2, 1}},
                                            {"isolated vertex and two components", {3, 0, 0}}}};
    const auto meshes = MakeMeshes();
    for (std::size_t index = 0; index < meshes.size(); ++index)
    {
        auto mesh = Geo::HalfEdgeMesh::Build(meshes[index].m_VertexCount, meshes[index].m_Polygons);
        if (mesh.HasValue() == false)
        {
            Check(false, meshes[index].m_Name);
            continue;
        }
        auto complex = Geo::DecComplex2D::Build(*mesh);
        if (complex.HasValue() == false)
        {
            Check(false, meshes[index].m_Name);
            continue;
        }
        const std::size_t rankD0 = Rank(ToDense(complex->GetD0()));
        const std::size_t rankD1 = Rank(ToDense(complex->GetD1()));
        const std::array<std::size_t, 3> betti{complex->GetVertexCount() - rankD0, complex->GetEdgeCount() - rankD0 - rankD1,
                                               complex->GetFaceCount() - rankD1};
        if (betti != expected[index].m_Betti)
        {
            std::printf("  Betti of %s: %zu %zu %zu\n", meshes[index].m_Name, betti[0], betti[1], betti[2]);
        }
        Check(betti == expected[index].m_Betti, expected[index].m_Name);
    }
}

void TestFailureAndLifetime()
{
    // 面のないメッシュは EmptyInput。
    auto empty = Geo::HalfEdgeMesh::Build(3, Geo::PolygonList{});
    Check(empty.HasValue(), "empty half-edge mesh builds");
    if (empty.HasValue() == true)
    {
        auto complex = Geo::DecComplex2D::Build(*empty);
        Check(complex.HasValue() == false && complex.GetError().m_Status == Geo::GeometryStatus::EmptyInput &&
                  complex.GetError().m_Element == Geo::GeometryError::NoElement,
              "empty mesh fails with EmptyInput");
    }

    // HalfEdgeMesh を破棄した後も DecComplex2D は使える（構築中のみ借用）。
    std::optional<Geo::DecComplex2D> kept;
    {
        auto mesh = Geo::HalfEdgeMesh::Build(4, MakeGrid("square", 1, 1, -1).m_Polygons);
        if (mesh.HasValue() == true)
        {
            auto complex = Geo::DecComplex2D::Build(*mesh);
            if (complex.HasValue() == true)
            {
                kept.emplace(std::move(*complex));
            }
        }
    }
    std::vector<double> u{1.0, 2.0, 4.0, 8.0};
    std::vector<double> du(5);
    Check(kept.has_value() && kept->GetEdgeCount() == 5 && kept->GetD0().Apply(u, du), "complex outlives its half-edge mesh");
}
}

int main()
{
    std::mt19937 random(20261217);
    for (const auto& mesh : MakeMeshes())
    {
        TestOneMesh(mesh, random);
    }
    TestKnownBetti();
    TestFailureAndLifetime();
    if (g_FailureCount != 0)
    {
        std::printf("DecExteriorDerivativeTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("DecExteriorDerivativeTests: all passed\n");
    return 0;
}
