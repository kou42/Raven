# Numerical Conservation — Phase 1.8 既存実装監査

状態: 静的監査初稿、ビルド・実行未実施
基準コミット: 7fda5c6fca4bd0e39a0cea04e3b622f3994637d6

## 根拠
structure.txt、Physics/Numerical/Transport/GridTransport.cpp:60–187、AMR/AMRTransfer.cpp:24–123、AMR/AMRFluxRegister.cpp:8–53、Transport/AMRDiffusion1D.cpp:20–107、AMRDiffusion2D.cpp:24–152、AMRDiffusion3D.cpp:24–160、Operators/GridDifferential.cpp:45–284、Linear/PoissonOperator.cpp:30–290、Execution/GPUAMRDiffusion1D.cpp、Physics/Coupling/ConservativeGridTransfer.cpp。パスは Root/Root/Raven/Physics/ 基準（先頭Physics省略）。テストファイル名検索ではNumerical専用テストを特定できず、Domain内テストの網羅確認は未実施。

## 輸送
有限体積収支 V_i Δu_i=−ΣΦ_f+S_i、共有面積分流束を反対符号で配分。ComputeClosedGridTransport は均一体積、閉鎖外面、upwind+拡散、共有面一回、流出係数>1でUnstableStep、変化量を返す。SparseTileGrid::AdvectScalar は逆追跡・三線形補間・ゼロ背景で一般に非保存。保存性、安定性、非負性、単調性、精度を別評価。密度とセル積分量を区別。可変体積・移動境界では相対流束と体積更新が必要。

## AMR
AMRTransfer は比2の1D prolongation（左右±勾配、平均保存、非負limiterなし）、1/2/3D restriction（2/4/8セル平均）。AMRFluxRegister は Lower: coarse−fine、Upper: fine−coarse、体積で割り補正、全更新検証後適用し成功時消費。1/2/3D diffusion は粗格子1step、細格子2substep、粗細界面中心間距離3h/4、粗側の旧値を細substepで使用、細界面流束を逆符号で粗側へ適用後restriction。2D/3D register入力は細/粗体積比1/4,1/8で正規化済み、Reflux volume=1、返却integralは物理面時間積分量。単位混同を避ける。複合総量は未被覆粗セル+細セルのみ、covered coarseを二重計上しない。明示拡散条件 2Σ D dt_f/h_f²≤1 を確認、界面を含む非負性と収束次数は別途検証。粗値固定・界面勾配近似の精度を製造解で評価。GPU1D経路あり、float/CPU double差、失敗時公開、同期とreadback、CPU同等性は追加監査。

## 離散微分・Poisson
GridDifferential は cell→face Gradient、face→cell Divergence、edge↔face Curl、Laplacian。Dirichlet/Neumann/Flux/Periodic、周期対整合検査。内部で div_h curl_h=0、curl_h grad_h=0 は対応する配置・境界・差分が整合する場合の構造的恒等式、全経路での成立は未検証。離散Gauss ΣV div F=Σ境界A F·n、部分積分 <u,D F>_V=−<G u,F>_face+境界項をテスト。
PoissonOperator は −div(k grad u)、正の共有面係数を対称配分、周期seam係数一致、Dirichlet半セル距離、Neumann/FluxをRHSへ。Dirichletなしはreference必須、PrepareRhsは正規化平均が許容範囲なら平均を引き、基準行列を除去し単位対角にする。互換条件違反は拒否。平均補正はsource変更なので診断に記録する候補。基準セルの物理残差は拘束後の代数残差と別に再計算。SPDや小さい線形残差だけでは物理保存性を保証しない。SparsePoisson、multigrid、GPU Poissonの詳細は未監査。

## Conservative Grid Transfer
同一世界座標の軸平行格子間で重複体積を積分しtarget体積で割る。Q_target=Σ_i u_i Σ_j overlap_ij。全source被覆時総量保存、部分被覆時は未転送量を別計上、未被覆targetはゼロ。温度でなく熱エネルギー密度、速度でなく運動量密度など保存対象を選ぶ。線形量の保存と二次エネルギー保存は別。

## 構造保存・診断
既存RigidBody semi-implicit Euler、XPBD、Yee leapfrogは各条件で性質が異なる。共通symplectic integrator、一般離散Noether、保存的高次輸送、全Domain共通budgetは今回未確認。Numericalは離散更新、Conservationは独立集計・境界/source/補正記録。残差 R=Q_after−Q_before+Φ_out−Φ_in−S、絶対+相対許容値、単位、時刻、scope、精度、CPU/GPU世代を保持。補償和・pairwise reductionは候補。

## Codex向け検証候補
NU01 共有面相殺、NU02 閉鎖輸送総量/非負性/CFL、NU03 semi-Lagrangian drift、NU04 prolong/restrict積分とlimiter、NU05 AMR複合総量/界面流束、NU06 1/2/3D異方格子と製造解収束、NU07 Reflux失敗時状態保持、NU08 div-curl/curl-gradと離散Gauss/部分積分、NU09 Poisson互換条件・平均補正・基準セル物理残差、NU10 転送被覆/異解像度/単位、NU11 CPU/GPU同等性・同期、NU12 長時間誤差・集計精度。既存テストの所在と実行結果を別途確認。優先順位はbaseline→共通診断→必要な修正。C++変更なし。次工程 Multiphysics Conservation。
