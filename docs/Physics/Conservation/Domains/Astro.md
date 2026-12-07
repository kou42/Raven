# Astro — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## Newton 多体系
P=Σm_i v_i、L_O=Σr_i×m_i v_i、E=Σm_i v_i²/2−Σ_{i<j}Gm_i m_j/r_ij。孤立した Newton 重力系で P,L,E 保存（一般の中心力ではエネルギー保存に時間非依存の保存力が必要）。重心は等速運動。近接距離制限・softening は力とポテンシャルを整合させる。
## 軌道不変量
二体相対運動で μ=G(m₁+m₂)、比エネルギー ε=v²/2−μ/r、比角運動量 h=r×v、離心率ベクトル e=(v×h)/μ−r/r_norm。逆二乗中心力で一定、面積速度 |h|/2。円制限三体問題の回転系 Jacobi 積分 C_J=2Ω_eff−|v_rot|² は同モデルで一定。一般多体系の個別軌道ではこれらは保存されない。
## Ravenと検証
GravitySolver.h の GenerateGravity/ReceiveGravity は非相互作用設定を許すため孤立系の仮定を確認する。Direct/BarnesHut と OrbitalDiagnostics が存在。Barnes–Hut の近似は対称力を自動保証しない。MinimumDistance と診断ポテンシャルの整合は未監査。検証: 二体円・楕円軌道、重心ドリフト、多体 P,L,E、近接距離、近似精度と長時間誤差。
