# Raven JobSystem / JobGraph 改修ロードマップ

- 作成日: 2026-12-28 (JST)
- バージョン: 1.0 / レビュー用設計案（未承認・未着手）
- 基準: `kou42/Raven` / `master` / `51707867f2e81f0b418a94fcad385fa51f0a94f7`
- 対象: `Root/Root/Raven/Core/Jobs`、`Root/Root/Raven/Graph`、既存利用箇所、テスト・登録・監査
- 反映候補: `roadmap/core/JobSystem_Roadmap.md` の改訂（旧Stageの目的を保持する）
- 本書はレビュー用成果物であり、リポジトリの変更・コミット・PR・マージは実施していない。

## 1. 目的・対象範囲

既存のCPU Worker Poolとfuture APIを維持しつつ、JobGroup、ParallelFor、DAG（有向非巡回グラフ）による依存関係駆動型実行を段階的に導入する。Graph理論基盤（GT00〜GT05）を再利用し、アルゴリズムを重複実装しない。正しさ・寿命・失敗契約を先に確立し、実利用および計測の結果を見て最適化を判断する。

### 1.1 成功条件

- 既存 Submit(Function) の戻り値、例外、停止時の無効future、CPU限定契約を維持する。
- DAGの全先行Jobが正常完了して初めて後続Jobを実行する。
- 閉路は実行開始前に拒否し、部分実行を発生させない。
- Workerが依存Jobをブロッキング待機せず、1 Workerでも実行可能とする。
- 例外、受付拒否、終了、メモリ確保失敗で永久待機、二重実行、寿命切れ参照が生じない。
- Graph側の逆依存を発生させず、Foundationの既存構成を維持する。
- 代表処理での直列・既存Jobs方式との数値的等価性と性能を検証する。速度向上は事前保証しない。

### 1.2 対象外（初期版）

GPU Fence / Barrier、Render Graphの実行、Main Thread専用JobのWorker実行、IO専用Pool、動的DAG編集・Graph間依存、任意のJob戻り値型をGraphで統一管理する機構、Workerからの同期ネスト実行、実行中Jobの強制停止、lock-free queue、全エンジンの一括移行。これらは必要性が判明した場合に別計画とする。

## 2. 現状ベースライン（確認済み事実とリスク）

### 2.1 基礎実装

| 対象 | 現状 | 改修ポイント |
|---|---|---|
| Core/Jobs/JobSystem.h | Submit、packaged_task、shared_ptr、future、共有FIFO | include、受付契約、グループ・Graph受付、テンプレート分離 |
| Core/Jobs/JobSystem.cpp | Worker生成、mutex/CV、Queue pop、ロック外で実行、停止・join | 生成途中失敗、終了条件、Worker識別、受付済みGraphの継続 |
| Core/Jobs/Tests/JobSystemSelfTests.h/.cpp | 基本的戻り値、16 Job、2 Worker。assert検証 | Releaseで有効な独立テスト、異常系 |
| Graph/Core（7ファイル） | Types、Concept、Result、AdjacencySnapshot | 原則無変更、読み取り専用の構造を再利用 |
| Graph/Dependency（2ファイル） | TopologicalSort（Kahn法） | Compile時のDAG検証 |
| Graph/Traversal（4ファイル） | BFS、非再帰DFS | 依存診断用。通常スケジューラで毎回探索しない |
| Graph/Connectivity（2ファイル） | 無向ConnectedComponents | DAGへ直接適用不可、将来の弱連結診断 |
| Raven.Foundation.Items.props | JobsとGraphを同一Foundationに登録済み | 新規実装のみ登録、別プロジェクト不要 |
| scripts/audit-graph-includes.py | Graph依存、glTF adapter許可リスト、Runtime所属検証 | Job側の個別許可とFoundation所属の検査を追加 |

Worker生成途中で例外が発生した際、生成済みjoinable threadの破棄を安全に扱う処理が見当たらない。停止時にQueueが空ならWorkerは終了するため、未解決依存Jobを管理するには終了条件の追加が必要。同一Pool内のfuture待機はWorker枯渇時にデッドロックし得る。実測・障害再現は未実施であり、これらはコードレビュー上のリスクである。

### 2.2 実際の利用箇所と移行制約

| 現行パス（Raven/以下） | 用途・実装 | 移行時の制約 |
|---|---|---|
| Core/Application.h | m_JobSystem所有、GetJobSystem、SceneTransitionControllerより後に破棄 | 所有順維持、外部借用者を先に停止 |
| Physics/Numerical/Execution/CPU/CpuDotProduct.h/.cpp | Serial/SIMD/Jobs、部分和を投入順に縮約 | spanの寿命、固定縮約順、空・小規模直列、拒否時のdrain |
| Data/Serialization/ParallelDeserialize.h/.inl | Chunk分割・並列変換、候補出力、キャンセル、エラー集約、成功時swap | Chunk別書き込み、決定的エラー順、既存キャンセル/結果公開契約 |
| Physics/Fluid/SPHSolver.h/.cpp | StepでPool借用、Density/Forceの範囲実行、caller参加、future待機 | 近傍参照、全Density完了、重み付き範囲、Verlet/SoA/CFL、Profiler、直列fallback |
| Physics/Fluid/SceneFluidSimulation.h/.cpp | m_pJobSystemをCPU Stepへ渡す | GPU経路・既存選択を変更しない |
| Physics/Fluid/Debug/DamBreakScene.cpp、FluidSPHDemoLayer.cpp | ApplicationのPoolを供給 | デモ固有処理をFoundationに移さない |
| Scene/SceneTransitionController.h/.cpp | 非同期CPU準備、futureを非ブロッキングで確認、Main Thread finalize | Scene/GPU/Cacheの更新はApplication Thread、破棄前に準備完了待機 |
| Core/Jobs/Tests、Data/Tests、Physics/Tests | 既存JobSystemの利用・性能・結果テスト | API互換性の回帰対象 |

追加調査: SPHSolver.cpp の ComputeForcesUsingCurrentGrid は caller側計算や future.get() が例外の場合、他の有効futureを必ずdrainする経路が見当たらない。SceneTransitionController.cpp の BeginAsyncLoading 後に Submit が無効futureを返すと Loading から遷移できない可能性がある。JG01で外側の利用契約を確認・独立再現し、修正対象の承認を得る。両者は静的リスクであり発生頻度は未計測。

## 3. アーキテクチャと依存規約

```mermaid
flowchart TD
    A[CPU利用側] --> B[JobGraphBuilder]
    B --> C[CompiledJobGraph]
    B --> G[Graph: Snapshot / TopologicalSort]
    C --> E[JobGraphExecutor]
    E --> S[JobSystem]
    E --> R[JobGraphExecution: 実行ごとの状態]
    S --> W[Worker Pool]
    A --> S
```

矢印は利用・データ受け渡しを示す。実装依存は Jobs → Graph、Jobs → 標準ライブラリのみを基本とし、Graph → Jobs/Physics/Scene/Renderer は禁止。JobSystemの公開ヘッダにGraphの具体型を安易に公開せず、必要な接続はJobs内に限定する。Poolの内部スケジューラとExecutorは同じFoundation内に置き、循環includeは前方宣言やprivate実装で避ける。既存Graphの include audit の制約を削除してはならない。

| 型 | 責務 | 所有権・寿命 |
|---|---|---|
| JobSystem | Worker、Ready Queue、受付・停止、実行状態の同期 | Application等の所有者。runを完了まで登録 |
| JobGroup | 依存なしの複数Jobの完了・失敗契約 | shared state、登録後seal、Waitは外部専用 |
| JobGraphBuilder | Job/辺の登録、Compile | 単一スレッドによる構築。Compile成功で消費 |
| CompiledJobGraph | 検証済みDAG、初期入次数、roots、Callable・名前 | 初期はmove-only・一回限り。実行中は不変トポロジー |
| JobGraphExecution | Job状態、pending、failed predecessor、残数、例外 | run単位。PoolとRunHandleで共有。完了条件まで保有 |
| JobGraphExecutor | DAG受付・後続解放、run completion | Poolへの非所有参照。所有者より先に破棄 |
| JobGraphNodeHandle | Builder内の頂点の外部識別 | graph token/世代/index。別Builderへ使用不可 |
| JobGraphRunHandle | 実行の観測・待機・例外取得 | run stateを保持。デストラクタは待たない |

構造を不変にし、実行状態を分離する。JG08でトポロジーと実行ごとのCallable/contextをさらに分離し、安全な再実行を許可する。初期は単発Graphなので、Callableの並行再利用・参照キャプチャの再バインドを許さない。

### 3.1 既存Graph API再利用表

| API | 再利用方法 | 注意 |
|---|---|---|
| graph::VertexIndex = size_t | 密なindexとして内部利用 | 公開Handleと区別。変換はJobs側 |
| graph::GraphDirection::Directed | predecessor -> successor | 無向Graphは不可 |
| graph::AdjacencyView | 必要に応じ静的concept適合テスト | viewは借用・同期解析用。実行中に借用のまま持たない |
| graph::AdjacencySnapshot::CreateFromEdges | 所有する不変隣接構造 | 参照/検証用の既存型をMVPで再利用。製品CSR化は計測後 |
| graph::TopologicalSort | 構築時に全頂点を検証 | m_InDegreeはソートで消費される。初期pendingを別に計算 |
| graph::GraphResult / GraphError | Graph構築失敗の詳細 | Jobs受付・実行エラーと区別 |
| BFS/DFS | 診断、影響範囲の探索 | hot pathの失敗伝播は反復的な辺走査で行う |
| ConnectedComponents | 無向化した診断ビュー等（将来） | 有向DAGに直接適用しない |
| SCC、彩色、Critical Path | 将来の汎用Graph拡張候補 | 現時点では未実装。別承認で追加 |

## 4. JobGraph API・契約案（JG00で確定、コード未実装）

以下は設計指示用の宣言例。C++23を前提とするが、対象の実ビルド標準・ツールチェーンをJG00で確認する。依存関係を公開ヘッダに持たせる範囲やResult型の実装方式は既存規約と照合する。

```cpp
struct JobGraphNodeHandle
{
    std::uint64_t m_GraphId;
    std::uint64_t m_Generation;
    std::size_t m_Index;
};

// JobResult<T> は名前付きの値またはJobErrorを表す提案型。
// GraphErrorを保持する場合はJobs側の境界で変換する。
class JobGraphBuilder
{
public:
    template<typename TFunction>
    JobResult<JobGraphNodeHandle> AddJob(
        std::string_view name, TFunction&& function);

    JobResult<void> AddDependency(
        JobGraphNodeHandle predecessor,
        JobGraphNodeHandle successor);

    JobResult<CompiledJobGraph> Compile() &&;
};

class JobGraphExecutor
{
public:
    explicit JobGraphExecutor(JobSystem& jobs);
    JobResult<JobGraphRunHandle> Execute(CompiledJobGraph&& graph);
};
```

