#pragma once

#include "Raven/Lab/Core/LabCommand.h"
#include "Raven/Lab/Core/LabStatus.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Raven::lab
{

// 1つの計算方式を参照実装と比べた結果です。
// 頂点の並び順や、共円の点で一意に決まらない三角形の選び方は、違いとして扱いません。
struct GeometryLabComparisonRow
{
    LabGeometryMethod m_Method = LabGeometryMethod::BowyerWatson;
    LabStatus m_Status = LabStatus::Ready;
    std::string m_Message;
    bool m_HasTriangulation = false;
    std::size_t m_TriangleCount = 0u;
    // 三角形の面積の合計と凸包の面積の差です。
    double m_HullAreaDifference = 0.0;
    // Bowyer-Watsonの結果に含まれない辺の数です。共円の点では0にならないことがあります。
    std::size_t m_DifferentEdgeCount = 0u;
    double m_CellAreaSum = 0.0;
    // 全点を比べる参照実装とのセル面積の差の最大です。
    double m_MaxCellAreaDifference = 0.0;
    // 隣接する点の集合が参照実装と異なるセルの数です。
    std::size_t m_DifferentNeighborCount = 0u;
    // 1回だけ実行した時間です。性能の評価にはLabGeometryBenchmarksを使います。
    double m_ElapsedMilliseconds = 0.0;
    // セルの面積と、三角形の面積の合計が許容差に収まった場合にtrueです。
    bool m_IsConsistent = false;
};

// すべての方式を同じ入力で実行します。入力に指定された方式は使いません。
std::vector<GeometryLabComparisonRow> CompareGeometryLabMethods(const LabInput& input);

}
