# ConservationMatrix — 分野横断対応

理論上の適用表。実装済み・テスト合格の認定ではない。

| 分野 | 主な収支 | 条件付き不変量・拘束 | Raven接続候補 | 検証 |
|---|---|---|---|---|
| RigidBody | M,P,L,E | 保存力下の力学E | RigidBodyDynamics, ContactSolver | 二体衝突、自由回転 |
| SoftBody | M,P,L,E | 体積拘束、弾性モデル | XPBD | 自由粒子、固定点反力 |
| Fracture | M,P,L,E | 分裂質量特性整合 | 既存剛体、将来の分裂機構 | 回転分裂、破壊仕事 |
| Fluid | M,P,L,E | Kelvin循環、渦位、非圧縮拘束 | GridTransport, FluidParticle | 閉鎖輸送、対力 |
| Thermal | E、化学種 | 可逆断熱S、第二法則不等式 | GridTemperatureField | 断熱拡散、熱源 |
| EM | 電荷、場＋物質E,P,L | Gauss拘束、条件付き磁束 | YeeFDTD, ElectricCharge | 周期波、電荷連続 |
| Astro | M,P,L,E | Kepler不変量 | OrbitalDiagnostics | 二体、多体ドリフト |
| Modern | 四元運動量、確率、電荷 | 時空・理論依存 | 未認定 | 理論拡張 |
| Numerical | 離散収支 | 構造保存は手法依存 | AMRFluxRegister, ConservativeGridTransfer | 粗細界面、転送 |
| Multiphysics | M,P,L,E,電荷 | 同期・交換整合 | PhysicsSimulationWorld, Coupling | 内部交換、外部供給 |

基本ID: MASS, LMOM, AMOM, ENER, CHRG。個別の成立条件は Laws/ と Domains/ を参照。監査では各候補の実装・テスト・未計測項を独立に確認する。
