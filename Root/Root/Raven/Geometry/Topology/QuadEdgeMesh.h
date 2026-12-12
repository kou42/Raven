#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include <array>
#include <compare>
#include <cstdint>
#include <vector>

// Computational Geometry ロードマップ CG02: Guibas–Stolfi の Quad-Edge 構造です
// （L. Guibas, J. Stolfi, "Primitives for the Manipulation of General Subdivisions and the Computation of Voronoi Diagrams",
//  ACM Transactions on Graphics 4(2), 1985）。向き付け可能な曲面の分割とその双対を同時に表し、
// 2D Delaunay の分割統治法（CG10）や Voronoi 双対（CG12）の基盤にします。
//
// 規約:
// - 1 本の辺は 1 つのレコード（4 つの向き付き辺）で表します。QuadEdgeRef は「レコード番号 × 4 + 回転数 r」です。
//   r = 0 が元の辺 e、r = 1 が Rot(e)（右の面から左の面へ向かう双対辺）、r = 2 が Sym(e)、r = 3 が InvRot(e) です。
//   Rot / Sym / InvRot は番号の算術だけで求まり、構造を参照しません。
// - Onext(e) は e と同じ始点を持ち、始点の周りを反時計回りに次の辺です。他の移動（Lnext など）は Onext と Rot から導きます。
// - 各向き付き辺に 32 ビットのデータを 1 つ持ちます。r = 0, 2 では始点の頂点番号、r = 1, 3 では始点（双対側）の面番号です。
//   GetOrigin(e) = data(e)、GetDestination(e) = data(Sym(e))、GetLeft(e) = data(InvRot(e))、GetRight(e) = data(Rot(e)) です。
//   未設定は無効値です。
//
// Lifetime: DeleteEdge で解放されたレコードは次の MakeEdge で再利用されます。そのため QuadEdgeRef は削除後に別の辺を指し得ます。
// 長く保持する参照は MakeHandle で世代付きの Handle にし、使う前に Resolve で生存を確認してください。
// 移動関数（Onext など）は生存している参照を前提とし、検証しません（Delaunay の内側ループで毎回検証しないため）。
// 変更関数（Splice / Connect / DeleteEdge / Swap）は引数の生存を検証し、無効なら何も変更せず InvalidHandle を返します。
namespace Raven::geometry
{
struct QuadEdgeRef
{
    static constexpr std::uint32_t InvalidValue = 0xFFFFFFFFu;

    std::uint32_t m_Value = InvalidValue;

    [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Value != InvalidValue; }
    [[nodiscard]] constexpr std::uint32_t GetRecord() const noexcept { return m_Value >> 2; }
    [[nodiscard]] constexpr std::uint32_t GetRotation() const noexcept { return m_Value & 3u; }
    [[nodiscard]] constexpr QuadEdgeRef Rot() const noexcept { return QuadEdgeRef{(m_Value & ~3u) | ((m_Value + 1u) & 3u)}; }
    [[nodiscard]] constexpr QuadEdgeRef Sym() const noexcept { return QuadEdgeRef{(m_Value & ~3u) | ((m_Value + 2u) & 3u)}; }
    [[nodiscard]] constexpr QuadEdgeRef InvRot() const noexcept { return QuadEdgeRef{(m_Value & ~3u) | ((m_Value + 3u) & 3u)}; }
    // 主辺（r = 0, 2：頂点を結ぶ辺）なら true、双対辺（r = 1, 3：面を結ぶ辺）なら false です。
    [[nodiscard]] constexpr bool IsPrimal() const noexcept { return (m_Value & 1u) == 0; }

    friend constexpr auto operator<=>(const QuadEdgeRef&, const QuadEdgeRef&) noexcept = default;
};

struct QuadEdgeHandle
{
    QuadEdgeRef m_Ref;
    std::uint32_t m_Generation = 0;

    friend constexpr auto operator<=>(const QuadEdgeHandle&, const QuadEdgeHandle&) noexcept = default;
};

class HalfEdgeMesh;
class QuadEdgeMesh;
struct QuadEdgeConversion;
[[nodiscard]] GeometryResult<QuadEdgeConversion> ConvertToQuadEdge(const HalfEdgeMesh& mesh);

class QuadEdgeMesh
{
public:
    // 孤立した 1 本の辺を作ります（Org と Dest は別の頂点、左右は同じ面）。返り値は r = 0 の向き付き辺です。
    // 辺数が上限に達した場合は CapacityExceeded です。
    [[nodiscard]] GeometryResult<QuadEdgeRef> MakeEdge();

