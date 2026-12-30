#pragma once

#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Lab/Core/LabCommand.h"
#include "Raven/Lab/Core/LabResultSnapshot.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace Raven::lab
{

struct GeometryLabCell
{
    // 座標が一致する点のうち、入力で最初に現れた点です。
    LabPointId m_PointId;
    bool m_IsEmpty = true;
    // 反時計回りの多角形です。
    std::vector<math::DVec2> m_Polygon;
    double m_Area = 0.0;
    math::DVec2 m_Centroid{ 0.0, 0.0 };
    // 領域の内側で、長さのある辺を共有するセルの点です。IDの昇順です。
    std::vector<LabPointId> m_Neighbors;
};

// 入力の点と、計算で使った代表の点の対応です。
struct GeometryLabPointLink
{
    LabPointId m_PointId;
    LabPointId m_RepresentativeId;

    bool IsDuplicate() const { return m_PointId != m_RepresentativeId; }
};

// 幾何計算の結果です。値だけを所有し、Solverの内部状態は参照しません。
// 計算に使った入力も含むため、入力が変わった後も前回の結果を正しい位置に表示できます。
struct GeometryLabResult
{
    LabResultSnapshot m_Summary;
    LabInput m_Input;

    // 失敗した場合の原因です。部分的な結果や警告ではm_Summaryだけを使います。
    std::optional<geometry::GeometryError> m_Error;
    LabPointId m_ErrorPointId;
    geometry::Completeness m_Completeness = geometry::Completeness::Complete;
    std::uint32_t m_DuplicateCount = 0u;

    // 三角形分割を作らない方式ではfalseです。falseのとき、三角形と辺は空です。
    bool m_HasTriangulation = false;
    std::vector<std::array<LabPointId, 3>> m_Triangles;
    std::vector<std::array<LabPointId, 2>> m_Edges;
    // 反時計回りの凸包の角です。すべての点が一直線上にある場合は両端の2点です。
    std::vector<LabPointId> m_Hull;
    // 代表の点ごとのセルです。入力で最初に現れた順です。
    std::vector<GeometryLabCell> m_Cells;
    // 入力のすべての点についての対応です。入力と同じ順です。
    std::vector<GeometryLabPointLink> m_PointLinks;
    double m_RegionArea = 0.0;
    double m_CellAreaSum = 0.0;
    // Bowyer-WatsonとLawson flipだけが設定します。
    geometry::DelaunayStatistics m_Statistics;

    // 計算と、結果の値を作る処理の時間です。合計はm_Summary.m_Runに入れます。
    double m_SolveMilliseconds = 0.0;
    double m_SnapshotMilliseconds = 0.0;

    bool HasGeometry() const;
    // 重複した点では代表の点のセルを返します。
    const GeometryLabCell* FindCell(LabPointId id) const;
    const GeometryLabPointLink* FindLink(LabPointId id) const;
};

}
