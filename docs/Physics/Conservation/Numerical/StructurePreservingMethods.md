# StructurePreservingMethods — 数値的保存性

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Integral Conservation](../Continuum/IntegralConservation.md)。

## Hamilton 系
正準状態 z=(q,p)、シンプレクティック形式 Ω=Σdq_i∧dp_i。離散写像 Ψ が Ψ*Ω=Ω を満たすとシンプレクティック。位相空間体積保存より強い条件。固定刻み・滑らかなHamiltonian等の条件下で長時間エネルギー誤差が有界振動する場合があるが、厳密エネルギー保存ではない。
分離型 H=T(p)+V(q) の symplectic Euler: p'=p−h∇V(q), q'=q+h∇T(p')。Velocity Verlet は半kick→drift→半kick。Implicit midpoint z'=z+h J∇H((z+z')/2) は正準系でシンプレクティック、二次不変量を保存（厳密解法の場合）。
## 変分・エネルギー保存
離散作用 Σ L_d(q_k,q_{k+1}) の停留から離散 Euler–Lagrange 方程式。連続群に対して不変な離散作用は対応する離散運動量写像を保存。離散勾配 ḡ は H(z')−H(z)=ḡ·(z'−z) を満たし z'−z=h J ḡ（J反対称）なら H 保存。一般にシンプレクティックではない。散逸系では物理的散逸収支を目標とする。
## Mimetic / DEC
離散外微分 d_k は向き付き incidence に対応し d_{k+1}d_k=0。適合格子の curl grad=0、div curl=0 に対応。Hodge star は計量・材料・内積を担い、境界条件と随伴性を別途設計。恒等式だけでエネルギー保存は保証しない。
## Raven
RigidBodyDynamics、Astro、XPBD、YeeFDTD、GridDifferential の構造保存性は実装監査対象。既存手法を一律にシンプレクティックと認定しない。検証: 調和振動子、Kepler軌道、自由回転、二次不変量、離散微分恒等式、非線形解法残差。
