// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA06 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA06）。
// TetMesh から作る 3 次元の向き付き複体 DecComplex3D について、番号と向きの規約、d1 d0 = 0・d2 d1 = 0、離散 Stokes、
// 境界面と TetMesh::m_Boundary（外向き）の一致、セルの向き反転、セルの並びに依存しない番号、実数上の階数による
// Betti 数と ComputeHomology（F2）の Betti 数・境界列 mod 2 の一致、失敗入力を確かめます。判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp、Geometry/Core・Geometry/Topology の .cpp に加え、BuildTetMesh・BuildDelaunay3D・ComputeHomology のため
// Tetrahedral3D.cpp・AdvancedGeometry.cpp とその依存（scripts/test-windows-dec.ps1 の $homologySources）をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/Advanced/AdvancedGeometry.h"
#include "Raven/Geometry/DEC/DecComplex3D.h"
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <set>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA06 開始時に固定）。d の成分は ±1 で、d1 d0・d2 d1 は整数の和なので厳密に 0 を要求します。
// 離散 Stokes は乱数の cochain の和の比較で、加算順が異なるため相対 1e−12。階数は ±1 行列の消去で許容値 1e−9（DE01 と同じ）。
constexpr double StokesTolerance = 1e-12;
constexpr double RankTolerance = 1e-9;

using EntryMap = std::map<std::pair<std::size_t, std::size_t>, double>;

double Determinant(const MathDVec3& a, const MathDVec3& b, const MathDVec3& c, const MathDVec3& d)
{
    return MathDVec3::Dot(b - a, MathDVec3::Cross(c - a, d - a));
}

// 格子 n0 × n1 × n2 の立方体を、各立方体の主対角線 (0,0,0)–(1,1,1) を共有する 6 個の四面体に分けます（Freudenthal 分割）。
// 隣り合う立方体で共有面の分割が一致するため、全体で整合した四面体分割になります。skip に含まれる立方体は除きます。
// 各セルは体積が正になるように頂点の順を整えます（BuildTetMesh が正の向きだけを受理するため）。
struct GridSolid
{
    std::vector<MathDVec3> m_Points;
    std::vector<Geo::TetVertices> m_Cells;
};

GridSolid MakeGridSolid(std::uint32_t n0, std::uint32_t n1, std::uint32_t n2, const std::set<std::array<std::uint32_t, 3>>& skip)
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
                    Geo::TetVertices cell{};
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

// 小さい整数行列の階数（部分ピボットの消去。DE01 のテストと同じ方法）。
std::size_t Rank(const Raven::math::SparseMatrix<double>& sparse)
{
    std::vector<std::vector<double>> matrix(sparse.GetSize(), std::vector<double>(sparse.GetColumnCount(), 0.0));
    for (const auto& [position, value] : ToMap(sparse))
    {
        matrix[position.first][position.second] = value;
    }
    std::size_t rank = 0;
    const std::size_t rows = matrix.size();
    const std::size_t columns = sparse.GetColumnCount();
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
        if (std::abs(matrix[pivot][column]) <= RankTolerance)
        {
            continue;
        }
        std::swap(matrix[pivot], matrix[rank]);
        for (std::size_t row = rank + 1; row < rows; ++row)
        {
            const double factor = matrix[row][column] / matrix[rank][column];
            if (factor == 0.0)
            {
                continue;
            }
            for (std::size_t k = column; k < columns; ++k)
            {
                matrix[row][k] -= factor * matrix[rank][k];
            }
        }
        ++rank;
    }
    return rank;
}

// 疎行列の積 A·B（A は行数 × 内側、B は内側 × 列数）の非ゼロ成分。
EntryMap Multiply(const Raven::math::SparseMatrix<double>& left, const Raven::math::SparseMatrix<double>& right)
{
    const EntryMap rightMap = ToMap(right);
    std::map<std::size_t, std::vector<std::pair<std::size_t, double>>> rightRows;
    for (const auto& [position, value] : rightMap)
    {
        rightRows[position.first].push_back({position.second, value});
    }
    EntryMap product;
    for (const auto& [position, value] : ToMap(left))
    {
        for (const auto& [column, rightValue] : rightRows[position.second])
        {
            product[{position.first, column}] += value * rightValue;
        }
    }
    return product;
}

