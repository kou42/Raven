# RigidBody — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 保存量と質量特性
M=∫ρdV、C=∫ρx dV/M、I_C=∫ρ[(r·r)1−rrᵀ]dV。固定慣性原点 O に対し P=Mv_C、L_O=(C−O)×P+I_worldω、K=M|v_C|²/2+ωᵀI_worldω/2。I_world=R I_local Rᵀ。重心・慣性は保存則ではなく物理特性。
## 運動と衝突
dP/dt=F_ext、dL_O/dt=τ_ext。重心まわりの body 座標では Iωdot+ω×Iω=τ。接触点 x の力積 J による変化は ΔP=J、ΔL_O=(x−O)×J。同一点で逆符号の力積を適用すれば二体の P,L が相殺される。固定壁・kinematic body は外部リザーバ。反発係数 e の摩擦なし単一接触では、接近速度 vn<0 に対し法線方向の運動エネルギー損失は (1−e²)m_eff vn²/2（他の拘束・外力なし）。摩擦・位置補正・拘束駆動の仕事は別途計測する。
## Ravenと検証
RigidBodyDynamics.h の慣性・点速度、ContactSolver.cpp の力積を再利用候補とする。warm start のキャッシュを毎 step の新規衝撃と混同しない。非球形自由回転の角運動量、二体衝突、静的壁反力、外力積、エネルギー残差を検証。回転積分の保存性は未実測。