- 初期Callable: void()、所有するコピー可能なcallable（std::function<void()>相当）をサポート。move-only Callableは既存Submitでは維持し、Graph側の最適化段階で別途評価する。
- Builder: コピー禁止。Handleの所属・世代を検査する。名前はコピーして所有する。範囲・自己辺・重複辺を拒否。重複辺はGraph一般の並行辺契約と異なるJobs固有仕様である。
- Compile: 全入力検証、Directed snapshot、TopologicalSort、入次数とrootsの生成。成功後にBuilderを消費し、旧Handleは新Builderで利用不可。失敗時にJobを実行しない。失敗後のBuilder再利用を保証しない（消費API）。
- Execute: 受付成功時はGraph全体をPoolが所有し、失敗時はJobを一つも公開せず、明示的エラーを返す。初期は一回限り。受付失敗後の移動元再実行は保証しない。
- RunHandle: Valid/IsReady/Wait/GetSummary/RethrowIfFailed等。WaitとRethrowIfFailedは外部スレッド専用とし、完了後に結果を読めるよう同期する。IsReadyは非ブロッキング。Handle破棄による勝手な取消・ブロックは行わない。
- Graph空入力: 正常な0件のrun、即時完了。ただし停止時の受付拒否規約は通常runと整合する。
- JobResult: InvalidHandle、DuplicateDependency、InvalidCallable、SelfDependency、CycleDetected（GraphError詳細付き）、RejectedStopping、ResourceFailure等を区別。失敗時の診断詳細・noexceptの可否をJG00で確定する。失敗時に値を使えない設計。
- メモリ確保失敗: 静的構築中は既存Graphと同じく bad_alloc 等の伝播を許容。受付前の確保失敗はジョブ非公開のまま ResourceFailure または明文化された例外を返す。Worker完了経路では後述の事前確保契約を守る。

## 5. Scheduler・終了・並行安全性の詳細契約

### 5.1 Compileと実行

1. 頂点列の全Job/名前/Callableを確定。
2. 辺リストの検証・重複拒否。Builderでの重複判定は membership index 等を用いて期待O(1)を候補とする。最終ソートで拒否する方式を採るならO(E log E)を計測・明示する。
3. AdjacencySnapshot::CreateFromEdges(Directed, V, edges)。
4. TopologicalSortの成功を確認（CycleDetectedでは部分順序を成功扱いしない）。
5. 出隣接を再走査し、初期入次数、初期rootsを生成。頂点と辺の走査はO(V+E)（重複判定等を除く）。
6. Executeでrun状態・JobごとのReadyノード・伝播用作業領域を事前確保し、Pool受付ロックを取得。
7. Runningのみ新規Graphを受付。受付単位で全runを登録してから初期rootsを公開。停止競合時は全体を拒否する。
8. WorkerはReadyを取り出しRunningへ遷移、user callableをロック外で実行。
9. 正常/例外の終端状態を公開。各後続のpendingを1回減らす。最後の依存が終端になったとき、失敗先行数0ならReady、それ以外はSkipped。
10. Skippedも終端として子孫に失敗を伝播（明示FIFO/反復、再帰しない）。独立分岐は実行継続。
11. 全頂点が終端、かつrunの実行中・Queue参照の処理が完了したら完了を公開、待機者へ通知。

### 5.2 状態と不変条件

```mermaid
stateDiagram-v2
    [*] --> Waiting
    Waiting --> Ready: pending=0 / 全先行成功
    Waiting --> Skipped: pending=0 / 失敗先行あり
    Ready --> Running
    Running --> Completed
    Running --> Failed
    Completed --> [*]
    Failed --> [*]
    Skipped --> [*]
```

| 値 | 契約 |
|---|---|
| pending[v] | 未終端の先行Job数。初期値は入次数。辺毎一回減算 |
| failed predecessors[v] | Failed/Skipped先行数。ready判定前に更新 |
| remaining | 未終端の頂点数（Vで初期化、各頂点一回減算） |
| state | Waiting / Ready / Running / Completed / Failed / Skipped |
| completion | remaining==0 かつ run固有のQueue参照/実行処理が終了。通知は一度 |

ユーザー処理の副作用は自動rollbackしない。独立分岐の成功は残る。例外は std::exception_ptr 等で保持し、初期版は失敗数・スキップ数・最小indexの実Job例外を完了後に決定的に取得する（first wall-clock failureとは区別）。依存順序はセマンティックなデータ競合を自動解決しない。同時にアクセスする外部データの安全性は利用側の責務。固定順序で結果を縮約することと、Worker実行順序が決定的であることは別である。

### 5.3 同期の基本案

初期版は既存Poolのscheduler mutex（queue/stop/Graph状態/受付済みrun）を統一同期境界とし、複数mutexの循環ロックを避ける。ユーザーJob本体、再入可能なCallable破棄、外部コールバック、joinはmutex外で行う。Waitは同じ状態を保護するCVまたはrun専用の明確な同期機構を使用し、待機条件は終端状態をpredicateとする。mutexによるrelease/acquireとQueue取り出しの同期で先行Jobの書き込みを後続Jobから参照可能にする。

Graphの後続公開は受付後のメモリ割当失敗を避けるため、JG05の基準設計ではV個のReady用ノードとV個の伝播作業領域を受付前に確保する。既存std::queueは通常Submitに残し、Graph内部には事前確保済みノードを連結するReady listをPool内に設ける。両者のReady数に基づき、両方がある場合に交互に取り出す等の公平性規約を設ける。通常Submit同士のFIFO順は維持する（Graphと通常Jobを跨ぐ全体FIFOは保証しない）。別実装を選ぶなら、後続公開時に確保失敗しても残runを安全に終端化できることをJG00/JG05で証明し、同じテストを満たす。

Workerは実行するrunを強参照で保持し、終端の公開後も関係するcallback/ノードの後処理を完了するまで状態が破棄されないこと。最後のrun参照やCallableの破棄をscheduler mutex保持中に行わない。ユーザーの参照キャプチャ先はrun完了まで生存する必要がある。利用側のWaitをRAIIで保証するか、共有所有データを渡す。

JG09の条件付きAtomic化では fetch_sub(1, memory_order_acq_rel) の旧値1だけがready権を獲得する。単なるrelaxedで依存完了を公開しない。全predecessorの書き込みのhappens-before、失敗フラグの順序、Queue同期、run lifetimeと終端管理を再検証する。atomic化単独でlock-free全体を保証しない。

### 5.4 同一Pool内の待機・再入

- WorkerLoop開始時にthread-localで所属Poolを設定、終了時に解除する。
- Wait(Group/Graph)、同期ParallelFor、停止・joinは同一Pool Workerから禁止（ParallelForは明示直列fallbackに限定）。
- 既存 std::future の get/wait 自体は標準APIのため横取りできない。禁止契約を文書化し、Raven提供の待機APIで実行時検査する。既存Worker内の同一Pool future待ちは呼び出し側を監査する。
- Workerは依存未解決Jobを取り出して待ち続けない。ReadyだけをQueueへ載せる。
- 複数Pool間の相互待機は保証対象外。Job callbackからPoolの破棄・停止・joinを行わない。

### 5.5 Shutdown

```mermaid
stateDiagram-v2
    [*] --> Running
    Running --> Draining: 所有スレッドが停止開始
    Draining --> Stopped: Queue空・active=0・受付済みruns=0 / join完了
```

Running: 通常受付可能。Draining: 外部Submitと新規runを拒否し、受付済みrunから発生したReady Jobだけは内部公開可能。Stopped: 全Worker join済み。Workerの終了条件は通常Queue/Graph Ready listが空、active==0、受付済みrunが0、かつDraining。Draining存在中にReadyがなくてもactive/runが残る間は待機する。状態遷移と受付判定は同一mutexで線形化する。公開APIにStop/Shutdownを加える場合、所有スレッドからの呼出しとidempotenceを定義し、破棄と外部API利用の競合は禁止する。既存IsStoppingと無効future契約を維持。停止前にrunが受付された場合は途中の依存Jobもすべて終端へ到達させる（実行不能なユーザーJobが無限にブロックする場合は保証できない）。

## 6. ファイル・ビルド構成案

以下の新規ファイルはマイルストーン単位で追加。不要な分割はJG00で調整する。パスはリポジトリルート相対。以降の表で Jobs/ = Root/Root/Raven/Core/Jobs/、Raven/ = Root/Root/Raven/ とする。

```text
Root/Root/Raven/Core/Jobs/
  JobSystem.h / .cpp / .inl
  JobTypes.h
  JobResult.h
  JobGroup.h / .cpp
  Graph/
    JobGraphBuilder.h / .cpp / .inl
    CompiledJobGraph.h / .cpp
    JobGraphExecutor.h / .cpp
    JobGraphExecution.h / .cpp
  Tests/
    JobSystemSelfTests.h / .cpp
Root/Tests/
  JobSystemTests.cpp
  JobGraphTests.cpp
  JobGraphBenchmarks.cpp
scripts/
  test-windows-jobs.ps1
  audit-graph-includes.py
```

- 製品実装: Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filtersに登録。既存Foundation.vcxprojがpropsを取り込むため、必要がなければ個別vcxprojは変更しない。
- Root/Testsのstandaloneテストは専用ps1で必要最小限の製品cppをリンク。Root本体内の既存SelfTestsの登録先はRaven.Root.Items.propsとRoot.vcxproj.filters。製品ソースをRootで重複コンパイルしない。
- structure.txt は Raven/以下のファイル追加・移動・削除と同じマイルストーンで更新。
- audit-graph-includes.py はGraph外の個別許可ファイルを所属プロジェクトごとの規約で検査。既存glTF Runtimeの登録、Graph Foundation登録、header単独コンパイル、逆依存禁止を保持。Jobs一般ディレクトリを無条件に許可しない。
- 非テンプレートは h/cpp、テンプレートは h/inl。m_（メンバ）、p（生ポインタ）、m_p（生ポインタメンバ）、1行1宣言・処理、名前付きstruct、重要な日本語コメント。AGENTS.mdに従う。

## 7. 全体マイルストーンと既存Stageの対応

| ID | 目的 | 優先 | 旧Stage | 前提 | 状態 |
|---|---|---|---|---|---|
| JG00 | 設計・契約確定 | P0 | 1,2,5設計 | なし | PR #639 の契約を承認済み |
| JG01 | Worker Pool安定化・測定基盤 | P0 | 1 | JG00 | レビュー待ち |
| JG02 | JobGroup / Counter | P1 | 2 | JG01 | レビュー待ち |
| JG03 | ParallelFor | P1 | 3 | JG02 | レビュー待ち |
| JG04 | JobGraph静的構築・検証 | P1 | 5前半 | JG02、原則JG03完了 | レビュー待ち |
| JG05 | DAG Executor・受付・終端 | P1 | 5後半 | JG04 | レビュー待ち |
| JG06 | 並行・異常・Shutdown検証 | P0 | 1,5 | JG05 | レビュー待ち |
| JG07 | 既存処理へ段階導入 | P1 | 4 | JG03, JG06 | JG07A・B・C完了（JG07Dは条件付き・未着手） |
| JG08 | 再利用・Profiler | P2 | 5,7,8 | JG07 | 完了（PR #650、Windows CI成功） |
| JG09 | 条件付き最適化 | P3 | 6,7,8 | JG08の測定 | 起床の改善は完了（PR #651）・OPT02は完了（PR #652）・A〜Eは判定済み |

