# Raven GPU物理演算 最適化・開発ロードマップ

- 対象: [kou42/Raven](https://github.com/kou42/Raven)
- 調査基準: `291284bea25b8fb97080ef955121cbef31c6c70d`
- 作成日: 2026-11-28
- 更新日: 2026-11-29（CPU/GPU選択・通常実行経路への統合を追加）
- 追加調査基準: `a2ac787eb93d7f4725c88db6e5ad75acd5e6cd67`
- 状態: 計画案（GPU実機計測・実装・ビルド未実施）
- 対象ディレクトリ: `Root/Root/Raven/Physics/Fluid`, `Root/Root/Raven/Assets/Shaders`

## 1. 目的と方針

既存GPU SPHおよびGPU Grid Fluidの正確性を維持しながら、GPU実行時間、CPU待機時間、メモリ使用量を削減する。計測 → CPU/GPU実行方式の抽象化 → Scene/Editor統合 → アルゴリズム → Shader → 同期 → Grid/SDF → 大規模化・品質向上の順で進める。各変更は独立して比較し、効果が確認できない最適化は正式採用しない。

## 2. 現状

| ファイル | 確認済みの機能・構造 |
|---|---|
| `GPUSPH.h/.cpp` | Fixed Step、Adaptive Frame、8種類のCompute Pipeline、Timestamp、粒子Buffer取得、Readback |
| `GPUSPH.comp` | Clear / Build / Density / Force / Integrate / CFL Begin / Reduce / Choose、64 threads、atomicExchangeによるLinked Cell |
| `GPUSPHFallback.h/.cpp` | Fixed StepのGPU Batch、Readback完了待ち、確定済み状態からのCPU再計算 |
| `GPUGridFluid.h/.cpp` | 速度場Ping-Pong、Grid・粒子Dispatch、非同期速度Readback、世代管理 |
| `GPUGridFluid.comp` | 64 threads、SDF勾配の差分計算、最大32回の粒子移動分割 |
| `Debug/RunGPUGridFluidDemo.cpp` | GPU流体・Resident描画の検証経路 |

現状のボトルネックは未確定。Linked Cellの不連続アクセス、Atomic競合、CFL制御、SDFサンプリング、Readback待機を計測候補とする。Grid Fluidに本格的な非圧縮性圧力投影が実装済みとは仮定しない。

### 2.1 現在のShader利用経路

| Shader | 読み込み・実行経路 | 現状 |
|---|---|---|
| GPUGridFluid.comp | main.cpp → RunGPUGridFluidDemo → PrepareShaders → GPUGridFluid::Prepare / SimulateFluid | 専用デモ・検証。GridとParticleの2 Dispatch |
| GPUSPH.comp | RunGPUSPHRenderDemo / RunGPUSPHVerification → GPUSPH | 専用描画デモ・数値検証 |
| DenseSDF.comp | RunGPUGridFluidDemo::PrepareShaders → Dense SDF生成 | GPU流体境界の生成 |
| SparseSDF.comp / .hlsl | SceneGame.cpp → SparseSDFUpdater | SceneのShowSparseSDFデバッグ経路 |

起動引数: `--gpu-sdf-fluid-demo`、`--test-gpu-sdf-fluid`、`--gpu-sph-demo`、`--test-gpu-sph-render`、`--test-gpu-sph`。通常のCPU SPHデモは FluidSPHDemoLayer が SPHSolver を直接保持する。GPUGridFluid は FluidSimulationParticipant として登録可能だが、通常のScene/Editorから同じ流体をCPU/GPU選択する共通経路は未確認。

GPUSPHFallback は固定刻み区間でGPUを優先し、非対応・容量不足・準備/Dispatch/Readback失敗・不正Snapshot時に最後の確定状態からCPUで区間を再計算する。CPUからGPUへの復帰は明示的な再初期化が必要。Adaptive CFLとGPU常駐描画の自動復旧は別課題。GPUGridFluidとCPU SPHは異なるアルゴリズムであり、相互Fallbackとして扱わない。

## 3. 全体計画

| Milestone | 内容 | 概算 | 依存 |
|---|---|---|---|
| M0 | 計測・正確性基準 | 1–2週 | なし |
| M0.5 | CPU/GPU実行バックエンド抽象化 | 2–4週 | M0 |
| M0.6 | FluidWorld・Scene・Editor統合 | 2–4週 | M0.5 |
| M1 | SPH近傍探索 | 2–4週 | M0、M0.5、M0.6 |
| M2 | Compute Shader | 2–3週 | M1の比較結果 |
| M3 | GPU Resident・同期 | 2–3週 | M0、RHI能力確認 |
| M4 | Grid Fluid・SDF | 2–3週 | M0 |
| M5 | 大規模化・品質向上 | 3–5週 | M1–M4 |

合計16–28週は暫定見積もり。M0の結果によりM3/M4を前倒し可能。期間は確約ではない。

## 4. M0 — GPU計測・正確性基準

- [ ] M0-1: 既存 `RHIComputeTimestamp` を利用したパス別GPU計測。Clear、Build、Density、Force、Integrate、CFL各パス、Grid更新、粒子更新を対象とする。
- [ ] M0-2: CPU記録・Submit・Barrier・Readback待機・描画時間を区別して計測する。
- [ ] M0-3: 粒子数、候補近傍数、実近傍数、セル占有率、最大セル粒子数、Dispatch数、Substep数、転送バイト数を記録する。Counterの計測負荷も別途測る。
- [ ] M0-4: 固定seed、固定初期条件、均一・密集・疎な分布、境界付近のケースを用意する。
- [ ] M0-5: CPU SPHと位置・速度・密度・圧力・運動量を比較し、NaN/Inf、境界貫通、CFL制限を検証する。
- [ ] M0-6: GPU機種、Driver、Backend、Build構成、commit、設定、中央値・p95をCSV等に記録する。

完了条件: 同一条件で再現可能なベースラインを取得し、最も重い処理を特定する。Timestamp取得は非同期化し、計測による強制同期を避ける。

### M0.5 — CPU/GPU実行バックエンド抽象化

- [ ] M0.5-1: PhysicsExecutionMode（CPU / GPU / Auto）を定義し、要求モードと実際の実行Backend、選択理由を区別する。CPUはGPU初期化不要、GPU明示指定は利用不能時にエラー、Autoは互換性のあるCPUへFallbackする。
- [ ] M0.5-2: SPH専用の共通実行インターフェースを設計し、既存SPHSolver / GPUSPHを再利用する。初期化、Step、状態取得、終了、エラー通知、対応する固定刻み・Adaptive CFL・連成機能を明確化する。
- [ ] M0.5-3: RHI Capability、Shader対応、容量、必要な連成機能に基づく初期選択を実装する。既存CPU経路を既定として維持し、GPU/Autoを明示的に選択可能にする。
- [ ] M0.5-4: GPUSPHFallbackの固定刻み区間確定・再計算を再利用する。失敗時に二重Stepや時刻のずれが起きないことを保証する。
- [ ] M0.5-5: CPU→GPU Upload、GPU→CPU Readbackと状態移行を設計する。粒子ID・位置・速度・密度・圧力・設定・時刻・連成状態の必要項目を確認し、固定Step境界でのみ切り替える。転送失敗時は元の確定状態を保持する。
- [ ] M0.5-6: 固定Stepの双方向切り替えを検証し、Adaptive CFLの復旧は別途検証後に有効化する。GPU常駐経路では毎Stepの全量Readbackを要求しない。復旧用Checkpointと描画用Bufferの責務を分離する。
- [ ] M0.5-7: CPU/GPUの総時間（転送・同期・描画・連成を含む）を比較し、Autoの負荷ベース選択基準を策定する。頻繁な切り替えを避けるヒステリシス・最小継続時間を検討し、実測前に閾値を固定しない。
- [ ] M0.5-8: CPU強制、GPU強制、Auto、GPU非対応、容量超過、Dispatch/Readback失敗、双方向切り替えの回帰テストを追加する。

完了条件: 同じSPH初期条件・対応機能でCPU/GPUを明示選択でき、AutoのFallback理由を取得できる。状態と物理時刻を失わず安全に切り替えられ、未対応機能は明示的に拒否または互換Backendへ移行する。

### M0.6 — FluidWorld・Scene・EditorへのGPU統合

- [ ] M0.6-1: SPHの実行管理をデモ固有のLayerから再利用可能なSimulation Participantへ分離する。PhysicsSimulationWorld / FluidWorldの既存実行順序を維持する。
- [ ] M0.6-2: Sceneの流体設定・生成・破棄経路を整理し、CPU/GPU/Autoを設定できるようにする。既存Sceneの互換性を保ち、設定の保存・読み込みとPlay/Stop、Scene切り替えを検証する。
- [ ] M0.6-3: EditorにSolver種類と実行モードを別々に表示し、実際のBackend・Fallback理由・対応機能・粒子数・計測値を確認可能にする。GPUGridFluidは独立Solverとして登録し、同等CPU実装がない限りCPU SPHへ自動切り替えしない。
- [ ] M0.6-4: Shader読み込み・Pipeline準備をデモから通常実行でも利用できる経路へ移す。RHIとAsset管理の既存責務に従い、Backend別Shader対応・欠損時の診断を整備する。
- [ ] M0.6-5: GPU粒子Bufferを通常の描画経路から参照し、Compute→Graphicsの同期、Resource寿命、Scene終了時の解放を保証する。詳細な同期最適化はM3で行う。
- [ ] M0.6-6: Collider/RigidBody/Thermal連成のCPU/GPU対応表を作成する。未対応の連成を黙って省略しない。CPU側の粒子BindingをGPUへそのまま適用せず、必要な転送と反作用を設計する。
- [ ] M0.6-7: Dense/Sparse SDFの生成・更新・公開済みSnapshot・衝突利用を整理し、Sceneデバッグ表示の有無に物理演算が依存しない構造を検討する。既存RHI SDFロードマップと重複実装しない。
- [ ] M0.6-8: 通常起動からScene/EditorでCPU SPH、GPU SPH、GPU Grid Fluidを利用する統合テストを追加し、既存CLIデモ・検証経路も維持する。

通常起動の `Fluid` メニューでは Solver と実行モードを個別に指定する。設定は SceneGame のローカル設定ファイルに保存する。既定はCPU SPHで、Collider／RigidBody連成を有効にする。GPUを使う場合は、この連成の要求を明示的に解除する。GPUパスでの常駐描画はOpenGLを対象とする。

| Solver / Backend | 境界 | Scene Collider / RigidBody | Thermal |
|---|---|---|---|
| CPU SPH | SolverのBox境界 | FluidWorldが計算済み粒子を参照して補正と反作用を適用 | Scene連成未接続 |
| GPU SPH | SolverのBox境界 | 未対応。要求時はAutoでCPUを選択し、GPU指定では理由を表示 | 未対応 |
| GPU Grid Fluid | GPUのDense SDFと格子外周 | SceneのCollider／RigidBodyとの反作用は未対応 | 既存の速度Snapshot連成を専用検証で確認。通常Sceneでは未接続 |

通常SceneのGrid Fluidは準備時にDense SDFを生成し、同じCompute経路で読み取り可能になったTextureをSolverと共有する。Sparse SDFの既存デバッグ生成・公開経路は独立しており、デバッグ表示の状態によって流体側のSDF生成は変化しない。動的なSparse SDFを物理境界へ渡す場合は、生成中のTextureと公開済みSnapshotを分け、Compute完了を確認した世代だけを採用する。

完了条件: 専用起動引数なしで通常のScene/Editorから対応するGPU流体を利用でき、実行モードとSolver種類を独立して選択できる。Fixed Step、描画、Scene寿命、設定保存、対応する連成の回帰テストが通る。未対応Backend・機能は明示される。

## 5. M1 — GPU SPH近傍探索

- [ ] M1-1: Linked Cell方式のBuildとDensity/Forceの走査コスト、Atomic競合を分析する。
- [ ] M1-2: Compact Cell Listを試作する。Cell ID → Count → Exclusive Prefix Sum → Scatter → Cell Range Traversal。
- [ ] M1-3: 既存方式と同一の近傍集合になることを検証する。空セル、境界、過密セル、容量超過を含める。
- [ ] M1-4: 粒子インデックスのみの連続化と、粒子状態自体のセル順並べ替えを別々に比較する。元IDとの対応を保持する。
- [ ] M1-5: AoS / SoA / AoSoAの比較。必要な属性だけを読み込める配置を検討する。
- [ ] M1-6: Density/Force間の近傍再利用を検討する。近傍リストの追加メモリと構築コストを含めて評価する。
- [ ] M1-7: 最適方式を正式採用し、小規模で有利ならLinked Cellも維持する。

完了条件: Scan・Scatterを含む総GPU時間が改善し、近傍集合と物理精度が基準を満たす。セル幅変更時は探索範囲も対応させる。

### M1の検証結果と採用方針

固定ステップの `GPUSPH::Neighborhood` に、連続IDのみ、粒子状態のAoS、SoA、32粒子単位のAoSoAを追加した。Countの後、64セル単位で局所Prefixを作り、ブロックPrefixを足してScatter先を決める。粒子状態の並べ替えは近傍読み取り用コピーに限り、積分・Readback・描画では元の粒子ID順を使う。セル幅と探索範囲は既存方式と同じ。

RTX 3080、OpenGL 4.3、NVIDIA 610.60、Release x64で各方式・ケース30ステップを3回計測した。表は各回で求めた中央値・p95の中央値（ms）。Clear／Count／Scan／Scatter／Density／Force／Integrateを含む。計測区間は初期配置を保つため重力・圧力剛性を0にし、カウンターとReadbackは区間外で実施した。

| ケース | Linked Cell | 連続ID | 状態AoS | 状態SoA | 状態AoSoA |
|---|---:|---:|---:|---:|---:|
| 均一 5,120粒子 | 0.562 / 0.899 | 0.519 / 0.757 | 0.468 / 0.756 | 0.398 / 0.713 | 0.408 / 0.412 |
| 密集 513粒子 | 0.468 / 0.759 | 0.443 / 0.454 | 0.450 / 0.461 | 0.407 / 0.714 | 0.366 / 0.376 |
| 疎 64粒子 | 0.037 / 0.037 | 0.047 / 0.049 | 0.048 / 0.049 | 0.047 / 0.048 | 0.047 / 0.048 |
| 境界付近 8粒子 | 0.031 / 0.032 | 0.042 / 0.043 | 0.043 / 0.044 | 0.043 / 0.043 | 0.043 / 0.043 |

- 均一ケースのパス別サンプルでは、Linked CellのBuildが0.006 ms、Densityが0.252 ms、Forceが0.300 ms。連続ID方式のScan＋Scatterは約0.016 msで、Densityが0.225 ms、Forceが0.274 msだった。513粒子が1セルへ集中するケースでもBuildは約0.006 msで、Dispatchの固定費を含むため、この比較からAtomic競合の寄与までは分離していない。
- 均一ケースの近傍バッファはLinked Cellが22,272 B、連続IDが25,884 B、状態並べ替え方式が189,724 B。均一・密集では中央値とp95の両方が改善したAoSoAを固定ステップの明示選択肢とする。追加メモリを抑える場合は連続IDを選べる。疎・小規模と既存呼び出しの既定はLinked Cellを維持し、自動切り替えのしきい値は設定しない。
- Densityの有効ペアをForceで共有する32bit IDリストは、自己ペアを含む上限側の見積もりで、行オフセット込み均一374,716 B、密集1,054,732 Bとなる。CountをDensityに統合しても、可変長の行を確定するScanと、IDを書き出すための追加走査または作業領域が必要になる。密集ケースは候補と有効ペアが同数で、共有しても除外できる候補がない。今回はリスト共有を見送り、構築のGPU時間は未計測。
- 4ケースで全セルの元ID集合と候補・有効ペア数が一致し、M0-5の位置・速度・密度・圧力・力・運動量・境界基準を満たした。制限したストレージ容量ではPrepareで拒否する。Adaptive Frameの近傍探索はLinked Cellを使う。

再計測は `RAVEN_SPH_COMPACT_BENCHMARK=1` を設定し、`Root.exe --test-gpu-sph` を実行する。

## 6. M2 — Compute Shader最適化

- [ ] M2-1: Workgroup Size 64 / 128 / 256をパス別に比較する。CFL共有配列・Reduction・C++側GroupCountも同時に整合させる。
- [ ] M2-2: Occupancy、Register Pressure、メモリ帯域、分岐効率を調査する。
- [ ] M2-3: Density/Forceの重複計算、sqrt、除算、Kernel定数を見直す。
- [ ] M2-4: Shared Memoryによる近傍データ再利用を試験する。
- [ ] M2-5: CFL ReductionのAtomic競合を計測し、必要なら階層Reductionを比較する。
- [ ] M2-6: Adaptive Stepで残り時間がなくなった後のDispatch負荷を計測し、RHIが対応する場合にIndirect Dispatch等を検討する。

完了条件: 総GPU時間が改善し、数値誤差・安定性が許容範囲内。Density→Forceの全粒子依存を壊す単純なDispatch統合は行わない。

## 7. M3 — GPU Resident・同期最適化

- [ ] M3-1: 正常系の粒子描画をGPU Buffer直接参照に統一し、不要なReadbackを排除する。
- [ ] M3-2: Fallbackの確定済みSnapshotと通常描画経路を分離する。Checkpoint以降の再実行と状態復旧を保証する。
- [ ] M3-3: Readbackの非同期化、世代管理、必要に応じたRing Bufferを検討する。
- [ ] M3-4: Compute→Compute / Graphics / Readbackの依存を整理し、不要なBarrierを削減する。必要な可視性・所有権遷移は維持する。
- [ ] M3-5: Prepare時のPipeline・Buffer生成頻度を計測し、必要に応じて再利用・容量管理を追加する。
- [ ] M3-6: OpenGL / Vulkan / DX12の対応能力を確認し、未対応機能にはFallbackを用意する。

完了条件: 通常描画フレームの粒子全量Readbackが不要で、障害復旧・連成に必要な同期は維持される。

## 8. M4 — Grid Fluid・SDF最適化

- [ ] M4-1: Grid更新、粒子更新、SDF Sample/Gradientのコストを分離する。
- [ ] M4-2: SDF勾配の事前計算・キャッシュと現行差分計算を比較する。メモリ増加も評価する。
- [ ] M4-3: 3D Gridのアクセス局所性、Buffer/Image配置、Workgroup形状を比較する。
- [ ] M4-4: 粒子移動分割回数の分布を計測し、境界貫通を増やさず最適化する。
- [ ] M4-5: 静的SDF再利用と動的更新範囲の限定を検討する。Dense/Sparse SDFの選択は既存RHI SDF計画と整合させる。
- [ ] M4-6: Grid Thermal等の連成で必要な速度Readbackの頻度と遅延許容範囲を評価する。

完了条件: 同じ解像度・粒子数・物理時間でGPU時間を短縮し、境界処理と数値安定性を維持する。

## 9. M5 — 大規模化・品質向上

- [ ] M5-1: 64K–128K粒子で容量・長時間安定性・メモリ使用量を検証する。
- [ ] M5-2: GPU負荷に応じた品質設定、描画LOD、必要ならGPU Cullingを検討する。
- [ ] M5-3: SPHの密度誤差・圧力安定性を評価し、DFSPH / PBFの追加を別Solverとして検討する。
- [ ] M5-4: Grid Fluidの非圧縮性が必要な場合、Divergence → Pressure Solve → Projectionを別機能として設計する。
- [ ] M5-5: RigidBodyとの双方向連成、境界条件、Thermal連成を拡張する。力・運動量の保存を検証する。

完了条件: 目標規模で安定動作し、用途ごとのSolver選択と性能・品質のトレードオフが明確になる。

## 10. ベンチマーク基準

以下は実測値ではなく、M0後にGPU機種・近傍数・Substep数に応じて改訂する暫定目標。GPU SPHの固定1 Stepを想定し、描画・Readbackを別計測する。

| 粒子数 | 暫定GPU時間目標 |
|---:|---:|
| 1,024 | 0.5 ms以下 |
| 4,096 | 1 ms以下 |
| 16,384 | 2 ms以下 |
| 65,536 | 5 ms以下 |
| 131,072 | 10 ms以下 |

Grid Fluidは32³ / 64³ / 128³を比較候補とし、粒子数を独立に変える。ウォームアップ後に複数回計測し、中央値・p95・ピークVRAM・CPU待機時間を記録する。Adaptive Frameは同一の進行物理時間で比較する。

採用判定: 改善が計測ノイズを超え、代表ケースの総時間が短縮し、回帰テストに合格すること。小規模・過密ケースの悪化も記録する。

## 11. 設計・既存ロードマップとの関係

- CPU `SPHSolver` は参照実装およびFallbackとして維持する。CPU向けSoA・SIMD最適化とGPU最適化を混同しない。
- `RHICompute` の既存抽象化を利用し、GPU Timestamp・Buffer Pool等の汎用機構は必要性を確認してRHI側へ配置する。
- GPU SPHとGPU Grid Fluidを無理に統合しない。PhysicsExecutionModeの概念は将来SoftBody / Cloth / RigidBodyへ展開可能だが、Solverインターフェースの強制共通化は行わない。
- 将来の追加候補: `Physics/Fluid/GPU/FluidGPUGrid.h`, `FluidGPUStatistics.h`, `Debug/FluidGPUBenchmark.cpp`, `Assets/Shaders/Fluid/SPHCellCount.comp`, `SPHPrefixSum.comp`, `SPHParticleScatter.comp`。名称・配置は提案であり、既存ファイルではない。
- 新規Shaderを追加する場合は既存ビルド・Backend別Shader生成・テスト経路との整合を確認する。

## 12. 次の実装単位

**M0-1: GPU SPHパス別プロファイリング**

既存Dispatch経路にオプトインの計測を追加する。通常実行への影響を最小化し、非同期Timestamp取得、パス別集計、固定StepとAdaptive Frameの区別を実装する。Debug/Releaseのビルドと既存GPUテストを確認し、結果を記録してからM0.5、M0.6を進め、M1以降の優先順位を確定する。

Buildが重い場合はCompact Cell List、Density/Forceが重い場合は局所性と近傍走査、CFLが重い場合はReduction、GPU時間に比べフレーム時間が長い場合は同期・Readbackを優先する。

## 13. 参照ソース

- [main.cpp（起動引数）](https://github.com/kou42/Raven/blob/a2ac787eb93d7f4725c88db6e5ad75acd5e6cd67/Root/Root/main.cpp#L121-L132)
- [RunGPUGridFluidDemo.cpp](https://github.com/kou42/Raven/blob/a2ac787eb93d7f4725c88db6e5ad75acd5e6cd67/Root/Root/Raven/Physics/Fluid/Debug/RunGPUGridFluidDemo.cpp)
- [GPUSPHFallback.cpp](https://github.com/kou42/Raven/blob/a2ac787eb93d7f4725c88db6e5ad75acd5e6cd67/Root/Root/Raven/Physics/Fluid/GPUSPHFallback.cpp)
- [SceneGame.cpp](https://github.com/kou42/Raven/blob/a2ac787eb93d7f4725c88db6e5ad75acd5e6cd67/Root/Root/Raven/Scene/SceneGame.cpp)

- [Physics/Fluid](https://github.com/kou42/Raven/tree/291284bea25b8fb97080ef955121cbef31c6c70d/Root/Root/Raven/Physics/Fluid)
- [Assets/Shaders](https://github.com/kou42/Raven/tree/291284bea25b8fb97080ef955121cbef31c6c70d/Root/Root/Raven/Assets/Shaders)
- [CPU SPH Optimization Roadmap](https://github.com/kou42/Raven/blob/291284bea25b8fb97080ef955121cbef31c6c70d/roadmap/new/Raven_SPH_Optimization_Roadmap.md)
- [RHI Compute SDF Roadmap](https://github.com/kou42/Raven/blob/291284bea25b8fb97080ef955121cbef31c6c70d/roadmap/proceed/RHI_COMPUTE_SDF_ROADMAP.md)

既存ロードマップとの詳細な重複確認、全Backendでの動作確認、実機性能測定は今後の作業とする。今回の更新はロードマップのみ。実装・ビルド・GPU実機検証は未実施。