bool IsZero(const EntryMap& entries)
{
    return std::all_of(entries.begin(), entries.end(), [](const auto& entry) { return entry.second == 0.0; });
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

// 3 頂点の昇順の組と、並べ替えの置換の符号（DecComplex3D の三角形の向きに対する、与えた頂点順の向き）。
struct SortedTriangle
{
    std::array<std::uint32_t, 3> m_Key{};
    int m_Sign = 1;
};

SortedTriangle SortTriangle(std::array<std::uint32_t, 3> vertices)
{
    SortedTriangle sorted;
    sorted.m_Key = vertices;
    for (std::size_t i = 1; i < 3; ++i)
    {
        for (std::size_t j = i; j > 0 && sorted.m_Key[j - 1] > sorted.m_Key[j]; --j)
        {
            std::swap(sorted.m_Key[j - 1], sorted.m_Key[j]);
            sorted.m_Sign = -sorted.m_Sign;
        }
    }
    return sorted;
}

std::map<std::array<std::uint32_t, 3>, std::uint32_t> FaceIds(const Geo::DecComplex3D& complex)
{
    std::map<std::array<std::uint32_t, 3>, std::uint32_t> ids;
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const Geo::DecFace3D& decFace = complex.GetFace(Geo::FaceIndex{face});
        ids[{decFace.m_Vertices[0].m_Value, decFace.m_Vertices[1].m_Value, decFace.m_Vertices[2].m_Value}] = face;
    }
    return ids;
}

struct Expectation
{
    const char* m_Name = "";
    Geo::TetMesh m_Mesh;
    // 期待する Betti 数（b0, b1, b2, b3）。負なら照合しない（Delaunay の乱数点群など）。
    std::array<int, 4> m_Betti{-1, -1, -1, -1};
};

// 番号・向きの規約（辺・三角形は昇順で辞書順、d0・d1 の成分）を確かめます。
void TestNumbering(const Geo::DecComplex3D& complex)
{
    bool isEdgeValid = true;
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        isEdgeValid = isEdgeValid && decEdge.m_Origin.m_Value < decEdge.m_Target.m_Value;
        if (edge > 0)
        {
            const Geo::DecEdge3D& previous = complex.GetEdge(Geo::EdgeIndex{edge - 1});
            isEdgeValid = isEdgeValid && std::pair(previous.m_Origin.m_Value, previous.m_Target.m_Value) <
                                             std::pair(decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value);
        }
    }
    const EntryMap d0 = ToMap(complex.GetD0());
    for (const auto& [position, value] : d0)
    {
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{static_cast<std::uint32_t>(position.first)});
        isEdgeValid = isEdgeValid && ((position.second == decEdge.m_Target.m_Value && value == 1.0) ||
                                      (position.second == decEdge.m_Origin.m_Value && value == -1.0));
    }
    isEdgeValid = isEdgeValid && d0.size() == static_cast<std::size_t>(complex.GetEdgeCount()) * 2;
    Check(isEdgeValid, "edges are sorted pairs in lexicographic order with d0 = (-1 origin, +1 target)");

    bool isFaceValid = true;
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const auto& vertices = complex.GetFace(Geo::FaceIndex{face}).m_Vertices;
        isFaceValid = isFaceValid && vertices[0].m_Value < vertices[1].m_Value && vertices[1].m_Value < vertices[2].m_Value;
        if (face > 0)
        {
            const auto& previous = complex.GetFace(Geo::FaceIndex{face - 1}).m_Vertices;
            isFaceValid = isFaceValid && std::tuple(previous[0].m_Value, previous[1].m_Value, previous[2].m_Value) <
                                             std::tuple(vertices[0].m_Value, vertices[1].m_Value, vertices[2].m_Value);
        }
    }
    // d1[f, (a,b)] = +1、d1[f, (b,c)] = +1、d1[f, (a,c)] = −1。
    for (const auto& [position, value] : ToMap(complex.GetD1()))
    {
        const auto& vertices = complex.GetFace(Geo::FaceIndex{static_cast<std::uint32_t>(position.first)}).m_Vertices;
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{static_cast<std::uint32_t>(position.second)});
        const bool isAc = decEdge.m_Origin == vertices[0] && decEdge.m_Target == vertices[2];
        const bool isAbOrBc = (decEdge.m_Origin == vertices[0] && decEdge.m_Target == vertices[1]) ||
                              (decEdge.m_Origin == vertices[1] && decEdge.m_Target == vertices[2]);
        isFaceValid = isFaceValid && ((isAc && value == -1.0) || (isAbOrBc && value == 1.0));
    }
    Check(isFaceValid, "faces are sorted triples in lexicographic order with d1 = boundary of [a,b,c]");
}

