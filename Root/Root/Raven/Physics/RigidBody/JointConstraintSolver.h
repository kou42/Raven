#pragma once

#include <cstddef>
#include <functional>
#include <span>

#include "Raven/Math/MathQuatanion.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/RigidBody/ContactConstraintSolver.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"

namespace Raven::ph
{

// 親子の剛体を1点でつなぐ関節のアンカーと可動域です。Swing/Twistの可動域はRagdollJointConstraintと同じ定義です。
// アンカーは各剛体の姿勢の原点を基準にしたローカル座標です。
struct JointConstraintFrame
{
    math::Vec3 ParentLocalAnchor{};
    math::Vec3 ChildLocalAnchor{};
    math::Quat ReferenceRelativeRotation = math::Quat::Identity();
    math::Vec3 TwistAxisLocal{ 0.0f, 1.0f, 0.0f };
    float SwingLimitRadians = 0.0f;
    float TwistMinRadians = 0.0f;
    float TwistMaxRadians = 0.0f;
};

// 関節が参照する剛体です。摩擦とIsTriggerは、静的な形状との接触にだけ使います。
// Viewの位置、姿勢、状態はnullptr以外が前提です。
struct JointBody
{
    RigidBodyView View{};
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;
    bool IsTrigger = false;
};

// Parent / Childは、一緒に渡すJointBodyの配列の番号です。
struct JointConstraint
{
    std::size_t Parent = 0;
    std::size_t Child = 0;
    const JointConstraintFrame* pFrame = nullptr;
};

// 関節でつながれたカプセルを支える、動かないBoxまたは平面です。IsPlaneに応じて片方だけを使います。
struct StaticSupport
{
    bool IsPlane = false;
    OBB Box{};
    PlaneGeometry Plane{};
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;
};

// 関節と一緒に解く接触です。
struct JointContactInput
{
    std::span<const StaticSupport> Supports{};
    // 引数はJointBodyとStaticSupportの番号です。trueを返した組は接触させません。空のfunctionは渡せません。
    std::function<bool(std::size_t, std::size_t)> IsIgnored;
    // 検出済みの接触のうち、関節の剛体が関わるものです。累積インパルスを引き継いで続きを解きます。
    std::span<const ContactConstraint> Contacts{};
};

// 位置積分の直前に、関節のアンカー速度、可動域、接触の速度をまとめて解きます。
// 接触だけを解いた速度で積分すると、床に止められた剛体と落ち続ける剛体の間で関節がずれ、
// 積分後の位置補正が毎Step重力位置エネルギーを戻して、倒れた後も動き続けるためです。
//
// 静的なBox・Planeに対しては、カプセル両端の隙間がこのStepで埋まる速度までを許します。
// 更新するのは速度だけです。アンカーの位置のずれは、必要ならCorrectJointAnchors()で戻してください。
// 番号が範囲外、親子が同じ、両方とも動かない関節は飛ばします。dtが0以下なら何もしません。
void SolveJointConstraintVelocities(
    std::span<const JointBody> bodies,
    std::span<const JointConstraint> joints,
    const JointContactInput& input,
    const ContactSolverSettings& settings,
    float dt);

// 位置積分の後に、親子のアンカーを重ねるように位置と姿勢を補正します。速度と可動域は扱いません。
// 1回の呼び出しで線形化した補正を1度行います。Sleep中の剛体は動かない相手として扱います。
// SceneのRagdollは独自の位置補正を持つため、この関数を使いません。
void CorrectJointAnchors(const RigidBodyView& parent, const RigidBodyView& child, const JointConstraintFrame& frame);

} // namespace Raven::ph
