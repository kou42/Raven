#pragma once

#include <vector>

#include "Raven/Math/MathQuaternion.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Contact.h"
#include "Raven/Physics/Solver/ContactSolver.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{

class Scene;

namespace ph
{

class PhysicsWorld;

// 親子の剛体を1点でつなぐ関節。Swing/Twistの可動域はRagdollJointConstraintと同じ定義。
struct JointVelocityConstraint
{
    Entity Parent;
    Entity Child;
    math::Vec3 ParentLocalAnchor{};
    math::Vec3 ChildLocalAnchor{};
    math::Quat ReferenceRelativeRotation = math::Quat::Identity();
    math::Vec3 TwistAxisLocal{ 0.0f, 1.0f, 0.0f };
    float SwingLimitRadians = 0.0f;
    float TwistMinRadians = 0.0f;
    float TwistMaxRadians = 0.0f;
};

// 位置積分の直前に、関節のアンカー速度、可動域、接触の速度をまとめて解く。
// 接触だけを解いた速度で積分すると、床に止められた剛体と落ち続ける剛体の間で関節がずれ、
// 積分後の位置補正が毎Step重力位置エネルギーを戻して、倒れた後も動き続けるため。
//
// 静的なBox・Planeに対しては、カプセル両端の隙間がこのStepで埋まる速度までを許す。
// 積分後に初めて床へ触れて大きな補正が入ることと、寝たカプセルが1点だけで支えられることを防ぐ。
// 関節に属さない剛体の速度は、関節側の剛体との接触を通してだけ変わる。
void SolveJointVelocities(
    Scene& scene,
    const PhysicsWorld& world,
    const std::vector<JointVelocityConstraint>& joints,
    std::vector<ContactManifold>& manifolds,
    const ContactSolverSettings& settings,
    float dt);

} // namespace ph
} // namespace Raven