// 境界面: m_IsBoundary が TetMesh::m_Boundary の三角形の集合と一致し、d2ᵀ·1（全セルの境界の和）が境界面だけに ±1 を持ち、
// その符号が TetMesh の外向きの面の頂点順の向き（昇順の三角形に対する置換の符号）と一致すること。
void TestBoundary(const Geo::TetMesh& mesh, const Geo::DecComplex3D& complex)
{
    const auto ids = FaceIds(complex);
    std::map<std::uint32_t, int> outward;
    bool isKnown = true;
    for (const Geo::TetFace& face : mesh.m_Boundary)
    {
        const SortedTriangle sorted = SortTriangle(face);
        const auto found = ids.find(sorted.m_Key);
        isKnown = isKnown && found != ids.end();
        if (found != ids.end())
        {
            outward[found->second] = sorted.m_Sign;
        }
    }
    const std::vector<double> ones(complex.GetCellCount(), 1.0);
    std::vector<double> total(complex.GetFaceCount());
    bool isValid = isKnown && complex.GetD2().ApplyTranspose(ones, total);
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const bool isBoundary = complex.GetFace(Geo::FaceIndex{face}).m_IsBoundary;
        const auto found = outward.find(face);
        if (found == outward.end())
        {
            isValid = isValid && isBoundary == false && total[face] == 0.0;
        }
        else
        {
            isValid = isValid && isBoundary == true && total[face] == static_cast<double>(found->second);
        }
    }
    Check(isValid, "boundary faces match TetMesh boundary with outward orientation");
}

// 離散 Stokes: ⟨d ω, 1⟩ と境界での和。
// - 2-form ω: Σ_t (d2 ω)_t = Σ_{境界面} (外向きの符号)·ω_f。
// - 0-form u: (d0 u)_e = u(target) − u(origin)。線形関数 u = x + 2y + 3z では、辺ベクトルとの内積に一致。
void TestStokes(const Geo::TetMesh& mesh, const Geo::DecComplex3D& complex, std::mt19937& random)
{
    const auto ids = FaceIds(complex);
    const std::vector<double> omega = RandomVector(complex.GetFaceCount(), random);
    std::vector<double> d2Omega(complex.GetCellCount());
    bool isApplied = complex.GetD2().Apply(omega, d2Omega);
    double interior = 0.0;
    double scale = 0.0;
    for (const double value : d2Omega)
    {
        interior += value;
        scale += std::abs(value);
    }
    double boundary = 0.0;
    for (const Geo::TetFace& face : mesh.m_Boundary)
    {
        const SortedTriangle sorted = SortTriangle(face);
        boundary += static_cast<double>(sorted.m_Sign) * omega[ids.at(sorted.m_Key)];
    }
    Check(isApplied && std::abs(interior - boundary) <= StokesTolerance * std::max(scale, 1.0), "discrete Stokes for 2-forms");

    std::vector<double> linear(complex.GetVertexCount());
    for (std::uint32_t vertex = 0; vertex < complex.GetVertexCount(); ++vertex)
    {
        const MathDVec3& point = mesh.m_Points[vertex];
        linear[vertex] = point[0] + 2.0 * point[1] + 3.0 * point[2];
    }
    std::vector<double> d0Linear(complex.GetEdgeCount());
    isApplied = complex.GetD0().Apply(linear, d0Linear);
    bool isValid = isApplied;
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        const MathDVec3 vector = mesh.m_Points[decEdge.m_Target.m_Value] - mesh.m_Points[decEdge.m_Origin.m_Value];
        const double expected = vector[0] + 2.0 * vector[1] + 3.0 * vector[2];
        isValid = isValid && std::abs(d0Linear[edge] - expected) <= StokesTolerance * std::max(std::abs(expected), 1.0);
    }
    Check(isValid, "d0 of a linear function equals its change along each edge");
}

