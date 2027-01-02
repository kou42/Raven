# Raven ロードマップ

技術分野別の実装計画・設計基準・検証記録の入口です。承認ゲートは [AGENTS.md](../AGENTS.md#11-マイルストーン承認ゲート) を優先します。

- 初回一覧の調査基準: [master 8b54c428](https://github.com/kou42/Raven/commit/8b54c428cde14e0b2a62708ae4b50e02466b94d5)（PR #673 マージ後）。
- 初回一覧作成日: 2027-01-01（JST）。
<!-- roadmap:summary:start -->
- 現在の一覧: 112件（Markdown 111、その他 1）。計画47件、付随資料65件。本READMEは別集計。
- 計画の状態: unreviewed 2、draft 5、planned 0、in-progress 19、validating 7、completed 14、on-hold 0、cancelled 0、superseded 0。付随資料は集計対象外。
<!-- roadmap:summary:end -->
- 初回ステータスは文書本文・付随記録に基づく**文書上の暫定分類**であり、現行コードの再監査、ビルド・再計測、開始・終了の新規承認ではない。本文の確定範囲・承認・検証結果を優先する。
- `completed` は明示された採用範囲のみを対象とし、未採用・追加診断・未検証条件を消去しない。古い記録と後続の検証は区別する。

## 1. 配置規約

進捗別フォルダ（new / proceed / close / closed）は再作成しない。計画のライフサイクルが変わってもパス・IDを維持する。主目的の分野に1つの正本を置き、他分野から相対リンクで参照する。分野・サブ分野が増える場合は関連する計画がある段階で作成する。既存ファイル名、Phase番号、履歴を原則保持する。

<!-- roadmap:domains:start -->
| ディレクトリ | 責務 | 件数 |
| --- | --- | ---: |
| [`animation/`](animation/) | Animation / Animator / Motion / Pose | 1 |
| [`character/`](character/) | Character / Character Controller / Locomotion | 2 |
| [`computational_science/`](computational_science/) | 計算科学横断計画（Math・Geometry・Physics・Graph） | 33 |
| [`core/`](core/) | Core / Memory / Containers / Jobs | 4 |
| [`data/`](data/) | Data / Serialization | 1 |
| [`diagnostics/`](diagnostics/) | Diagnostics / Debug | 1 |
| [`geometry/`](geometry/) | Geometry | 2 |
| [`infrastructure/`](infrastructure/) | プロジェクト構成・ビルド・開発ツール（launcher / project_organization） | 9 |
| [`math/`](math/) | Math | 4 |
| [`physics/`](physics/) | Physics（破壊表現は destruction/） | 26 |
| [`raven_ai_lab/`](raven_ai_lab/) | AI / Lab / Experiment（既存の統合計画を維持） | 6 |
| [`rhi/`](rhi/) | Renderer/RHI・Compute・PlatformのGPU基盤 | 6 |
| [`scene/`](scene/) | Scene / ECS / Runtime / Muninn | 13 |
| [`ui/`](ui/) | UI / Editor UI | 4 |
<!-- roadmap:domains:end -->

分類例: GPU Compute共通基盤は rhi、GPU流体最適化は physics、JobGraph導入は core、計算科学のGraph Theoryは computational_science。Math/Geometry/Physicsを横断する計算科学計画とRavenAI/Labの統合計画は分割しない。

docs/ は設計仕様・理論・ADR・利用ガイドの管理場所。既存の [Physics文書の管理規約](../docs/Physics/README.md#文書の管理規約) と docs/Physics/Roadmap/ を維持し、無断で移動・複製しない。仕様は既存の正本を参照する。

## 2. ステータスと検証状況

| status | 意味 |
| --- | --- |
| unreviewed | 既存文書の状態が不明・矛盾し、採用範囲や完了条件の再照合が必要 |
| draft | 設計案、実装着手未承認 |
| planned | 計画・対象範囲が承認済み、実装未着手 |
| in-progress | 本計画の作業を開始し未完了（次の開始承認待ちを含む。現在実行中を意味しない） |
| validating | 採用範囲の実装記録あり、検証・完了判定が残っている |
| completed | 採用範囲の完了条件を満たす記録あり。対象外・未検証範囲を明記 |
| on-hold | 明示的に保留された計画 |
| cancelled | 明示的に中止された計画 |
| superseded | 後継計画へ置き換わった計画（後継リンクを必須とする） |

承認待ちと保留は区別する。承認済みのPhaseが一部完了していても、ロードマップ全体を自動で completed にしない。後で不具合・未達が確認された場合は根拠を残して状態を戻す。

検証は status と独立に `verification` を使用する。対象構成、実行コマンド、基準コミット、テスト結果、未検証項目、失敗・残課題を本文に記録する。

| verification | 意味 |
| --- | --- |
| unknown | 記録不足・未照合 |
| not-run | 対象範囲で検証未実施と明記 |
| partial | 一部検証済み。未検証条件あり（失敗を隠さない） |
| passed | 定義された対象条件の検証成功を記録 |
| failed | 対象条件に未解決の検証失敗あり |
| not-applicable | 文書のみ等、当該検証が適用外。理由を記録 |

追加診断の未達を、本来の採用範囲の合格と混同しない。CPU・GPU・Windows実機・その他環境は必要に応じ個別に記録。文書に書かれた結果を再実行したものとして扱わない。

## 3. Markdownメタデータ規約（schema 1）

新規の計画書・付随Markdownおよび次回の承認済み改訂で YAML Front Matter を導入する。既存文書には行番号参照があるため、初回は一括挿入せず`scripts/roadmap-legacy.json` を初期分類の正本として使用する。既存Markdownにメタデータを導入する同じPRで対応するlegacy項目を削除し、新規ファイルをlegacyへ追加しない。既存ファイルを改訂するときは行番号参照への影響を確認し、見出しリンクまたは固定コミット参照を優先する。既存CSVは改変しない。

例（架空の新規計画）:

```yaml
---
schema_version: 1
id: math-example
title: "数学基盤の追加計画"
category: math
document_type: roadmap
status: draft
verification: not-run
reviewed_at: "2027-01-01"
scope: "提案する追加機能の初期範囲"
status_evidence: "本文の目的・承認・進捗節"
tags:
  - numerical
---
```

| キー | 要件 |
| --- | --- |
| schema_version | 整数 1。規約の互換性変更は別途承認 |
| id | リポジトリ内で一意、安定した英数字・ハイフン・アンダースコアのID。パス・statusに依存しない |
| title | 文書タイトル（文字列） |
| category | roadmap/ 直下の分野名。サブフォルダ名とは区別 |
| document_type | roadmap / baseline / implementation-record / validation / analysis / guide / checklist |
| status | roadmapでは必須。他の文書は省略（親の状態を継承・推測しない） |
| verification | roadmapでは必須。付随資料では記録上必要な場合のみ |
| reviewed_at | 状態確認日（JST、ISO YYYY-MM-DD、引用符付き文字列）。ビルド日を意味しない |
| scope | roadmapでは必須。判定対象の採用範囲 |
| status_evidence | roadmapでは必須。本文の節、付随文書・PR等の判定根拠 |
| parent_id | 付随資料で親IDが付与済みなら記録。それまでは本文の相対リンクで対応 |
| superseded_by | status が superseded のとき必須。後継IDと本文リンクを保持 |
| tags / dependencies / priority | 必要時の任意項目。dependenciesは既存ID、priorityは承認済みの値のみ |

付随資料には計画のライフサイクルを付与しない。例:

```yaml
---
schema_version: 1
id: math-example-baseline
title: "数学基盤の設計基準"
category: math
document_type: baseline
parent_id: math-example
---
```

READMEは計画のメタデータが存在する場合その要約、未移行文書では本文根拠に基づくインデックス。矛盾があれば根拠を確認し、推測による補完をしない。正式な進捗変更は本文・メタデータ・READMEを同一PRで更新する。

## 4. 計画・付随資料一覧

リンクは本READMEからの相対パス。未移行計画の状態は初回調査基準の記録から判断し、メタデータ導入済みの計画はその記載を使用する。付随資料の「—」は独立した進捗を管理しないことを意味する。

<!-- roadmap:inventory:start -->
### animation/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_AnimationSystem_Separation_Roadmap.md](animation/Raven_AnimationSystem_Separation_Roadmap.md) | roadmap | validating | ANS01〜ANS07: Scene依存分離、CPU Animation境界、Batch/Job/Standalone Library計画；根拠: ANS01〜03 #699〜701統合、ANS03 CI成功。ANS04 #702統合。ANS05 #703、ANS06 #704統合、Windows Debug/Releaseビルド成功。ANS07 CMakeの独立ライブラリ、LinuxのDebug/Releaseでインストールと外部利用まで成功、PR確認待ち。Windows Scene回帰の実行は未検証（§11）；検証: partial；確認日: 2027-01-02 |

### character/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_CharacterController_Separation_Roadmap.md](character/Raven_CharacterController_Separation_Roadmap.md) | roadmap | in-progress | CCS00〜CCS06: CharacterControllerのScene/ECS・PhysicsWorld・入力デバイス・glTF依存分離、既存挙動維持、SceneなしのCPU実行検証；根拠: 本文 §1（承認範囲）、§7（各マイルストーン）、§10（完了判定）；検証: partial；確認日: 2027-01-03 |
| [CCS00_Baseline.md](character/CCS00_Baseline.md) | baseline | — | — |

### computational_science/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_Advanced_Numerical_Roadmap.md](computational_science/Raven_Advanced_Numerical_Roadmap.md) | roadmap | completed | 採用範囲（AN/AC）。Master 完了記録、AN/AC 検証記録。発展的ソルバー等は未実装。 |
| [Raven_Advanced_Signal_Roadmap.md](computational_science/Raven_Advanced_Signal_Roadmap.md) | roadmap | completed | 採用範囲（SG/SGA）。Master 完了記録、§7–8。全組合せ・他adapter・Scene lifecycleは未検証。 |
| [Raven_Computational_Science_CS0_Completion_Roadmap.md](computational_science/Raven_Computational_Science_CS0_Completion_Roadmap.md) | roadmap | completed | CSV00〜07。冒頭およびCS0終了判定。ユーザー承認済み。構成依存の未検証範囲はBaseline。 |
| [Raven_Computational_Science_Roadmap.md](computational_science/Raven_Computational_Science_Roadmap.md) | roadmap | completed | CS0、Phase 1〜9の採用範囲。完了記録。全条件合格は保留、追加診断の未達・制約はEI §8。後続RC18と区別。 |
| [Raven_Continuum_Roadmap.md](computational_science/Raven_Continuum_Roadmap.md) | roadmap | completed | 採用範囲（CM/CA）。冒頭、§9〜19、Master 完了記録。各節の未検証・残課題を維持。 |
| [Raven_Control_Roadmap.md](computational_science/Raven_Control_Roadmap.md) | roadmap | completed | 採用範囲（CT/CTA）。冒頭、§11–12、Master 完了記録。GUI人型Asset・GPU等は未検証。 |
| [Raven_DEC_Roadmap.md](computational_science/Raven_DEC_Roadmap.md) | roadmap | completed | DE00〜04、DA00〜07の採用範囲。冒頭および§20の完了記録。3D拡張、大規模・float等の未検証範囲を維持。 |
| [Raven_Engine_Integration_Roadmap.md](computational_science/Raven_Engine_Integration_Roadmap.md) | roadmap | completed | Phase 9の採用範囲。冒頭・§8.5。追加診断の失敗・環境制約・全条件の合格保留を維持。後続RC18と区別。 |
| [Raven_Graph_Theory_Roadmap.md](computational_science/Raven_Graph_Theory_Roadmap.md) | roadmap | completed | GT00〜05の採用範囲。§13とMaster 完了記録。各検証環境・残課題は本文。 |
| [Raven_Large_Scale_Optimization_Roadmap.md](computational_science/Raven_Large_Scale_Optimization_Roadmap.md) | roadmap | completed | 採用範囲（LO/LA）。冒頭と後続検証記録、Master 完了記録。各節の未検証・残課題を維持。 |
| [Raven_Ragdoll_Contact_Roadmap.md](computational_science/Raven_Ragdoll_Contact_Roadmap.md) | roadmap | completed | RC18採用条件の範囲。RC18測定結果と採用判定：1機種・1Asset・静的水平床で全条件達成。描画目視等は未検証。 |
| [Raven_Stochastic_Roadmap.md](computational_science/Raven_Stochastic_Roadmap.md) | roadmap | completed | 採用範囲（ST/STA）。§8・§10とMaster 完了記録。各節の未検証・残課題を維持。 |
| [Raven_Advanced_Numerical_AN00_Baseline.md](computational_science/Raven_Advanced_Numerical_AN00_Baseline.md) | baseline | — | — |
| [Raven_Advanced_Signal_SG00_Baseline.md](computational_science/Raven_Advanced_Signal_SG00_Baseline.md) | baseline | — | — |
| [Raven_Advanced_Signal_SGA00_Baseline.md](computational_science/Raven_Advanced_Signal_SGA00_Baseline.md) | baseline | — | — |
| [Raven_Computational_Science_CS0_Baseline.md](computational_science/Raven_Computational_Science_CS0_Baseline.md) | baseline | — | — |
| [Raven_Computational_Science_CS0_Include_Analysis.md](computational_science/Raven_Computational_Science_CS0_Include_Analysis.md) | analysis | — | — |
| [Raven_Computational_Science_CS0_Solver_Results.md](computational_science/Raven_Computational_Science_CS0_Solver_Results.md) | validation | — | — |
| [Raven_Continuum_CA00_Baseline.md](computational_science/Raven_Continuum_CA00_Baseline.md) | baseline | — | — |
| [Raven_Continuum_CM00_Baseline.md](computational_science/Raven_Continuum_CM00_Baseline.md) | baseline | — | — |
| [Raven_Control_CT00_Baseline.md](computational_science/Raven_Control_CT00_Baseline.md) | baseline | — | — |
| [Raven_Control_CTA00_Baseline.md](computational_science/Raven_Control_CTA00_Baseline.md) | baseline | — | — |
| [Raven_DEC_DA00_Baseline.md](computational_science/Raven_DEC_DA00_Baseline.md) | baseline | — | — |
| [Raven_DEC_DE00_Baseline.md](computational_science/Raven_DEC_DE00_Baseline.md) | baseline | — | — |
| [Raven_Engine_Integration_EI00_Baseline.md](computational_science/Raven_Engine_Integration_EI00_Baseline.md) | baseline | — | — |
| [Raven_Engine_Integration_Usage.md](computational_science/Raven_Engine_Integration_Usage.md) | guide | — | — |
| [Raven_Graph_Theory_GT00_Baseline.md](computational_science/Raven_Graph_Theory_GT00_Baseline.md) | baseline | — | — |
| [Raven_Large_Scale_Optimization_LO00_Baseline.md](computational_science/Raven_Large_Scale_Optimization_LO00_Baseline.md) | baseline | — | — |
| [Raven_Ragdoll_Contact_RC00_Baseline.md](computational_science/Raven_Ragdoll_Contact_RC00_Baseline.md) | baseline | — | — |
| [Raven_Ragdoll_Contact_RC07_Baseline.md](computational_science/Raven_Ragdoll_Contact_RC07_Baseline.md) | baseline | — | — |
| [Raven_Ragdoll_Contact_RC13_Baseline.md](computational_science/Raven_Ragdoll_Contact_RC13_Baseline.md) | baseline | — | — |
| [Raven_Stochastic_ST00_Baseline.md](computational_science/Raven_Stochastic_ST00_Baseline.md) | baseline | — | — |
| [Raven_Stochastic_STA00_Baseline.md](computational_science/Raven_Stochastic_STA00_Baseline.md) | baseline | — | — |

### core/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [JobSystem_Roadmap.md](core/JobSystem_Roadmap.md) | roadmap | draft | 設計提案。冒頭は未実装・未計測。既存Worker Poolの存在と本計画の着手を区別する。 |
| [Raven_JobGraph_Refactoring_Roadmap.md](core/Raven_JobGraph_Refactoring_Roadmap.md) | roadmap | draft | JG計画。冒頭：レビュー用設計案、未承認・未着手。 |
| [RAVEN_STL_ROADMAP.md](core/RAVEN_STL_ROADMAP.md) | roadmap | in-progress | Core Containers・Memory。Phase 6等の実装記録とPhase 9検証を参照。Phase 10を含む全完了は確認していない。 |
| [RAVEN_STL_PHASE9_VALIDATION.md](core/RAVEN_STL_PHASE9_VALIDATION.md) | validation | — | — |

### data/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [RAVEN_STRUCTURED_DATA_ROADMAP.md](data/RAVEN_STRUCTURED_DATA_ROADMAP.md) | roadmap | in-progress | Phase 0〜11の実装・残課題。冒頭：Adapter、Codec、Loopback等の実装記録。Reflection・外部通信等は未対応。 |

### diagnostics/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [RAVEN_DIAGNOSTICS_ROADMAP.md](diagnostics/RAVEN_DIAGNOSTICS_ROADMAP.md) | roadmap | in-progress | M1〜M6。冒頭：M1〜M5およびM6-Aを実装・検証、M6残り未着手。 |

### geometry/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_Computational_Geometry_Roadmap.md](geometry/Raven_Computational_Geometry_Roadmap.md) | roadmap | validating | CG00〜63の記録された採用範囲。冒頭：Stage 0〜9・11〜13実装、Stage 10限定検証。Stage 13まとめの適用範囲・未検証事項を参照。 |
| [Raven_Computational_Geometry_CG0_Baseline.md](geometry/Raven_Computational_Geometry_CG0_Baseline.md) | baseline | — | — |

### infrastructure/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_Launcher_Roadmap.md](infrastructure/launcher/Raven_Launcher_Roadmap.md) | roadmap | completed | Phase 0〜5。冒頭・Phase 5記録：実装完了。SDK実版等の未検証項目は本文。 |
| [RAVEN_PROJECT_ORGANIZATION_ROADMAP.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_ROADMAP.md) | roadmap | completed | M0〜M5の採用範囲。末尾の各M記録とM5 Audio検証。実デバイス再生等は対象外。 |
| [RAVEN_PROJECT_ORGANIZATION_M0_BASELINE.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M0_BASELINE.md) | baseline | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M0_SOURCES.csv](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M0_SOURCES.csv) | data (CSV) | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M1_FOUNDATION.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M1_FOUNDATION.md) | implementation-record | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M2_SERVICES.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M2_SERVICES.md) | implementation-record | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M3_RUNTIME_EDITOR.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M3_RUNTIME_EDITOR.md) | implementation-record | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M4_GRAPHICS.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M4_GRAPHICS.md) | implementation-record | — | — |
| [RAVEN_PROJECT_ORGANIZATION_M5_AUDIO.md](infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_M5_AUDIO.md) | implementation-record | — | — |

