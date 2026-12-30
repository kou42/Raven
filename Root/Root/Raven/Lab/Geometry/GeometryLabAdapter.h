#pragma once

#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabInput.h"
#include "Raven/Lab/Geometry/GeometryLabResult.h"

#include <cstdint>
#include <optional>

namespace Raven::lab
{

// Raven/Geometryの計算を呼び出し、結果を値へ写します。UI、Application、GPUには依存しません。
// 入力が不正な場合も例外は投げず、理由を持つ結果を返します。
GeometryLabResult SolveGeometryLab(const GeometryLabInput& input);

// 指定した位置に最も近い点を返します。点がない場合と位置が有限でない場合は無効なIDです。
// 座標が一致する点では、入力で最初に現れた点を返します。
LabPointId FindNearestLabPoint(const LabInput& input, const math::DVec2& position);

// セルの面積の合計と領域の面積を比べるときの許容差です（RL00の基準）。
double GetLabAreaTolerance(double areaSum, double regionArea);

// Sessionの確定した入力が変わったときだけ計算し、結果の新旧を管理します。
// Sessionを借用します。SessionはこのObjectより長く生存する必要があります。
class GeometryLabRunner final
{
public:
    explicit GeometryLabRunner(LabSession& session);

    // 計算した場合はtrueを返します。点の移動中は確定するまで計算しません。
    bool Update();

    // 最後に成功した結果です。入力が変わった後や、新しい計算が失敗した後も残ります。
    const std::optional<GeometryLabResult>& GetResult() const { return m_Result; }
    // 結果が現在の入力に対応し、移動中の点もない場合にtrueです。
    bool IsResultCurrent() const;

private:
    LabSession& m_Session;
    std::optional<GeometryLabResult> m_Result;
    std::uint64_t m_AttemptedRevision = 0u;
    std::uint64_t m_NextRunNumber = 1u;
};

}