// 実数上の階数による Betti 数と、ComputeHomology（F2）の Betti 数・境界列の mod 2 を照合します。
std::array<std::size_t, 4> TestHomology(const Geo::DecComplex3D& complex, const Geo::TetMesh& mesh)
{
    const std::size_t rank0 = Rank(complex.GetD0());
    const std::size_t rank1 = Rank(complex.GetD1());
    const std::size_t rank2 = Rank(complex.GetD2());
    const std::array<std::size_t, 4> betti{complex.GetVertexCount() - rank0, complex.GetEdgeCount() - rank0 - rank1,
                                           complex.GetFaceCount() - rank1 - rank2, complex.GetCellCount() - rank2};

    std::vector<Geo::FilteredSimplex> simplices;
    for (std::uint32_t vertex = 0; vertex < complex.GetVertexCount(); ++vertex)
    {
        simplices.push_back({{vertex}, 0.0});
    }
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        simplices.push_back({{decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value}, 0.0});
    }
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const auto& vertices = complex.GetFace(Geo::FaceIndex{face}).m_Vertices;
        simplices.push_back({{vertices[0].m_Value, vertices[1].m_Value, vertices[2].m_Value}, 0.0});
    }
    for (const Geo::TetVertices& cell : mesh.m_Cells)
    {
        simplices.push_back({{cell.begin(), cell.end()}, 0.0});
    }
    auto homology = Geo::ComputeHomology(simplices);
    if (homology.HasValue() == false)
    {
        Check(false, "ComputeHomology on the 3D complex");
        return betti;
    }
    Check(homology->m_Betti[0] == betti[0] && homology->m_Betti[1] == betti[1] && homology->m_Betti[2] == betti[2] &&
              homology->m_Betti[3] == betti[3],
          "Betti numbers from real ranks match F2 homology");

    // ComputeHomology の単体（m_Order）を DEC の番号へ対応付け、境界列の非ゼロ集合が |d| の行と一致することを確かめます。
    std::map<std::vector<std::uint32_t>, std::uint32_t> ids;
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge3D& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        ids[{decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value}] = edge;
    }
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const auto& vertices = complex.GetFace(Geo::FaceIndex{face}).m_Vertices;
        ids[{vertices[0].m_Value, vertices[1].m_Value, vertices[2].m_Value}] = face;
    }
    for (std::uint32_t cell = 0; cell < complex.GetCellCount(); ++cell)
    {
        std::vector<std::uint32_t> key(mesh.m_Cells[cell].begin(), mesh.m_Cells[cell].end());
        std::sort(key.begin(), key.end());
        ids[key] = cell;
    }
    auto toId = [&](std::vector<std::uint32_t> vertices) -> std::uint32_t
    {
        std::sort(vertices.begin(), vertices.end());
        return vertices.size() == 1 ? vertices[0] : ids.at(vertices);
    };
    std::array<std::map<std::size_t, std::set<std::size_t>>, 3> rows;
    const std::array<const Raven::math::SparseMatrix<double>*, 3> operators{&complex.GetD0(), &complex.GetD1(), &complex.GetD2()};
    for (std::size_t degree = 0; degree < 3; ++degree)
    {
        for (const auto& [position, value] : ToMap(*operators[degree]))
        {
            if (std::fmod(std::abs(value), 2.0) == 1.0)
            {
                rows[degree][position.first].insert(position.second);
            }
        }
    }
    bool isValid = true;
    for (std::size_t column = 0; column < homology->m_Order.size(); ++column)
    {
        const auto& vertices = homology->m_Order[column].m_Vertices;
        std::set<std::size_t> f2;
        for (const std::uint32_t row : homology->m_Boundary[column])
        {
            f2.insert(toId(homology->m_Order[row].m_Vertices));
        }
        if (vertices.size() >= 2)
        {
            isValid = isValid && f2 == rows[vertices.size() - 2][toId(vertices)];
        }
        else
        {
            isValid = isValid && f2.empty();
        }
    }
    Check(isValid, "d0, d1 and d2 mod 2 match F2 boundary columns");
    return betti;
}