### math/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_Math_Geometry_Tensor_Roadmap.md](math/Raven_Math_Geometry_Tensor_Roadmap.md) | roadmap | unreviewed | G/T/V計画。冒頭は設計提案。他計画に実施記録あり。最新の全Phase対応・終了判定を別途照合する。 |
| [Raven_Math_Roadmap.md](math/Raven_Math_Roadmap.md) | roadmap | in-progress | 数学体系拡張。Stage 3/4/5/7/8の実装状況を記録。冒頭の設計提案と後続実績が混在、全完了は未認定。 |
| [Raven_Math_Geometry_Tensor_G0_Baseline.md](math/Raven_Math_Geometry_Tensor_G0_Baseline.md) | baseline | — | — |
| [Raven_Math_Phase0_Baseline.md](math/Raven_Math_Phase0_Baseline.md) | baseline | — | — |

### physics/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [ASTRO_WORLD_ROADMAP.md](physics/ASTRO_WORLD_ROADMAP.md) | roadmap | in-progress | AstroWorld・重力Solver。実装状況：Multi-rate、LOD、軌道回帰等。Sleepingは後続候補、全計画終了は未認定。 |
| [Raven破壊表現実装計画.md](physics/destruction/Raven%E7%A0%B4%E5%A3%8A%E8%A1%A8%E7%8F%BE%E5%AE%9F%E8%A3%85%E8%A8%88%E7%94%BB.md) | roadmap | in-progress | 破壊デモ。第3・4段階のDebug/OpenGL実測あり。全段階の完了判定は未確認。 |
| [Raven_GPU_Physics_Optimization_Roadmap.md](physics/Raven_GPU_Physics_Optimization_Roadmap.md) | roadmap | in-progress | GPU物理最適化。冒頭は計画案、M1検証結果・採用方針を本文に追記。全計画完了は未認定。 |
| [Raven_NumericalPhysicsCore_Roadmap.md](physics/Raven_NumericalPhysicsCore_Roadmap.md) | roadmap | unreviewed | 旧数値物理共通化計画。設計提案と実装記録が混在。docs/Physics/Roadmap側の設計修正・進捗との対応を再確認する。 |
| [Raven_Physics_Demo_Roadmap.md](physics/Raven_Physics_Demo_Roadmap.md) | roadmap | validating | D1〜D4の列挙済みデモ。冒頭：D1-1〜D4-2の実装記録、Windows目視確認記録なし。 |
| [Raven_Physics_GPU_Backend_Roadmap.md](physics/Raven_Physics_GPU_Backend_Roadmap.md) | roadmap | in-progress | GPUの物理計算を、Scene描画なしのVulkanとDirectX 12で外部から使えるようにする。；根拠: 本文§2（コード調査とシェーダーのコンパイル確認）・§7（承認記録）。PGB00で実行の契約と既存テストの基準を記録。PGB01でEncoderをScene描画用Contextから分離。PGB02〜PGB04でシェーダーの供給とVulkanの独立実行環境を追加。PGB05・PGB06でDirectX 12の独立実行環境とHLSLの流体を追加。PGB07・PGB08で計測の手順、Backendごとの利用例、CI、利用手順書を追加。GPU実機（NVIDIA RTX 3080、Windows）で統合テスト36件、OpenGLとDirectX 12の独立したテスト、計測に成功。Vulkanの独立したテストは、Loaderの通知による失敗を直して成功。AMDとIntelは未確認。；検証: partial；確認日: 2027-01-02 |
| [Raven_Physics_Standalone_Roadmap.md](physics/Raven_Physics_Standalone_Roadmap.md) | roadmap | in-progress | 既存PhysicsのCPU独立ビルド、実行・データ・Scene/RHI境界、外部利用API、および任意のGPU/Integration提供。；根拠: 本文§2.3〜§2.14・§8。#682マージ、PHS01独立Windows/Linux CI 4/4×2成功。PHS02の33/25 cpp、Linux4構成24+4 CTest、混合2構成、Jobs/Allocator/計測比較・依存監査成功。#683マージ、PHS02独立CPU CI成功。PHS03はField/Grid/SDFの7 cppを追加した40/32 cppでLinux Debug/Release・依存監査・分割前後のビット一致を確認。#684マージ、PHS03のWindows/Linux独立CPU CIとWindows Build成功。PHS04A/PHS04Bは衝突形状・接触・衝突候補の11 cppを追加した51/43 cppでLinux Debug/Release・依存監査・変更前後のビット一致を確認。#685マージ、PHS04のWindows/Linux独立CPU CIとWindows Build成功。PHS05A/PHS05Bは剛体計算と独立RigidBodyWorldの9 cppを追加した60/52 cppでLinux Debug/Release・依存監査・変更前後と新旧Worldのビット一致を確認。#686マージ、PHS05のWindows/Linux独立CPU CIとWindows Build成功。PHS06A/PHS06Bは各Domainの63 cppを追加した124/116 cppでLinux Debug/Release・依存監査・変更前後のScene経路のビット一致を確認。#688マージ、PHS06のWindows/Linux独立CPU CIとWindows Build成功。PHS07は流体と剛体の連成、剛体接触の熱伝導、固定Step、保存量の観測の7 cppを追加した131/123 cppでLinux Debug/Release・依存監査・変更前後のScene経路のビット一致を確認。#689マージ、PHS07のWindows/Linux独立CPU CIとWindows Build成功。PHS08はGPU計算13 cppとOpenGLの実行環境3 cppを、CPUライブラリから分けた任意ターゲットとして追加し、失敗時のCPU切り替えと、ソフトウェア描画でのCPU計算との一致を確認。#690マージ。PHS09はインストール、find_package、公開APIの文書、外部からの利用のCIを追加。ライセンスが未定のため外部への配布は停止。#697マージ。PHS10は描画なしの剛体の実験を、インストールしたライブラリと既存の実験の契約で実行し、Sceneの経路とのビット一致と処理量を確認して採用。GPU実機、Windowsでの全体回帰は未確認。；検証: partial；確認日: 2027-01-02 |
| [Raven_PhysicsField_Visualization_Roadmap.md](physics/Raven_PhysicsField_Visualization_Roadmap.md) | roadmap | draft | Field可視化計画。末尾に実装・ビルド検証未着手と記載。現行機能の有無は別途照合。 |
| [Raven_SPH_Optimization_Roadmap.md](physics/Raven_SPH_Optimization_Roadmap.md) | roadmap | in-progress | CPU SPH最適化。Phase 1〜8の実装・実測記録あり。Phase 9は将来候補。本文の計測条件を参照。 |
| [Raven_NumericalPhysicsCore_Phase0_Baseline.md](physics/Raven_NumericalPhysicsCore_Phase0_Baseline.md) | baseline | — | — |
| [Raven_Physics_GPU_Backend_PGB00_Contract.md](physics/Raven_Physics_GPU_Backend_PGB00_Contract.md) | baseline | — | — |
| [Raven_Physics_GPU_Backend_PGB01_Implementation.md](physics/Raven_Physics_GPU_Backend_PGB01_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md](physics/Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md](physics/Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md](physics/Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS00_Baseline.md](physics/Raven_Physics_Standalone_PHS00_Baseline.md) | baseline | — | — |
| [Raven_Physics_Standalone_PHS01_Implementation.md](physics/Raven_Physics_Standalone_PHS01_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS02_Implementation.md](physics/Raven_Physics_Standalone_PHS02_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS03_Implementation.md](physics/Raven_Physics_Standalone_PHS03_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS04_Implementation.md](physics/Raven_Physics_Standalone_PHS04_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS05_Implementation.md](physics/Raven_Physics_Standalone_PHS05_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS06_Implementation.md](physics/Raven_Physics_Standalone_PHS06_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS07_Implementation.md](physics/Raven_Physics_Standalone_PHS07_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS08_Implementation.md](physics/Raven_Physics_Standalone_PHS08_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS09_Implementation.md](physics/Raven_Physics_Standalone_PHS09_Implementation.md) | implementation-record | — | — |
| [Raven_Physics_Standalone_PHS10_Implementation.md](physics/Raven_Physics_Standalone_PHS10_Implementation.md) | implementation-record | — | — |

