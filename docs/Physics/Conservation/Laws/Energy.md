# Energy

状態: レビュー用理論仕様案（Phase 0）

一定質量の質点では F·v=d(mv²/2)/dt より仕事と運動エネルギーの関係を得る。全力が時間非依存の保存力 F=−∇U なら K+U 一定。回転 K=ωᵀIω/2、弾性 U=∫σ:ε/2 dV（線形）、熱変化 mcΔT（比熱一定）、場エネルギー (εE²+B²/μ)/2（線形等方媒質）、破壊仕事 GcΔA（一定靭性）。閉鎖系 ΔE=Qin−Wout。内部・化学・表面エネルギーの重複を避ける。離散残差は外部仕事・熱・境界輸送を差し引く。Raven: Astro/OrbitalDiagnostics.cpp、Thermal/GridTemperatureField.cpp の GetTotalEnergy（ΣT×セル熱容量）、YeeFDTD.h の周期離散エネルギー診断。重力の最小距離処理と力の整合は未検証。検証: 保存力、非弾性衝突、熱拡散、周期電磁波。
