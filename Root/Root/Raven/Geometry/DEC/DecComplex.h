#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <cstdint>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）DE01: HalfEdgeMesh から作る 2 次元の向き付き複体と離散外微分です。
// 設計の正は roadmap/new/computational_science/Raven_DEC_DE00_Baseline.md §2〜§4 です。
//
// 規約:
// - 頂点・面の番号は HalfEdgeMesh と同じです。孤立頂点も 0-cochain の成分に含めます（d0 の列はすべて 0）。
// - 辺は半辺の組 {h, twin(h)} で、代表を min(h, twin(h)) とします。HalfEdgeMesh は面を持つ半辺に境界半辺より小さい番号を
//   振る（HalfEdgeMesh.h の Build の説明）ため、代表は必ず面を持つ半辺です。辺番号は代表の昇順に 0 から振ります。
//   これにより辺番号は入力の面の並びだけで決まり、ハッシュ順などに依存しません。
// - 辺の向きは代表半辺の origin → target です。d0[e, target] = +1、d0[e, origin] = −1。
// - 面の向きは HalfEdgeMesh の面の頂点順です。d1[f, e] は、面 f の半辺が e の代表なら +1、代表の twin なら −1。
// - k-cochain・k-chain は呼出側所有の std::span<double> で、長さは k 単体の個数です。所有型は作りません。
//   d は GetD0()/GetD1() の SparseMatrix::Apply、境界作用素 ∂1 = d0ᵀ、∂2 = d1ᵀ は ApplyTranspose で作用させます
//   （転置行列は保持しません）。
// - 既存の F2 homology（Geometry/Advanced の ComputeHomology）は向きを持たない別の表現で、ここでは置き換えません。
// - 座標は持ちません。Hodge star（DE02）が座標を受け取ります。
// - 構築後は不変です。HalfEdgeMesh は Build の間だけ借用し、保持しません（構築後に HalfEdgeMesh を破棄してよい）。
namespace Raven::geometry
{
// 辺 e の向きと代表半辺です。
struct DecEdge
{
    VertexIndex m_Origin;
    VertexIndex m_Target;
    // 辺の向きを決める代表半辺（面を持つ）。
    HalfEdgeIndex m_HalfEdge;
    // 代表の twin が境界半辺（面なし）なら true。
    bool m_IsBoundary = false;
};

// 半辺が属する辺と、半辺の向きが辺の向きと同じなら +1、逆なら −1 です。
struct DecOrientedEdge
{
    EdgeIndex m_Edge;
    std::int8_t m_Sign = 0;
};

class DecComplex2D
{
public:
    // 失敗: 面が 0 個なら EmptyInput。CSR の組立が失敗した場合（添字の上限は HalfEdgeMesh 側で 32 ビットに制限されるため、
    // 現状の入力では起きない）は CapacityExceeded。どちらも m_Element は NoElement です。
    [[nodiscard]] static GeometryResult<DecComplex2D> Build(const HalfEdgeMesh& mesh);

    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetEdgeCount() const;
    [[nodiscard]] std::uint32_t GetFaceCount() const;

    // 以下の参照関数は有効な番号を前提とします（範囲外は未定義動作。HalfEdgeMesh の参照関数と同じ規約）。
    [[nodiscard]] const DecEdge& GetEdge(EdgeIndex edge) const;
    [[nodiscard]] DecOrientedEdge GetHalfEdgeEdge(HalfEdgeIndex halfEdge) const;

    // d0: 0-cochain → 1-cochain（辺数 × 頂点数）、d1: 1-cochain → 2-cochain（面数 × 辺数）。成分は ±1 です。
    [[nodiscard]] const math::SparseMatrix<double>& GetD0() const;
    [[nodiscard]] const math::SparseMatrix<double>& GetD1() const;

private:
    DecComplex2D(std::uint32_t vertexCount, std::uint32_t faceCount, std::vector<DecEdge> edges,
                 std::vector<DecOrientedEdge> halfEdgeEdges, math::SparseMatrix<double> d0, math::SparseMatrix<double> d1);

    std::uint32_t m_VertexCount = 0;
    std::uint32_t m_FaceCount = 0;
    std::vector<DecEdge> m_Edges;
    // 半辺ごと（HalfEdgeMesh の半辺数と同じ長さ）。
    std::vector<DecOrientedEdge> m_HalfEdgeEdges;
    math::SparseMatrix<double> m_D0;
    math::SparseMatrix<double> m_D1;
};
}
