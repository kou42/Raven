#pragma once

#include <vector>

#include "Raven/Physics/Contact.h"
#include "Raven/Physics/RigidBody/ContactConstraintSolver.h"

namespace Raven
{
class Scene;

namespace ph
{

// 計算はRigidBody/ContactConstraintSolver.hにあります。ここではEntityから剛体の参照を求めて渡します。
// 破棄済みのEntity、Transformのない相手、重心モードが無効になった剛体の接触は解きません。

// マニホールド配列全体を解くメイン入口です。
// 1 step内で WarmStart -> Velocity Iteration -> Position Iteration を実行します。
void SolveContactManifolds(
    Scene& scene,
    std::vector<ContactManifold>& manifolds,
    float dt,
    const ContactSolverSettings& settings = ContactSolverSettings{});

// 接触の剛体の参照を求め、解ける接触だけをconstraintsへ加えます。Triggerと接触点なしは加えません。
// 参照はSceneの構造を変えない間だけ有効です。解く間は、最初に求めた参照をそのまま使います。
void AddContactConstraint(
    Scene& scene,
    ContactManifold& manifold,
    std::vector<ContactConstraint>& constraints);

// 単一マニホールド版のユーティリティ。主にテスト/デバッグ用途です。
void SolveContactManifold(
    Scene& scene,
    ContactManifold& manifold,
    float dt);

} // namespace ph
} // namespace Raven
