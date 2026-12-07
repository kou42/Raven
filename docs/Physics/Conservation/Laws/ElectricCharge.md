# ElectricCharge

状態: レビュー用理論仕様案（Phase 0）

Q=Σq [C]。Ampère–Maxwell の式 curl H=J+∂tD の発散と Gauss 則 div D=ρq から $\partial_t\rho_q+\nabla\cdot J=0$（自由電荷・自由電流の定義）。離散式 (ρq^{n+1}−ρq^n)/Δt+div_h J^{n+1/2}=0。粒子と格子の電荷を二重計上しない。Raven: ElectricCharge.h の ChargeCoulombs、YeeFDTD.h は均質無電荷モデル。IsEnabled の変更は物理輸送と区別する。検証: 全電荷、境界電流、将来の電荷保存型 deposition。
