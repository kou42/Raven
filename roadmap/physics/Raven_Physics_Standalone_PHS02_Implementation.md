---
schema_version: 1
id: raven-physics-standalone-phs02-implementation
title: "Raven Physics Standalone — PHS02 CPU実行・メモリ・計測の任意化"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "PHS01の製品33 cppのうちJobs/GraphとHeapAllocatorを独立に選択可能にし、SPH/SoftBodyの実行と計測境界を整備する。"
status_evidence: "Linux GCC 14.2 Debug/Release × Jobs/Serial 各6 CTest＋外部Consumer、混合2構成whole-archive、実依存監査、JobGraph/JobSystem回帰成功。Windows CI・実機性能/全体回帰未確認。"
tags: [physics, standalone, cpu, jobs, allocator, diagnostics]
---

# PHS02 — CPU Execution / Allocator / Diagnostics の任意化

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [master bfb8ef7c](https://github.com/kou42/Raven/commit/bfb8ef7c3064909878ddc464466ac8025b1d7494)、[#682](https://github.com/kou42/Raven/pull/682) マージ後。2027-01-01 JST、ユーザーからPHS02着手の明示的依頼を受領。
- PHS01の製品範囲は保持し、SPH/SoftBodyの実装は回帰専用ターゲットでコンパイル・リンクする。PHS03以降や57 cppへの拡張、install/export、GPU支援は今回の対象外。

## 1. 選択できる構成

| CMakeオプション | 既定 | OFF時 |
| --- | --- | --- |
| RAVEN_BUILD_PHYSICS_STANDALONE | OFF | 既存Root.slnへの変更なし |
| RAVEN_PHYSICS_ENABLE_JOBS | ON | Jobs/Graphの7 cppおよびThreads packageへの製品依存を取り除く |
| RAVEN_PHYSICS_USE_RAVEN_HEAP | ON | HeapAllocator.cppを除外し、SparseTileGridの索引を標準アロケータへ |
| RAVEN_PHYSICS_BUILD_TESTS | OFF | テスト専用Domain/Diagnostics/FrameAllocatorはビルドしない |

| Jobs | Heap | 製品cpp数 | 用途 |
| --- | --- | ---: | --- |
| ON | ON | 33 | PHS01互換、既存のJobs経路とHeap |
| ON | OFF | 32 | 並列実行と標準索引確保 |
| OFF | ON | 26 | Serial/SIMDとRaven Heap |
| OFF | OFF | 25 | 標準ライブラリ中心の最小CPU |

```sh
cmake -S . -B build/physics-minimal -DRAVEN_BUILD_PHYSICS_STANDALONE=ON -DRAVEN_PHYSICS_ENABLE_JOBS=OFF -DRAVEN_PHYSICS_USE_RAVEN_HEAP=OFF
cmake --build build/physics-minimal --config Release
```

利用側は引き続き `target_link_libraries(app PRIVATE Raven::PhysicsCPU)`。別ConsumerでもこれらのCMakeオプションを渡す。 `PhysicsBuildConfig.h` の既定値は従来のMSBuild/手動ソースビルド互換のためすべて1。CMake製品archiveは計測を0にし、利用側へ同じ定義をPUBLIC伝播する。異なる定義の翻訳単位やarchiveを同一プログラム内へ混在させない。オプションの組み合わせを切り替える場合は独立build directoryを使う。

## 2. 実行契約

- `CpuDotProduct` のSerial/SIMD/Jobs/JobGraphを維持。 `IsCpuExecutionModeAvailable` でビルド・CPUの利用可否を問い合わせる。x64の既存SSE2 SIMDを維持し、その他のCPUはSerial fallback。未対応のJobs要求、nullプール、同一プールのWorkerからの同期再入はSerialへ戻す。停止したプールの受付拒否も既存のSerial fallback。入力spanは同期呼び出し中だけ借用し、Workspaceは同時共有しない。
- SPHに `ExecutionBackend::Serial` を末尾に追加（既存enum値を保持）。Jobsなし・null・同一プールworkerからの呼出しはSerialへ戻す。Jobs/JobGraphの範囲分割とエラー時の投入済み処理待機は維持。別Solver・別粒子配列の同時処理を試験し、同一Solverの並列呼出しは保証しない。範囲単位の既存実行を活用し、粒子/セルごとの仮想呼出しは追加しない。
- LinearSolverは既存 `CpuExecution` と `DotProduct` を利用するため数値アルゴリズム変更なし。縮約順の差を許容する。長さ不一致はNaN、空は0、非有限値は既存演算規約に従う。

## 3. メモリ・計測契約

- FlatHashMapの既存Allocator参照コンストラクタを維持し、標準 `std::allocator<Slot>` も選択可能。SparseTileGrid既定索引はビルド設定に従う。追加のCreate overloadで `std::shared_ptr<Allocator>` を注入でき、nullptrは標準確保。Gridのコピーはデータと索引領域が独立。注入先だけ共有所有し、Map破棄後まで保持する。生存中のResetは禁止、共有Allocatorを同時変更する際の同期は呼出側責任。失敗時の既存Grid状態ロールバックを維持する。索引bytesは当該Mapのslot領域であり、共有Allocator全体の使用量ではない。タイル本体のvectorは従来どおり標準確保。
- SoftBodySolver: Heap/FrameAllocator選択を既存設定で維持。Heap設定を渡す新constructorではArenaを確保しない。切替時は前Step統計を提出・Reset後にArenaを解放/確保する。FrameはSolver所有、コピーごとに独立Arena、Step-local container終了前のReset禁止。可変GetSettingsによる既存経路は統合Step開始時に反映する。
- `PhysicsMeasurement.h` でSPH/FluidSpatialHashGrid、SoftBodySolver/IntegratedStep/VolumeStep、三角形Hash/TemporaryCandidateOutputおよびSolverTemporaryAllocationCounterの計測を集約。既存エンジンではScope、Counter名、Category、Frame IDを保つ。独立構成では実体・サービス初期化を要求しないNo-op。計測の有無はビルド単位で、World単位のRuntime切替ではない。測定時刻・カウンタ等の診断値は状態同等性の対象外。
- MSBuildの従来のsource ownershipを維持し、新規ヘッダーをItems.props、filters、structure.txtに追加。製品archiveは33/25の範囲のまま。SoftBody/Fluid以外のDomainの診断接続整理は後続の対象であり、全Physicsの完全な独立化を意味しない。

## 4. 検証

Debian 13 x86-64 / GCC 14.2.0 / CMake 4.5.2。固定基準SHAから取得・blob照合した部分checkout相当、変更後ソースで構成・コンパイル・実行。CIでは完全checkoutを使う。

| 構成 | Root CTest | 別Consumer | ヘッダー | 実依存数 | archive bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug | 6/6 | 1/1 | 21/21 | 130 | 15,746,366 |
| Jobs/Heap Release | 6/6 | 1/1 | 21/21 | 130 | 488,996 |
| Serial/標準 Debug | 6/6 | 1/1 | 21/21 | 102 | 8,149,916 |
| Serial/標準 Release | 6/6 | 1/1 | 21/21 | 102 | 268,802 |

混合構成（ON/OFF・OFF/ON）のRelease whole-archive試験も各1/1成功。標準構成はJobs/Graphのヘッダー・実体、HeapAllocatorのヘッダー・実体、Scene/RHI/Graphics/Diagnostics実体なし。ELF NEEDEDは全4構成で標準C++/C/math/GCC runtimeのみ。既存PHS01 manifestのMSBuild所有と一致。Root CTest 24/24＋別Consumer 4/4＋混合2/2。

追加検証:
- 65,536要素の非整列/重複span、空、NaN/Inf、長さ不一致、停止済みpool、2 Workerを同時に占有した同一pool再入のJobs/JobGraph結果。
- SPH 2,048粒子のSerial/Jobs/JobGraph・null・2 Worker再入・独立状態の比較（有限、相対許容1e-5）。
- 独自Allocator初期確保失敗、成長失敗時の既存値・active数、Copy/Move/lifetime/解放、Heap/FrameのStep-local統計。
- SoftBody 4×4 ClothのHeap/Frame両経路2 Stepの位置一致、Arenaを持たないHeap設定、Copyの独立Arena、Assignmentと可変設定でのArena解放。
- 計測あり専用実行ファイルで実際のCPUProfilerおよびDiagnosticSessionを使い、SPH計測有効/無効の位置・速度・力・密度・圧力完全一致、既存ParticleCountカウンタを両サービスで確認。No-op構成のDomain回帰にはDiagnostics実体をリンクしない。
- 既存 JobGraphTests DG01–DG09 / OPT01–OPT02、JobSystemTests JS01–JS08 PASS（Linux、既存の障害注入macro・試験専用JobGroup/Profile等を追加リンク）。全Root.sln実行と等価ではない。既存計測ありのSPH/SoftBody変更翻訳単位はGCCで構文コンパイル成功。

再現: `python scripts/test-physics-standalone.py --backend jobs --configuration both --output <checkout外の新規ディレクトリ>`、`--backend serial`、オプション混合時の `--backend jobs-std` / `--backend serial-heap`。CIはWindows/Linux×Debug/Release×jobs/serialの8ジョブに拡張。テスト専用にThreads/Diagnosticsを利用する構成があっても製品archiveの監査と混同しない。

### 4.1 固定入力の参考性能（Linux Release）

同じGCC/CMake Release設定のPHS01 archiveとPHS02のJobs/Heap archive、1,048,576 doubles×2、各要素1.25/2.0、4 workers、10 warmup＋41回中央値を交互3セット測定。3セットの中央値（µs）は次のとおり。全結果2,621,440で一致。

| Mode | PHS01 | PHS02 |
| --- | ---: | ---: |
| Serial | 2422.591 | 2329.822 |
| SIMD | 507.501 | 550.215 |
| Jobs | 370.696 | 317.737 |
| JobGraph | 323.825 | 323.194 |

共有環境・他のビルドの並行実行あり。SIMD中央値は約8%増、JobGraph旧測定の一部は大きなばらつき。最適化の優劣や性能閾値合格は主張しない。Sparse/SoftBody allocatorの失敗・所有・bytesは上記の機能試験、全Domainの固定入力性能と割当数のベースラインは別途安定環境で測定が必要。ASan/UBSan、非x64、Clangも今回未検証。

## 5. 残りのゲート

- PHS02 PR CI: Windows MSVC x64の新2構成、既存Root.sln、独立CPU CI、roadmap CIの結果待ち。全Physicsの独立化、外部配布、GPU/Scene統合、未検証の性能・例外条件は後続へ明記。現時点のverificationはpartialとし、マージはユーザーレビューに委ねる。
- PHS03はField/Grid/SDFのCPUデータとGPU型/資源の分離。開始には別途承認を得る。
