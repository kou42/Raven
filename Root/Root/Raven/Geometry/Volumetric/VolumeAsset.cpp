#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace Raven::geometry
{
namespace
{
using Id = std::uint32_t;
using V = math::DVec3;
constexpr auto invalid = GeometryStatus::InvalidArgument;
constexpr Id magic = 0x31545652; // RVT1。派生情報や構造体のパディングは保存しない。
constexpr Id limit = 1000000;
bool Positive(double x)
{
    return std::isfinite(x) && x > 0;
}
}
GeometryResult<VolumeRestData> BuildVolumeRestData(const VolumeAsset& asset)
{
    const auto& mesh = asset.m_Mesh;
    const double scale = asset.m_MetersPerUnit;
    if (Positive(scale) == false || mesh.m_Cells.size() != asset.m_CellRegions.size() ||
        std::max({mesh.m_Points.size(), mesh.m_Cells.size(), asset.m_DensityKgPerM3.size(), asset.m_BindPoints.size()}) > limit ||
        std::all_of(asset.m_DensityKgPerM3.begin(), asset.m_DensityKgPerM3.end(), Positive) == false)
    {
        return MakeGeometryError(invalid);
    }
    auto points = mesh.m_Points;
    for (auto& p : points)
    {
        p = p * scale;
    }
    auto rest = BuildTetMesh(points, mesh.m_Cells);
    if (rest.HasValue() == false)
    {
        return MakeGeometryError(rest.GetError());
    }
    VolumeRestData data;
    data.m_Rest = std::move(*rest);
    data.m_CellRegions = asset.m_CellRegions;
    data.m_NodeMass.resize(points.size());
    for (size_t i = 0; i < mesh.m_Cells.size(); ++i)
    {
        Id region = data.m_CellRegions[i];
        if (region >= asset.m_DensityKgPerM3.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
        auto t = mesh.m_Cells[i];
        auto a = points[t[0]];
        // 一次四面体の形状関数の積分は体積の 1/4。材料境界の節点には両側の寄与を足す。
        double share = V::Dot(points[t[1]] - a, V::Cross(points[t[2]] - a, points[t[3]] - a)) / 24 * asset.m_DensityKgPerM3[region];
        if (Positive(share) == false)
        {
            return MakeGeometryError(invalid, i);
        }
        for (auto j : t)
        {
            data.m_NodeMass[j] += share;
        }
    }
    if (std::all_of(data.m_NodeMass.begin(), data.m_NodeMass.end(), Positive) == false)
    {
        return MakeGeometryError(invalid);
    }
    for (auto q : asset.m_BindPoints)
    {
        q = q * scale;
        auto cell = LocateTet(data.m_Rest, q);
        if (cell.HasValue() == false)
        {
            return MakeGeometryError(cell.GetError());
        }
        // LocateTet は領域外を正常な検索結果 UINT32_MAX として返す。
        if (*cell >= mesh.m_Cells.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, data.m_Bindings.size());
        }
        auto t = mesh.m_Cells[*cell];
        auto bary = math::geometry::TetrahedronBarycentric(q, points[t[0]], points[t[1]], points[t[2]], points[t[3]]);
        if (bary.has_value() == false)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
        data.m_Bindings.push_back({*cell, bary->m_Weights});
    }
    return data;
}

GeometryResult<std::vector<std::uint8_t>> EncodeVolume(const VolumeAsset& a)
{
    auto check = BuildVolumeRestData(a);
    if (check.HasValue() == false)
    {
        return MakeGeometryError(check.GetError());
    }
    std::vector<std::uint8_t> bytes;
    auto word = [&](Id x) {
        for (int i = 0; i < 4; ++i)
        {
            bytes.push_back(static_cast<std::uint8_t>(x >> (8 * i)));
        }
    };
    auto real = [&](double value) {
        auto bits = std::bit_cast<std::uint64_t>(value);
        word(static_cast<Id>(bits));
        word(static_cast<Id>(bits >> 32));
    };
    auto point = [&](V v) {
        for (int k = 0; k < 3; ++k)
        {
            real(v[k]);
        }
    };
    word(magic);
    word(static_cast<Id>(a.m_Mesh.m_Points.size()));
    word(static_cast<Id>(a.m_Mesh.m_Cells.size()));
    word(static_cast<Id>(a.m_DensityKgPerM3.size()));
    word(static_cast<Id>(a.m_BindPoints.size()));
    real(a.m_MetersPerUnit);
    for (auto p : a.m_Mesh.m_Points)
    {
        point(p);
    }
    for (auto t : a.m_Mesh.m_Cells)
    {
        for (auto i : t)
        {
            word(i);
        }
    }
    for (auto x : a.m_DensityKgPerM3)
    {
        real(x);
    }
    for (auto i : a.m_CellRegions)
    {
        word(i);
    }
    for (auto p : a.m_BindPoints)
    {
        point(p);
    }
    return bytes;
}
GeometryResult<VolumeAsset> DecodeVolume(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 28)
    {
        return MakeGeometryError(invalid);
    }
    size_t offset = 0;
    auto word = [&]() {
        Id x = 0;
        for (int i = 0; i < 4; ++i)
        {
            x |= Id(bytes[offset++]) << (8 * i);
        }
        return x;
    };
    auto real = [&]() {
        std::uint64_t bits = word();
        bits |= std::uint64_t(word()) << 32;
        return std::bit_cast<double>(bits);
    };
    auto point = [&]() { return V{real(), real(), real()}; };
    if (word() != magic)
    {
        return MakeGeometryError(invalid);
    }
    const auto np = word();
    const auto nc = word();
    const auto nd = word();
    const auto nb = word();
    // 件数上限と全長を確定してから領域を確保する。切り詰めと末尾の余分なデータも拒否する。
    if (std::max({np, nc, nd, nb}) > limit || bytes.size() != 28 + 24 * (np + nb) + 20 * nc + 8 * nd)
    {
        return MakeGeometryError(invalid);
    }
    VolumeAsset a;
    a.m_MetersPerUnit = real();
    std::vector<V> p(np);
    std::vector<TetVertices> cells(nc);
    for (auto& v : p)
    {
        v = point();
    }
    for (auto& t : cells)
    {
        for (auto& i : t)
        {
            i = word();
        }
    }
    for (Id i = 0; i < nd; ++i)
    {
        a.m_DensityKgPerM3.push_back(real());
    }
    for (Id i = 0; i < nc; ++i)
    {
        a.m_CellRegions.push_back(word());
    }
    for (Id i = 0; i < nb; ++i)
    {
        a.m_BindPoints.push_back(point());
    }
    auto mesh = BuildTetMesh(p, cells);
    if (mesh.HasValue() == false)
    {
        return MakeGeometryError(mesh.GetError());
    }
    a.m_Mesh = std::move(*mesh);
    auto check = BuildVolumeRestData(a);
    if (check.HasValue() == false)
    {
        return MakeGeometryError(check.GetError());
    }
    return a;
}
}