旧Stage 0は実装済み。Stage 4（実利用）のうち安全なGroup/ParallelFor導入はJG03で検証用に実施可能だが、大規模移行はJG07へ分離する。

```mermaid
flowchart LR
    A[JG00] --> B[JG01] --> C[JG02] --> D[JG03] --> E[JG04] --> F[JG05] --> G[JG06] --> H[JG07] --> I[JG08] --> J[JG09]
```

以下の全マイルストーンは個別承認制。各開始前に基準SHA、対象範囲、テスト、完了条件、リスクを提示する。変更が範囲を超える場合は停止し再承認。完了時は作業ブランチからPRを作り、差分・試験・未検証・残課題を記載して停止する。master直接変更/マージは別途明示承認。

## 8. JG00 — 詳細設計と承認

**目的:** 本書の提案を実装可能なAPI/責務/エラー契約へ確定する。コード製品変更なし。

**対象:** roadmap/core/JobSystem_Roadmap.md、必要に応じて設計記録（承認後）。読み取り対象は基準コード、Graph GT00/GT05、AGENTS.md、既存登録、structural audit、Windows実行スクリプト。

**実装指示（設計作業）**
- [ ] 基準SHAで既存利用先とJobSystemのAPI/停止/所有順を再確認。対象外の派生設計は別項目。
- [ ] 本書4〜5節のAPI、失敗契約、寿命、重複依存、RunHandle、Ready list、単一scheduler mutexを正式決定。
- [ ] 既存Submitの互換表作成（void、戻り値、move-only Callable、例外、無効future）。
- [ ] Graph auditの許可ファイル/所属先対応案、ビルド登録、独立テスト入口を明記。
- [ ] JG01のP0修正とSPH/Sceneの利用側リスクを同一PRで扱うか別PRにするか確定。問題再現が未確認なら修正を強制しない。
- [ ] JG01以降の変更対象を利用側まで明記。計測環境・数値精度契約を定義。

**検証:** 文書レビュー、既存API・コードとの対応表、スコープ確認。製品ビルド不要。

**完了条件:** ユーザーが対象範囲、実行契約、JG01の着手範囲を明示承認。未決事項に決定者と次の判断条件を付す。

**リスク:** API名やエラー型を過早に固定、既存futureの破壊的変更。判断が必要な箇所は承認待ちとして残す。

## 9. JG01 — JobSystem安定化・基本計測

**前提:** JG00承認。Graphを実行する機能は追加しない。

**対象:** Jobs/JobSystem.h/.cpp/.inl（テンプレート分離）、Jobs/Tests/JobSystemSelfTests.h/.cpp（必要時）、Root/Tests/JobSystemTests.cpp（新）、scripts/test-windows-jobs.ps1（新）、Foundation props/filters・structure.txt、計画書。利用側修正は別承認の場合はJG01aとして管理。

**実装指示**
- [ ] <memory>等の必要includeを明示。既存Submitのテンプレートをh/inlへ移す場合、宣言/定義/戻り値を一致させる。
- [ ] Worker生成時の部分失敗をcatchし、生成済みWorkerに停止通知して全join、その後再送出。決定的に生成失敗を注入できるテスト境界を用意する（本番に恒常的な失敗設定を持ち込まない）。
- [ ] 所属Poolのthread-local識別・テスト。Pool所有者による停止のみ、破棄との競合は禁止。
- [ ] Queue受付、pop、active、状態をロックで整合させる。Running/Draining/Stopped（または同等の明示状態）と停止後の受付拒否を定義。
- [ ] 既存future経由の例外伝播を維持。Failed計器を追加するならpackaged_taskが例外をfutureへ格納することを考慮（外側try/catchだけで失敗数を数えない）。
- [ ] 受付・開始・終端・拒否、pending/active、最大Queue深度、待機・実行時間を計測可能にする。計測on/offの費用比較。
- [ ] SPH Force・Scene async受付拒否のリスクを再現する独立試験/静的契約を作り、必要なら許可範囲内でdrain/失敗遷移修正。未承認の利用側変更は行わない。

**テスト**
- JS01: Void/値型/move-only callable、戻り値、Job例外。
- JS02: 1/2/4/自動Worker、N件のexactly-once、並行Producer、空Queue。
- JS03: 生成途中例外、投入割当失敗、停止と受付競合、受付済みJobの実行、停止後無効future。
- JS04: 所有スレッドの停止、Active=0/Queue空の整合、Worker所属の検査。
- MSVC x64 Debug/Releaseでstandaloneテスト、Foundationの関連ビルド。既存SPH/Serialization/Numerical/Scene対象テストは利用箇所に影響する場合に実行。

**完了条件:** 既存API互換性を維持し、上記の異常系でもterminate/deadlock/参照寿命違反なし。計測結果の基準値と未実施環境を記録。Releaseでassertに依存しない。

**リスク:** packaged_taskの例外契約破壊、停止とJob登録の競合。破棄と外部APIの競走をサポートする設計と誤解されないようにする。

### JG01 検証記録

Stop は構築スレッドのみ実行可能。破棄も同じスレッドで行う。時計計測は第2引数で有効化し、既定は無効。受付・終端などの件数は常に記録する。終端には例外を格納したfutureも含む。

MSVC x64 Debug / Release でFoundationビルドと scripts/test-windows-jobs.ps1 のJS01–04が成功。Windows NT 10.0.26300、Core i9-10900K、Visual Studio 18（Foundation v143）。2 Workerで空のJob 10,000件の投入開始から停止完了までを各条件20回交互に測定。Releaseの中央値 / p95 は時計計測なし 5.913 / 6.389 ms、あり 6.123 / 6.550 ms。単一環境の参考値。

SceneのLoading完了条件は拒否時に偽となり、SPHの先行get例外時には後続の借用が残り得ることを独立モデルで確認した。実際のScene・SPHの実行頻度は未計測。

### JG01a 利用側の異常経路

SceneTransitionController は受付拒否時に PreparationFailed を記録し、既存の失敗処理で旧Sceneを維持して暗転を解除する。SPHSolver は呼び出し元の計算または get の失敗時に、残る有効なfutureをwaitしてから元の例外を再送出する。

MSVC x64 Debug / Releaseで変更対象と既存テストをコンパイルし、JS01–04と独立検証を実行。停止済みPoolでInstant・FadeのLoading終了と、SPHの呼び出し元・Workerの例外時に2 Workerの回収と元の例外を確認した。ComputeForceRange は noexcept のため、検証用コピーの呼び出し直前に例外を注入した。DebugでSceneLifecycle・FluidSPHの既存セルフテストも成功。Releaseではassert依存のセルフテストを省略した。

## 10. JG02 — JobGroup / Counter

**前提:** JG01完了・マージ確認。依存辺なしの一括待機を先に確立する。

**対象:** Jobs/JobGroup.h/.cpp、JobTypes.h、JobResult.h（必要に応じて追加）、JobSystem.h/.cpp/.inl、Root/Tests/JobSystemTests.cpp、登録/structure.txt。

**実装指示**
- [x] Group shared state（pending、closed、failure count、例外、CV）。外部のgroup handleが失われても受付済みJobが所有する。
- [x] 複数producerで登録可能、Sealで登録終了を線形化。Seal後の受付は拒否。WaitはSeal済みのみ、空Groupは即時完了。
- [x] 受付とpending増加の順序を同期。Queueへの登録に失敗した場合は必ずrollbackし、受付済みJobは終端時に一回減算。
- [x] terminal guard（RAIIまたは同等）でユーザーJobの例外を捕捉し、Counterの減算と完了通知を保証。例外は明示的に取得する。
- [x] Worker内Waitを検出し拒否。既存個別future APIは維持する。
- [x] 初期Groupは一回限り。必要に応じ新規Groupを生成する。Wait完了前にresetしない。

**テスト:** JS05 空、Seal後登録、複数producer、途中投入拒否、例外、handle破棄、Wait競合。JS06 1 Worker、同一Pool Worker内Wait拒否、途中停止。監視timeoutで永久待機を検出。

**完了条件:** pendingがunderflowせず、Waitは受付成功分が全て終端となるまで復帰しない。失敗と拒否が区別できる。既存Submitの回帰なし。

**リスク:** Sealと登録の競合、例外時のcountリーク。ロック順序を検証し、JobGroupをGraphのDAG状態と混同しない。

### JG02 実装・検証記録

JobGroupはJobSystemを借用する。外部操作中はPoolを生存させる。受付済みJobは共有状態を所有し、Groupの破棄による待機や取消は行わない。Submitはコピー可能なvoid()を受け取り、受付拒否はSubmitResultで返す。投入時の確保失敗はpendingを戻して再送出する。

登録はGroupからPoolの順にロックを取得する。WorkerはPoolのロックを解放してからユーザー処理と終端通知を行う。Seal後のWaitは全件の終端を待つ。実行失敗はGetSummaryで失敗数と最初に記録した例外を取得する。Waitの完了は全件成功を意味しない。

MSVC x64 Debug / ReleaseでFoundationビルドとscripts/test-windows-jobs.ps1のJS01–06が成功。登録とSealの競合、途中の受付拒否、投入失敗、複数待機者、Group破棄後の実行、単一Workerでの自Pool待機拒否を確認した。監視時間は30秒。

## 11. JG03 — ParallelFor

**前提:** JG02完了。利用側の範囲分割を共通化する。

**対象:** JobSystem.h/.inl、必要ならJobRange等の名前付き型、Root/Tests/JobSystemTests.cpp、必要ならテスト用小規模ベンチマーク。SPH/データ本体の全面移行はしない。

**実装指示**
- [x] 半開区間 [begin,end) をgrainSize単位で分割する同期API。end<begin、grainSize==0、overflowを処理する。
- [x] 0要素は何もしない、1 Workerまたは小規模区間は直列実行を許容する。閾値は設定/測定結果に基づく。
- [x] 同一Pool Workerからの呼出しは直列fallback（外部スレッドと同等の処理結果）を明記。一般Graph Waitは禁止。
- [x] 受付前に可能な作業領域を確保し、部分受付失敗では既受付Jobを全drain後に明示エラーを返す。黙って全範囲を再実行しない。既存SPHの未投入範囲fallbackは移行時に別契約として維持。
- [x] 全範囲の排他的書き込み、Callableの並行呼出し安全性、例外後の結果未確定を文書化。成功時だけ「全Index一度」を保証。失敗時の副作用rollbackはしない。
- [x] まず共通ParallelForと独立テストで確認し、caller参加、重み付き分割は実利用に基づいて別途追加。

