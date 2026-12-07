# HamiltonianMechanics

状態: レビュー用理論仕様案（Phase 0）

正則な Legendre 変換 p=∂L/∂qdot、H=p·qdot−L。Hamilton 方程式 $\dot q_i=\partial H/\partial p_i,\quad\dot p_i=-\partial H/\partial q_i$。Poisson 括弧 {A,B}=Σ(A_q B_p−A_p B_q)、dA/dt=∂tA+{A,H}。自律系 H は保存。流れは標準シンプレクティック形式 Σdq_i∧dp_i を保存し、Liouville 体積保存を導く。シンプレクティック Euler（分離型 H=T(p)+V(q)）は p'=p−h∇V(q), q'=q+h∇T(p')。Verlet も分離型で構造保存。厳密エネルギー保存とは異なる。検証: 調和振動子、長時間エネルギー誤差、位相面積。