// セルの向き反転（v0 と v1 の交換）で d2 の該当行だけが符号反転し、d0・d1 は変わらないこと。
// セルの並びを逆にしても、辺・三角形の番号と d0・d1 は同じで、d2 の行が並び替わるだけであること。
void TestOrientationAndOrder(const Geo::TetMesh& mesh, const Geo::DecComplex3D& complex)
{
    Geo::TetMesh flipped = mesh;
    std::swap(flipped.m_Cells[0][0], flipped.m_Cells[0][1]);
    auto flippedComplex = Geo::DecComplex3D::Build(flipped);
    bool isValid = flippedComplex.HasValue();
    if (isValid == true)
    {
        const EntryMap original = ToMap(complex.GetD2());
        const EntryMap changed = ToMap(flippedComplex->GetD2());
        isValid = original.size() == changed.size() && ToMap(complex.GetD0()) == ToMap(flippedComplex->GetD0()) &&
                  ToMap(complex.GetD1()) == ToMap(flippedComplex->GetD1());
        for (const auto& [position, value] : original)
        {
            const auto found = changed.find(position);
            isValid = isValid && found != changed.end() && found->second == (position.first == 0 ? -value : value);
        }
    }
    Check(isValid, "flipping one cell negates only its row of d2");

    Geo::TetMesh reversed = mesh;
    std::reverse(reversed.m_Cells.begin(), reversed.m_Cells.end());
    auto reversedComplex = Geo::DecComplex3D::Build(reversed);
    isValid = reversedComplex.HasValue() && reversedComplex->GetEdgeCount() == complex.GetEdgeCount() &&
              reversedComplex->GetFaceCount() == complex.GetFaceCount();
    if (isValid == true)
    {
        isValid = ToMap(complex.GetD0()) == ToMap(reversedComplex->GetD0()) && ToMap(complex.GetD1()) == ToMap(reversedComplex->GetD1());
        const std::size_t cellCount = complex.GetCellCount();
        EntryMap permuted;
        for (const auto& [position, value] : ToMap(reversedComplex->GetD2()))
        {
            permuted[{cellCount - 1 - position.first, position.second}] = value;
        }
        isValid = isValid && permuted == ToMap(complex.GetD2());
        for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
        {
            isValid = isValid && complex.GetFace(Geo::FaceIndex{face}).m_IsBoundary ==
                                     reversedComplex->GetFace(Geo::FaceIndex{face}).m_IsBoundary;
        }
    }
    Check(isValid, "numbering does not depend on the order of cells");
}

void TestMeshes()
{
    std::mt19937 random(20261218);
    std::vector<Expectation> cases;
    auto add = [&](const char* name, const GridSolid& solid, std::array<int, 4> betti)
    {
        auto mesh = Geo::BuildTetMesh(solid.m_Points, solid.m_Cells);
        if (mesh.HasValue() == false)
        {
            std::printf("BuildTetMesh failed for %s (status %d)\n", name, static_cast<int>(mesh.GetError().m_Status));
            Check(false, name);
            return;
        }
        cases.push_back({name, *mesh, betti});
    };
    GridSolid single;
    single.m_Points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    single.m_Cells = {{0, 1, 2, 3}};
    add("single tetrahedron", single, {1, 0, 0, 0});
    add("cube 1x1x1", MakeGridSolid(1, 1, 1, {}), {1, 0, 0, 0});
    add("cube 3x3x3", MakeGridSolid(3, 3, 3, {}), {1, 0, 0, 0});
    // 3×3×1 の中央の立方体を抜くと中実トーラス（b1 = 1）、3×3×3 の中心を抜くと空洞のある立方体（b2 = 1）です。
    add("solid torus 3x3x1", MakeGridSolid(3, 3, 1, {{1, 1, 0}}), {1, 1, 0, 0});
    add("cube with cavity 3x3x3", MakeGridSolid(3, 3, 3, {{1, 1, 1}}), {1, 0, 1, 0});
    {
        std::uniform_real_distribution<double> distribution(0.0, 1.0);
        std::vector<MathDVec3> points;
        for (int i = 0; i < 40; ++i)
        {
            points.push_back({distribution(random), distribution(random), distribution(random)});
        }
        auto delaunay = Geo::BuildDelaunay3D(points);
        if (delaunay.HasValue() == true)
        {
            cases.push_back({"delaunay 40 random", delaunay->m_Mesh, {1, 0, 0, 0}});
        }
        else
        {
            Check(false, "BuildDelaunay3D");
        }
    }

    std::printf("mesh                     V     E     F     T     b0 b1 b2 b3  boundary faces\n");
    for (Expectation& expectation : cases)
    {
        auto complex = Geo::DecComplex3D::Build(expectation.m_Mesh);
        if (complex.HasValue() == false)
        {
            Check(false, expectation.m_Name);
            continue;
        }
        Check(complex->GetVertexCount() == expectation.m_Mesh.m_Points.size() &&
                  complex->GetCellCount() == expectation.m_Mesh.m_Cells.size(),
              "vertex and cell counts follow TetMesh");
        TestNumbering(*complex);
        Check(IsZero(Multiply(complex->GetD1(), complex->GetD0())), "d1 d0 = 0");
        Check(IsZero(Multiply(complex->GetD2(), complex->GetD1())), "d2 d1 = 0");
        TestBoundary(expectation.m_Mesh, *complex);
        TestStokes(expectation.m_Mesh, *complex, random);
        const std::array<std::size_t, 4> betti = TestHomology(*complex, expectation.m_Mesh);
        bool isExpected = true;
        for (std::size_t degree = 0; degree < 4; ++degree)
        {
            isExpected = isExpected && (expectation.m_Betti[degree] < 0 || betti[degree] == static_cast<std::size_t>(expectation.m_Betti[degree]));
        }
        Check(isExpected, "Betti numbers match the expected topology");
        const long long euler = static_cast<long long>(complex->GetVertexCount()) - complex->GetEdgeCount() + complex->GetFaceCount() -
                                complex->GetCellCount();
        Check(euler == static_cast<long long>(betti[0]) - static_cast<long long>(betti[1]) + static_cast<long long>(betti[2]) -
                           static_cast<long long>(betti[3]),
              "Euler characteristic matches alternating Betti sum");
        TestOrientationAndOrder(expectation.m_Mesh, *complex);
        std::printf("%-24s %-5u %-5u %-5u %-5u %zu  %zu  %zu  %zu   %zu\n", expectation.m_Name, complex->GetVertexCount(),
                    complex->GetEdgeCount(), complex->GetFaceCount(), complex->GetCellCount(), betti[0], betti[1], betti[2], betti[3],
                    expectation.m_Mesh.m_Boundary.size());
    }
}

