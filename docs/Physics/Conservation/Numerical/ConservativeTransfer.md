# ConservativeTransfer — 数値的保存性

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Integral Conservation](../Continuum/IntegralConservation.md)。

## 格子間転送
区分一定密度 u_i と交差体積 V_ij=|S_i∩T_j| に対し u'_j=Σ_i u_i V_ij/|T_j|。Σ_j |T_j|u'_j=Σ_i u_i Σ_j V_ij。転送先が元領域を重複なく覆う場合に総量一致。未被覆分は明示的な範囲外量とし、転送自体を物理的流出と混同しない。熱エネルギー保存が目的なら温度ではなく基準温度と熱容量を含むエネルギー密度を転送する。
## 粒子格子
m_g=Σ_p w_gp m_p、p_g=Σ_p w_gp m_p v_p。Σ_g w_gp=1 で質量・並進運動量保存。Σ_g w_gp x_g=x_p で単純P2Gの角運動量も整合する。G2P、境界切断、APIC の affine 成分、運動エネルギーは別検証。速度だけの補間では運動量保存を保証しない。
## AMR
restriction は体積加重平均、prolongation は親セル積分量と子セル総量を一致させる。粗細界面の時間積分流束差を reflux で補正する。複合格子総量は有効セルのみ。subcycling では同期区間全体の細流束を合算。
## Raven
ConservativeGridTransfer.cpp は軸別重複長/転送先幅の積で密度を集計し未被覆をゼロとする。AMRFluxRegister.cpp は Lower で coarse−fine、Upper で fine−coarse を蓄積し粗体積で除して加算、全補正を検証後に適用し成功時に消去する。既存機能を再利用し、重複実装しない。検証: 同一格子、異解像度、部分重複、符号付き密度、粗細同期、失敗時不変。
