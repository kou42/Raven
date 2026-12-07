# BalanceLaw

状態: レビュー用理論仕様案（Phase 0）

固定領域の局所収支は $\partial_t u+\nabla\cdot F=s$。発散定理より $dQ/dt=-\oint F\cdot n\,dA+\int s\,dV$。外向き法線を正とする。ベクトル密度の流束はテンソル。離散残差 R=Qafter−Qbefore−In+Out−Source+Sink。各項は時間積分量で同じ単位。内部交換を全体収支で二重計上しない。検証: 共有面流束の相殺、外部供給、ゼロ近傍の絶対許容誤差。