### raven_ai_lab/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [RavenAI_Implementation_Roadmap.md](raven_ai_lab/RavenAI_Implementation_Roadmap.md) | roadmap | in-progress | RA00〜RA12。RA00〜RA02Bは実装済み。今回の更新はRA02Bの3択以上の操作と範囲のない観測。；根拠: RA00_Baseline.mdの検証結果、本文RA02B節の実装結果、10節の進捗チェックリスト。；検証: partial；確認日: 2027-01-01 |
| [RavenAI_RavenLab_Integrated_Roadmap.md](raven_ai_lab/RavenAI_RavenLab_Integrated_Roadmap.md) | roadmap | in-progress | RC共通実験基盤。今回の更新はRC03の記録・Replay・バッチ実行。；根拠: 本文のRC03実装・検証記録と進捗チェックリスト。；検証: partial；確認日: 2027-01-01 |
| [RavenLab_Implementation_Roadmap.md](raven_ai_lab/RavenLab_Implementation_Roadmap.md) | roadmap | draft | RL実装計画。冒頭：版0.2、承認前提案。 |
| [RA00_Baseline.md](raven_ai_lab/RA00_Baseline.md) | baseline | — | — |
| [RavenLab_RL00_Baseline.md](raven_ai_lab/RavenLab_RL00_Baseline.md) | baseline | — | — |
| [RC00_Baseline.md](raven_ai_lab/RC00_Baseline.md) | baseline | — | — |

