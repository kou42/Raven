# Electromagnetic Conservation — Phase 1.6 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: caf09706e2dd35e8510398aad8594010a7376815

## 根拠
structure.txt、Root/Root/Raven/Physics/Electromagnetism/ の ElectricCharge.h、ElectricField.cpp、ElectricPotentialField.cpp、MagneticField.cpp、CoulombForce.cpp、BarnesHutCoulombSolver.cpp、ElectromagneticSystem.cpp:107–312、GridElectromagnetism.cpp:190–435、YeeFDTD.cpp:193–289、YeeFDTD.h、ElectromagneticStatistics.h を確認。Tests/ElectricPotentialFieldSelfTests.cpp、Tests/ElectromagnetismSelfTests.cpp:138–234,314–431 を確認。

## 電荷・粒子力
Q=Σq、連続式 ∂ρq/∂t+div J=0。点電荷の保持あり。有効フラグ・生成削除・電荷変更を物理電荷とSolver参加範囲に分ける。時間依存の電荷保存型deposit/current更新は未確認。
Direct Coulombはpairを一度計算し反対符号で蓄積、中心力。受力不可Bodyへの反力、非有限値skip、丸めを区別。Barnes–Hutは対象ごとの探索で正負電荷別集約、総力・総トルク相殺は一般に保証されない。
点電荷電場は kq/max(r,a)^2 の放射方向、電位は kq/max(r,a)。a=MinimumDistance>0 の内部で E≠−grad φ。中心近傍ゼロ処理も考慮する。現行力に対応する電位候補は内部 kq(2/a−r/a²)、外部 kq/r（中心ゼロ閾値の扱いは別）。滑らかな代替は kq/sqrt(r²+a²)。ペアエネルギーは q_i φ_j を各pair一回集計。既存のclamp電位テストとの互換性を明示し、採用式は未決定。

> 2026-12-27: 電位を内部 kq(2/a−r/a²)、外部 kq/rにした。力は変えていない（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

Lorentz F=q(E+v×B)、磁気仕事率ゼロ。陽的速度更新なら磁場だけでもK増加があり得る。実際の積分経路を確認してBoris等を比較。外部場の源への反作用は別収支。

## 静電・定常電流格子
−div(ε grad φ)=ρq、−div(σ grad φ)=0。共有面積分fluxを反対符号で加算、自由セルの残差を再計算し許容値超過は公開しない。PositiveFaceFlux、NetOutwardFlux、MaximumAbsoluteResidualを再利用。静電flux単位C、定常電流flux単位A。固定電位セルは電極・外部reservoirとして反応量を集計。定常電流は時間依存電荷連続式とは別。
JouleHeat=セル中心J·E。面fluxから両面平均で再構成しているため、一般に離散電源仕事と厳密一致しない。面コンダクタンスg、I=g(φ_i−φ_j)なら P_face=I(φ_i−φ_j)=g(Δφ)^2、各面一回。固定電位セルの Σφ_i NetOutwardFlux_i と比較（自由セル残差込み）。例: 等間隔Nセル、一定電流I、外面fluxゼロ、内部面電場E一定なら端セルの再構成J,Eは半分、セル積分は(N−1.5)σE²V、面積分は(N−1)σE²V。N≥2。実測ではない。面電力のセル配分・異種導電率・電極境界・転送被覆を設計検証する。静電場エネルギー候補は共有面 1/2 g_ε(Δφ)^2。点電荷pairエネルギーと同一相互作用を二重計上しない。

## Yee FDTD
均質無電荷・無電流媒質、E edge/H face、leapfrog。H^{n+1/2}=H^{n−1/2}−dt curl E^n/μ、E^{n+1}=E^n+dt curl H^{n+1/2}/ε。CFL上限、固定dt、失敗時状態保持。周期、PEC、吸収dampingあり。吸収層はPMLと同一視しない。
GetPeriodicDiagnostics は周期無損失格子で U_d=V/2 Σ[ε|E^n|²+μ H^{n−1/2}·H^{n+1/2}] を計算（次半stepを予測、重複周期端除外）。連続体の同時刻エネルギーとは区別。div D、div Bの最大絶対値も保持。初期Gauss誤差を自動除去する機構とは別。既存2D/3D周期テスト、PEC反射・吸収テストあり。非周期の完全なエネルギー収支は未確認。

## 場の収支
線形・時間不変媒質で u=(E·D+B·H)/2、S=E×H、∂u/∂t+div S=−J·E。真空で g=ε0 E×B、T=ε0(EE−|E|²I/2)+(BB−|B|²I/2)/μ0、f=div T−∂g/∂t。場角運動量=∫(x−O)×g dV。媒質内の運動量分割は物質モデルに依存。Poynting境界積分、吸収損失、Maxwell stress、場運動量・角運動量、粒子場双方向連成は今回未確認。Joule熱転送は既存、電源仕事と熱増加を同じtick・被覆で照合する。

## Codex向け候補
EM01 電荷生成削除・有効範囲、EM02 Direct総力/トルク、EM03 Barnes–Hut残差、EM04 clamp内外の電位勾配と仕事、EM05 磁場円運動K、EM06 静電Gauss面収支、EM07 定常電流電極収支、EM08 面Joule電力対セル積分（均質・異種・電極）、EM09 熱転送被覆と電源仕事、EM10 Yee周期離散エネルギー/Gauss、EM11 PEC/吸収境界収支、EM12 Poynting flux、EM13 場P/L・Maxwell stress、EM14 粒子場連続式/交換。既存テスト再利用、独立集計、単位・時刻・許容誤差を明示。実行合格未確認。
C++変更なし。次工程: Astro Conservation。
