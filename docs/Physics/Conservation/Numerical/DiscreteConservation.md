# DiscreteConservation — 数値的保存性

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Integral Conservation](../Continuum/IntegralConservation.md)。

## 離散収支
セル積分量 Q_i=V_i u_i に対し Q_i^{n+1}=Q_i^n−Σ_f Φ_if+S_i。Φ は時間・面積積分済み外向き流束、S は時間・体積積分済み供給。内部面で Φ_if=−Φ_jf なら全セル和で相殺する。移動セルでは相対流束と幾何保存則 dV/dt=∮w·n dA が必要。
局所保存と大域保存は区別する。大域補正だけでは局所誤差を隠す。保存性、整合性、安定性、収束性、正値性、エントロピー適合性は別の性質。浮動小数点では丸め誤差を許容する。
## Raven
GridTransport.cpp の ComputeClosedGridTransport は共有面を一度処理し逆符号で change を蓄積、流出係数が1を超える場合は UnstableStep。等体積格子の密度更新に対応する。SparseTileGrid::AdvectScalar は逆追跡補間であり同じ保存保証を持たない。検証: 二セル、不等体積の一般式、閉鎖・開放境界、移動格子、一様場、失敗時の状態不変。
