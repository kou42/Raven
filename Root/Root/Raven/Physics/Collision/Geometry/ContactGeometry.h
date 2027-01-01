#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "Raven/Math/MathVector.h"

namespace Raven::ph
{

// ContactFeatureType は、衝突に関与した幾何学的特徴の種類を表します。
// Narrow Phase では、この値を使って接触が face、edge、vertex のどれに由来するかを識別します。
// さらに Persistence では、古い接触情報を再利用できるかどうかを判断するために比較されます。
enum class ContactFeatureType : uint8_t
{
    Unknown = 0,
    Face = 1,
    Edge = 2,
    Vertex = 3
};

// ContactFeatureID は、衝突に関与する各ボディの特徴情報を保持します。
// 2 つのボディのどちらも意味のある特徴タイプを持っている場合にのみ、接触は有効と見なされます。
struct ContactFeatureID
{
    ContactFeatureType TypeA = ContactFeatureType::Unknown;
    ContactFeatureType TypeB = ContactFeatureType::Unknown;

    // 各ボディ上の特徴インデックスです。
    // たとえばボックス衝突形状では、face / edge / vertex のインデックスが形状ごとのルールで符号化されます。
    uint8_t IndexA = 0xFF;
    uint8_t IndexB = 0xFF;

    bool IsValid() const
    {
        return TypeA != ContactFeatureType::Unknown && TypeB != ContactFeatureType::Unknown;
    }

    bool operator==(const ContactFeatureID& other) const
    {
        return TypeA == other.TypeA &&
               TypeB == other.TypeB &&
               IndexA == other.IndexA &&
               IndexB == other.IndexB;
    }
};

// ContactGeometryPoint は、Narrow Phaseが求めた1つの接触点の幾何情報だけを表します。
// Solverの蓄積Impulseや局所アンカーは持ちません。それらはContactPoint（Contact.h）が付加します。
struct ContactGeometryPoint
{
    // この接触点のワールド空間上の位置です。
    math::Vec3 Position{0.0f, 0.0f, 0.0f};
    float Penetration = 0.0f;
    ContactFeatureID Feature{};
};

// ContactGeometry は、2つの形状の接触を形状だけから表した値です。
// Entity・材質・Trigger・Solver状態を含まないため、Sceneなしで生成・比較できます。
// 所有する配列は固定長で、入力の形状やMeshへの参照は保持しません。
struct ContactGeometry
{
    static constexpr std::size_t MaxPointCount = 4;

    // ワールド空間の単位法線です。Narrow Phaseの引数の順で、A（第1形状）からB（第2形状）へ向きます。
    math::Vec3 Normal{0.0f, 1.0f, 0.0f};
    std::array<ContactGeometryPoint, MaxPointCount> Points{};
    std::size_t PointCount = 0;

    void ClearPoints()
    {
        PointCount = 0;
    }

    bool AddPoint(const ContactGeometryPoint& point)
    {
        if (PointCount >= MaxPointCount)
        {
            return false;
        }

        Points[PointCount] = point;
        ++PointCount;
        return true;
    }
};

} // namespace Raven::ph