**テスト:** JS07 空、1要素、端数、grain=0、不正範囲、上限境界、1/2/4 Worker、全Index訪問回数。JS08 例外・停止・部分受付・ネスト、直列結果との比較。

**完了条件:** 成功した全Indexがexactly-once。失敗後に借用中のJobが残らない。計測による直列fast pathの確認。

**リスク:** 範囲加算overflow、Callableの可変状態を共有する競合、既存利用側の分割・精度・fallback破壊。

### JG03 実装・検証記録

JobSystem::ParallelFor(begin, end, grainSize, function) は各Indexを渡す同期API。空区間は処理なし。逆順・粒度ゼロはinvalid_argument、停止による拒否はruntime_error。1区画、1 Worker、同一Pool内の呼び出しは直列実行する。直列の閾値は指定粒度に基づく。

並列経路では区画数に比例する作業領域を受付前に確保する。受付失敗時もJobGroupをSealして全受付分の終了を待ち、受付例外を優先して再送出する。受付成功時は最初に記録された実行例外を再送出する。成功時は各Indexを一度だけ処理する。共有Callableの並行呼び出しと書き込み先の分離は利用側が保証し、失敗時の副作用は残る。

MSVC x64 Debug / ReleaseでFoundationビルドとJS01–08が成功。上限境界、過大な区画数、途中の確保失敗、停止済みPool、例外、ネストを確認。Releaseで2 Worker、8要素の加算を1,000回実行した参考値は、粒度8で投入0件・46 µs、粒度4で投入2,000件・2,424 µs。実利用先の負荷と閾値はJG07で検証する。

## 12. JG04 — JobGraph静的構築・検証

**前提:** JG02完了、原則JG03完了。Worker実行はまだ実装しない。

**対象:** Jobs/Graph/JobGraphBuilder.h/.cpp/.inl、CompiledJobGraph.h/.cpp、JobTypes/JobResultの拡張、Root/Tests/JobGraphTests.cpp、Foundation props/filters、structure.txt、scripts/audit-graph-includes.py、test-windows-jobs.ps1。

**実装指示**
- [x] Builder/Handle/Graphの所有権・move規約。異なるBuilderのハンドルと古い世代を拒否する。
- [x] AddJobで所有するJob名とvoid callableを構築。失敗時のBuilder整合性を保証。無効Callableは拒否。
- [x] AddDependency(predecessor, successor)の順序を統一。端点、自己辺、重複辺を拒否する。
- [x] Compileで graph::AdjacencySnapshot::CreateFromEdges と graph::TopologicalSort を使用。一回の構造世代内でdense indexが有効。
- [x] 初期入次数・rootsを別に作成。Topo workspaceの消費済み入次数は使用しない。Topo orderは全辺制約検証・診断用に保持。
- [x] CompiledJobGraphの構造を実行中に変更できない設計とし、借用spanを所有対象より長く保持しない。
- [x] Graphの既存15ファイルは原則無変更。新規Graph利用ファイルをauditに個別登録しFoundation所属を検証。glTF既存チェック維持。
- [x] Graphの失敗とJobsの失敗を変換し、循環時に部分順序や実行可能runを返さない。

**テスト:** DG01 空、孤立、Chain、Fan-in/out、Diamond、非連結、deep chain。DG02 自己依存/複数頂点閉路/重複/不正Handle/不正Callable/メモリ確保失敗。DG03 初期入次数・root・全辺のtopological orderを独立計算と比較（固定seed）。既存Graph5本の独立テストとaudit（MSVC/利用可能Linux）。

**完了条件:** 正常DAG以外は実行可能なGraphを取得できない。Graph基盤のAPI/依存/テスト維持。新規ファイル登録整合とヘッダ単独コンパイルを確認。

**リスク:** 重複辺の数え方、ID取り違え、GraphResultの失敗値誤使用、auditのRuntime所属前提の修正漏れ。

### JG04 実装・検証記録

JobGraphBuilderは単一スレッドで構築し、Compile() && の成否にかかわらず消費される。HandleはBuilderの識別子・世代・添字を検査する。ジョブ名とコピー可能なvoid()を所有し、依存は先行から後続の順で登録する。重複を検出する集合と入力順の辺列を保持し、辺列の追加失敗時は集合への登録も取り消す。

Directed snapshotとTopologicalSortに成功した場合のみ、元の辺から初期入次数とrootsを生成する。CompiledJobGraphは移動専用。名前と配列の借用ビューは移動・破棄まで有効で、一時オブジェクトからの取得を禁止する。循環はGraphErrorを保持するCycleDetected、確保失敗はResourceFailureとして返す。構築中はジョブを実行しない。

MSVC x64 Debug / ReleaseでFoundationビルド、JS01–08、DG01–03、既存Graph独立テスト5本とGraphBenchmarksが成功。20,000頂点の連鎖と固定seed 20261229の128グラフで初期入次数、roots、全辺の順序を照合。登録・辺追加・Compileの確保失敗をテスト専用の注入点で確認した。依存監査とClangのヘッダー単独コンパイル13本が成功。検証用コピーで許可外の直接includeを拒否することも確認した。Linuxは未検証。

## 13. JG05 — JobGraphExecutor / Run State

**前提:** JG04完了。最初の並列DAG実行を行う。

**対象:** Jobs/Graph/JobGraphExecutor.h/.cpp、JobGraphExecution.h/.cpp、CompiledJobGraph（実行で必要な内部参照）、JobSystem.h/.cpp/.inl（内部受付/Ready list/run registry）、JobTypes/JobResult、Root/Tests/JobGraphTests.cpp、登録/structure.txt。

**実装指示**
- [x] Executeで実行状態を事前確保し、PoolのRunning受付とpending初期化を完了させてからrootsを公開する。
- [x] Graphの初期・後続Readyは受付済みrun固有のノードから投入（追加確保なし）。通常Queueとの公平性を保証する。
- [x] Worker取り出し・状態遷移はscheduler mutex配下、Callableはロック外。例外は内部で捕捉。
- [x] 完了時に出隣接を走査し、pendingを一回減算。最後の先行終端でReadyまたはSkippedへ遷移。
- [x] Failed/Skippedの子孫を反復で伝播させる。remaining/active/registryとの整合を保つ。実行中Jobの強制停止はしない。
- [x] RunHandleのready/wait/summary/例外取得と寿命を確実にする。通知は状態遷移と同期させる。
- [x] Drainingでは外部受付拒否、内部Ready公開許可。Queue空だけでWorkerを停止しない。
- [x] 通常Submitへの影響を最小化し、既存の戻り値、例外、FIFO（通常同士）を回帰確認する。

**テスト:** DG04 Chain/Fan-out/Fan-in/Diamond/disconnected・実行回数、1/2/4 Worker、先行書き込みが後続で可視。DG05 単一失敗/複数失敗/全root失敗/独立分岐継続/深いskip chain。DG06 空Graph、run handle破棄、受付拒否、初期確保失敗、run所有権。基本停止中の後続実行。

**完了条件:** DAGはすべて終端となり、成功Jobのみ後続を解放。Ready listの追加確保なし（測定または注入試験）、Worker内部待機なし。既存JobSystemの回帰なし。

**リスク:** Queue登録とrun状態の分離不整合、子孫への失敗伝播、完了通知後のUAF、停止時のWorker早期退出。JG06が完了するまで本番利用しない。

### JG05 実装・検証記録

Executeは移動専用Graphから頂点ごとのReadyノードと伝播領域を確保する。Poolのmutex内でrunを登録した後にrootsを公開する。通常FIFOとGraphのReady listが同時に非空なら交互に取得する。Pool統計は実行可能になったJobを数え、実行を省略した頂点はrunのSkippedに集計する。

Workerはロック外でCallableを実行する。各先行の終端で後続のpendingを一度減らし、最後の先行がReadyまたはSkippedを決める。失敗は反復で伝播する。Draining中も内部公開を継続し、両キューが空、activeゼロ、登録runなしで終了する。最後のWorkerがrunを保持したままロック外でcaptureを破棄し、完了をreleaseで公開する。WaitとIsReadyはacquireで結果を参照する。ハンドルの破棄は取消・待機を行わず、完了後の結果はPool破棄後も取得できる。

MSVC x64 Debug / ReleaseでFoundationビルド、JS01–08、DG01–06が成功。1/2/4 Workerで依存順と先行書き込みの可視性、20,000頂点の失敗伝播、同一Pool待機拒否、停止中の後続処理、実行状態確保・run登録の失敗を検証した。単一Workerでroot終了から次のGraph Job開始までの通常のnewは0件。依存監査とClangによる単独ヘッダーコンパイル13本、新規ヘッダー2本の単独検査も成功。JG06のstress・競合診断は未実施。

## 14. JG06 — 並行安全性・終了・異常系専用検証

**前提:** JG05の基本実行が動作。利用側移行なし。

**対象:** JobSystem/JobGroup/JobGraphExecutor/Execution（本フェーズで判明した不具合のみ）、JobSystemTests.cpp、JobGraphTests.cpp、test-windows-jobs.ps1、必要ならCIへの独立テスト組み込み（承認対象）。

**実装指示**
- [x] ready公開・pop・例外・完了の同期点をリスト化。偽通知、停止競合、複数実行者の状態遷移を監査。
- [x] latch/barrier等で先行Jobを意図的に止め、停止開始後に解放。待機中Graphの後続が必ず実行/終端となることを検証。
- [x] 受付前のallocation failureとWorker生成失敗を注入し、受付済みrunは途中の割当なしで終端へ進めることを検証。
- [x] 早期RunHandle破棄、複数Graph、多数Producer、通常Submit混在、所有データ破棄の競合を検証。禁止された寿命/再入をテストで明確に区別。
- [x] 依存不変条件の観測・検査（pending、remaining、終端数、active、queue、registry）。assertのみでなくRelease判定を追加。
- [x] 固定seedランダムDAGで独立のトポロジカル参照と照合し、任意のWorkerスケジュールで全先行完了条件を検査。
- [x] Linux環境が利用可能ならTSan、ASan/UBSanを別々に実行。Windows MSVC Debug/Releaseを実行。未使用のsanitizerや未検証環境は記録。

**テスト:** DG07 多数producer/graphの混在、shutdown競合、依存失敗、Join、完了/IsReady/Wait競合。DG08 100,000程度の鎖（資源に合わせ調整、深さへの非再帰性）、幅広いfan-out、疎ランダムDAG、重いfan-in、各Jobの非atomicな専用結果を後続が読む可視性検査。失敗注入とwatchdog。既存5 Graphテスト/auditとFoundationビルド。

**完了条件:** 全テスト通過・タイムアウトなし。データ競合/寿命違反の診断がない（実行した環境に限る）。未検証であればその理由・必要なWindows実機試験を残し、本番移行判断を別途承認。安全性リスクが残った場合JG07へ進まない。

**リスク:** 時間依存テストの不安定さ、TSan環境制約、テスト成功と証明の混同。sleepだけで順序を作らず、同期プリミティブ・外部watchdogで再現性を確保。

### JG06 検証記録

