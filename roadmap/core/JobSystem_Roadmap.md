# Raven JobSystem Roadmap

- 対象: `Root/Root/Raven/Core/Jobs/JobSystem.h` / `JobSystem.cpp`
- 作成日: 2026-11-29
- 状態: 設計提案（未実装・未計測）
- 方針: 正しさ → 利便性 → 実利用 → 計測 → 最適化

## 1. 目的

JobSystemをエンジン全体で再利用できるCPU並列処理基盤へ発展させる。Asset、Physics、SoftBody、Animation、CPU側Rendering処理を対象とし、Renderer / Window / SceneなどのMain Thread専用オブジェクトへの直接アクセスは禁止する。

## 2. 現状（確認済み）

- [x] Worker Thread Pool（既定は hardware_concurrency - 1、最低1本）
- [x] 共有FIFO Queue (`std::queue<std::function<void()>>`)
- [x] `Submit()` / `std::packaged_task` / `std::future`
- [x] Mutex / Condition Variableによる同期
- [x] ロック外でのJob実行
- [x] 登録済みJobを消化してjoinする終了処理
- [x] コピー禁止

確認元: [JobSystem.h](https://github.com/kou42/Raven/blob/master/Root/Root/Raven/Core/Jobs/JobSystem.h)（blob `897430b5ea1f58165e141318d6acb5f76c136d9d`）、[JobSystem.cpp](https://github.com/kou42/Raven/blob/master/Root/Root/Raven/Core/Jobs/JobSystem.cpp)（blob `d7921076e8d2cc4ae8ace43f21ec0dc35b3904d7`）。

## 3. 全体ロードマップ

| Stage | 内容 | 優先度 | 状態 |
|---|---|---|---|
| 0 | Basic Thread Pool | — | 実装済み |
| 1 | 安定性・テスト・計測基盤 | P0 | 未着手 |
| 2 | Job Group / Counter | P1 | 未着手 |
| 3 | ParallelFor | P1 | 未着手 |
| 4 | Physics / SoftBody / Animation適用 | P1 | 未調査・提案 |
| 5 | Job Dependency / Task Graph | P2 | 提案 |
| 6 | Work Stealing | P3 | 計測結果次第 |
| 7 | Memory Optimization | P3 | 計測結果次第 |
| 8 | Priority / Cancellation等 | P3 | 必要性次第 |

## Stage 1 — 安定性・計測基盤

- [ ] `<memory>` を明示的にincludeし、未使用includeを整理する。
- [ ] Worker生成途中で例外が発生した場合、停止通知・生成済みWorkerのjoinを行ってから再送出する。
- [ ] 停止時のSubmit拒否（現状は無効future）をAPI契約として明文化する。
- [ ] 所有スレッドからの終了処理、破棄と外部Submitの競合を禁止し、寿命管理を明文化する。
- [ ] Worker内で同一Poolのfutureをブロッキング待機することを禁止する。
- [ ] Submitted / Started / Completed / Failed / Rejected / Pending / Active Counterを追加する。Failedの計測はpackaged_taskが例外を内部保存することを考慮する。
- [ ] Queue待機時間・実行時間・最大Queue深度を計測する。計測自体の負荷を比較する。
- [ ] 単体テストとストレステストを追加する。

完了条件: 全Jobが一度だけ実行され、例外がfuture経由で伝達される。停止時に受付済みJobが完了する。Worker生成失敗時にterminateしない。Worker数1および複数で検証する。

## Stage 2 — Job Group / Counter

複数Jobを個別futureではなくグループ単位で同期する。

```cpp
// API案（未実装）
JobGroup group;
jobSystem.Submit(group, [] { /* CPU work */ });
jobSystem.Wait(group);
```

- [ ] Group共有状態、未完了Counter、完了通知を設計する。
- [ ] 登録失敗・Job例外でもCounterが正しく減少するようRAIIで管理する。
- [ ] Groupへの登録完了とWaitの契約を定義する（初期版は登録完了後にWait）。
- [ ] Groupの寿命、例外伝達方針、再利用条件を定義する。
- [ ] 初期版のWaitは外部スレッド専用とする。
- [ ] 必要ならWaitIdleを追加する。Queueが空でも実行中Jobが存在する点に注意する。

完了条件: 空Group、複数Job、例外、登録拒否、並行登録をテストし、早期復帰・永久待機・Counter underflowがないことを確認する。

## Stage 3 — ParallelFor

```cpp
// API案（未実装）：同期型、半開区間 [begin, end)
jobSystem.ParallelFor(0, particles.size(), 256,
    [&](std::size_t i) { IntegrateParticle(particles[i], dt); });
```

- [ ] 半開区間をgrainSize単位で分割し、Job Groupで完了を待つ。
- [ ] 空区間、端数、grainSize=0、不正区間、整数overflowを処理する。
- [ ] 小規模処理の直列Fast Pathを追加する。
- [ ] 例外時も登録済みJobの完了を待ってから呼び出し元へ伝達する。
- [ ] Workerからのネスト呼び出しは初期版では禁止または直列実行とする。
- [ ] 直列版と結果・処理時間を比較する。

完了条件: 全Indexを重複・欠落なく処理し、戻る時点で全Jobが完了している。Worker数・grainSizeを変えて検証する。

## Stage 4 — エンジンへの適用

実際の呼び出し箇所とデータ所有権を調査してから変更する。

| 順序 | 対象候補 | 注意事項 |
|---|---|---|
| 1 | Physics / SoftBodyの独立粒子積分 | 要素ごとの排他的書き込み |
| 2 | Broad / Narrow Phaseの独立候補判定 | Thread-local出力、決定的なマージ |
| 3 | Animationの独立キャラクター・Pose計算 | 親子Bone依存、共有Poseへの書き込み |
| 4 | AssetのCPU解析・Geometry生成 | Main Threadで結果反映・GPU生成 |
| 5 | CPU Culling等 | Sceneの安全なSnapshotを利用 |

- [ ] 各処理に直列フォールバックを残す。
- [ ] SoftBody Constraint Solverは同一粒子への書き込み競合があるため、Graph ColoringやJacobi方式などを別途検討する。既存Solverの意味を無断で変更しない。
- [ ] フレーム境界、固定Time Step、データ寿命を明確にする。
- [ ] 直列結果との差、数値誤差、再現性、フレーム時間を検証する。

完了条件: 少なくとも1つの実処理で正しさを維持し、代表的な負荷における性能を比較できること。

## Stage 5 — Job Dependency / Task Graph

```mermaid
graph TD
    A[Integration] --> B[Broad Phase]
    B --> C[Narrow Phase Batch A]
    B --> D[Narrow Phase Batch B]
    C --> E[Merge Contacts]
    D --> E
    E --> F[Solver]
```

- [ ] JobHandle、依存Counter、後続Jobリストを設計する。
- [ ] 依存がすべて解決したJobのみQueueへ登録する。
- [ ] DAGの循環検出、失敗伝播、キャンセル時の依存解決を定義する。
- [ ] GraphとJobの寿命・世代管理を定義する。
- [ ] Shutdown時に未実行依存Jobをどう扱うか定義する。

完了条件: Chain、Fan-out、Fan-in、Diamond、循環、例外をテストする。Workerが依存Jobをブロッキング待機しないこと。

## Stage 6 — Work Stealing（条件付き）

共有QueueのMutex競合が実測で支配的な場合に着手する。

- [ ] Worker Local Dequeと外部Submit用Global Queueを設計する。
- [ ] Local Job優先、他WorkerからのSteal、待機・起床方式を定義する。
- [ ] Starvation、公平性、終了時の全Queue消化を検証する。
- [ ] 初期版はロック付きDequeを検討し、Lock-free化は必要性が確認されてから行う。

完了条件: 共有Queue版と比較し、正しさを維持したうえで代表負荷の改善を確認する。改善がなければ採用を保留する。

## Stage 7 — Memory Optimization（条件付き）

- [ ] Job登録あたりのallocation回数・サイズ・時間を計測する。
- [ ] 結果不要Job向け軽量APIを検討する。
- [ ] Move-only callable、Small Buffer Optimization、Job Pool / Slab Allocatorを比較する。
- [ ] Alignment、破棄処理、Pool枯渇時の方針、スレッド安全性を検証する。
- [ ] 既存future APIとの互換性を維持する。

完了条件: allocation負荷の削減を実測し、リーク・二重破棄・寿命違反がないこと。

## Stage 8 — 追加機能（必要性次第）

- [ ] Job Priority（低優先度Jobの飢餓対策を含む）
- [ ] Cooperative Cancellation（実行中Jobの強制停止は行わない）
- [ ] Main ThreadへのCompletion Queue
- [ ] Profiler連携、Job名、Subsystem別統計
- [ ] Worker affinity / IO専用Pool（CPU Poolを長時間のIOで占有する場合）

## 4. 共通テスト・ベンチマーク計画

| 項目 | 条件・確認内容 |
|---|---|
| 正常実行 | 0 / 1 / 多数Job、戻り値void・値型・move-only型 |
| 並行登録 | 複数Producer、Worker数1 / 2 / 4 / 自動 |
| 例外 | Job内例外、登録失敗、Worker生成失敗 |
| 終了 | 空Queue、実行中Job、Pending Job、停止後の受付拒否 |
| 並列化 | Indexの重複・欠落、直列結果との比較 |
| 競合 | 利用可能な環境でThreadSanitizer等を使用 |
| 性能 | Job throughput、Queue待機時間、実行時間、allocation、Worker利用率 |
| フレーム | 同一Scene・同一設定で中央値 / p95 / p99を比較 |

ベンチマークではRelease Build、同一ハードウェア、Warm-up、複数回試行を基本とする。Job粒度とWorker数を変化させ、計測結果を保存する。性能目標の数値はベースライン測定後に決定する。

## 5. 実装運用ルール

- 1 Stageずつ小さな変更に分け、ビルド・テスト・レビュー後に次へ進む。
- JobSystemが保護するのは内部Queue等であり、Jobがアクセスする外部データの安全性は呼び出し側の責務とする。
- 同期点で保持するロックや参照の寿命を確認する。
- 高度な最適化は推測ではなくプロファイル結果を根拠に採用する。
- 各Stageの完了時に本ロードマップのチェック項目と計測結果を更新する。

## 6. 次回の着手項目

Stage 1を優先する。まず `<memory>` の明示、Worker生成失敗時の例外安全性、終了・待機契約の整理、基本テストを実施し、その後Counterを追加する。

## 7. 調査範囲・未確定事項

本資料は直前に取得したJobSystem.h/.cppの静的調査に基づく。エンジン全体の利用箇所、ビルド設定、テスト基盤、実測性能は未確認。Stage 1以降のAPI名、優先順位、適用順序は提案であり、既存実装や確定仕様ではない。本ロードマップの追加はドキュメント変更のみであり、JobSystemの実装変更は含まない。

## 8. JG00 設計記録（承認待ち）

基準は master 51707867f2e81f0b418a94fcad385fa51f0a94f7。以下は Raven_JobGraph_Refactoring_Roadmap.md の第4・5節を実装するための判断案。承認後は本節を旧Stage案より優先する。

### 既存契約とJG01

Core/Jobs/JobSystem.h の Submit は packaged_task を共有所有し、コピー可能なラッパーをFIFOに積む。受付判定は task 構築後に行う。JobSystem.cpp のデストラクタは同じ mutex で停止を通知し、Worker は停止かつ空になるまで処理し、所有者が全員を join する。

|入力・状況|維持する結果|
|---|---|
|void / 値|future<void> / future<invoke_result_t<Function>>。get で完了同期・値取得|
|move-only callable|右辺値で所有権を移し一度実行。停止時も構築で消費し得る|
|実行中の例外|get で再送出。Worker は次の仕事を続ける|
|停止後の受付|無効 future。valid を確認してから待機|
|構築・投入失敗|呼び出し元に例外を伝播。受付数は増やさない|

JG01では所有スレッドの Stop と破棄で共通の停止処理を使う。Running → Draining → Stopped。生存中の Stop と Submit の競合は mutex 内の投入成功を境に判定。停止通知後は受付を閉じ、ロック外で join してから Stopped を公開する。破棄前に外部呼び出しを終了させる。生成途中の例外でも生成済みWorkerを通知・joinして再送出する。テスト専用の生成境界で失敗位置を固定する。

WorkerLoop の入口と出口で thread_local の所属Poolを設定・解除。自Poolの停止、join、Group/Graph待機は禁止し、提供APIでは即時エラーとする。std::future の自Pool待機は呼び出し側の禁止事項。Pool間の循環待機も禁止。同期ParallelForの自Pool呼び出しは直列実行する。

### Graph契約

- JobGraphBuilder は名前とコピー可能な void() を所有する。AddJob は空の関数を拒否。AddDependency は所属・世代・範囲を検査し、自己辺と同方向の重複を拒否する。辺集合で重複を検査し、追加失敗時は集合と辺列を巻き戻す。
- Compile() && はBuilderを消費し、GraphのDAG検証で循環を拒否する。入次数、出隣接、rootsを構築する。Execute(CompiledJobGraph&&) は一回限りの入力を消費し、空Graphは受付成功時に即完了する。
- JobResult<T> は値または JobError の排他型とし、void は成功状態のみ。InvalidHandle、InvalidCallable、SelfDependency、DuplicateDependency、CycleDetected（GraphError詳細）、RejectedStopping、ResourceFailure、InvalidWorkerContext を区別する。公開操作は noexcept を保証しない。確保失敗は追加確保を要しない ResourceFailure とし、ユーザー型の構築例外は呼び出し元へ伝える。
- Executor はPoolを借用する。受付前にrunと頂点数分のReadyノード・伝播領域を確保。単一のPool mutexで受付、run保持、roots公開、取り出し、終端通知を直列化する。受付失敗時は実行ゼロ。通常FIFOとGraph Ready listが共に非空なら交互に取り出す。呼び出しとユーザー資源の破棄はロック外。
- Waiting → Ready → Running → Completed / Failed。先行の終端ごとに後続の残数を一度減らし、ゼロで全成功ならReady、失敗・SkippedがあればSkippedとして反復伝播する。独立枝は継続。Draining中も内部公開を続け、全run終端・両キュー空・activeゼロでWorkerを終了する。
- JobGraphRunHandle は共有状態を保持し、破棄しても待機・取消しない。Valid と IsReady は待機なし。外部の Wait は完了を同期し、GetSummary は完了後に集計を返す。RethrowIfFailed は待機後に失敗頂点の最小IDの例外を再送出する。無効handleや完了前の集計取得はエラーとする。完了済み状態はPool破棄後も参照できる。借用データは実行完了まで呼び出し側が保持する。

### 変更境界と検証

|段階|対象|
|---|---|
|JG01|Core/Jobs/JobSystem.h/.cpp/.inl、Tests/JobSystemSelfTests.h/.cpp、Root/Tests/JobSystemTests.cpp、scripts/test-windows-jobs.ps1、Foundation登録・filters、structure.txt、本計画書|
|JG02–03|JobsのGroup・Counter・ParallelForと独立試験|
|JG04–06|JobsのBuilder・Executor・RunHandle、Graph監査、登録、並行・停止試験|
|JG07|承認した利用先ごとに移行。候補は CpuDotProduct、SPHSolver、SceneTransitionController|
|JG08–09|Jobsの再利用・計測、測定で必要性を確認した最適化|

Root/Root/Raven.Foundation.Items.props と Raven.Foundation.vcxproj.filters の既存JobSystem.cpp登録に合わせる。GraphのGT00/GT05境界を維持し、scripts/audit-graph-includes.py は実際にGraphを参照するJobsファイル単位でFoundation所属を検査する。glTFのRuntime所属、逆依存禁止、単独ヘッダー検査を維持する。scripts/test-windows-graph.ps1 と独立したJobs入口でMSVC x64 Debug/ReleaseのJS01–04とFoundationビルドを実施する。

受付・開始・終端・拒否、pending・active・最大深度は同一ロックで取得。静止時に受付＝終端、pending＝active＝0を確認する。失敗数は外側のcatchで推定しない。ReleaseでCPU、OS、MSVC、Worker数、負荷、反復数を記録し、同一入力で計測有無を交互に比較する。steady_clock で受付から開始、開始から終端を測り中央値とp95を報告する。整数・実行回数は完全一致。浮動小数点は固定分割・固定集約順で比較し、順序変更時の絶対・相対許容差はJG07前に利用側責任者が参照値と物理単位に基づき承認する。

Application.h の宣言順でSceneTransitionControllerはJobSystemより先に破棄される。SceneTransitionController.cpp 157行のvalid条件と337行以降の投入、SPHSolver.cpp 984–1024行の借用とgetを確認した。JG01では独立試験で受付拒否後のLoading滞留と、Forceの例外時に残るWorkerの参照寿命を検証する。Densityの例外時の回収処理も比較する。再現した場合のみユーザーがJG01aの別PRで失敗遷移・全future回収の対象を承認する。

JG00の完了判定者はユーザー。上記の実行契約とJG01の対象・検証範囲を承認した時点で設計確定とする。
