#pragma once

#include <cstdint>
#include <functional>
#include <span>

#include "Raven/Physics/RigidBody/ContactConstraint.h"

namespace Raven::ph
{

struct ContactSolverSettings
{
    // 速度拘束の反復回数。大きいほど反発/摩擦の収束が良くなります。
    uint32_t VelocityIterations = 8;

    // Position Solverも反復させます。Velocity Solverとは分離し、速度へ人工的な
    // エネルギーを注入せずにpenetrationだけを解消します。
    uint32_t PositionIterations = 3;
    // この値未満の微小貫通は許容し、ジッターを抑えます。
    float PenetrationSlop = 0.001f;
    // 1反復で補正する割合。1.0に近いほど強く押し戻します。
    float PositionCorrectionPercent = 0.8f;

    // この速度以下の衝突では反発を無効化し、細かな振動を防ぎます。
    float RestitutionVelocityThreshold = 0.5f;

    // Contact Persistenceで前Stepから引き継いだ累積Impulseを、反復Solver開始前に
    // 初期解としてBodyへ適用します。積み重ね・静止接触の収束を高速化します。
    bool EnableWarmStart = true;
};

// ============================================================================
// 接触の拘束計算
// ============================================================================
// SceneやEntityを使わず、借りた剛体の値と接触の値だけを更新します。
// 渡した順に解き、同じ入力と同じ順序からは同じ結果になります。
//
// 次の接触は解かずに飛ばします: Trigger、接触点なし、位置か姿勢がnullptr、起きているDynamicがない、法線の長さが0。
// 非有限値は検査しません。呼んでいる間は、参照先の剛体と接触を移動・解放しないでください。

// Warm Start -> Velocity Iteration -> Position Iteration を実行します。dtが0以下なら何もしません。
// 反発で離れる速さは、呼んだ時点の近づく速さから接触点ごとに一度だけ決めます。反復回数によって変わりません。
void SolveContactConstraints(
    std::span<const ContactConstraint> constraints,
    float dt,
    const ContactSolverSettings& settings = ContactSolverSettings{});

// 関節など、ほかの拘束と交互に接触の速度を解きます。1反復ごとにsolveOthersを先に呼び、falseを返したら終了します。
// SolveContactConstraints()が求めた反発の速さと累積インパルスを引き継ぎ、Warm Startと位置補正は行いません。姿勢と慣性は最初に一度だけ求めるため、
// solveOthersの中で姿勢を変えないでください。
void SolveContactConstraintVelocities(
    std::span<const ContactConstraint> constraints,
    std::uint32_t iterations,
    const std::function<bool()>& solveOthers);

} // namespace Raven::ph