基準はmaster 5ced083a。製品コード変更なし。JobSystemの受付・Ready公開・取り出し・終端・run登録解除は同じmutexで同期する。Workerは条件変数の通知後に両キューと終了条件を再評価する。Callableはロック外で実行し、先行の書き込みは終端処理と後続の取り出しを介して可視になる。最後のWorkerがrunを保持し、capture破棄後にreleaseで完了を公開する。Wait・IsReadyはacquireで観測する。

DG07は8 producerが各32 runと通常Jobを登録し、成功・失敗・Skippedを照合する。停止競合では先行Jobをlatchで保持し、停止開始後に解放する。4待機者、8 producerの各16回の受付競合、早期handle破棄、所有データの破棄件数を確認した。実行中の受付数＝開始数＋pending、開始数＝終端数＋activeを検査した。停止後に全件の終端と空のキューを集計で確認した。run内pending・remainingとregistryの整合は依存順、終端数、joinおよびコードの確認による間接検証。

DG08は10万頂点の成功・失敗連鎖、4,096分岐と合流、固定seed 20261229の512頂点の疎DAGを1/2/4 Workerで各16例検証した。非atomicの頂点別出力は生成順に独立計算した参照値と一致。単一Workerで4,096分岐のroot終了から合流開始までに観測した通常のnewは0件。Worker生成失敗は4 Workerの各生成位置に注入し、Graphの受付前確保と登録の失敗も再検証した。

Windows MSVC x64 Debug / ReleaseでFoundationビルド、JS01–08、DG01–08、既存Graph独立テスト5本とGraphBenchmarksが成功。ReleaseのJobGraphTestsは追加10回も成功。依存監査とClangによるヘッダー単独コンパイル13本が成功。scripts/test-windows-jobs.ps1のAsan構成（/O1 /MD /DNDEBUG /fsanitize=address）でもJS01–08とDG01–08が成功し、診断出力は空。外部監視は各実行ファイル180秒でタイムアウトなし。

LinuxはWSL未導入で利用できず、TSanとLinux版ASan/UBSanは未実施。Windows ASanはデータ競合の検出を保証しない。Linuxの診断を実施できる環境で別々に再検証し、本番利用の判断は別途承認を得る。

## 15. JG07 — 既存処理へ段階的導入

**前提:** JG06完了。各サブマイルストーンの開始を個別承認。既存方式を残して比較する。性能悪化・数値誤差・不具合時は新方式を既定にしない。

| ID | ファイル・目的 | 詳細指示と検証 | 完了条件・リスク |
|---|---|---|---|
| JG07A | Physics/Numerical/Execution/CPU/CpuDotProduct.h/.cpp、関連PhysicsFieldSelfTests：小規模Fan-in | 部分和を専用領域へ書き、固定投入順のReductionをJobGraphで試す。Serial/SIMD/既存Jobsを保持。空・小規模・不正サイズ・例外・drainを比較。 | 既存Jobsと同じ分割/縮約順で一致または許容誤差根拠あり。計測により採用可否を記録。小Job粒度で負荷増の可能性。 |
| JG07B | Data/Serialization/ParallelDeserialize.h/.inl、Data/Tests/ParallelDeserializeTests.cpp、StructuredDataBenchmarks.cpp | Chunkごとの独立変換→エラー集約→候補確定。キャンセル、部分失敗、既存output不変更、最小失敗index等の契約維持。最終swapは利用側の安全な同期境界で行う。 | 既存直列/並列の出力・エラー・キャンセルの結果一致。MinElements/MinTokens維持。共有Adapterのスレッド安全性未保証に注意。 |
| JG07C | Physics/Fluid/SPHSolver.h/.cpp、SceneFluidSimulation（必要時）、Physics/Tests/FluidSPHSelfTests.cpp | density分割→全Density/近傍確定→force分割→全Force確定→積分/境界/統計。近傍粒子の他範囲データ参照があるため同範囲だけの依存は禁止。既存weighted ranges、caller参加の性能、Verlet/cache、CFL substep、AoS/SoA、CPU/ GPU選択を維持。既存専用ProfilerがMain Thread限定なら結果を同期後に発行。 | 直列/旧Jobs/Graphで粒子密度・力・位置・速度・統計を比較。例外時drain。CFL/Verlet・重み付き範囲の回帰。異常・性能劣化時は旧方式へ。 |
| JG07D（条件付き） | SceneTransitionController.h/.cpp、関連Sceneテスト、CPU Asset準備部分 | 現行futureを必要がない限り変更しない。複数の独立CPU preparationが確認された場合だけGraph化。Scene生成/GPU/Cache finalizeはApplication Threadへ戻す。 | 非ブロッキング更新、失敗/拒否/取消時の旧Scene維持、破棄順を検証。長時間IOのCPU Pool占有に注意。 |

将来候補: Animationの独立キャラクター/Pose処理、Asset CPU解析、Collision候補の独立処理、Physics Constraint Solver。本計画で自動的に実装せず、実コードのデータ所有権・依存関係を別途調査する。

**共通テスト:** 比較モード、同じ設定/入力/Worker、固定seed、Warm-up、Release計測、境界値と失敗経路。既存テスト（scripts/test-windows-structured-data.ps1、test-windows-advanced-numerical.ps1、test-windows-continuum.ps1等）とmain.cppの対象入口を実行。SPHは既存SelfTests・測定入口を確認して選択する。

**完了条件:** 最低1つの実処理で数値/出力/失敗契約を維持し、代表負荷で比較可能な測定を記録。置換が有効でない対象は旧方式を維持し、保留理由を明記。

### JG07A 実装・採用判断

