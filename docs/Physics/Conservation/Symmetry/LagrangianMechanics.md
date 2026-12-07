# LagrangianMechanics

状態: レビュー用理論仕様案（Phase 0）

一般化座標 q、速度 qdot、L(q,qdot,t)=T−V（自然力学系）。作用 $S=\int_{t_0}^{t_1}L\,dt$。端点固定の変分 δS=0（最小とは限らない）を部分積分すると $d(\partial L/\partial\dot q_i)/dt-\partial L/\partial q_i=0$。非保存一般化力は右辺に加える。循環座標 ∂L/∂q_i=0 なら p_i=∂L/∂qdot_i が保存。エネルギー関数 E=Σp_i qdot_i−L、運動に沿って dE/dt=−∂L/∂t（非保存力なし）。例: 中心力の極角は循環座標、pθ=mr²θdot。拘束は独立座標または乗数で扱う。検証: 自由粒子、振り子、中心力。