### rhi/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_GPU_Compute_Foundation_Roadmap.md](rhi/Raven_GPU_Compute_Foundation_Roadmap.md) | roadmap | in-progress | C0〜C9。冒頭と§14：C0〜8完了、C9-2実機カウンター未計測。 |
| [RAVEN_RHI_UNIFICATION_ROADMAP.md](rhi/RAVEN_RHI_UNIFICATION_ROADMAP.md) | roadmap | draft | RU00〜13改訂計画。冒頭：設計改訂であり実装着手の承認ではない。 |
| [RHI_COMPUTE_SDF_ROADMAP.md](rhi/RHI_COMPUTE_SDF_ROADMAP.md) | roadmap | in-progress | Compute/SDF、Physics連携。冒頭：Phase 00〜07確認・実装検証。後続範囲の完了は未認定。 |
| [RHI_MAINLINE_ROADMAP.md](rhi/RHI_MAINLINE_ROADMAP.md) | roadmap | in-progress | RHI本流統合。2026-09-27作業区切りとPhase 1未完了項目。RU改訂計画との最新照合は別途。 |
| [Raven_GPU_Compute_Foundation_C0_Baseline.md](rhi/Raven_GPU_Compute_Foundation_C0_Baseline.md) | baseline | — | — |
| [RHI_MIGRATION_CHECKLIST.md](rhi/RHI_MIGRATION_CHECKLIST.md) | checklist | — | — |

