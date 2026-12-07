# ConservativeDiscretization — 数値的保存性

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Integral Conservation](../Continuum/IntegralConservation.md)。

## 有限差分・有限体積
1D 保存形差分 u_i^{n+1}=u_i^n−h/Δx(F_{i+1/2}−F_{i−1/2})+h s_i。数値流束は F(u,u)=f(u) を満たす。有限体積はセル平均と面積分を使い非一様格子へ拡張する。線形移流の上流流束 F=a⁺u_L+a⁻u_R、a⁺=max(a,0), a⁻=min(a,0)。拡散流束 −κ∇u。陽解法の正値性には流出係数和≤1等の条件が必要。CFL条件は手法依存。高次再構成・limiter・Riemann solver は保存性とは別に精度・振動・エントロピーを評価。
## FEM・粒子法
連続 Galerkin の弱形式は適切な試験空間・境界で大域収支を満たし得るがセル局所保存は一般に保証しない。DG・混合 FEM は共有数値流束で局所収支を構成できる。粒子法は固定粒子質量、対力 f_ij=−f_ji で並進運動量、中心対力で角運動量を保存する条件を持つ。時間積分・拘束・境界も別途検証。
## Raven
TransportSchemes.h の ComputeUpwindWeights は signedFlow=h speed/spacing と1ステップ無次元 diffusion を受ける。AccumulateConservativeFlux を既存共通機構として扱う。半Lagrange補間は一般に非保存。GridDifferential の適合演算は別検証。テスト: 周期移流、拡散、CFL超過、正値性、格子収束、対力、境界収支。
