#pragma once

#include "Raven/Lab/Geometry/GeometryLabResult.h"

#include <optional>
#include <string>

namespace Raven::lab
{

// 画面とSVGで共通の、表示する図形の選択です。
struct GeometryLabDisplayOptions
{
    bool m_IsDelaunayVisible = true;
    bool m_IsVoronoiVisible = true;
    bool m_IsHullVisible = false;
    bool m_IsCentroidVisible = false;
    bool m_IsAreaVisible = false;
};

// 入力の点ごとに1行のCSVを作ります。統合された重複点は、代表の点のIDと状態だけを書き、
// 面積と重心を空欄にします。合計を取っても面積を二重に数えません。
// 計算に失敗した結果では値を返しません。
std::optional<std::string> CreateGeometryLabCsv(const GeometryLabResult& result);

// 領域、点、点のIDと、選択した図形をSVGにします。計算に失敗した結果では値を返しません。
std::optional<std::string> CreateGeometryLabSvg(const GeometryLabResult& result, const GeometryLabDisplayOptions& options);

}