### scene/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [Raven_Muninn_Scene_Rewind_Roadmap.md](scene/Raven_Muninn_Scene_Rewind_Roadmap.md) | roadmap | in-progress | MN00〜06実装済み、MN07以降未承認。冒頭とID表。個別検証・非対応範囲を参照。 |
| [RAVEN_RUNTIME_ROADMAP.md](scene/RAVEN_RUNTIME_ROADMAP.md) | roadmap | in-progress | 現行Scene改善Phase 01〜06。Phase 1〜3記録を参照。独立RuntimeWorld構想は明示保留（計画全体とは区別）。 |
| [RAVEN_SCENE_GRAPH_ROADMAP.md](scene/RAVEN_SCENE_GRAPH_ROADMAP.md) | roadmap | validating | SG0〜5。SG4 CPU検証、SG5接続判断の記録。SG2/3実機描画・Demo・長時間性能は未検証。 |
| [RAVEN_SCENE_TRANSITION_ROADMAP.md](scene/RAVEN_SCENE_TRANSITION_ROADMAP.md) | roadmap | validating | Phase 1〜13 Runtime基盤。現在地点：基盤実装済み。注意点・検証条件を参照、Concrete Audio Backendは未実装。 |
| [RAVEN_RUNTIME_PHASE1_LIFETIME_AUDIT.md](scene/RAVEN_RUNTIME_PHASE1_LIFETIME_AUDIT.md) | implementation-record | — | — |
| [RAVEN_RUNTIME_PHASE2_STRUCTURAL_SAFETY.md](scene/RAVEN_RUNTIME_PHASE2_STRUCTURAL_SAFETY.md) | implementation-record | — | — |
| [RAVEN_RUNTIME_PHASE3_MEASUREMENTS.md](scene/RAVEN_RUNTIME_PHASE3_MEASUREMENTS.md) | validation | — | — |
| [RAVEN_SCENE_GRAPH_SG0.md](scene/RAVEN_SCENE_GRAPH_SG0.md) | implementation-record | — | — |
| [RAVEN_SCENE_GRAPH_SG1.md](scene/RAVEN_SCENE_GRAPH_SG1.md) | implementation-record | — | — |
| [RAVEN_SCENE_GRAPH_SG2.md](scene/RAVEN_SCENE_GRAPH_SG2.md) | implementation-record | — | — |
| [RAVEN_SCENE_GRAPH_SG3.md](scene/RAVEN_SCENE_GRAPH_SG3.md) | implementation-record | — | — |
| [RAVEN_SCENE_GRAPH_SG4.md](scene/RAVEN_SCENE_GRAPH_SG4.md) | implementation-record | — | — |
| [RAVEN_SCENE_GRAPH_SG5.md](scene/RAVEN_SCENE_GRAPH_SG5.md) | implementation-record | — | — |