void TestUnusedVertexAndFailures()
{
    // どのセルにも使われない頂点は d0 の列がすべて 0 で、b0 に 1 を加えます。
    Geo::TetMesh unused;
    unused.m_Points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {5, 5, 5}};
    unused.m_Cells = {{0, 1, 2, 3}};
    auto unusedComplex = Geo::DecComplex3D::Build(unused);
    bool isValid = unusedComplex.HasValue() && unusedComplex->GetVertexCount() == 5;
    if (isValid == true)
    {
        for (const auto& [position, value] : ToMap(unusedComplex->GetD0()))
        {
            isValid = isValid && position.second != 4;
        }
        isValid = isValid && unusedComplex->GetVertexCount() - Rank(unusedComplex->GetD0()) == 2;
    }
    Check(isValid, "unused vertex has an empty d0 column and adds a component");

    Geo::TetMesh empty;
    empty.m_Points = {{0, 0, 0}};
    auto emptyResult = Geo::DecComplex3D::Build(empty);
    Check(emptyResult.HasValue() == false && emptyResult.GetError().m_Status == Geo::GeometryStatus::EmptyInput &&
              emptyResult.GetError().m_Element == Geo::GeometryError::NoElement,
          "no cells fails with EmptyInput");

    Geo::TetMesh outOfRange = unused;
    outOfRange.m_Cells.push_back({0, 1, 2, 5});
    auto outOfRangeResult = Geo::DecComplex3D::Build(outOfRange);
    Check(outOfRangeResult.HasValue() == false && outOfRangeResult.GetError().m_Status == Geo::GeometryStatus::IndexOutOfRange &&
              outOfRangeResult.GetError().m_Element == 1,
          "vertex index equal to the vertex count fails with IndexOutOfRange at the cell");

    Geo::TetMesh repeated = unused;
    repeated.m_Cells.push_back({0, 1, 1, 3});
    repeated.m_Cells.push_back({0, 1, 2, 9});
    auto repeatedResult = Geo::DecComplex3D::Build(repeated);
    Check(repeatedResult.HasValue() == false && repeatedResult.GetError().m_Status == Geo::GeometryStatus::DegenerateElement &&
              repeatedResult.GetError().m_Element == 1,
          "repeated vertex fails with DegenerateElement at the first bad cell");
}
}
}

int main()
{
    DecTest::TestMeshes();
    DecTest::TestUnusedVertexAndFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecComplex3DTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecComplex3DTests: all passed\n");
    return 0;
}