導入前に [Linux追加検証](https://github.com/kou42/Raven/actions/runs/52338133774) で基準コミット21fccb61のJS01–08とDG01–08を確認した。Ubuntu 24.04、C++23、-O1、-DNDEBUG、-pthread。TSanはGCC 14.2.0、ASan/UBSanはClang 18.1.3で診断なし。初回Clang TSanではテスト用new/deleteとランタイムの重複でリンクに失敗したため、TSanのみGCCに切り替えた。

CpuExecutionMode::JobGraphは明示選択の比較用。Jobsと同じ区画境界で部分和を専用領域へ書き、全区画から依存を受ける縮約Jobが区画順で加算する。停止による受付拒否は全件未実行のため直列に戻す。確保失敗はbad_alloc、実行例外は全頂点の終端後に再送出する。同一PoolのWorkerからは直列実行する。

MSVC x64 Debug / ReleaseでRunCpuExecutionSelfTests、LinearSolverCrossValidationTests、PhysicsNumericalComparisonTestsを確認。桁落ちを含む不均等分割でJobsとビット単位で一致した。検証用コピーで先頭区画に例外を注入し、両経路で残り3区画の完了後に元の例外が伝わり、同じWorkspaceを再利用できることを確認した。

Core i9-10900K、MSVC 14.44、Release、4 Worker。既存の決定的な入力を使用し、各経路5回のウォームアップ後に測定順を交替して100回計測。各値は独立した5回の実行で得た中央値・p95それぞれの中央値（µs）。

| 要素数 | Jobs 中央値 / p95 | JobGraph 中央値 / p95 |
|---:|---:|---:|
| 4 | 8.50 / 11.80 | 15.90 / 22.80 |
| 1,024 | 9.55 / 11.80 | 20.85 / 26.80 |
| 65,536 | 28.15 / 30.00 | 41.60 / 45.30 |
| 1,048,576 | 372.00 / 520.40 | 383.30 / 519.10 |

**採用判断:** 既定への採用は見送る。毎回の構築・確保・依存解決を含む経路は小規模入力で時間が増え、大規模入力でも明確な改善を確認できなかった。既存の実行経路を維持し、再利用の評価はJG08で扱う。

### JG07B 実装・採用判断

ArrayReadOptions::Backend は既定でJobs。EnableParallel、MinElements、MinTokens、Worker数の条件を満たす場合だけJobGraphを選択できる。既存の区間分割・変換を共用し、全区間から依存を受ける集約Jobが区間順に失敗数と最小indexの診断を確定する。SubmittedJobsは変換区間数。呼び出し元は終端を待ってから成功時だけoutputを交換する。受付拒否と確保失敗はResourceFailure。同一PoolのWorkerからの並列呼び出しは投入前に拒否する。Adapterの並行呼び出し安全性は利用側の契約とする。

MSVC x64 DebugとReleaseで構造化データ・ネットワーク試験が成功し、ビルド警告0件。ParallelDeserializeは通常82項目、Releaseの確保失敗注入を含む構成で130項目、失敗0件。閾値、順序、入れ子の診断、例外、取消、停止済みPoolによる受付拒否、既存output保持、失敗後の再利用を確認した。latchで取消と例外の順を固定し、完了済みの失敗1件だけを集計した。

Core i9-10900K、MSVC x64 Release。TestSettingsのエスケープ付き入力で32、128、512、2,048、8,192行、各行の値0または64件、2/4/8 Workerの30条件を比較。各経路で1回のウォームアップ後に20回計測し、5回の実行で得た中央値とp95のそれぞれの中央値を採用。全条件で逐次出力と一致。JobGraphは中央値で19条件、p95で17条件がJobsより長かった。

| 行数 / 行ごとの値数（4 Worker） | Jobs 中央値 / p95（µs） | JobGraph 中央値 / p95（µs） |
|---|---:|---:|
| 32 / 0 | 26.75 / 34.90 | 36.20 / 41.40 |
| 128 / 0 | 41.65 / 47.20 | 55.00 / 57.70 |
| 512 / 64 | 488.25 / 516.30 | 451.25 / 501.90 |
| 8,192 / 64 | 6,934.05 / 7,194.30 | 6,785.30 / 6,985.20 |

既定への採用は見送る。小規模入力での負荷増と、条件別の改善のばらつきがあるため、既存の閾値とJobsを維持する。実アプリのAdapterとLinux上のJG07B変更後の診断は未検証。

### JG07C 実装・採用判断

SPHSolver::SetExecutionBackendで比較用のJobGraphを選択できる。既定はJobs。密度と力は別のGraphで、全密度区間の終端後に近傍情報を確定してから力の区間を決める。重み付き分割も既存の境界を使う。Graphは全区間をWorkerに渡すため、従来の呼び出し元担当分もJob数に含む。全区間の終了後に呼び出し元で統計を集約し、積分と境界処理を行う。受付前の失敗は既存経路へ戻す。実行例外は全区間を回収して再送出する。

MSVC x64 DebugでFluidSPHSelfTestsが成功。キャッシュの上限超過・保持、停止済みPool、重み付き分割、CFLとVerlet、AoS・SoA・セル順・AVX2を確認した。検証用コピーで密度と力の先頭区間に個別に例外を注入し、Debug / Releaseとも全区間の回収後に例外が伝わり、積分が行われないことを確認した。

Releaseの独立実行ではSceneの静的衝突試験で異常終了した。変更前のmaster 332c8c87でも同じ構成で異常終了する。既存のライブラリを利用した検証用の実行ファイルで、原因は未確定。Sceneの当該試験を除いた検証用コピーは最適化とassertを有効にして成功した。実アプリの全体ビルドとReleaseの全セルフテストは未確認。

Core i9-10900K、MSVC x64 Release、Force比較、dt=1/60秒、5回のウォームアップ後20回計測。1/2/4/7 Workerの16条件で粒子状態とSubstep統計がJobsと一致。512粒子は並列化の閾値未満。以下は4 WorkerのStep時間（ms）。

| 粒子数・配置 | Jobs 中央値 / p95 | JobGraph 中央値 / p95 |
|---|---:|---:|
| 1,024・均一 | 4.601 / 4.653 | 4.259 / 4.354 |
| 5,120・均一 | 13.839 / 14.338 | 18.795 / 18.869 |
| 5,120・偏りあり | 122.173 / 122.677 | 162.508 / 163.014 |

5,120粒子では両配置・全Worker数で中央値とp95が悪化したため、既定への採用は見送る。呼び出し元の計算参加とGraph構築の負荷を個別に測定する余地がある。

## 16. JG08 — CompiledGraph再利用とProfiler

**前提:** JG07の実用性・計測結果を確認。

**対象:** CompiledJobGraph、JobGraphExecution、JobGraphExecutor、JobGraphBuilder（構造と実行入力分離）、Root/Tests/JobGraphTests.cpp、Root/Tests/JobGraphBenchmarks.cpp、既存Core/Diagnostics利用境界（必要時）。FoundationからDiagnosticsへの逆依存を作らず、結果のsnapshotや外部sink側で取得する。

**実装指示**
- [x] トポロジー（依存・名前・初期入次数）とrunごとのcallable/context bindingを分離。初期再利用は直列のrun再実行に限定し、同一Graphの同時実行は別contextが明確に分離できる場合のみ承認する。
- [x] graph token/generationが有効な限りトポロジー固定。構造更新は新CompiledGraphを構築し、古いrunと混同しない。
- [x] 各runのpending、状態、例外、残数の完全初期化。実行中Graphをresetしない。
- [x] Graphの構築/実行/Queue待ち/依存待ち/実Job時間、run Node/Arc数、Worker稼働率、allocated bytes/countを記録。
- [x] Job名・実行ID・Worker番号・時刻を収集し、診断時のDAG可視化用DOT/JSON等はsnapshot出力。Hot pathで毎Jobの動的文字列生成を避ける。収集on/off費用を比較。
- [x] BenchmarksにChain、wide、diamond/reduction、疎DAG、微小/中/大Job粒度、既存実処理を追加。

**テスト:** DG09 反復実行、例外後の新run、異なる入力context、古いhandleの誤用、計測有効/無効の結果同一性。ウォーム再実行時の割当とtime分布を記録。

**完了条件:** 複数フレーム経過しても古い状態が残らない。診断値が実測状態と一致。性能差の原因を構築負荷/Queue競合/Job本体/起床/割当として切り分けられる。

**リスク:** 参照キャプチャの古いデータ、Profilerの競合、計測負荷、Foundation→Diagnostics依存の逆転。

### JG08 実装・検証記録

基準はmaster 7c6953dc。CompiledJobGraphを、変更しないJobGraphTopology（名前・依存・初期入次数・roots・順序）と、処理と頂点ごとの作業領域を持つJobGraphBindingに分けた。Execute(CompiledJobGraph&&)は従来どおり一回限り。Execute(CompiledJobGraph&)はGraphを消費せず、完了後に再実行できる。実行中の再実行・一回限りの実行への受け渡し・差し替えはAlreadyRunningで拒否する。同一Graphの同時実行は対象外。

runごとに全頂点のpending・状態・失敗フラグ・連結先を初期値から作り直す。受付前の失敗ではGraphを消費せず、再試行できる。runは完了を公開する前にbindingの使用権を返すため、Waitの復帰後はすぐに再実行できる。以前のRunHandleは自分のrunの結果と記録を保持する。CompiledJobGraph::Rebind(handle, function)でrunの合間に処理を差し替える。別のGraph・別世代・範囲外のHandleは拒否する。再利用するGraphのcaptureはrun後も残るため、参照先はGraphの破棄か差し替えまで利用側が保つ。

JobGraphRunOptions::m_IsProfileEnabled（既定は無効）で、頂点ごとの状態・Worker番号・ready / 開始 / 終了時刻を記録する。領域は受付前に一括確保し、実行中は文字列を生成しない。GetProfileは完了後に複製を返し、ToDot・ToJsonが文字列へ変換する。依存待ちは受付から全先行の終端まで、Queue待ちはreadyから処理の開始まで。Worker稼働率はこのrunの実行時間合計を、受付から全終端までの時間とWorker数の積で割る。割当回数・バイト数はJobGraphBenchmarksだけがnewを置換して数える。Diagnosticsへの依存は追加していない。

**検証:** Linux（Ubuntu 24.04）、GCC 13.3とClangの-O2 -DNDEBUGでDG01–09が成功。GCCのTSanとASan/UBSanでJS01–08とDG01–09が成功し、診断なし。DG09は1/2/4 Workerで128頂点の疎DAGを各120回、成功・失敗、入力、記録の有無を変えて再実行し、独立に計算した結果・状態・実行回数と照合した。記録は先行終了とreadyの順序、同一Worker内の区間の非重複、集計を検査した。2回目以降のExecuteの割当回数は4頂点と4,096頂点で同じ。検証用コピーで頂点の初期化省略、使用権の検査省略、ready時刻の誤りを個別に入れ、いずれもDG09が失敗することを確認した。既存Graph独立テスト5本、ParallelDeserialize 82項目、LinearSolverCrossValidationTests、依存監査とヘッダー単独コンパイル13本も成功。

**未検証:** MSVCでのscripts/test-windows-jobs.ps1（JobGraphBenchmarksを追加）、FluidSPHSelfTests。SPHSolver.cppは構文検査のみ。製品側の内積・デシリアライズ・SPHは一回限りのGraphのままで、既定の実行方式も変更していない。

**計測:** Intel Xeon 2.30GHz（KVM、4論理CPU）、GCC 13.3 -O2、4 Worker、256頂点。3方式の順序を交替し、5回の独立実行で得た中央値の中央値（µs）。rebuildは登録・Compile・Executeを毎回行う。Jobの処理時間は小が0.04–0.08 µs、中が約6.4 µs、大が約63 µs。

| 形状 / 粒度 | 直列 | rebuild | reuse | reuse + 記録 |
|---|---:|---:|---:|---:|
| Chain / 小 | 0.50 | 210.85 | 161.04 | 312.91 |
| Chain / 中 | 1,604.74 | 8,586.80 | 8,548.45 | 8,520.77 |
| Chain / 大 | 16,055.50 | 24,654.20 | 24,648.70 | 24,665.80 |
| 独立 / 小 | 0.15 | 101.97 | 91.15 | 132.72 |
| 独立 / 中 | 1,598.82 | 629.56 | 619.49 | 633.94 |
| 独立 / 大 | 16,025.40 | 4,123.85 | 4,107.31 | 4,128.20 |
| 分岐・合流 / 小 | 0.28 | 154.55 | 116.92 | 170.87 |
| 分岐・合流 / 中 | 1,599.09 | 650.46 | 598.75 | 619.39 |
| 分岐・合流 / 大 | 16,047.60 | 4,322.60 | 4,283.25 | 4,301.27 |
| 疎DAG / 小 | 0.49 | 188.88 | 137.94 | 227.76 |
| 疎DAG / 中 | 1,597.40 | 690.10 | 605.59 | 650.94 |
| 疎DAG / 大 | 16,039.20 | 4,296.64 | 4,240.38 | 4,257.05 |

割当はrebuildが33–550回（86–125 KB）、reuseが2回（216 B）、記録ありが3回（10,456 B）。疎DAG・小の内訳（µs）は登録32.4、Compile 15.1、実行状態の準備4.0、最初のJob開始まで36.3、受付から全終端まで208.6（記録あり）、完了通知から復帰まで11.7。記録による増加は小粒度で42–152 µs。Chain・小はp95が3 msを超え、ばらつきが大きい。Chain・中のreadyから開始までは1 Jobあたり26.6 µsで、Jobの処理時間より長い。mutexの競合と条件変数による起床は、このQueue待ちに含まれ、個別には計測していない。

内積（4 Worker、中央値、µs）は次のとおり。並列3経路の結果はビット単位で一致した。reuseはCpuDotProductと同じ区画・縮約順の比較用実装。

| 要素数 | Serial | Jobs | JobGraph | Graph再利用 |
|---:|---:|---:|---:|---:|
| 4 | 0.07 | 31.93 | 56.22 | 48.96 |
| 1,024 | 2.16 | 32.44 | 70.97 | 61.86 |
| 65,536 | 136.54 | 44.34 | 105.80 | 95.89 |
| 1,048,576 | 2,300.95 | 396.93 | 426.15 | 404.50 |

**採用判断:** Graphの再利用は構築と割当の費用を減らすが、内積では全サイズでJobsの中央値が短い。既定の実行方式は変更しない。JG09の着手には、対象環境のWindows Releaseでの計測と、Queue待ちの内訳の計測が必要。

## 17. JG09 — 条件付きスケジューリング最適化

**前提:** JG08の測定が特定のオーバーヘッドを示す。各施策は個別承認・比較検証。性能改善がない場合は採用しない。

| ID | 施策 | 着手根拠 | 詳細設計/検証 |
|---|---|---|---|
| JG09A | Atomic dependency counters | scheduler mutexの依存通知競合が支配的 | acq_relによる先行書き込みの可視性、旧値1による唯一のready担当、failure伝播、queue/updateの線形化、TSan・fan-in stress |
| JG09B | Critical Path優先度 | 待ち行列の順序によるmakespan増大が支配的 | 既存topological orderの逆順で残経路長を計算。Job時間の推定値は有限・非負、overflow検査。公平性・飢餓防止。重み計測はJobs、汎用DAG最長経路だけGraph側追加を検討 |
| JG09C | Work Stealing | 共有Ready Queueの競合・Worker間負荷偏り | Local deque + 外部Global Queue。まずロック付きdeque。steal/通知/Draining/全Queue消化/公平性を検証 |
| JG09D | Allocation最適化 | std::functionやqueue/shared stateの確保が支配的 | move-only callable、SBO、Job Pool/Slab、既存Core/Memory適合、alignment、枯渇/破棄/寿命検証 |
| JG09E | 追加機能 | 実利用要求 | 協調的取消、Main Thread completion queue、IO Pool、priority/affinity。別契約。Graph動的編集・GPU実行は別ロードマップ |

Critical Pathの式: R(v) = w(v) + max(R(u))（uは後続頂点、終端ではmax=0）。逆トポロジカル順にO(V+E)。理論下限 T_P >= max(W/P,L) は全仕事量W、Critical Path L、P本の等価Workerでの下限であり、実際の速度予測ではない。

**完了条件:** 変更前後の同一負荷・同一ハードウェア・Releaseで再現性ある改善、数値結果/安全性/公平性の維持。改善しない施策は保留または撤回。性能条件の目標値はJG08基準に基づいて設定し、固定の高速化率を保証しない。

### JG09 実装・判定記録

基準はmaster 7b80db76。JG08の計測を詳しく調べ、A〜Eにない起床処理の費用が最も大きいことを確認した。WorkerはGraphのJobを終えるたびに、後続があればmutexを保持したまま待機中の全Workerを起こしていた。

**変更:** 終えたWorkerは眠る前に必ずQueueを確認するため、新しく公開した件数から自分の1件を除いた数だけを、mutexの解放後に起こす。要求数が待機数以上なら一括で通知する。Graphの受付ではmutexを保持したまま通知し、起こす数だけをroot数に合わせる。通常Submitの経路は変更していない。

受付の通知もmutexの外へ出す案では、独立・小のJobの中央値が約106 µsから約65 µsになった。一方、16件に1件が16倍重い256頂点の疎DAG（24 seed、各回3,600 run）で、実行可能なJobが残ったままWorkerが2 msを超えて動かない区間が毎回9–24件あり、変更前は0–2件だった。停滞を捕捉した15回はすべて、待機中と数えたWorkerがカーネル上では実行可能な状態で、起こし忘れは確認されなかった。遅れる理由は特定していない。受付だけを元の位置に戻すと減ったため、この案は採用しない。最終版の3回は2・4・0件、同時に測った変更前は0件。

**検証:** Linux、GCC 13.3とClang 18の-O2 -DNDEBUGでDG01–09とOPT01が成功。TSanとASan/UBSanではJS01–08も含めて成功し、診断なし。OPT01は4 Workerが同時に動かなければ進めないJobを、root・後続・通常Jobとの混在で各200回、停止中の公開で1回実行する。検証用コピーで、後続の通知を1件減らす、受付の通知を1件減らす、停止時の一括通知を省く変更を個別に入れ、試験が失敗または監視時間を超えることを確認した。依存監査も成功。MSVCでのscripts/test-windows-jobs.ps1とWindowsでの計測は未実施。

**計測:** JG08と同じ環境（Intel Xeon 2.30GHz、KVM、4論理CPU、4 Worker）。同じJobGraphBenchmarksを変更前後のJobSystemで交互に3回実行した。再利用Graphの中央値の中央値（µs）。

| 形状 | 小 | 中（約6.5 µs） | 大（約65 µs） | 偏りあり |
|---|---:|---:|---:|---:|
| Chain | 668.06 → 53.88 | 10,747.57 → 1,767.04 | 27,007.11 → 16,879.42 | 12,567.24 → 3,316.42 |
| 独立 | 107.59 → 108.49 | 655.49 → 645.91 | 5,496.29 → 4,526.43 | 1,161.23 → 1,167.08 |
| 分岐・合流 | 140.88 → 84.48 | 678.55 → 581.59 | 4,429.35 → 4,357.23 | 1,213.85 → 1,100.92 |
| 疎DAG | 166.26 → 140.22 | 728.72 → 648.17 | 4,533.83 → 4,301.89 | 1,269.14 → 1,293.47 |
| 独立の後に直列 | 126.02 → 95.82 | 3,105.09 → 1,009.28 | 10,149.99 → 7,950.54 | 3,935.08 → 1,754.55 |

独立は後続がなく、変更の対象外。独立・大とChain・小は実行ごとのばらつきが大きい。疎DAG・偏りありは改善を確認できず、中央値は1.9%長い。内積のJobGraph経路は1,024要素で97.84 → 77.41 µs、65,536要素で132.46 → 93.21 µs、1,048,576要素で523.51 → 482.35 µs。既存Jobsは同じ順に40.27、56.45、491.66 µs（変更後）。既定の実行方式は変更しない。

**A〜Eの判定:** mutexの待ちと保持は、計測を埋め込んだコピーで変更後のJobSystemを4 Workerで測った1 Jobあたりの平均値。計測自体の費用を含む。gapはMakespanを、実測したJob時間の合計 / Worker数と最長経路の大きい方で割った値。

| ID | 判定 | 根拠 |
|---|---|---|
| JG09A | 保留 | Chain以外でmutex待ちは1.8–2.9 µs。依存通知は保持時間の24–47%で、残りはQueue操作と統計。依存カウンタだけをAtomic化してもQueueのmutexは残る |
| JG09B | 保留 | 最長経路の投入が最後になる形状ではgapが1.84–2.24（中・大・偏りあり）。現在の利用先は独立（SPH）と一段の合流（内積・デシリアライズ）で、この形状に当たらない |
| JG09C | 保留 | 独立・中のgapは1.53、大は1.04。中粒度ではmutex待ち2.3 µsがJob時間の約1/3に当たる。Work Stealingの前に、終端処理と次のJobの取得を1回のロックにまとめる案を比較する。受付の通知もロック外に出した版での試作では、独立・小が69.4 → 53.8 µs、中が614.0 → 533.9 µs。比較の結果はOPT02を参照 |
| JG09D | 見送り | 再利用時の割当は2回・216 Bで頂点数に依存しない。割当を含む準備時間は2–10 µs |
| JG09E | 見送り | 協調的取消、IO Poolなどの利用要求を確認できない |

### OPT02 終端処理と次のJobの取得を1回のロックにまとめる

基準はPR #651を含むmaster 84e80099。JG09Cの前段として比較した。

**変更:** WorkerはGraphのJobの終端処理で取得したmutexを、次の仕事の取得まで保持する。後続の公開に伴う通知は、次の仕事を取ってmutexを解放した後に送る。runの完了、例外の破棄、Poolの終了があるときは、従来どおり先にmutexを解放する。未完了のrunはregistryも所有するため、mutexを保持したままWorkerの所有権を手放しても破棄されない。

通常Jobはcaptureの破棄をmutexの外で行う必要があり、経路を変更していない。通常Jobにも広げた版をParallelFor（16・256区画、処理3種類、交互に12回）で比べたが、変更前との中央値の差は各条件の実行間のばらつきに収まった。

**検証:** Linux、GCC 13.3とClang 18の-O2 -DNDEBUGでDG01–09、OPT01、OPT02が成功。JS01–08はGCCの-O2で成功。TSanとASan/UBSanでもすべて成功し、診断なし。OPT02は、通常Jobのcaptureと、保存されない例外・差し替えられた例外が、mutexの外で破棄されることを検査する。検証用コピーで、通常Jobでもmutexを保持し続ける、例外があっても保持し続ける、後続の通知を省く変更を個別に入れ、試験が失敗することを確認した。依存監査も成功。MSVCでの試験とWindowsでの計測は未実施。

**計測:** JG09と同じ環境と条件で、変更前後を交互に5回実行した。再利用Graphの中央値の中央値（µs）。

| 形状 | 小 | 中（約6.5 µs） | 大（約65 µs） | 偏りあり |
|---|---:|---:|---:|---:|
| Chain | 54.52 → 48.31 | 1,732.48 → 1,737.53 | 16,481.54 → 16,574.24 | 3,280.15 → 3,271.67 |
| 独立 | 111.24 → 103.00 | 642.97 → 658.80 | 4,484.09 → 4,319.29 | 1,157.25 → 1,157.23 |
| 分岐・合流 | 81.90 → 75.06 | 572.69 → 542.24 | 4,376.93 → 4,345.74 | 1,082.41 → 1,040.81 |
| 疎DAG | 137.39 → 145.23 | 683.41 → 649.46 | 4,452.50 → 4,348.32 | 1,258.44 → 1,280.60 |
| 独立の後に直列 | 91.19 → 84.86 | 1,002.22 → 992.62 | 7,964.79 → 7,922.73 | 1,746.96 → 1,722.09 |
| 5形状の幾何平均の変化 | −5.9% | −1.7% | −1.3% | −0.8% |

ほとんどの条件で、変更前後の5回の範囲は重なる。重ならないのは分岐・合流の偏りありだけ。疎DAG・小は5.7%長い。内積の再利用Graphは4要素で64.57 → 71.54 µs、1,024要素で66.79 → 72.04 µsと長く、65,536要素で84.39 → 83.86 µs、1,048,576要素で465.10 → 450.22 µs。これらも5回の範囲は重なる。

JG09の試作で見た独立・中の短縮（614.0 → 533.9 µs）は再現しなかった。試作は受付の通知もロック外に出しており、条件が異なる。独立・中のgapも1.52のままで、ロックの取得回数を減らすだけでは中粒度の損失は減らない。

JG09と同じ疎DAG（各3,600 run、交互に6回）で、実行可能なJobが残ったままWorkerが2 msを超えて動かない区間は、変更前1件、変更後1件。

**採用判断:** 効果は主に小さなJobに限られ、最大でも約11%。PR #652で採用した。JG09Cは保留とし、着手前に中粒度の損失の内訳を計測する。

### 中粒度の損失の内訳（Linux）

master 378a91feの検証用コピーに時刻の記録を加え、JG09と同じ環境で計測した。独立した256 Job、1 Job約6.5 µs、4 Worker、再利用Graph。製品コードは変更していない。Windowsの結果は次節に示す。

#### 1 Workerあたりの内訳（µs、各回の平均値の範囲）

計測用の時刻取得の費用を含む。

| 区間 | 時間 | 回数 |
|---|---:|---:|
| Jobの実行 | 416–428 | 6回 |
| 最初のJobを始めるまで | 61–121 | 6回 |
| ロック待ち | 40–66 | 6回 |
| ロック保持 | 16–17 | 6回 |
| ロック解放 | 23–25 | 3回 |
| 他のWorkerの終了待ち | 6–15 | 3回 |

#### Workerの不参加

runの12–31%（600回中72・131・187回）で、4 Workerのうち1本以上が、1件もJobを実行しないままrunが終わった。
Workerを別々の論理CPUに固定すると、600回中0・0・1回になった。

#### 条件を変えた比較（JobGraphBenchmarks、交互に3回、中央値の中央値、µs）

- 固定: Workerを別々の論理CPUに固定する。
- 短い再試行: 終端処理のロックを、休眠する前に最大200回取り直す。

| 条件 | 現在 | 固定 | 短い再試行 | 両方 |
|---|---:|---:|---:|---:|
| 独立・中 | 634 | 507 | 631 | 477 |
| 疎DAG・中 | 666 | 570 | 642 | 505 |
| 分岐・合流・中 | 537 | 541 | 512 | 504 |
| 独立・小 | 100 | 95 | 138 | 123 |
| 内積 1,048,576要素・再利用Graph | 455 | 357 | 458 | 353 |
| 内積 1,048,576要素・既存Jobs | 484 | 528 | 483 | 533 |

5形状の幾何平均の変化（再利用Graph）

| Jobの大きさ | 固定 | 短い再試行 | 両方 |
|---|---:|---:|---:|
| 小 | −3.4% | +8.5% | +2.8% |
| 中 | −8.6% | −2.6% | −14.5% |
| 大 | −1.1% | +1.4% | −2.0% |
| 偏りあり | −10.4% | −0.7% | −11.7% |

**判断:** この環境で最も大きい損失は、Workerの参加の遅れと不参加。固定は既存Jobsの一部を遅くしたため、この結果だけでは採用しない。JobGraphBenchmarksに参加状況（absent_runs、last_join_us）と、比較用の`--pin-stride=N`を追加し、Windowsで同じ現象の有無を確認してから施策を決める。

### Windowsでの確認

環境は、Windows 11 Home（10.0.26300）、Intel Core i9-10900K（10コア、20論理プロセッサ）、MSVCのRelease。JobGraphBenchmarksを、固定なし、`--pin-stride=1`、`--pin-stride=2`で交互に3回ずつ、4 Workerで実行した。普段のアプリは起動したままで、CPU使用率は計測前後とも7%。値は3回の中央値。

| 再利用Graph（µs） | 固定なし | stride=1 | stride=2 | 固定なしのgap | 固定なしのabsent_runs |
|---|---:|---:|---:|---:|---:|
| 独立・中 | 342.90 | 371.40 | 352.70 | 1.08 | 0% |
| 分岐・合流・中 | 358.00 | 382.30 | 358.00 | 1.13 | 0% |
| 疎DAG・中 | 353.00 | 373.90 | 351.20 | 1.10 | 0% |
| 独立の後に直列・中 | 606.80 | 597.00 | 595.70 | 1.91 | 0% |
| 独立・小 | 46.90 | 50.80 | 49.60 | 52.14 | 6.0% |
| 内積 1,048,576要素 | 261.70 | 265.00 | 282.70 | — | — |

4 Workerの中・大・偏りありでは、Chainを除くすべての形状で、固定なしのabsent_runsは3回とも0%だった。Linuxで見つかった不参加は、この環境では小さなJobに限られる。固定は独立・中を短縮しなかった。

19 Workerで1回だけ実行した結果は、独立・中がgap 2.73・absent_runs 12.0%、独立・大がgap 1.16・absent_runs 0%。

**MSVCでの検証:** 同じPCのWindows PowerShell 5.1で、scripts/test-windows-jobs.ps1がDebug・Releaseとも成功した（JS01–08、DG01–09、OPT01、OPT02、ベンチマーク。警告0件）。初回は、ベンチマークとWindows.hのAddJobマクロの衝突、同時刻の記録を重なりとする試験の誤判定、スクリプトの終了コードの取得漏れで失敗し、いずれも試験側を修正した。計測値は修正前のコミットのもので、以後に製品コードの変更はない。

**採用判断:** WorkerのCPU固定は採用しない。ロックの短い再試行も、Linuxで小さなJobを遅くしたため採用しない。4 Workerの中粒度では、独立・中のgapが1.08で、JG09Cに着手する根拠はない。Worker数を増やしたときの中粒度の損失は、1回だけの計測のため、施策の前に再計測が必要。

## 18. 共通テスト対応表

| ID | 検証項目 | 開始段階 | 合格条件 |
|---|---|---|---|
| JS01〜04 | Basic/Future/Worker生成/終了 | JG01 | 既存互換、例外伝達、受付済み完了、停止後拒否 |
| JS05〜06 | JobGroup/Counter/Wait | JG02 | Seal一貫性、全受付済み終端、Underflowなし |
| JS07〜08 | ParallelFor | JG03 | 正常時全Index一度、失敗時drain、ネスト安全 |
| DG01〜03 | Static DAG・エラー・入次数 | JG04 | 全辺順序、循環/自己依存等拒否、Graph回帰 |
| DG04〜06 | 実行・結果・失敗 | JG05 | 依存順、exactly-once、skip伝播、寿命 |
| DG07〜08 | 同時受付・停止・stress | JG06 | 安全な終端、競合の診断なし、再現性 |
| INT01 | CpuDotProduct | JG07A | 固定縮約順、許容差、旧方式比較 |
| INT02 | ParallelDeserialize | JG07B | エラー順・output commit・取消契約 |
| INT03 | SPH | JG07C | 粒子/統計/近傍/cache/CFL、例外drain |
| INT04 | Scene async | JG07D | CPU準備とMain Thread境界、ロード失敗 |
| DG09 | 再実行・診断 | JG08 | fresh run state、正しい計器、比較計測 |
| OPT01〜 | 個別性能施策 | JG09 | 改善・回帰・安全性 |

### 18.1 実行方針・コマンド候補

新規スクリプトの契約案（未作成・未実行）:

```powershell
# JG01以降: 新規提案スクリプト
powershell -ExecutionPolicy Bypass -File scripts/test-windows-jobs.ps1 -Configuration Debug
powershell -ExecutionPolicy Bypass -File scripts/test-windows-jobs.ps1 -Configuration Release

# JG04以降: 既存Graph回帰
powershell -ExecutionPolicy Bypass -File scripts/test-windows-graph.ps1 -Configuration Debug
powershell -ExecutionPolicy Bypass -File scripts/test-windows-graph.ps1 -Configuration Release
```

```bash
# 既存監査。JG04でFoundationの承認済み利用先を追加した版を使用
python3 scripts/audit-graph-includes.py --cxx g++
python3 scripts/audit-graph-includes.py --cxx clang++
```

standalone testは最低限の製品cppをC++23/-pthread（Linux）、MSVC /std相当でリンクする。実際のコンパイルフラグは既存scripts・Raven.Library.props等と照合。LinuxはTSanとASan/UBSanを別のexe/構成で実行し、Debug/Releaseに相当する最適化条件を記録。Windowsはx64 Debug/Releaseと /W4 等、利用可能なVS2026実機で確認する。MSBuildは対象Foundation→関係プロジェクト→必要に応じ全体。既存テストスクリプトの実引数は実行時に確認。CIへの追加は承認された範囲のみ。

### 18.2 性能試験

| 指標 | 取得方法 | 比較の注意 |
|---|---|---|
| Compile time | 辺構築・検証・Topo・初期state個別計測 | cold/warm分離 |
| Graph execution overhead | 実Jobが極小のDAG | 同数Job/辺、受付と実行を分離 |
| Queue wait / dependency wait | Ready登録/Worker開始/先行解決時刻 | 定義を混同しない |
| Worker utilization | active時間/観測時間 | caller参加は別計上 |
| allocation count / bytes | 計測用allocator/専用exeのみnew/delete計数 | 本番のグローバル置換はしない |
| throughput / latency | 件数/秒、中央値/p95/p99 | fixed seed、warm-up、複数試行 |
| 実処理フレーム | Numerical/Data/SPH同条件 | 旧Serial/旧Jobs/Graph、CPU/GPU混在区別 |

比較条件（CPU、OS、コンパイラ、構成、Worker数、粒度、V/E、試行数、計測on/off、基準SHA）を保存。短い処理でGraph計算費用が支配的なら直列/既存Jobsを選ぶ。性能試験は達成値と未計測項目を区別する。

## 19. 主要リスク、採否判断

| リスク | 重要度 | 対応/判断 |
|---|---|---|
| 依存未解決Jobの待機 | P0 | Readyのみ投入、Worker Wait禁止、1 Worker test |
| 例外/停止/受付途中失敗 | P0 | 事前確保、原子的受付、終端回数、drain、failure injection |
| 外部データの寿命切れ | P0 | run owns callable/state、借用期間契約、handle破棄試験 |
| 複数先行の可視性 | P0 | mutex同期、Atomic化は別検証 |
| JobGraphとPhysicsの誤った依存 | P0 | 全Density barrier、固定縮約順、共有書き込み監査 |
| Graph↔Jobs依存逆転 | P1 | 依存監査・Foundation所属検証 |
| 不要なGraph構築費用 | P1 | Compile/Execute分離、JG08再利用、旧方式維持 |
| メインスレッド制約違反 | P0 | Scene/GPU/Window/CacheはWorkerから直接操作しない |
| 最適化複雑化 | P2 | JG09条件付き、施策別PR・比較 |
| Graph一般の拡張の乱発 | P2 | SCC/彩色/CSR等は需要と別承認。初期Graph配下変更不要 |

## 20. 運用・進捗記録テンプレート

マイルストーンID:
- 開始承認日時:
- 基準SHA / 作業ブランチ:
- 承認された目的・対象ファイル:
- 実装内容・設計差分:
- テストコマンド / 環境 / 終了コード:
- 成功・失敗件数 / Warning:
- ベンチマーク条件 / 結果:
- 未実行・残リスク:
- PR URL / merge状態:
- 完了条件を満たしたか:
- 次マイルストーンの開始承認: 未承認

全マイルストーンについてユーザーの承認を得るまでは未着手として管理する。本書の作成はJG00承認やJG01実装完了を意味しない。

## 21. 将来構想（初期ロードマップの外側）

Graph理論の共有基盤を利用して Frame Task Graph（CPU処理の順序）、Animation Graph、Asset Dependency Graph、Physics Island/Constraintカラーリング、Render Graph、GPU Compute Graphへ発展できる。CPU JobとGPU fence/barrier、Main Thread制約を同じExecutorで無理に処理しない。JobGraphはCPU依存実行、Graphは純粋な構造解析の責務を維持する。

## 22. 根拠資料

基準コミット: https://github.com/kou42/Raven/tree/51707867f2e81f0b418a94fcad385fa51f0a94f7

- 既存JobSystem Roadmap: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/roadmap/new/JobSystem_Roadmap.md
- Graph Theory Roadmap (GT05検証記録含む): https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/roadmap/new/computational_science/Raven_Graph_Theory_Roadmap.md
- GT00 Baseline: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/roadmap/new/computational_science/Raven_Graph_Theory_GT00_Baseline.md
- Graph実装: https://github.com/kou42/Raven/tree/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Graph
- Jobs実装: https://github.com/kou42/Raven/tree/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Core/Jobs
- SPHSolver: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Physics/Fluid/SPHSolver.cpp
- CpuDotProduct: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.cpp
- ParallelDeserialize: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Data/Serialization/ParallelDeserialize.inl
- SceneTransitionController: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven/Scene/SceneTransitionController.cpp
- Foundation登録: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/Root/Root/Raven.Foundation.Items.props
- Graph監査: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/scripts/audit-graph-includes.py
- AGENTS.md: https://github.com/kou42/Raven/blob/51707867f2e81f0b418a94fcad385fa51f0a94f7/AGENTS.md

前回の関連ファイル調査に基づき、本書作成時にmasterが同じSHAであることを再確認した。Notion運用ガイドとRaven開発・C++実装・技術調査スキルは同セッションで確認済み。今回のAPI/ファイル分割、テスト名、同期方式は新規提案であり、コンパイル済みではない。既存GT05の試験通過は当時のロードマップの記録であり、今回の再実行結果ではない。ローカル未コミット変更、実行時の未知の利用経路、現行性能は未確認。

**次の作業:** JG00の対象・決定事項をレビューし、リポジトリへの計画反映とJG01開始を個別に承認する。
