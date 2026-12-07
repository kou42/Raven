# EnergyExchange — 連成物理の保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Conservation Residual](../Numerical/ConservationResidual.md)。

## 仕事とエネルギー交換
界面の機械仕事率 P=F·v_C+τ_C·ω（τ_C は重心まわりの全トルク）。作用点速度を用いるなら P=F·v_x+τ_couple·ω とし、独立偶力のみを追加する。共通界面速度なら逆符号の力の仕事は相殺する。滑り・非弾性接触では機械エネルギー差を熱、内部変形、表面形成等に配分する。一定質量・慣性・姿勢の瞬間力積では ΔK=v_C·J+|J|²/(2M)+ω·K_J+K_JᵀI_W⁻¹K_J/2、K_J=(x−C)×J。速度は適用前。複数力積は順次または合計で整合する仕事を評価する。
熱流束 q=−k∇T、界面熱交換 Q=∫∫q·n dA dt。Joule 熱密度 J·E、導電モデルでは σ|E|²。電源が維持する準静的場では電源仕事を外部供給として扱い、場エネルギー減少を無条件に仮定しない。燃焼は化学→熱、浮力は圧力・重力・内部エネルギーとのモデル整合が必要。破壊仕事 GcΔA は面積規約を明示し、表面・塑性・熱と二重計上しない。未モデル化散逸と数値残差を分離する。
## Ravenとの対応
GridThermalCoupling.cpp の SetJouleHeating は W/m³ を TransferGridDensity で転送し、失敗時旧入力を保持。Advance は熱源と燃焼を substep で処理し、成功時 generation/stamp を更新する。転送範囲外の熱率、時間積分、電源側収支、化学エネルギーは別計測が必要。PhysicsSimulationWorld.cpp は熱 step と接触同期を持つが、機械損失が全て熱へ変換されるとは未確認。FluidRigidBodyCoupling の力積強度から仕事を直接推定しない。
## 検証
既知熱源、異格子 Joule 転送、断熱熱交換、摩擦・反発、電源供給、燃焼、破壊、未モデル化散逸、substep と失敗時の重複適用。
