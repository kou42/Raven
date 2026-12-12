#include "Raven/Geometry/Topology/QuadEdgeMesh.h"

namespace Raven::geometry
{
GeometryResult<QuadEdgeRef> QuadEdgeMesh::MakeEdge()
{
    std::uint32_t record = 0;
    if (m_FreeRecords.empty() == false)
    {
        record = m_FreeRecords.back();
        m_FreeRecords.pop_back();
    }
    else
    {
        // レコード番号 × 4 + 3 が無効値（0xFFFFFFFF）と衝突しないよう、レコード数を 2^30 - 1 未満に制限します。
        if (m_Records.size() >= (QuadEdgeRef::InvalidValue >> 2))
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded);
        }
        record = static_cast<std::uint32_t>(m_Records.size());
        m_Records.emplace_back();
    }
    Record& data = m_Records[record];
    const QuadEdgeRef e{record << 2};
    // 主辺 e と Sym(e) は始点の輪がそれぞれ自分 1 本だけ、双対辺 Rot(e) と InvRot(e) は同じ面（左右が同じ）なので互いを指します。
    data.m_Next[0] = e;
    data.m_Next[1] = e.InvRot();
    data.m_Next[2] = e.Sym();
    data.m_Next[3] = e.Rot();
    data.m_Data.fill(QuadEdgeRef::InvalidValue);
    data.m_IsAlive = true;
    ++m_LiveEdgeCount;
    return e;
}

QuadEdgeRef& QuadEdgeMesh::NextRef(QuadEdgeRef e)
{
    return m_Records[e.GetRecord()].m_Next[e.GetRotation()];
}

void QuadEdgeMesh::SpliceUnchecked(QuadEdgeRef a, QuadEdgeRef b)
{
    // Guibas–Stolfi (1985) の定義: α = Rot(Onext(a))、β = Rot(Onext(b)) とし、
    // Onext(a) と Onext(b)、Onext(α) と Onext(β) をそれぞれ入れ替えます。
    const QuadEdgeRef alpha = Onext(a).Rot();
    const QuadEdgeRef beta = Onext(b).Rot();
    const QuadEdgeRef aNext = Onext(a);
    const QuadEdgeRef bNext = Onext(b);
    const QuadEdgeRef alphaNext = Onext(alpha);
    const QuadEdgeRef betaNext = Onext(beta);
    NextRef(a) = bNext;
    NextRef(b) = aNext;
    NextRef(alpha) = betaNext;
    NextRef(beta) = alphaNext;
}

GeometryResult<void> QuadEdgeMesh::Splice(QuadEdgeRef a, QuadEdgeRef b)
{
    if (IsAlive(a) == false || IsAlive(b) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle);
    }
    if (a.IsPrimal() != b.IsPrimal())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    SpliceUnchecked(a, b);
    return {};
}

GeometryResult<QuadEdgeRef> QuadEdgeMesh::Connect(QuadEdgeRef a, QuadEdgeRef b)
{
    if (IsAlive(a) == false || IsAlive(b) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle);
    }
    if (a.IsPrimal() != b.IsPrimal())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // MakeEdge は m_Records を再配置し得ますが、ここでは参照ではなく番号だけを保持しているので安全です。
    const auto created = MakeEdge();
    if (created.HasValue() == false)
    {
        return created;
    }
    const QuadEdgeRef e = *created;
    SetData(e, GetData(a.Sym()));
    SetData(e.Sym(), GetData(b));
    SpliceUnchecked(e, Lnext(a));
    SpliceUnchecked(e.Sym(), b);
    return e;
}

GeometryResult<void> QuadEdgeMesh::DeleteEdge(QuadEdgeRef e)
{
    if (IsAlive(e) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle);
    }
    SpliceUnchecked(e, Oprev(e));
    SpliceUnchecked(e.Sym(), Oprev(e.Sym()));
    Record& record = m_Records[e.GetRecord()];
    record.m_IsAlive = false;
    // 世代を進めて、削除前に作られた Handle を無効にします。
    ++record.m_Generation;
    m_FreeRecords.push_back(e.GetRecord());
    --m_LiveEdgeCount;
    return {};
}

GeometryResult<void> QuadEdgeMesh::Swap(QuadEdgeRef e)
{
    if (IsAlive(e) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle);
    }
    if (e.IsPrimal() == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // Guibas–Stolfi (1985) の Swap: e を両端から外し、a = Oprev(e) と b = Oprev(Sym(e)) の終点を結び直します。
    const QuadEdgeRef a = Oprev(e);
    const QuadEdgeRef b = Oprev(e.Sym());
    SpliceUnchecked(e, a);
    SpliceUnchecked(e.Sym(), b);
    SpliceUnchecked(e, Lnext(a));
    SpliceUnchecked(e.Sym(), Lnext(b));
    SetData(e, GetData(a.Sym()));
    SetData(e.Sym(), GetData(b.Sym()));
    return {};
}

