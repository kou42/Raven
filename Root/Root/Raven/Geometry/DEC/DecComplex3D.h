#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA06: TetMesh から作る 3 次元の向き付き複体と
// 離散外微分 d0・d1・d2 です。計画は roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA06、
// 記録は Raven_DEC_Roadmap.md §19 です。
//
// 規約（TetMesh は辺・三角形の番号を持たないため、ここで決めます）:
// - 頂点の番号は TetMesh::m_Points と同じです。どのセルにも使われない頂点も 0-cochain の成分に含めます（d0 の列はすべて 0）。
// - セル（四面体）の番号と向きは TetMesh::m_Cells と同じで、頂点順 (v0, v1, v2, v3) を向きとします。
//   BuildTetMesh は ExactOrient3D が正（体積が正）のセルだけを受理します（Tetrahedral3D.cpp の BuildTetMesh）。
// - 辺は 2 頂点の昇順の組 (a, b)、a < b で、向きは a → b です。辺番号は (a, b) の辞書順に 0 から振ります。
//   d0[e, b] = +1、d0[e, a] = −1（DE01 の 2 次元複体と同じ「終点 +1、始点 −1」）。
// - 三角形は 3 頂点の昇順の組 (a, b, c) で、向きは a → b → c です。番号は (a, b, c) の辞書順に 0 から振ります。
//   ∂[a, b, c] = [b, c] − [a, c] + [a, b] なので、d1[f, (a,b)] = +1、d1[f, (b,c)] = +1、d1[f, (a,c)] = −1。
// - ∂[v0, v1, v2, v3] = Σ_i (−1)^i [v0 … v̂i … v3] とし、各項を昇順の三角形に並べ替えた置換の符号を掛けて d2[t, f] とします。
//   この符号は、正の向きのセルで外向きの面の向き（Tetrahedral3D.cpp の Face の順 {1,2,3}、{0,3,2}、{0,1,3}、{0,2,1}）と一致します。
// - 番号は入力のセルの集合だけで決まり、ハッシュ順などに依存しません。
// - 座標は持ちません（Hodge star は DA07 で座標を受け取ります）。構築後は不変で、TetMesh は Build の間だけ借用します（セルの頂点は複製して保持します）。
namespace Raven::geometry
{
// 辺の向き（m_Origin < m_Target）。
struct DecEdge3D
{
    VertexIndex m_Origin;
    VertexIndex m_Target;
};

// 三角形の頂点（昇順。向きはこの順）。m_IsBoundary はちょうど 1 つのセルにだけ含まれる三角形で true です。
struct DecFace3D
{
    std::array<VertexIndex, 3> m_Vertices{};
    bool m_IsBoundary = false;
};

class DecComplex3D
{
public:
    // TetMesh の m_Points（個数のみ）と m_Cells を使います。m_Neighbors・m_Boundary・m_Volume は使いません。
    // 失敗（m_Element はセル番号。指定がなければ NoElement）:
    // - EmptyInput: セルが 0 個。
    // - CapacityExceeded: 頂点数またはセル数が 32 ビットの番号に収まらない、または CSR の組立に失敗した。
    // - IndexOutOfRange: 頂点数以上の頂点番号を持つセル。
    // - DegenerateElement: 同じ頂点を 2 回以上含むセル。
    // 向き（体積の符号）と多様体性は検査しません（BuildTetMesh の結果を想定します）。d の成分と d1 d0 = 0・d2 d1 = 0 は
    // 頂点の組合せだけで決まるので、向きが負のセルでもその頂点順を向きとして成り立ちます。
    [[nodiscard]] static GeometryResult<DecComplex3D> Build(const TetMesh& mesh);

    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetEdgeCount() const;
    [[nodiscard]] std::uint32_t GetFaceCount() const;
    [[nodiscard]] std::uint32_t GetCellCount() const;

    // 以下の参照関数は有効な番号を前提とします（範囲外は未定義動作。DecComplex2D と同じ規約）。
    [[nodiscard]] const DecEdge3D& GetEdge(EdgeIndex edge) const;
    [[nodiscard]] const DecFace3D& GetFace(FaceIndex face) const;
    // セルの頂点（TetMesh::m_Cells と同じ順。DA07 の Hodge star が座標から体積などを求めるために保持します）。
    [[nodiscard]] const TetVertices& GetCell(std::uint32_t cell) const;
    // 2 頂点・3 頂点（順不同）の辺・三角形の番号。複体に含まれなければ nullopt です（昇順の番号付けを二分探索します）。
    [[nodiscard]] std::optional<EdgeIndex> FindEdge(VertexIndex first, VertexIndex second) const;
    [[nodiscard]] std::optional<FaceIndex> FindFace(VertexIndex first, VertexIndex second, VertexIndex third) const;

    // d0: 辺数 × 頂点数、d1: 三角形数 × 辺数、d2: セル数 × 三角形数。成分は ±1 です。
    [[nodiscard]] const math::SparseMatrix<double>& GetD0() const;
    [[nodiscard]] const math::SparseMatrix<double>& GetD1() const;
    [[nodiscard]] const math::SparseMatrix<double>& GetD2() const;

private:
    DecComplex3D(std::uint32_t vertexCount, std::vector<TetVertices> cells, std::vector<DecEdge3D> edges, std::vector<DecFace3D> faces,
                 math::SparseMatrix<double> d0, math::SparseMatrix<double> d1, math::SparseMatrix<double> d2);

    std::uint32_t m_VertexCount = 0;
    std::vector<TetVertices> m_Cells;
    std::vector<DecEdge3D> m_Edges;
    std::vector<DecFace3D> m_Faces;
    math::SparseMatrix<double> m_D0;
    math::SparseMatrix<double> m_D1;
    math::SparseMatrix<double> m_D2;
};
}