### ui/

| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |
| --- | --- | --- | --- |
| [RAVEN_UI_MODERNIZATION_ROADMAP.md](ui/RAVEN_UI_MODERNIZATION_ROADMAP.md) | roadmap | validating | M0〜M7の記録範囲。M5/M7実装・検証記録。物理Monitor DPI、実機Gamepad・Runtime GPU等は未検証。 |
| [RAVEN_UI_ROADMAP.md](ui/RAVEN_UI_ROADMAP.md) | roadmap | in-progress | Phase 1〜14。冒頭と順序・進捗。Font/IME、異DPI・他Backend等の継続課題。 |
| [脱ImGuiのロードマップ.md](ui/%E8%84%B1ImGui%E3%81%AE%E3%83%AD%E3%83%BC%E3%83%89%E3%83%9E%E3%83%83%E3%83%97.md) | roadmap | validating | 移行・撤去および残るExit Gate。Phase 8撤去は検証記録参照。Phase 5/7実機・正式性能Baseline・長時間操作は残存。 |
| [RAVEN_IMGUI_PHASE7_VALIDATION.md](ui/RAVEN_IMGUI_PHASE7_VALIDATION.md) | validation | — | — |
<!-- roadmap:inventory:end -->

## 5. 更新・検証手順

1. 対象分野・正本文書・既存ID・関連計画を確認し、[AGENTS.md](../AGENTS.md) の承認ゲートに従う。
2. 目的、対象ファイル、依存、承認範囲、テスト、完了条件を記載する。既存段階の結果は削除・上書きせず日付と基準を維持する。
3. 状態変更時は本文の実績と検証条件を更新し、メタデータ・本READMEを同じPRで同期する。承認・ビルド未実施を完了扱いしない。
4. ファイル追加・移動時は相対リンク、READMEの件数・一覧、IDの重複、カテゴリ一致を検査する。歴史的な固定コミットのURLは保持する。
5. 旧進捗別フォルダを復活させない。変更ファイル・検証結果・未検証事項を報告し、PRを作成して次の承認を待つ。

