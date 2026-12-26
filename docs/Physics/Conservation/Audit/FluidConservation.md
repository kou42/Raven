# Fluid Conservation — Phase 1.4 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: b23d31bdc49844ba4ec70fe123b7a6dc90e2e405

## 証拠
structure.txt、Root/Root/Raven/ 以下の関連コードと PBF 検索を確認。専用PBF solverは今回未確認（検索結果に用語があることと実装は別）。
| 項目 | 根拠 |
|---|---|
| SPH質量・密度・EOS | Physics/Fluid/FluidParticle.h、SPHSolver.cpp:666–813,861–876 |
| CPU圧力・粘性 | Physics/Fluid/SPHSolver.cpp:1099–1140 |
| GPU圧力・粘性 | Assets/Shaders/GPUSPH.comp:429–514 |
| MAC投影 | Physics/Fluid/MacFluidReference.cpp:163–323 |
| MAC移流・拡散 | 同:326以降 |
| GPU格子移流・拡散 | Assets/Shaders/GPUGridFluid.comp:75–99 |
| 剛体連成 | Physics/Coupling/FluidRigidBodyCoupling.cpp:180–332 |
| 保存的格子輸送・AMR | Physics/Numerical/Transport/GridTransport.cpp、Numerical/AMR/AMRFluxRegister.cpp（先行Numerical理論調査） |

## SPH
M=Σm_i、P=Σm_i v_i、L_O=Σ(x_i−O)×m_i v_i、K=Σm_i|v_i|²/2。粒子追加・削除・質量変更を別収支にする。密度はΣm_j W_ij、EOS p=k(ρ−ρ0)。密度誤差と質量残差は別。
圧力 F_ij=−m_i m_j(p_i/ρ_i²+p_j/ρ_j²)grad_i W_ij は相互近傍が整合すれば反対称かつ中心力。CPU/GPUとも確認。丸め・近傍キャッシュ・並列経路の差は実測する。
粘性 F_ij=μ m_i m_j/ρ_j (v_j−v_i) lapW_ij。逆方向は1/ρ_iなので密度差で合力が非ゼロ。CPU/GPUとも同形式。対称係数（例: (1/ρ_i+1/ρ_j)/2）を候補とするが、連続体粘性への整合・安定性を検証して選択。対称化のみでは非中心力の角運動量保存を保証しない。非負対称係数aなら対の仕事率=−a|v_i−v_j|²、現行非対称形式では一般にこの保証なし。剛体回転場での粘性応答も検証。

> 2026-12-27: 係数を(1/ρ_i+1/ρ_j)/2に変え、合力を0にした（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

EOSに対応する比内部エネルギー候補 e(ρ)=k[ln(ρ/ρ0)+ρ0/ρ−1] (ρ>0, de/dρ=p/ρ²)。ただし密度Poly6と圧力Spikyの勾配不一致、時間積分のためこのエネルギーの厳密保存は保証しない。境界反発・重力・粘性を個別収支にする。

## 格子
MAC: u_new=u_star−grad φ、−lap φ=−div u_star。φは圧力力積/密度相当。Denseは周期・閉境界・自由表面を区別、Jacobi前処理CGの収束を要求。Sparseも投影とdivergence前後のノルムあり。非圧縮性残差と質量/運動量/エネルギー残差は別。周期境界の重複面を二重集計せず、面の双対体積・密度を定義する。直交投影のエネルギー非増加は離散随伴性・境界・収束条件付き。
AdvectMacVelocityは逆追跡・三線形補間、一般に保存的ではない。GPUGridFluid.compも速度の逆追跡と旧速度の近傍拡散、重力、SDF境界処理を確認。確認したshaderに圧力投影はない。CPU MAC参照実装とGPU格子を同一機能とみなさない。GPU全dispatch経路の監査は別途。
ComputeClosedGridTransportの共有面反対符号、AMRFluxRegisterのrefluxは既存の保存的基盤。ただし速度の移流が自動で運動量保存になるわけではない。ρuの保存形、面配置、境界流束、質量流束との整合が必要。

## 流体・剛体連成
法線衝突、圧力反作用、浮力、抗力は粒子と動的剛体に等量反対の力積を適用する構造。法線/抗力は回転有効逆質量を含む。粒子位置のみ補正し、剛体にはcontact.Pointで力積を適用するため、角運動量残差は (x_particle−x_contact)×J と位置補正の寄与を含む。法線方向に平行な差なら法線力積の項はゼロだが、接線抗力等は一般にゼロでない。浮力・圧力の仕事とエネルギー源、重力との二重計上を検証。浮力の等量反対反力は運動量交換であり、物理的浮力精度の証明ではない。統計は力積の大きさの合計で、ベクトル収支ではない。

> 2026-12-27: 作用点を粒子の位置にそろえ、位置補正による角運動量の変化も剛体へ渡すようにした（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

## 既存テスト
Physics/Tests/FluidSPHSelfTests.cpp:740–774 圧力/粘性、1086–1130 参照力式（現行非対称粘性を再現）、1234 質量一致。FluidRigidBodyCouplingSelfTests.cpp:40–41,102–103,143–144,186–188 は運動量assert、FluidWorldSelfTests.cpp は連成統計。実行・合格認定なし。
## Codex向け候補（未確定）
FL01 質量/粒子生成削除、FL02 圧力対称性とP/L、FL03 異密度粘性対の合力（CPU/GPU）、FL04 粘性仕事率・剛体回転、FL05 近傍探索/SoA/並列/GPU整合、FL06 EOSエネルギーとdt収束、FL07 境界反力、FL08 MAC投影div/P/K、FL09 周期移流のP/Kドリフト、FL10 格子保存的輸送/AMR、FL11 連成P（既存テスト再利用）、FL12 偏心抗力/位置補正のL、FL13 圧力/浮力の仕事、FL14 GPU格子境界・投影有無の経路監査。独立集計、絶対/相対許容誤差、共通座標とtick。統合保存則診断は今回未確認。
C++変更なし。次工程: Thermal Conservation。