    // Guibas–Stolfi の Splice です。a と b の始点の輪（Onext の巡回）を、同じ輪なら 2 つに分け、別の輪なら 1 つにつなぎます。
    // 双対側の輪も同時に更新されます。a, b は両方主辺か両方双対辺でなければなりません（混在は InvalidArgument）。
    [[nodiscard]] GeometryResult<void> Splice(QuadEdgeRef a, QuadEdgeRef b);

    // a の終点から b の始点へ新しい辺 e を張り、Left(e) = Left(a) = Left(b) となるようにつなぎます（Org / Dest のデータも設定）。
    [[nodiscard]] GeometryResult<QuadEdgeRef> Connect(QuadEdgeRef a, QuadEdgeRef b);

    // 辺を両端の輪から外して解放します。解放後、e を指す Handle は Resolve できなくなります。
    [[nodiscard]] GeometryResult<void> DeleteEdge(QuadEdgeRef e);

    // 2 つの三角形に挟まれた辺 e を、四辺形のもう一方の対角線へ付け替えます（Lawson flip の位相操作）。
    // 幾何的な妥当性（四辺形が凸か）は検査しません。呼び出し側が述語で判定してから使います。
    [[nodiscard]] GeometryResult<void> Swap(QuadEdgeRef e);

    [[nodiscard]] bool IsAlive(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeHandle MakeHandle(QuadEdgeRef e) const;
    // 世代が一致し生存していれば参照を返し、そうでなければ InvalidHandle です。
    [[nodiscard]] GeometryResult<QuadEdgeRef> Resolve(QuadEdgeHandle handle) const;

    [[nodiscard]] QuadEdgeRef Onext(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Oprev(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Dnext(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Dprev(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Lnext(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Lprev(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Rnext(QuadEdgeRef e) const;
    [[nodiscard]] QuadEdgeRef Rprev(QuadEdgeRef e) const;

    [[nodiscard]] std::uint32_t GetData(QuadEdgeRef e) const;
    void SetData(QuadEdgeRef e, std::uint32_t data);
    [[nodiscard]] VertexIndex GetOrigin(QuadEdgeRef e) const;
    [[nodiscard]] VertexIndex GetDestination(QuadEdgeRef e) const;
    [[nodiscard]] FaceIndex GetLeft(QuadEdgeRef e) const;
    [[nodiscard]] FaceIndex GetRight(QuadEdgeRef e) const;
    void SetEndpoints(QuadEdgeRef e, VertexIndex origin, VertexIndex destination);
    void SetFaces(QuadEdgeRef e, FaceIndex left, FaceIndex right);

    // 確保済みレコード数（解放済みを含む）と生存している辺の数です。
    [[nodiscard]] std::uint32_t GetRecordCount() const;
    [[nodiscard]] std::uint32_t GetLiveEdgeCount() const;
    // 生存している各辺の r = 0 の向き付き辺を、レコード番号の昇順で返します。
    [[nodiscard]] std::vector<QuadEdgeRef> GetLiveEdges() const;

private:
    struct Record
    {
        std::array<QuadEdgeRef, 4> m_Next{};
        std::array<std::uint32_t, 4> m_Data{QuadEdgeRef::InvalidValue, QuadEdgeRef::InvalidValue, QuadEdgeRef::InvalidValue, QuadEdgeRef::InvalidValue};
        std::uint32_t m_Generation = 0;
        bool m_IsAlive = false;
    };

    // Half-Edge からの変換は Onext を直接設定するため、内部へのアクセスを許可します。
    friend GeometryResult<QuadEdgeConversion> ConvertToQuadEdge(const HalfEdgeMesh& mesh);

    QuadEdgeRef& NextRef(QuadEdgeRef e);
    void SpliceUnchecked(QuadEdgeRef a, QuadEdgeRef b);

    std::vector<Record> m_Records;
    // 解放済みレコードの番号です。末尾から再利用します（LIFO、決定的）。
    std::vector<std::uint32_t> m_FreeRecords;
    std::uint32_t m_LiveEdgeCount = 0;
};
}