bool QuadEdgeMesh::IsAlive(QuadEdgeRef e) const
{
    return e.IsValid() == true && e.GetRecord() < m_Records.size() && m_Records[e.GetRecord()].m_IsAlive == true;
}

QuadEdgeHandle QuadEdgeMesh::MakeHandle(QuadEdgeRef e) const
{
    if (IsAlive(e) == false)
    {
        return QuadEdgeHandle{};
    }
    return QuadEdgeHandle{e, m_Records[e.GetRecord()].m_Generation};
}

GeometryResult<QuadEdgeRef> QuadEdgeMesh::Resolve(QuadEdgeHandle handle) const
{
    if (IsAlive(handle.m_Ref) == false || m_Records[handle.m_Ref.GetRecord()].m_Generation != handle.m_Generation)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle);
    }
    return handle.m_Ref;
}

QuadEdgeRef QuadEdgeMesh::Onext(QuadEdgeRef e) const
{
    return m_Records[e.GetRecord()].m_Next[e.GetRotation()];
}

QuadEdgeRef QuadEdgeMesh::Oprev(QuadEdgeRef e) const
{
    return Onext(e.Rot()).Rot();
}

QuadEdgeRef QuadEdgeMesh::Dnext(QuadEdgeRef e) const
{
    return Onext(e.Sym()).Sym();
}

QuadEdgeRef QuadEdgeMesh::Dprev(QuadEdgeRef e) const
{
    return Onext(e.InvRot()).InvRot();
}

QuadEdgeRef QuadEdgeMesh::Lnext(QuadEdgeRef e) const
{
    return Onext(e.InvRot()).Rot();
}

QuadEdgeRef QuadEdgeMesh::Lprev(QuadEdgeRef e) const
{
    return Onext(e).Sym();
}

QuadEdgeRef QuadEdgeMesh::Rnext(QuadEdgeRef e) const
{
    return Onext(e.Rot()).InvRot();
}

QuadEdgeRef QuadEdgeMesh::Rprev(QuadEdgeRef e) const
{
    return Onext(e.Sym());
}

std::uint32_t QuadEdgeMesh::GetData(QuadEdgeRef e) const
{
    return m_Records[e.GetRecord()].m_Data[e.GetRotation()];
}

void QuadEdgeMesh::SetData(QuadEdgeRef e, std::uint32_t data)
{
    m_Records[e.GetRecord()].m_Data[e.GetRotation()] = data;
}

VertexIndex QuadEdgeMesh::GetOrigin(QuadEdgeRef e) const
{
    return VertexIndex{GetData(e)};
}

VertexIndex QuadEdgeMesh::GetDestination(QuadEdgeRef e) const
{
    return VertexIndex{GetData(e.Sym())};
}

FaceIndex QuadEdgeMesh::GetLeft(QuadEdgeRef e) const
{
    return FaceIndex{GetData(e.InvRot())};
}

FaceIndex QuadEdgeMesh::GetRight(QuadEdgeRef e) const
{
    return FaceIndex{GetData(e.Rot())};
}

void QuadEdgeMesh::SetEndpoints(QuadEdgeRef e, VertexIndex origin, VertexIndex destination)
{
    SetData(e, origin.m_Value);
    SetData(e.Sym(), destination.m_Value);
}

void QuadEdgeMesh::SetFaces(QuadEdgeRef e, FaceIndex left, FaceIndex right)
{
    SetData(e.InvRot(), left.m_Value);
    SetData(e.Rot(), right.m_Value);
}

std::uint32_t QuadEdgeMesh::GetRecordCount() const
{
    return static_cast<std::uint32_t>(m_Records.size());
}

std::uint32_t QuadEdgeMesh::GetLiveEdgeCount() const
{
    return m_LiveEdgeCount;
}

std::vector<QuadEdgeRef> QuadEdgeMesh::GetLiveEdges() const
{
    std::vector<QuadEdgeRef> edges;
    edges.reserve(m_LiveEdgeCount);
    for (std::uint32_t record = 0; record < m_Records.size(); ++record)
    {
        if (m_Records[record].m_IsAlive == true)
        {
            edges.push_back(QuadEdgeRef{record << 2});
        }
    }
    return edges;
}
}
