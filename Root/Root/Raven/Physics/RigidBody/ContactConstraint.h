#pragma once

#include <array>
#include <cstddef>

#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ContactGeometry.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"

namespace Raven::ph
{

// ContactPoint は、接触マニホールド内の 1 つの衝突点を表します。
// 1 つのマニホールドに複数の点を持たせることで、ボックスが辺に沿って接触するような複雑な形状でも扱いやすくなります。
struct ContactPoint
{
    // この接触点のワールド空間上の位置です。
    math::Vec3 Position{0.0f, 0.0f, 0.0f};
    float Penetration = 0.0f;

    // ソルバーの反復計算中に蓄積されたインパルスです。
    // 法線方向のインパルスは 2 つのボディを押し離し、接線方向のインパルスは滑り抵抗を表します。
    float AccumulatedNormalImpulse = 0.0f;
    float AccumulatedTangentImpulse = 0.0f;
    math::Vec3 CachedTangent{0.0f, 0.0f, 0.0f};

    // Narrow Phase で得られた幾何学的特徴情報です。
    // これは Persistence でワールド空間座標を比較する前に保持されます。
    ContactFeatureID Feature{};

    // ローカル空間上のアンカーは、ソルバーの反復計算中に接触位置を安定して保持するために使われます。
    // 特にボディの局所座標系に対して接触点を計算する必要がある場合に有効です。
    math::Vec3 LocalAnchorA{0.0f, 0.0f, 0.0f};
    math::Vec3 LocalAnchorB{0.0f, 0.0f, 0.0f};
    float InitialSeparation = 0.0f;

    // 衝突後に離れる速さの目標 [m/s] です。SolveContactConstraints()が、インパルスを加える前の速度から求めます。
    float RestitutionSpeed = 0.0f;
    bool PositionAnchorsInitialized = false;
};

// ContactConstraintData は、2つの剛体の接触から、剛体の参照を除いた値です。
// SceneのContactManifoldとRigidBodyWorldのRigidBodyContactが、それぞれの方法で剛体の組を加えます。
struct ContactConstraintData
{
    // 1 つのマニホールドに格納できる接触点の最大数です。
    static constexpr std::size_t MaxContactPointCount = ContactGeometry::MaxPointCount;

    // ワールド空間上の衝突法線です。剛体Aから剛体Bへ向きます。
    // Solverは、この向きのインパルスをBへ、逆向きをAへ加えて2つのボディを分離します。
    math::Vec3 Normal{0.0f, 1.0f, 0.0f};

    // ソルバーが衝突応答計算に用いる物理パラメータです。
    float Restitution = 0.0f;
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;

    // true の場合、この接触は実体の衝突制約ではなく、トリガー領域の重なりとして扱われます。
    bool IsTrigger = false;

    // 両側とも起きていないため、このStepで解かなかった接触です。次のStepで、接触が変わったかの判定に使います。
    bool IsSleeping = false;

    // このボディペアに対して収集された接触点の配列です。
    std::array<ContactPoint, MaxContactPointCount> Points{};
    std::size_t PointCount = 0;

    void ClearPoints()
    {
        PointCount = 0;
    }

    bool AddPoint(const ContactPoint& point)
    {
        if (PointCount >= MaxContactPointCount)
        {
            return false;
        }

        Points[PointCount++] = point;
        return true;
    }

    // 形状だけの接触結果で、法線と接触点を置き換えます。
    // Solverの蓄積Impulseとアンカーは未初期化へ戻ります。材質とTriggerは変更しません。
    void SetGeometry(const ContactGeometry& geometry)
    {
        Normal = geometry.Normal;
        ClearPoints();
        for (std::size_t index = 0; index < geometry.PointCount; ++index)
        {
            ContactPoint point{};
            point.Position = geometry.Points[index].Position;
            point.Penetration = geometry.Points[index].Penetration;
            point.Feature = geometry.Points[index].Feature;
            AddPoint(point);
        }
    }
};

// 1つの接触と、その2つの剛体の参照です。法線はAからBへ向きます。
// pDataはnullptr以外が前提で、Solverが蓄積Impulseと貫通量を書き込みます。
struct ContactConstraint
{
    ContactConstraintData* pData = nullptr;
    RigidBodyView A{};
    RigidBodyView B{};
};

} // namespace Raven::ph
