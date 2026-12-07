# MomentumExchange — 連成物理の保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Conservation Residual](../Numerical/ConservationResidual.md)。

## 界面力と力積
共通慣性座標系・固定原点 O で、A から B への力積 J に対し ΔP_A=−J、ΔP_B=J。共通作用点 x なら ΔL_A=−(x−O)×J、ΔL_B=(x−O)×J。独立した偶力も逆符号で交換する。作用点が異なる場合の合角力積は (x_B−x_A)×J であり、並進運動量の一致だけでは角運動量を保証しない。
連続界面では traction t=σn、界面両側の法線は逆向き。界面自身の蓄積・表面応力・質量移動がなく、他の界面力がない場合に反力が相殺する。質量移動を伴う場合は移流運動量も計上する。固定壁・kinematic body・外部駆動は対象系外なら外部リザーバとして記録。
## Ravenとの対応
FluidRigidBodyCoupling.cpp は法線、圧力、浮力、drag の力積を粒子速度と AddImpulseAtPoint に逆符号で適用する。既存の TotalNormalImpulse 等はスカラー強度の集計であり、ベクトル運動量収支ではない。粒子位置と剛体接触点の差、位置補正、実際の受理力積、固定物体反力を監査する。PhysicsSimulationWorld.cpp は SoftBody collider 同期、SoftBody step、剛体への反力適用を行う。反力の座標変換・作用点・時刻・質量重みは追加監査対象。
## 検証
孤立二体の逆符号力積、偏心接触の角運動量、非一致作用点、固定壁、圧力・浮力・drag 個別、SoftBody 反力、複数 binding、substep 合算。実状態の前後差と交換記録を独立比較する。
