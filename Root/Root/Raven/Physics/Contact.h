#pragma once

#include <cstddef>

#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ContactGeometry.h"
#include "Raven/Physics/RigidBody/ContactConstraint.h"
#include "Raven/Scene/Entity.h"

namespace Raven::ph
{

// 接触の型は3段に分けます。
//   - ContactGeometry（Geometry/ContactGeometry.h）: 形状だけから決まる法線・位置・貫通量・Feature ID
//   - ContactConstraintData（RigidBody/ContactConstraint.h）: それに合成した材質、Trigger、Solverの作業値を付けたもの
//   - ContactManifold（このファイル）: さらにSceneのEntityの組を付けたもの
// Feature IDの型もContactGeometry.hにあり、このヘッダーから従来どおり使えます。

// ContactManifold は、1 対のエンティティに対する複数の接触点をまとめた構造体です。
// 衝突解決のためにソルバーへ渡される主要なデータ構造として使われます。
// 法線、材質、接触点はContactConstraintDataが持ち、ここではEntityの組だけを加えます。
struct ContactManifold : ContactConstraintData
{
    // この接触セットに含まれる 2 つのエンティティです。
    Entity A;
    Entity B;
};

// Contact は、マニホールドへ変換される前の軽量な一時的な接触情報です。
// 衝突検出やマニホールド生成の入力として使われる、シンプルな構造体です。
struct Contact
{
    Entity A;
    Entity B;
    math::Vec3 Point{0.0f, 0.0f, 0.0f};
    math::Vec3 Normal{0.0f, 1.0f, 0.0f};
    float Penetration = 0.0f;
    float Restitution = 0.0f;
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;
    bool IsTrigger = false;
};

// 単一の Contact からマニホールドを作成します。
// 共通の物理情報をコピーし、接触点をマニホールドの先頭に格納することで、
// ソルバーに渡す構造を統一します。
inline ContactManifold MakeContactManifold(const Contact& contact)
{
    ContactManifold manifold{};
    manifold.A = contact.A;
    manifold.B = contact.B;
    manifold.Normal = contact.Normal;
    manifold.Restitution = contact.Restitution;
    manifold.StaticFriction = contact.StaticFriction;
    manifold.DynamicFriction = contact.DynamicFriction;
    manifold.IsTrigger = contact.IsTrigger;

    ContactPoint point{};
    point.Position = contact.Point;
    point.Penetration = contact.Penetration;

    manifold.AddPoint(point);
    return manifold;
}

// 形状だけの接触結果に、対象のEntityの組を付けます。
// 材質は既定値、Solverの蓄積Impulseとアンカーは未初期化のままです。前Stepの値は、
// 接触の対応付け（RestorePersistentContacts）がFeature IDを比べてから引き継ぎます。
inline ContactManifold MakeContactManifold(Entity entityA, Entity entityB, const ContactGeometry& geometry)
{
    ContactManifold manifold{};
    manifold.A = entityA;
    manifold.B = entityB;
    manifold.SetGeometry(geometry);
    return manifold;
}

} // namespace Raven::ph
