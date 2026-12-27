#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"

namespace Raven
{
class Material;
class Mesh;

namespace ph
{
// ============================================================================
// DebugTrail
// ============================================================================
// 検証用Sceneで、複数の物体が通った位置を新しい順に一定数だけ残して描きます。
// 古い点を上書きする固定長のリングバッファで、すべての物体が書き込み位置を共有します。
class DebugTrail
{
public:
    // capacityは物体1つあたりの点の数です。1以上を指定します。
    DebugTrail(std::size_t bodyCount, std::size_t capacity);

    void Clear();
    // 全物体の現在位置を1点ずつ追加します。positionsの数はbodyCountと一致させます。
    void Record(std::span<const math::Vec3> positions);

    std::size_t GetCount() const { return m_Count; }
    // ageは0が最新の点です。GetCount()未満を指定します。
    const math::Vec3& GetPoint(std::size_t body, std::size_t age) const;

    // Rendererの描画中に呼び出します。古い点ほど小さく描き、進む向きがわかるようにします。
    void Draw(std::size_t body, const Ref<Mesh>& mesh, const Ref<Material>& material, float pointSize) const;

private:
    std::size_t m_BodyCount = 0u;
    std::size_t m_Capacity = 0u;
    std::vector<math::Vec3> m_Points;
    std::size_t m_Next = 0u;
    std::size_t m_Count = 0u;
};
}
}
