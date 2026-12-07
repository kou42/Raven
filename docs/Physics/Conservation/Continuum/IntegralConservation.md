# Integral Conservation — 積分形式・弱形式

状態: レビュー用理論仕様案（Phase 0）

## 1. 時空間積分
固定セル K と時間区間 [t₀,t₁] について

$$\int_K u(t_1)dV-\int_K u(t_0)dV+\int_{t_0}^{t_1}\oint_{\partial K}F\cdot n\,dA\,dt=\int_{t_0}^{t_1}\int_K s\,dV\,dt.$$

局所微分形式より弱い正則性で意味を持つ。移動セルでは相対流束を使用する。

## 2. 弱形式
内部でコンパクトな台を持ち終端時刻 T でゼロの滑らかな試験関数 φ を用い、部分積分すると

$$\int_0^T\int_\Omega(u\partial_t\phi+F\cdot\nabla\phi+s\phi)dVdt+\int_\Omega u_0\phi(0)dV=0.$$

境界まで非ゼロの試験関数を用いる場合は外向き境界流束項を差し引く。ベクトル方程式では成分ごとに適用する。弱解の一意性には追加条件が必要な場合がある。

## 3. Rankine–Hugoniot 条件
不連続面の法線 n を左から右、法線速度 c、ジャンプ [a]=a_R−a_L とする。面に特異な供給・蓄積がない場合、薄い移動検査体積の極限から

$$c[u]=[F\cdot n].$$

例: 1D Burgers 方程式 F=u²/2 では u_L≠u_R の衝撃波速度 c=(u_L+u_R)/2。u_L=2,u_R=0 なら c=1。保存則だけでは非物理的弱解を排除できず、適切なエントロピー条件が必要。破壊面に表面エネルギー等が存在する場合は界面収支を別途導入する。

## 4. 有限体積法
セル平均 u_i と体積 V_i に対して

$$V_i^{n+1} u_i^{n+1}=V_i^n u_i^n-\sum_f \mathcal F_{if}+\mathcal S_i.$$

固定セルでは V_i^{n+1}=V_i^n。移動セルでは相対流束を用いる。ここで Fcal は外向き面積・時間積分流束、Scal は体積・時間積分供給。隣接セルで Fcal_if=−Fcal_jf とすることで内部流束が厳密に相殺される（浮動小数点丸めを除く）。一貫性、安定性、正値性、精度、エントロピー適合性は別途検証する。

例: 等体積2セルの総量 (3,1) から 0.5 を左→右に輸送すると (2.5,1.5)、総量4は不変。境界流出0.2があれば総量3.8が期待値。

## 5. AMRと有限要素法
粗細界面で粗面積分流束と細面・細時間ステップの積分流束の総和を一致させる。差分を粗セルに補正する refluxing を用いる。有限要素法は弱形式に基づくが、標準連続 Galerkin がセルごとの局所保存を自動保証するわけではない。必要なら混合形式、DG、保存的流束再構成を検討する。

## 6. Ravenとの対応・検証
GridTransport.h の共有面逆符号配分、AMRFluxRegister.h の正軸方向積分流束と体積正規化、GridDifferential.h の面発散を再利用候補とする。実装・テストの完全監査は未実施。検証候補: 二セル交換、不等体積、境界流出、粗細時間刻み、Burgers 衝撃波速度、局所・大域残差。

## 7. 参考文献（理論の参照先）
- R. J. LeVeque, Finite Volume Methods for Hyperbolic Problems, Cambridge University Press, 2002.
- L. C. Evans, Partial Differential Equations, 2nd ed., AMS, 2010.
- J. E. Marsden and T. J. R. Hughes, Mathematical Foundations of Elasticity, 1983.

