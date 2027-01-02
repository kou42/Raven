---
schema_version: 1
id: raven-physics-standalone-phs10-implementation
title: "Raven Physics Standalone — PHS10 外部実験での利用実証"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-02"
scope: "インストールした物理ライブラリを、Ravenの実験の契約（Runner、記録、再生、一括実行）から描画なしで使う例、計測、採否の判断。"
status_evidence: "Linux GCC 13.3のDebug・Releaseで、実験の例の4,673項目が成功。ASan/UBSanとTSanで指摘なし。同じ場面をSceneの経路と300 Step比較し、3場面でビット一致。既存の実験のテスト4件とScene Rewind 751項目が成功。Windowsは標準のCIで確認する。"
tags: [physics, standalone, cpu, experiment, headless, benchmark]
---

# PHS10 — 外部実験での利用実証

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [#697](https://github.com/kou42/Raven/pull/697) マージ後の `b2859665`。
- 承認: 2027-01-02 15:44 JST、ユーザーからPHS10の対応開始の依頼を受領。
- 動く例: [`Root/Tests/PhysicsStandalone/ConsumerExperiment`](../../Root/Tests/PhysicsStandalone/ConsumerExperiment)
- 対象外: AIの学習、RavenLabの画面、新しい物理分野や公開APIの追加、Python / C#、GPUの一括実行、状態の保存と復元。

## 1. 実装

- **実験の例:** `RigidBodyPushEnvironment`。床の上の箱を水平な力で押し、目標の位置で止める。他の箱を最大256個置ける。採用済みの分野から、剛体の `RigidBodyWorld` を使った。
- **依存:** 物理のヘッダーとライブラリは、インストールしたパッケージだけを使う。実験の仕組み（`Raven/Experiment`、`Raven/Data`）はソースからビルドする。Scene、Renderer、ウィンドウは使わない。
- **一括実行:** `RunEnvironmentBatch` を加えた。既存の `RunExperimentBatch` は振動子の環境に固定されていたため、環境を作る関数をrunごとに渡せる入口が必要だった。両方が同じ処理を使い、既存の入口の動作は変えていない。

物理ライブラリの計算、公開API、既定値、ソースの一覧は変えていない。

### 責務の分け方

| 対象 | 担当 |
| --- | --- |
| run ID、seed、固定時間、観測、actionの形式 | 既存の `RunManifest`、`ExperimentSchema` |
| tick、予算、中断 | 既存の `ExperimentRunner` |
| 剛体の状態 | 環境ごとに1つの `RigidBodyWorld`。環境の間で共有しない |
| 記録と再生 | 既存の `RunStore`、`VerifyReplay` |
| 並列の実行 | 利用側が所有する `JobSystem`。1つのrunは1つのworkerで進める |

**再生は状態の復元ではない。** 初期状態からactionを与え直し、記録と比べる。SceneのReplayとMuninnが扱う途中の状態の保存と復元には、対応しない。

## 2. 検証

`ExperimentPhysicsTests` が次を確認する。

- 環境を通した結果と、`RigidBodyWorld` を直接進めた結果が一致する。
- 同じ設定、seed、actionから、同じ結果になる。再生の照合は300 Stepでビット一致した。
- 4つのWorldを交互に進め、途中で1つを破棄しても、単独で進めた結果とビット単位で一致する。
- workerが0、1、2、4のどれでも、一括実行の結果が一致する。
- 物理のStepが失敗しても、状態、時刻、次のStepの力に影響しない。途中で失敗した記録は完成品として公開せず、失敗した位置と理由を残す。
- 中断、Step数とメモリの上限、無効な設定、1つのrunだけの失敗を、他のrunへ影響させずに報告する。

| 環境 | 内容 | 結果 |
| --- | --- | --- |
| Ubuntu 24.04、GCC 13.3 | `test-physics-standalone.py` のJobs/Heap Debug（実験の例を含む）、Serial/標準 Release | 成功 |
| 同上 | 実験の例のRelease | 成功（4,673項目） |
| 同上、ASan/UBSanとTSan | ライブラリと実験の例のDebug | 指摘なし |
| 同上 | 既存の `test-linux-experiment.sh` のDebug・Release | 成功 |
| 同上、Clang 18.1 | 既存の `test-linux-scene-rewind.sh`（Sceneの実験の接続を含む） | 成功（751項目） |

`test-physics-standalone.py` に実験の例を加えた。標準のCIのうち、Jobsが有効なCPUの構成（WindowsとLinux、DebugとRelease）が毎回実行する。Linuxでは、物理のヘッダーをパッケージだけから読むことも調べる。Jobsのないパッケージでは、CMakeが理由を示して止まることを確認する。

## 3. 計測

Intel Xeon 2.10 GHz、4コアの仮想マシンで、2027-01-02に計測した。他の機種、Windows、Jobs以外の構成では計測していない。

### Sceneを使う経路との比較

同じ箱、床、力の列を、`SceneEnvironmentAdapter` とSceneの経路でも進めた。300 Stepを7回、Clang 18.1の `-O2` で比べた。表の時間は中央値である。

| 箱の数 | 1 Step（独立 / Scene） | 準備（独立 / Scene） | メモリ（独立 / Scene） | 300 Stepの結果 |
| --- | --- | --- | --- | --- |
| 1 | 6.5 / 13.3 µs | 3.8 / 11.2 µs | 2 / 299 kB | ビット一致 |
| 16 | 67.6 / 92.8 µs | 18.3 / 36.8 µs | 41 / 365 kB | ビット一致 |
| 64 | 106.7 / 166.4 µs | 51.5 / 53.2 µs | 158 / 567 kB | ビット一致 |

- メモリは、独立の側がWorldの申告値（`GetAllocatedBytes`）、Sceneの側が実際の確保量である。Sceneの側には、剛体以外の機能の領域も含まれる。
- Sceneの経路は、既存の `test-linux-scene-rewind.sh` が選ぶ313個のソース（テストを含む）と、使わない関数を未解決のままにするリンクで動かした。独立の側は、インストール済みのライブラリに、実験の仕組み17個と環境1個を加えるだけで済む。

### 一括実行と記録

`ExperimentPhysicsBenchmark` の結果である。GCC 13.3、Release、64 run × 300 Step、3回の中央値。

| 箱の数 | 並列なし | worker 1 | worker 2 | worker 4 |
| --- | --- | --- | --- | --- |
| 1 | 15.9万 Step/秒 | 11.8万 | 30.0万 | 55.6万 |
| 16 | 1.29万 Step/秒 | 1.34万 | 2.55万 | 5.03万 |

記録は1 Stepあたり944 byteだった。箱が16個の場合、記録を含む1 Stepは平均87 µs、照合を含む再生は平均110 µsだった。

## 4. 採否の判断

**描画なしの剛体の実験には、独立したライブラリを採用する。**

- 結果は、比べた3場面でSceneの経路とビット単位で一致した。
- 1 Stepの時間とメモリは、比べた3場面ですべてSceneの経路より小さかった。
- worker 4で、並列なしの3.5〜3.9倍の処理量になった。
- SceneとRavenLabへの依存は増えていない。

次の場合は、Sceneの経路を使う。独立したライブラリは対応していない。

- キャラクター、アニメーション、Ragdollを使う実験。
- 途中の状態の保存と復元、Muninnの巻き戻しが必要な実験。

流体、熱などの他の分野、Python / C#、GPUの一括実行、RavenLabの画面からの利用は、この判断に含めない。必要になった時点で、別の計画と承認を得る。

## 5. 未確認

- Windowsでの処理量とメモリ。CIは動作だけを確認する。
- 剛体以外の分野を使う実験。
- 4,096 Stepを超える実験。既存の記録の上限である。
- Raven本体の全体の実行回帰。