既知の未収録リンクはUI Phase2/Phase4 Test Auditへの4参照、STL Phase9の過去の検証成果物への11参照。参照先は現行ツリーに存在せず、別途調査する。RM03では管理規約と一覧を整備し、既存の計画本文・検証記録・ソースを変更しない。RM04では一覧自動生成とCI検証を導入した。生成対象はHTMLコメントで囲まれた3区画のみで、手書きの規約は保持する。既存の状態分類を再評価せず引き継ぐ。

### 自動生成・検証

リポジトリルートから実行する（Python 3、依存は requirements に固定）。

```sh
python -m pip install -r scripts/requirements-roadmap.txt
python scripts/generate-roadmap-index.py
python scripts/generate-roadmap-index.py --check
python scripts/validate-roadmaps.py
python -m unittest discover -s scripts -p test_roadmap_tools.py
```

PRとmasterへのpush時に Roadmap validation が実行される。READMEの生成差分、メタデータの型・必須項目・ID参照、カテゴリ、旧フォルダ、既存文書の一覧整合性を検査する。リンクは roadmap 以下のMarkdown、docs 以下のMarkdownとAGENTS.mdからroadmapへのリンクについて、相対パス・リポジトリルートパス・現行masterのGitHubリンクの参照先の存在を確認する。外部URL、固定コミットURL、見出しアンカー、コード例、プレーンテキストのパスは対象外。Markdownの一般的なインラインリンクと参照定義を対象とし、完全なMarkdownパーサではない。

既知の欠落リンクはmanifestに文書・参照先・件数・理由を記録し、新しい欠落を許可しない。修正時は例外も同時に削除する。CIは承認・実装状況・検証結果の真実性を判定しない。状態変更は従来どおり本文の根拠と承認を確認する。

