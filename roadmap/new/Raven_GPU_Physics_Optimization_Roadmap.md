# Raven GPU物理演算 最適化・開発ロードマップ

- 対象: [kou42/Raven](https://github.com/kou42/Raven)
- 調査基準: `291284bea25b8fb97080ef955121cbef31c6c70d`
- 作成日: 2026-11-28
- 状態: 計画案（GPU実機計測・実装・ビルド未実施）
- 対象ディレクトリ: `Root/Root/Raven/Physics/Fluid`, `Root/Root/Raven/Assets/Shaders`

## 1. 目的と方針

既存GPU SPHおよびGPU Grid Fluidの正確性を維持しながら、GPU実行時間、CPU待機時間、メモリ使用量を削減する。計測 → アルゴリズム → Shader → 同期 → Grid/SDF → 大規模化・品質向上の順で進める。各変更は独立して比較し、効果が確認できない最適化は正式採用しない。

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

## 3. 全体計画

| Milestone | 内容 | 概算 | 依存 |
|---|---|---|---|
| M0 | 計測・正確性基準 | 1–2週 | なし |
| M1 | SPH近傍探索 | 2–4週 | M0 |
| M2 | Compute Shader | 2–3週 | M1の比較結果 |
| M3 | GPU Resident・同期 | 2–3週 | M0、RHI能力確認 |
| M4 | Grid Fluid・SDF | 2–3週 | M0 |
| M5 | 大規模化・品質向上 | 3–5週 | M1–M4 |

合計12–20週は暫定見積もり。M0の結果によりM3/M4を前倒し可能。期間は確約ではない。

## 4. M0 — GPU計測・正確性基準

- [ ] M0-1: 既存 `RHIComputeTimestamp` を利用したパス別GPU計測。Clear、Build、Density、Force、Integrate、CFL各パス、Grid更新、粒子更新を対象とする。
- [ ] M0-2: CPU記録・Submit・Barrier・Readback待機・描画時間を区別して計測する。
- [ ] M0-3: 粒子数、候補近傍数、実近傍数、セル占有率、最大セル粒子数、Dispatch数、Substep数、転送バイト数を記録する。Counterの計測負荷も別途測る。
- [ ] M0-4: 固定seed、固定初期条件、均一・密集・疎な分布、境界付近のケースを用意する。
- [ ] M0-5: CPU SPHと位置・速度・密度・圧力・運動量を比較し、NaN/Inf、境界貫通、CFL制限を検証する。
- [ ] M0-6: GPU機種、Driver、Backend、Build構成、commit、設定、中央値・p95をCSV等に記録する。

完了条件: 同一条件で再現可能なベースラインを取得し、最も重い処理を特定する。Timestamp取得は非同期化し、計測による強制同期を避ける。

## 5. M1 — GPU SPH近傍探索

- [ ] M1-1: Linked Cell方式のBuildとDensity/Forceの走査コスト、Atomic競合を分析する。
- [ ] M1-2: Compact Cell Listを試作する。Cell ID → Count → Exclusive Prefix Sum → Scatter → Cell Range Traversal。
- [ ] M1-3: 既存方式と同一の近傍集合になることを検証する。空セル、境界、過密セル、容量超過を含める。
- [ ] M1-4: 粒子インデックスのみの連続化と、粒子状態自体のセル順並べ替えを別々に比較する。元IDとの対応を保持する。
- [ ] M1-5: AoS / SoA / AoSoAの比較。必要な属性だけを読み込める配置を検討する。
- [ ] M1-6: Density/Force間の近傍再利用を検討する。近傍リストの追加メモリと構築コストを含めて評価する。
- [ ] M1-7: 最適方式を正式採用し、小規模で有利ならLinked Cellも維持する。

完了条件: Scan・Scatterを含む総GPU時間が改善し、近傍集合と物理精度が基準を満たす。セル幅変更時は探索範囲も対応させる。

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
- GPU SPHとGPU Grid Fluidを無理に統合しない。
- 将来の追加候補: `Physics/Fluid/GPU/FluidGPUGrid.h`, `FluidGPUStatistics.h`, `Debug/FluidGPUBenchmark.cpp`, `Assets/Shaders/Fluid/SPHCellCount.comp`, `SPHPrefixSum.comp`, `SPHParticleScatter.comp`。名称・配置は提案であり、既存ファイルではない。
- 新規Shaderを追加する場合は既存ビルド・Backend別Shader生成・テスト経路との整合を確認する。

## 12. 次の実装単位

**M0-1: GPU SPHパス別プロファイリング**

既存Dispatch経路にオプトインの計測を追加する。通常実行への影響を最小化し、非同期Timestamp取得、パス別集計、固定StepとAdaptive Frameの区別を実装する。Debug/Releaseのビルドと既存GPUテストを確認し、結果を記録してからM1以降の優先順位を確定する。

Buildが重い場合はCompact Cell List、Density/Forceが重い場合は局所性と近傍走査、CFLが重い場合はReduction、GPU時間に比べフレーム時間が長い場合は同期・Readbackを優先する。

## 13. 参照ソース

- [Physics/Fluid](https://github.com/kou42/Raven/tree/291284bea25b8fb97080ef955121cbef31c6c70d/Root/Root/Raven/Physics/Fluid)
- [Assets/Shaders](https://github.com/kou42/Raven/tree/291284bea25b8fb97080ef955121cbef31c6c70d/Root/Root/Raven/Assets/Shaders)
- [CPU SPH Optimization Roadmap](https://github.com/kou42/Raven/blob/291284bea25b8fb97080ef955121cbef31c6c70d/roadmap/new/Raven_SPH_Optimization_Roadmap.md)
- [RHI Compute SDF Roadmap](https://github.com/kou42/Raven/blob/291284bea25b8fb97080ef955121cbef31c6c70d/roadmap/proceed/RHI_COMPUTE_SDF_ROADMAP.md)

既存ロードマップとの詳細な重複確認、全Backendでの動作確認、実機性能測定は今後の作業とする。本計画ではリポジトリを変更していない。
