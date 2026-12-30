# RavenLab — 数学・物理・科学技術計算 実装計画書（統合改訂版）

- 作成日: 2026-12-30 (JST)
- 対象: kou42/Raven / master
- 調査基準: [35c86b54d302e6fd35d0f46a6b4eb81c55628196](https://github.com/kou42/Raven/commit/35c86b54d302e6fd35d0f46a6b4eb81c55628196)（PR #662、MN06）
- 版: 0.2 / 承認前の提案。2026-12-30の初版（MN05B基準）を置き換える新規ドラフト。旧版は削除・変更しない。
- 正本の配置: `roadmap/raven_ai_lab/RavenLab_Implementation_Roadmap.md`（2026-12-30のユーザー指定）
- 調査・設計時の作業範囲: 読み取り・設計のみ。ソース変更、ブランチ、コミット、PR、マージなし。文書配置のみ別途ユーザー指定により実施。
- 調査方法: 前版の130ファイル静的調査を引き継ぎ、GitHubコネクタで最新固定コミットのtree（2,625 entries、2,400 blobs、truncated=false）と前版SHAとの差分（4 commits、29 files）を確認。今回さらに81ファイルを取得し関連箇所を確認した。前版表の非変更APIは差分に基づく継承であり全ファイルの逐行再レビューではない。今回のビルド・実測は未実施。
- 文書作成基準: Notion Agent Operating Guide 0.0.7、raven-development、raven-technical-research、technical-documentation、document-review、資料作成テンプレート集を参照済み。過去の方針より現行コードを優先する。
- 表記: **確認**＝ソース・設定・過去の検証記録から確認、**提案**＝新規仕様、**検証待ち**＝実機・ビルド・性能未確認。

## 0. RavenAIとの関係と共有フェーズ

本書は [RavenAI_RavenLab_Integrated_Roadmap.md](RavenAI_RavenLab_Integrated_Roadmap.md)（以下「統合計画」）と [RavenAI_Implementation_Roadmap.md](RavenAI_Implementation_Roadmap.md) とセットで使用する。共通の実験契約・ログ・時刻・環境・チェックポイントとMuninn連携の正本は統合計画（RC00〜RC05）。本書はLabのUI、科学計算アダプター、解析・可視化に責任を持つ。AIは別層のモデル・学習・方策・推論に責任を持ち、Labの画面やAIの学習器にEngineを依存させない。RA（AI）とRL（Lab）は共通RCのみを介して連携、必要時は上位のCompositionで接続する。

- RL00はRC00と同時に基準を整理し、RC01の共通値契約・I/Oが確定してからRL01/RL02Bへ進む。
- RL05の固定tick付き実験はRC02で確立した環境制御処理を再利用。RL06はRC04のMuninn連携契約とMN06を前提とする。
- RL12〜14として、前の検討で挙がった応用ツール・AI評価・逆問題の機能を段階追加する。既存数学機能があることと、アプリが利用可能であることは別。
- 旧版のRL識別子を維持する。初期はGeometry Labを独立リリースできるが、同時にRC/RAの最小実験環境を準備する。

## 1. 結論

Raven LabはRavenの数値計算・シミュレーションを対話的に利用する、開発者向け実験・解析・アセット生成環境とする。計算アルゴリズムを再実装するのではなく、既存APIをツール用の値データへ接続し、入力編集、可視化、比較、診断、保存を整える。

**最初の製品は Geometry Lab（2D点群・Delaunay/Voronoi・凸包・面積・SVG/CSV/JSON出力）を推奨する。** 10〜100点のサッカー配置分析からゲーム用の点群生成にも直接応用でき、物理やGPUの初期化を必要としない計算経路を検証できる。既存の多数の幾何テストを使えるため、Labという層を追加したことに起因する不具合を切り分けやすい。

次に少ない追加実装で価値を出せるMass Properties / Tensor / Rotation Calculator、関数解析、既存物理デモの操作性改善、制御、信号、メッシュ・FEMへ進む。Raven SDKやPython bindingは、C++の公開契約とGUI/CLI共用が安定した後に検討し、今回の必須範囲には入れない。

### 1.1 達成したい成果

- **開発:** Collision、Solver設定、慣性テンソル、保存量、収束、数値誤差を再現可能な入力で検証。
- **制作:** 点群、領域分割、メッシュ、SDF、曲線、近似係数を出力してゲーム制作へ利用。
- **学習:** 微分・積分・応力テンソル、制御、波動、流体をパラメータと結果の対応で理解。
- **解析:** アルゴリズム間差分、実行時間、反復回数、残差、実験の履歴を記録。
- **非目標:** 商用CAE相当の認証精度、汎用CAS、全GPU実装、Python配布、ネットワーク経由の操作、汎用シーンエディタの再開発。

## 2. 現行実装の棚卸し

以下のRaven内パスは特記がなければ `Root/Root/Raven/` 相対。テストは `Root/Tests/` または既存モジュールのTestsを利用する。API名は実際に読んだヘッダーから、候補のみの機能は区別して記載する。

### 2.1 数学・幾何学

| 領域 | 確認した既存API・実装 | Labでの利用 | 追加・留意点 |
|---|---|---|---|
| 微分 | Math/Calculus/Differentiation.h/.inl: DifferentiateCentral、DifferentiateFivePoint、DifferentiateSecond | 解析値との差と刻み幅比較 | 不正hはNaN。描画では線を切り、失敗を明示 |
| 積分 | Math/Calculus/Quadrature.h: IntegrateAdaptiveSimpson、IntegrateAdaptiveGaussKronrod、Romberg等 | 面積、積分誤差、評価回数 | 特異点を跨ぐ積分・発散の扱いを検証 |
| 自動微分 | Math/AutomaticDifferentiation/AutoDifferentiation.h/.inl: AutoDifferentiate、AutoSecondDerivative、AutoGradient、AutoJacobian、AutoHessian | 接線・勾配・Hessian | callableがDual/HyperDualに対応する必要。文字列式は別途評価器 |
| テンソル | Math/Tensor/TensorInvariants.h、TensorDecomposition.h: PrincipalValues、PrincipalInvariants、J2、Symmetric、Deviatoric | 主応力・固有方向・球形成分と偏差成分 | 対称性、重複固有値で方向任意、符号・単位を明示 |
| 制御 | Math/Control/PIDController.h/.inl: StepPID、ResetPID、PIDConfig/State/StepResult。KalmanFilter.h: PredictKalman、CorrectKalman。LinearMPC.h: SolveLinearMPC | 応答・追従・飽和・推定比較 | 状態とWorkspaceを実験ごとに所有、MPCは固定次元・契約の範囲 |
| 信号 | Math/Signal/FftPlan.h: Create、ExecuteReal/ExecuteInverseReal。SpectralEstimation.h/.inl: EstimateWelch。SignalProcessingPipeline.h | FFT/PSD、フィルタ、リサンプルの評価 | Hz、窓関数・ENBW・振幅スケーリング、Plan/Scratch、時間遅れ |
| 近似・統計 | Math/Approximation/Minimax.h: RemezPolynomial。Math/Statistics/Regression.h: LinearRegression | 近似式と最大誤差、回帰 | 近似区間外の精度保証なし、係数生成と検証分離 |
| 線形代数・最適化 | Math/Numerical/LinearAlgebra、Optimization（Engine Integration Usageの採用APIとテスト） | Ax=b、固有値、収束曲線、目的関数最小化 | 全solverを一つの入口で再実装しない。行列特性、停止理由・真残差 |
| 2D三角形分割 | Geometry/Delaunay/DelaunayTriangulation2D.h/.inl: BuildDelaunayTriangulation2D、InsertPoint/MoveVertex/RemoveVertex、Validate、GetStatistics。DelaunayDivideConquer2D.h/.inl: ComputeDelaunayDivideConquer2D | 2D点群の編集、三方式比較 | 初期MVPは安全な全体再構築。頂点IDと入力IDの対応、退化・重複の扱い |
| Voronoi | Geometry/Voronoi/BoundedVoronoi2D.h/.inl/.cpp: ValidateVoronoiRegion2D、ComputeBoundedVoronoi2D、ComputeBoundedVoronoiBruteForce2D。FortuneVoronoi2D.h: ComputeFortuneVoronoi2D。VoronoiQueries2D.h: FindNearestSite2D、ComputeSibsonCoordinates2D | 有界セル・セル面積/重心・隣接、算法比較 | 反時計回り凸領域のみ。double構成値。Fortuneは近似イベント順序で共円等に差が出る |
| 重み付き領域 | Geometry/Weighted/PowerDiagram2D.h: ComputeBoundedPowerDiagram2D、ComputePowerCellAreaGradient2D | 重み付き配置・領域設計 | 通常Voronoiと別モード。セルが空になり得る。到達時間の物理モデルとは異なる |
| 凸包・メッシュ | Geometry/ConvexHull/ConvexHull2D.h: ComputeConvexHull2D。Geometry/Meshing/Meshing2D.h: TriangulatePolygon2D、BuildConstrainedDelaunay2D、RefineDelaunay2D | 凸包、ポリゴン分割、制約付きメッシュ生成 | 制約・非凸輪郭は有界Voronoiの代用にしない |
| 点群生成 | Geometry/Sampling/Sampling.h: SamplePoissonDisk2D/3D、EvaluateCvt2D、OptimizeCvt2D | 配置点生成、均等密度・CVT最適化 | seed、上限、密度・部分結果。10～100点MVPと大規模生成を分離 |
| 3D空間検索 | Geometry/Spatial/Spatial3D.cpp: PointTree3D::Build/Nearest/Radius/Range、BoxBvh3D::Build/Refit/Query/Ray | 点群検索、BVH可視化と計測 | 未確認の公開ノード取得を仮定しない。可視化用のread-only Adapterを検討 |
| トポロジー・メッシュ編集 | Geometry/Topology/TopologyValidation.h: AnalyzeTopology。Geometry/Processing/SurfaceProcessing.h/.cpp: EditSurface、SmoothSurface、SimplifySurface、RemeshSurface、DeformArap | Mesh Audit / Repair / Simplify | 前後比較、属性・境界と面の向き保存。目標未達フラグを表示。万能修復ではない |
| 微分幾何 | Math/DifferentialGeometry/TriangleMesh.h: DifferentialTriangleMesh::Build、ComputeCurvature、EstimatePrincipalCurvature、EdgeDistances、HeatDistances | 曲率着色、測地距離 | 面の向き、境界、連結成分、非多様体等の前提確認 |
| ボリューム | Geometry/Volumetric/Volumetric.h: SampleField、MeshPrimitive、BuildVolumeRestData、EncodeVolume/DecodeVolume。Geometry/Implicit/ImplicitGeometry.h: MeshBoolean、MarchingCubes、DualContouring、ReconstructPoisson | SDF/等値面生成、四面体アセット出力 | 3D格子の容量、解像度、境界、位相・メッシュ品質検査 |
| DEC | Geometry/DEC/DecPoisson.h: SolveDecDirichletPoisson（2D/3D） | メッシュ上のPoisson、場の解析 | 双対量・向き・境界条件と零空間、収束状態を判定 |

補足: Math/Noise、Stochastic、SIMD、Deterministic、Rotation/Lie、Graphの存在もtreeで確認。全APIの契約照合は今回の主軸外のため、各Labフェーズで追加確認する。

### 2.2 Physics

| 領域 | 確認した既存コード | Lab化の方針・制約 |
|---|---|---|
| 質量特性 | Physics/Conservation/MassProperties/PrimitiveMassProperties.h/.cpp: ComputeBoxMassProperties、ComputeSphereMassProperties、ComputeCapsuleMassProperties。CompositeMassProperties.h、InertiaTensor.h | primitive/composite の質量、体積、重心、重心周りの慣性テンソル。m、kg、kg·m²。half extentsやhalf length、積慣性符号をUIで明示 |
| 剛体・衝突 | PhysicsWorld.h: Step、RayCast系、GetSolverDebugStatistics、SetSolverSettings。PhysicsDebugRenderer.h: AABB/OBB/Tree/Contact/Normal/統計 | 既存Scene上で形状ペア・摩擦・反発・反復回数を変更、接触点/法線と貫通を可視化 |
| 柔体 | Physics/SoftBody/SoftBodySolver、XPBD制約、Debug/SoftBodySqueezeScene.h | 布・ゼリー・押し込みの再現。既存の体積・めり込み計測と制約設定を再利用 |
| 流体 | Physics/Fluid/SPHSolver.h: Step、SetSettings、SetExecutionBackend、WasLastSubstepLimitReached。SceneFluidSimulation.h: Configure、Reset、SimulateFluid/SynchronizeFluidOutput、GetBackend/GetReason/GetCpuParticles | CPU SPHを既定、GPUは能力別。粒子、密度、時間、壁との連成。GPUの粒子をCPUと同一扱いしない |
| 天体 | Physics/Astro/AstroWorld.h: 重力Solver設定、Direct/Barnes-Hut、GetLastDiagnostics、GetStatistics。Debug/AstroOrbitScene.h/.cpp | 二体・三体、軌跡、Solver比較。デモは無次元・Sceneのfloat状態。診断時刻が力計算前である点を表示 |
| 熱 | Physics/Thermal/GridTemperatureField.h、ThermalContactScene、JouleHeatingScene.h | 接触伝導、融解、格子断面、Joule熱。既存格子熱物性の一様性などモデルの制限を表示 |
| 電磁気 | Physics/Electromagnetism/YeeFDTD.h: Step。Debug/YeeWaveScene.h、ChargedParticleScene | 周期/完全導体/吸収境界を比較。現行Yeeデモは初期場のみ・途中波源APIなし、周期境界のみエネルギー診断 |
| 連続体 | Physics/Continuum/LinearTetElement.h: BuildLinearTetElement、ComputeElementStrain。LinearElasticStatic.h/.cpp: SolveLinearElasticStatic。ContinuumWorld.h | 既存VolumeRestData→剛性行列→拘束付き静的FEM→応力/主応力表示。未収束でも値が返り得る。微小ひずみの範囲 |
| 場の可視化 | Physics/Field/PhysicsField.h、Physics/Debug/PhysicsFieldDebugSampler.h/.cpp、PhysicsFieldDebugDraw.h | VectorFieldの矢印、ScalarFieldのSlice/色。現在のDebug gridは固定上限・Spacing制限、任意解像度の科学描画には拡張が必要 |
| 保存量 | PhysicsConservationMonitor.h、ConservationDebugPanel.h、PhysicsSubsystemIntegrationResults.md | Pass/Fail/NotEvaluatedと理由・閾値、欠落や外部入力、採取intervalを表示。一部のエネルギー項のみの場合は全エネルギー合否を出さない |
| 物理統合 | PhysicsSimulationWorld.h/.cpp、Scene.cpp | Sceneの正規固定stepと出力同期を利用。Lab独自のPhysicsWorld統合ループを作らない |
| Muninn | Scene/SceneRewindHistory.h、SceneSnapshot.cpp、PhysicsWorldState.cpp、各SceneRewindParticipant | MN06の確認モード・Editor Rewindパネルを再利用。保存量monitorとの同時有効、稼働中GPU流体、Scene登録外の柔体、カスタム重力Solver等は引き続き拒否。 |

### 2.3 既存Editor / 描画 / データ / 検証の再利用

- `Core/Application.h` — ApplicationSpecification, Application::SetScene, PushLayer, GetUIContext。既存の初期化・フレーム進行・終了順を流用。
- `Editor/EditorLayer.h/.cpp` — Attach/Detach、Panel snapshot、Scene/ViewのRHI offscreen、入力ルーティング、Scene切替・巻き戻し後の参照無効化。Labは設計パターンを再利用。既存Editorとの相互依存や巨大化を避ける。
- `Editor/EditorDockLayout.h`、`UI/Docking/UIDockSpace.h`、`docs/raven-editor-dock-layout.md` — stable tab ID、Dock Snapshot、Primary/backup/default復旧。
- `UI/Core/UIContext.h` / `UIElement.h` / `UIDrawList.h` — レイアウト、mouse capture、clip、座標変換、矩形・円・ポリゴン描画。UIImmediateContext.hはButton/Checkbox/InputText/SliderFloatを提供。グラフ向けCanvas/Plotは追加候補（前版の名称検索の範囲では既存専用Plotを確認できず、RL00再確認）。
- `Renderer/Renderer.h` — SubmitDebugLines、RHIOffscreenRenderTarget。OpenGLとExplicit BackendのFrame準備・描画経路を維持し、LabからGL/DX12/Vulkanを直接呼ばない。
- `Scene/SceneViewportRenderer.h` — Viewport側のカメラを利用するインターフェース。全デモが対応済みとは限らない。例えばAstro/Yee/DamBreakのデモは独自OnRenderを持つ。
- `Editor/Panels/StatisticsActions.h` — StatisticsUIRecording/Session、SaveCSVの実装パターン。UIメトリクス専用なので物理時系列を無理に格納せず、共通CSV設計・生命周期を参考にする。
- `Data/Formats/Json/JsonParser.h` / `JsonWriter.h` — DataDocumentの読み書き。新規汎用JSONライブラリを導入しない。
- `Debug/GeometryIntegration.h` — InspectCloth、InspectFluid、InspectSvg、PrepareFlesh、PrepareFracture、GeometryDebugSvg。Runtime側に既存Bridgeあり。Labの数値Coreをここへ依存させない。SVGは対応可能な入力を確認して再利用。
- `Debug/BrowserDebugServer.h` は127.0.0.1限定の少数GET経路のDebug専用品。Lab GUIをWeb化するためにこのServerを拡張しない。
- `Root/Root/main.cpp` に多数の専用デモと自己テストの引数分岐が存在（--astro-demo、--thermal-demo、--joule-demo、--em-wave-demo、--dam-break-demo等）。通常起動と既存CLIを変えずに新モードを追加可能か実査する。
- `docs/UI_MODERNIZATION_M6_HEADLESS.md` のCPU UIDrawList Snapshotは、GPU初期化なしでレイアウト・clip・描画順・入力を回帰テストできる仕組み。Labにも適用する。

### 2.4 プロジェクト分割の事実

`Root/Root/Raven.Foundation.Items.props` にMath、Geometry（DEC、Spatial、Processingを含む）、Graph等が登録され、FoundationはStaticLibrary。`Raven.Runtime.Items.props` にはPhysics、UI Core、GeometryIntegration等が登録されている。EditorはFoundation/Data/Diagnostics/RuntimeをProjectReference、RuntimeはFoundation/Data/Diagnostics/Graphics/Audioを参照し、最終Root.exeが8ライブラリを参照している。中間libのProjectReferenceにはLinkLibraryDependencies=falseがある。

従って、**Math/Geometryを利用するためにRuntime全体へ依存する設計は避ける**が、Foundation全体をリンクすれば任意のCPUツールが無条件に独立実行できるとは断定しない。既存テストの個別ソースリンクと、Foundation/Core/Geometryのinclude依存監査から確認する（RL00）。

現在の `Raven.Library.props` / `Root.vcxproj` はv143、`Raven.Common.props` はstdcpp23。CODEX_CLOUD.mdの目標はVS2026/v145/C++23だが、CIはwindows-2022。Lab追加とToolset移行を別変更とし、実際のCompiler/flagsを結果に記録。

## 3. ツール優先度（提案）

難易度S=小、M=中、L=大、XL=研究/統合。既存APIの確認度・追加UX・テスト量の相対評価であり、工数の実測値ではない。

| 優先 | ツール | 具体的な使い方 | 再利用見込み | 難易度 | Phase |
|---|---|---|---|---|---|
| P0 | Geometry Lab | ピッチへ点を置き領域面積を調べる、Delaunay/Voronoi比較、SVG | 非常に高い | M | RL01–02 |
| P0 | Mass / Tensor / Rotation Calculator | Colliderの重心・慣性、主応力、回転変換の確認 | 高い | S–M | RL03 |
| P1 | Math Lab | 微分、積分、函数グラフ、数値誤差 | 高いが式評価器は新規 | M | RL04 |
| P1 | Simulation Workbench | 既存デモを操作、step、グラフ、保存・巻き戻し | 高いがScene固有設定の抽出が必要 | L | RL05–06 |
| P1 | Control Lab | PID調整、応答、飽和、LQR/MPCとの比較 | 高い | M–L | RL07 |
| P1 | Signal Lab | CSV時系列のFFT/PSD・フィルタ比較 | 高い | M | RL08 |
| P2 | Mesh / Volume Lab | 形状修復、簡略化、曲率、SDF・等値面、tet | 高いがアセット変換・3D表示が必要 | L | RL09 |
| P2 | Scientific Lab | FEM変位・応力、Poisson、熱・数値最適化 | 高いが検証が必要 | XL | RL10 |
| P3 | Headless CLI / SDK | バッチ生成・回帰・外部利用 | 中 | M–L | RL11 |

RL00–02が最初のリリース。RL03以降は独立した選択式モジュールとして実装する。特にMesh/FEMには安全係数や用途適合性の保証・専門家検証がないため、学習・試作・エンジン検証用途に限定する。

## 4. 推奨アーキテクチャ

### 4.1 起動方式の比較

| 案 | 利点 | 欠点 | 判定 |
|---|---|---|---|
| A: Editorに全ツールを埋め込む | Scene・UIを即利用 | EditorLayerの肥大化、Game Sceneへの副作用、編集履歴と実験履歴混在 | 将来の個別Panel連携のみ |
| B: 既存Root.exeのLabモード | 初期化/Asset/RHIを再利用、起動モードで通常ゲームと分離、新exe不要 | Root.exeは既存GPU/リンク依存を持つ。CPUだけの実行は別テスト入口 | **採用推奨** |
| C: Lab専用exe/static libを新設 | 起動と配布を分離 | MSBuild設定・最終リンク・Asset管理・Platform対応の追加 | RL11で利用頻度を見て再評価 |
| D: Web GUI | UI実装の選択肢が多い | C++との通信、セキュリティ、描画二重化 | MVP対象外 |

MVPは既存Root.exeに新しい `--lab` モード（提案）を追加。通常のApplicationを使い、専用LabLayerをApplication所有のLayerとして接続する。2D/計算器は空のLab用Scene（物理停止、必要性はRL00で確認）を利用。物理タブ有効時のみ専用の実験Sceneへ入れ替える。既存EditorLayerや既存デモへ無条件にLabを差し込まない。LabPanelの状態はApplicationのLayerに、実験状態はLabSession/専用Sceneに分離する。

```mermaid
flowchart TB
    Root["Root.exe --lab（通常起動と分離）"] --> App["既存 Application / Window / RHI"]
    App --> Shell["LabLayer / Dock / Tool Registry"]
    Shell --> Session["LabSession：入力、履歴、設定、状態"]
    Session --> Adapter["各ツールの Adapter（CPU・値データ）"]
    Adapter --> Foundation["Raven.Foundation：Math / Geometry / Graph"]
    Adapter --> Runtime["Raven.Runtime：Physics / Scene（物理のみ）"]
    Runtime --> Foundation
    Adapter --> Shared["Experiment Contracts / Runner / RunStore（共通）"]
    Shared --> Snapshot["LabResultSnapshot / Plot / Mesh / Diagnostics"]
    AI["RavenAI（評価結果を共通RunStoreへ）"] --> Shared
    Snapshot --> Shell
    Shell --> UI["既存 UIContext / UIDrawList / RHI Viewport"]
    Snapshot --> Export["Data JSON / CSV / SVG / Volume出力"]
    Tests["CPU専用テスト / 後のCLI"] --> Adapter
```

重要: 矢印は呼び出し・データ依存を表す概念図。エンジンFoundation/Physicsの公開ヘッダーがLab/UIをincludeすることを禁止。UIは結果Snapshotのみを参照し、Solver stateへ直接書き込まない。LabのCPU-onlyテストはUI/GPUをリンクしない経路を用意する。

### 4.2 追加配置案（すべて新規候補）

```text
Root/Root/Raven/
  Lab/
    Core/           LabToolId.h, LabToolDescriptor.h, LabSession.h/.cpp
                    LabStatus.h, LabResultSnapshot.h, LabCommand.h
                    LabTimeSeries.h/.cpp, LabRunMetadata.h
    Geometry/       GeometryLabInput.h, GeometryLabAdapter.h/.cpp
                    GeometryLabResult.h, GeometryLabExport.h/.cpp
    Calculators/    MassPropertiesLab.*, TensorLab.*, RotationLab.*
    Math/           MathLabAdapter.*, LabExpression.*（後期）
    Physics/        LabPhysicsController.*, LabPhysicsScene.*
                    LabRewindController.*, LabConservationAdapter.*
    Control/        ControlLabAdapter.*
    Signal/         SignalLabAdapter.*
    Mesh/           MeshLabAdapter.*, MeshLabImport.*
    Scientific/     ContinuumLabAdapter.*, DecLabAdapter.*
    IO/             LabSessionSerializer.*, LabCsvWriter.*, LabSvgWriter.*
    UI/             LabLayer.*, LabDockLayout.*, LabCanvas2D.*, LabPlot.*
                    Panels/GeometryLabPanel.*, LabInspectorPanel.*, LabResultsPanel.*
Root/Tests/
    LabCoreTests.cpp, LabGeometryTests.cpp, LabExportTests.cpp
    LabCalculatorTests.cpp, LabMathTests.cpp, LabPhysicsTests.cpp
    LabControlTests.cpp, LabSignalTests.cpp, LabMeshTests.cpp, LabScientificTests.cpp
scripts/
    test-windows-lab.ps1
roadmap/raven_ai_lab/
    RavenLab_Implementation_Roadmap.md
```

ファイル名・型名は提案で、既存と衝突しないことをRL00で確認する。初期はLabのGUIをRaven.Editor.Items.props / Raven.Editor.vcxproj.filtersへ、値契約・CPU Adapterは独立した翻訳単位へ登録する。統合計画RC00でRuntime/Editorの所属と純CPUターゲットの最小リンクを決定し、必要なソースだけ直接コンパイルするテストを採用候補とする。共有ExperimentをLab側に重複実装しない。既存static lib数を安易に増やさない。LabのGUI依存を持つ.cppとCPU専用Adapterを別translation unitにする。Rootプロジェクトでは起動分岐・必要なテスト登録だけ変更。新ファイルは同一作業内でstructure.txtとfiltersを整合させる。RL00でプロジェクト所属・最小リンクClosureを確定する。

### 4.3 共通契約（新規設計・擬似API、未コンパイル）

```cpp
// GUIとCLIの境界で使う値。Solverの内部ポインタを保存しない。
namespace Raven::lab
{
enum class LabStatus
{
    Ready,
    Running,
    Succeeded,
    Partial,
    InvalidInput,
    NotConverged,
    Unsupported,
    Cancelled,
    Failed
};

struct LabRunMetadata
{
    std::uint64_t m_RunId = 0;
    std::uint64_t m_InputRevision = 0;
    std::uint64_t m_Seed = 0;
    double m_ElapsedMilliseconds = 0.0;
};

struct GeometryLabResult
{
    LabStatus m_Status = LabStatus::Ready;
    LabRunMetadata m_Run;
    // 点、実三角形、セル多角形、辺の出所、点ID対応を所有する。
    // GeometryError/Completeness/統計は欠落せず保持する。
};

// 各ドメインの型付き入力から、所有される結果を生成する。
// GeometryLabResult SolveGeometry(const GeometryLabInput& input);
}
```

- 共通化するのはライフサイクル、表示用値、計測、I/O、エラー表現、Tool ID。全Solverの計算入力を巨大なvariantやvoid*に集約しない。
- RegistryはMVPでは静的なdescriptor配列と小さなdispatchで十分。数学Kernelは既存template/inlineを維持。実験HostとUIのみ必要なら型消去・virtualを使う。
- 入力と結果はRevisionで対応させる。ドラッグ中の非同期完了は古いRevisionなら破棄。InvalidInputで以前の結果を不正な新結果と見せない（「前回成功結果」と表示）。取消しても既存結果とSolverを破損しない。
- GeometryResult/Completeness、ContinuumResult、SignalStatus、MatrixFreeStatus、ConservationValidity/Verdictの原情報を保持する。単純なboolへの変換や未収束の成功扱いは禁止。
- UI座標は左上原点・Y下、計算2D座標は数学座標（Y上）を選定し、3D Sceneは既存座標規約を明示して変換。viewportのDPI/clip/pan/zoomは変換関数一箇所で処理。数値計算は可能な範囲でdouble、描画時のみ適切にfloatへ変換。
- 所有規則: Application→LabLayer→LabSession、SessionまたはScene→各Solver/Workspace。UIは所有結果のconst参照を安全なFrame内だけ利用する。GPU resourceはDevice破棄前に解放、RHIのfenceまで保持。borrowしたspan/Entity/pointerはScene変更やrestoreを跨いで保管しない。
- 100点の初期MVPは同期再構築で十分か実測し、p95が予算超過するときだけJobSystemを利用する（古いJob結果破棄、完了待機/キャンセル、破棄前join）。同一可変Workspace/Planを複数Jobに共有しない。新JobGraphの専用拡張は前提にしない。

### 4.4 GUI・I/O契約

```text
┌────────────────────────────────────────────────────────────────────┐
│ Raven Lab | Geometry ▾ | 新規  開く  保存  Export  Help            │
├───────────────┬─────────────────────────────┬──────────────────────┤
│ ツール/設定   │ Canvas / 3D Viewport        │ 入力/選択詳細         │
│ Delaunay      │ 点・辺・セル、Zoom・Pan     │ ID、x/y、面積、重心   │
│ Voronoi       │ 選択・ドラッグ              │ エラーと元要素        │
│ Hull          │ レイヤーON/OFF              │ Solver設定            │
├───────────────┴─────────────────────────────┴──────────────────────┤
│ 結果一覧 | 比較/時系列 | 実行時間、残差、状態、入力Revision        │
└────────────────────────────────────────────────────────────────────┘
```

- Tab名・安定IDはLab専用。既存RavenEditorDock.layout.jsonを上書きしない。独立したRavenLabDock.layout.json（提案）を使用し、既存Dock APIのSnapshot保存/復旧方式を流用する。
- 保存形式 `*.ravenlab.json`（提案）: schemaVersion、toolId、入力値、単位系、seed、solver options、実験設定、生成時のrevision/engine commit。永続保存にraw pointer、GPU handle、Scene snapshotは含めない。
- CSV出力: UTF-8、固定ロケール、小数点、十分な精度、header/単位、空欄+status（NaNを0としない）、時刻はsimulation time、runId/epoch。外部入力由来のラベルはCSV式実行防止を考慮。
- SVG出力: 現行GeometryDebugSvgの活用可否を確認し、足りない2D色セル/軸/ラベルだけ専用Writerで作る。XML escape、Y反転、同じworld座標系とviewBox、非有限値拒否、書き出し先を選択。
- JSON load: schemaVersion不明、型違い・非有限・配列上限超過・不正IDは拒否。入力検証後にatomic swapし、失敗時の現行Sessionは保持。saveは一時ファイルから置換、上書きの確認。
- 情報は結果の種類・単位と時刻を表示。データを数値/CSV/グラフで一致させる。下軸は時刻/反復数/入力点数など明示。

## 5. マイルストーン実装指示

依存: RC00→RL00→RC01→RL01→RL02A→RL02B→RL03/04/07/08/09。RL05はRC02とRL02B・RL04のPlot後、RL06はRL05とRC04後。RL10はRL09（tet/field I/O）およびRL04（Plot）後。RL11はRL02でHeadless契約のみ先取りし、正式CLIは各Tool安定後。RL12–14の依存は各節記載。RL05のA/B/C等も各々独立に承認する。以下の対象ファイルは提案または既存参照先。変更は対象フェーズの承認後に確定する。

### RL00 — 実査・基準確定（最初の承認対象）

**目的:** この設計を実装可能な最小リンク構成と作業単位へ落とす。新規アルゴリズム、GPU APIを増やさない。

**対象:** AGENTS.md、structure.txt、Root/Root.sln、Root/Root/{Root,Raven.Foundation,Raven.Runtime,Raven.Editor,Raven.Graphics,Raven.Data}.vcxproj、関連Items.props/filters、main.cpp、Core/Application.cpp、EditorLayer.cpp、Scene.cpp、UI/Rendering、Root/Tests、scripts/test-windows-math.ps1 と test-windows-ui.ps1、既存ロードマップ。記録候補 `roadmap/raven_ai_lab/RavenLab_RL00_Baseline.md`。

**手順:**
1. 承認後、master HEADを再取得し本書との差分確認。既存Lab/Plot/CLI/汎用SVG処理が増えていないか探索。
2. 2D点群だけの最小CPU include/link表を作る。Foundationへの実装登録と必要な.cpp/依存（RobustPredicate、Topology、Delaunay/Voronoi）をtest-windows-math.ps1から追跡。GUIをリンクしない小さなコンソール試験用構成の可否を確認。
3. 既存起動分岐から、Applicationの既存Window/RHI初期化、Asset/font、Layer attach、SetScene、Run、Shutdown順を追跡する。Labモードを既存Editor/Scene起動前に安全に分岐できるかを記録。OpenGLを初期GUI対象とする。
4. UIContext/UIDrawListのcustom element、clip、input、DPI、Dock、Viewportの描画境界を確認し、MVPで必要なCanvasの実装地点を確定。
5. Geometryの動的編集API、重複ID、退化・Partial、Voronoi境界、既存テストを読んで対応表を完成。100点のビルド・セル・ドロー計測を基準化。必要に応じてサッカーピッチ105×68m（設定可能な例示値）のfixtureを採用。
6. 既存Windowsビルドと該当suiteのDebug/Releaseを実行可能な環境で確認。既存失敗・GPU未検証はblockと記録。新規実装とは分離。
7. RL01–02のファイル、依存、エントリーポイント、テスト、予算、実行手順を確定。

**完了条件:** 基準SHA、API/ファイル/Project/テスト対応表、最小CPU経路、GUI起動手順、現環境のビルド可否、リスクと決定事項を記録。未実測項目を成功にしない。本段階で本番コード編集は原則なし。

### RL01 — Lab共通基盤＋2D Canvas

**依存:** RL00、RC01。**対象新規:** Lab/Core/{LabToolId,LabToolDescriptor,LabStatus,LabSession,LabCommand,LabResultSnapshot,LabRunMetadata}、Lab/UI/{LabLayer,LabDockLayout,LabCanvas2D,Panels/LabInspectorPanel,Panels/LabResultsPanel}、Root/Tests/LabCoreTests.cpp、scripts/test-windows-lab.ps1。既存変更: main.cpp、Raven.Editor.Items.props、Raven.Editor.vcxproj.filters、必要なRoot登録、structure.txt。

**手順:**
- `--lab` 起動、Raven UI有効、通常Editorと独立したLayer。UI attach時にDock・入力欄・Canvas・結果欄を登録。OnDetachでWidget、描画資源、Jobを順に解放。
- Canvasへ点/線/ポリゴン入力経路を追加。UIDrawList::AddCircle/AddPolygon等とclipを利用し、数学座標⇔画面座標変換を独立関数へ。
- 点選択、追加、ドラッグ、削除、pan/zoom、リセット、Undo（入力値の履歴）まで。負座標、DPI、Viewportの境界、マウスcaptureを扱う。初期点群100、固定上限、UI最小限の例示点のみ。
- 安定IDを入力に付ける。カーソルや選択はIDで保持し、内部配列の添字に依存しない。リセット/Session変更はRevision更新。パラメータ未確定の間はSolverを動かさない。
- フレーム毎に必要な部分だけ再描画し、CPU-onlyテストからApplicationやGPU参照なしでSession/Canvas変換を検証。

**テスト:** LabCoreTests、既存UI snapshot/入力回帰、通常起動とLab起動、100%/高DPI、resize、Tab閉じ・再開、メモリ/リソース解放。OpenGL実機での点編集を確認。
**完了条件:** 2D座標変換が往復で許容誤差内、点IDが維持、Undo/redo一致、破損入力拒否、通常Editorレイアウト無変更、Debug/Releaseビルド・CPUテスト成功。GUIの目視確認を実施記録。

**実装記録（2026-12-30 JST、実装済み・実機での操作確認待ち）:**
- `Root.exe --lab` で起動する。併用できる引数は `--backend=opengl` と `--diagnostics-*` だけで、それ以外は起動前に拒否する。Application.cppとEditorLayerは変更していない。
- 配置は `RavenLabDock.layout.json` へ保存し、読めない場合は `.bak`、既定配置の順に復旧する。Editorの配置ファイルは読み書きしない。
- 上限は点100個、履歴100件、座標の絶対値1e9。入力の保存・再読込はRL02Bの範囲で、終了すると点は残らない。画面の文言は既存Editorと同じ英語。
- 線・ポリゴンはCanvasの描画口だけを用意した。図形を計算して渡す処理はRL02Aで追加する。

| 確認項目 | 環境 | 結果 |
|---|---|---|
| LabCoreTests | Linux、g++とclang++（C++23、警告をエラー扱い）、g++のASan+UBSan | 2377件、失敗0 |
| `--lab` の起動、点の追加・選択・ドラッグ・削除、Undo/Redo、数値入力、pan/zoom、Fit、Reset、Tabの非表示・再表示、分割線、resize、終了、再起動、破損した配置の復旧 | Linux、clang++（C++20）、検証専用のWindow実装とフォント指定、仮想画面、OpenGL 4.5（llvmpipe） | 目視で確認 |
| 併用できない引数の拒否 | 同上 | 終了コード1 |
| UITextReflowTests（古い期待値3か所を修正後） | 同上 | 終了コード0、meiryo.ttcを使う文字確認1件はスキップ |
| Rootのx64 Debug/Releaseビルド | Windows実機（MSVC 14.44） | 両構成とも成功。Raven/Labとmain.cppの警告0件 |
| test-windows-lab.ps1 | 同上、Debug/Release | 両構成とも2377件、失敗0 |
| test-windows-ui.ps1 -SkipBootstrap | 同上、Debug | 終了コード0 |
| `--lab` の起動、文字と点の表示、終了、配置ファイルの作成（Editorの配置は作成されない） | 同上、Debug/Release、3840×2160・150% | 確認 |
| 引数なしの通常起動と終了 | 同上、Debug/Release | 確認。Debugは起動後の約20秒間、応答なしになった（RL01より前からあるかは未確認） |
| 実機でのマウス・キー操作（点の編集、Undo/Redoなど）、100%表示 | Windows実機 | 未実施 |

### RL02A — Geometry Lab MVP / 点群分割

**依存:** RL01。**対象:** Lab/Geometry/{GeometryLabInput,GeometryLabResult,GeometryLabAdapter}、Lab/UI/Panels/GeometryLabPanel、Root/Tests/LabGeometryTests.cpp。再利用: DelaunayTriangulation2D、BoundedVoronoi2D、ConvexHull2D、GeometryResult、VoronoiQueries2D、RobustPredicate。

**手順:**
1. 0～100点、有限double、安定PointId、領域（MVPは矩形、後で凸ポリゴン）を検証。点が領域外の場合は拒否するUI方針（既存核は領域外も扱える）。重複入力は保持したまま警告し、計算は既存の統合結果とID対応を保存。
2. BuildDelaunayTriangulation2D<double>を使い、GetTriangles/GetHullVertices/GetStatistics/Validateを取得。m_InputToVertex/m_VertexToInputで表示IDへ変換。実三角形だけを描き、幽霊三角形や削除スロットを描かない。
3. ComputeBoundedVoronoi2D(result.m_Triangulation, region)でセルを作り、m_Polygon/m_Area/m_Centroid/m_EdgeSourcesをSnapshotへ写す。重複siteの面積は二重計上しない。空・共線・共円・同一座標の状態を個別表示。
4. 凸包、点ID、セル面積、重心、隣接辺、NearestSiteの選択表示。Delaunay/Voronoi/凸包のレイヤー切替。点追加と移動ではまず再構築方式で全体の整合性を確保。MoveVertex等のdynamic更新は後続で測定して選択。
5. サッカー用Preset（例: 105×68m、22点、2チーム色）、ランダム点（seed記録）、四角形、共線・共円、重複のfixtureを搭載。Voronoi面積は最近傍による静的領域であり、移動速度・ボール位置や実際の支配力を表す指標ではないと注記。

**テスト:** 既存GeometryDelaunayTests/GeometryVoronoiTests/GeometryConvexHullTests、追加で空/1点/2点/全共線/共円/重複/NaN/無効境界/100点、ランダム固定seed。凸領域の面積分割、セル内点の所属、隣接ID整合。重複を統合したユニークなセル面積合計と領域面積を比較する（近似構成値のため絶対＋相対許容、標準サイズ候補 abs 1e-8×領域面積、退化は既存test契約を優先しRL00で決定）。
**完了条件:** 10～100点を編集し、三角形/セル/凸包/個別面積が正しく更新。GeometryResultの失敗を画面で説明。未確定入力と前回結果の区別。既存テスト回帰なし。

### RL02B — Geometry Lab出力・算法比較（初期リリース）

**依存:** RL02A。**対象:** Lab/IO/{LabSessionSerializer,LabCsvWriter,LabSvgWriter}、Lab/Geometry/GeometryLabExport、LabGeometryTests/LabExportTests、Panel。再利用: Raven::Data::JsonParser/JsonWriter、GeometryDebugSvgの適合部分。追加アルゴリズム: ComputeDelaunayDivideConquer2D、ComputeFortuneVoronoi2D、ComputeBoundedVoronoiBruteForce2D、Sampling.h。

**手順:** 
- Bowyer–Watson/Lawsonの既存DelaunayBuildOptions、Divide&Conquer、Voronoi dual/brute force、Fortuneの比較ボタン。異なる頂点番号・共円三角形分割を単純な配列一致で評価せず、幾何不変量・セル面積・辺・エラーを比較する。
- Fortuneはnear-zero edge/近似イベントの限界を表示し、既定の正解扱いにしない。brute forceは同一の重複統合済みsiteで比較。Power Diagram、PoissonDisk/CVTは独立の追加Presetとして、APIと予算を確認後に追加。
- 保存・再読込: 点ID/座標/領域/seed/選択solverを復元できるJSON。CSV: 点/チーム/面積/重心/状態、SVG: 点・辺・ポリゴン。CLI-readyなAdapter APIをUIと分離。
- 性能: 同一入力・同じ構成、warmup、5回以上の反復、p50/p95、100点および10/22/50点。計算、Snapshot化、Canvas描画を別計測。

**テスト:** JSON→再読込→再計算一致、未知version/破損/負容量の拒否、Unicode/特殊文字、SVG構文・座標変換、CSV列とセルID、既存Voronoi/Weighted/Sampling回帰、100点ドラッグと描画。
**完了条件:** 既存Windows Debug/Releaseに加え、実機でGeometry編集→エクスポート→再読込を実施。目標（提案）: Releaseで最大100点の計算+Snapshot p95 5ms以内、フレーム全体p95 16.7ms以内を基準PCで測定。超過時はプロファイルで区間を特定し、UI頻度制限/Jobを検討。達成数値の実測を記録し、未達の場合は制約と次PRを報告。**ここが最初の実用版の完了点。**

**RL02A・RL02B 実装記録（2026-12-30 JST、実装済み・実マウスでの操作確認待ち）:**
- 右側のGeometryタブで、計算方式、表示する図形、例題、ランダム点、領域、ファイルを操作する。このタブがない配置を保存していた場合も、起動時に自動で表示する。
- 領域外の点は追加も移動も拒否する。重複した点は入力に残し、結果をPartialとして、面積を二重に数えない。点の移動中は再計算せず、前回の入力の結果を暗く表示する。
- 保存先は作業フォルダの `RavenLab`。`*.ravenlab.json`（schemaVersion 1）、CSV、SVGを書き出す。既存ファイルへの上書きは、続けてもう一度押したときだけ行う。
- 比較の基準は、全点を比べるVoronoi。辺はBowyer-Watsonとの差を数える。Fortuneは近似と表示し、基準には使わない。
- GeometryDebugSvgはDebugGeometry専用のため使わず、LabSvgWriterを追加した。
- 範囲外のまま: 凸多角形の領域編集、点の動的更新、Power Diagram、PoissonDisk、CVT、コマンドライン実行。

| 確認項目 | 環境 | 結果 |
|---|---|---|
| LabCoreTests / LabGeometryTests / LabExportTests | Linux、g++（C++23、警告をエラー扱い）、ASan+UBSan | 2416件 / 850600件 / 738件、失敗0 |
| GeometryDelaunayTests / GeometryVoronoiTests / GeometryConvexHullTests | Linux、g++のASan+UBSan | 成功 |
| 例題、計算方式の切替、点の移動、チームの変更、領域外の拒否、最近傍、比較、保存、上書き確認、読込、CSV、SVG、RL01の配置からの移行、終了 | Linux、検証専用のWindow実装とフォント指定、仮想画面、OpenGL 4.5（llvmpipe） | 目視で確認 |
| Rootのx64 Debug/Releaseビルド | Windows実機（Core i9-10900K、MSVC 14.44） | 両構成とも成功。Raven/Labの警告0件 |
| test-windows-lab.ps1 | 同上、Debug/Release | 両構成とも2416件 / 850600件 / 738件、失敗0 |
| test-windows-ui.ps1 -SkipBootstrap | 同上、Debug | 終了コード0 |
| GeometryDelaunayTests / GeometryVoronoiTests / GeometryConvexHullTests | 同上、Release | 成功 |
| `--lab` の表示、RL01の配置からの移行、Pitch 22、方式の比較、読込 | 同上、Debug/Release、3840×2160・150%、ウィンドウメッセージでクリック | 確認 |
| 保存、上書きの確認表示、CSV、SVG | 同上、Release | 確認 |
| 実マウスでの操作、点のドラッグ、Nearest、Undo/Redo、図形の表示切替、100%表示 | Windows実機 | 未実施 |

性能（Windows実機、Release、固定種のランダム点、予熱50回の後に1000回、p50 / p95、単位ms）:

| 点数 | 計算 | 結果の作成 | 計算+結果 | 図形の作成 | 描画リスト（文字を除く） |
|---|---|---|---|---|---|
| 10 | 0.027 / 0.028 | 0.007 / 0.007 | 0.034 / 0.036 | 0.003 / 0.003 | 0.024 / 0.024 |
| 22 | 0.071 / 0.076 | 0.018 / 0.022 | 0.089 / 0.096 | 0.005 / 0.006 | 0.053 / 0.053 |
| 50 | 0.193 / 0.204 | 0.050 / 0.058 | 0.243 / 0.261 | 0.014 / 0.015 | 0.126 / 0.131 |
| 100 | 0.403 / 0.422 | 0.105 / 0.119 | 0.509 / 0.536 | 0.032 / 0.034 | 0.257 / 0.262 |

- 計算方式はBowyer-Watson。100点の計算+結果のp95は、最も長い全点比較のVoronoiで1.660 msであり、5つの方式とも目標の5 ms以内。
- フレーム間隔（垂直同期あり、100点の静止表示、1005フレーム）はp50 16.67 ms、p95 17.07 msで、目標の16.7 ms以内は未達。更新とUI描画の計測区間の合計はp95 4.29 ms。点の移動中は未計測。
- 100点を生成した直後の1回は、計算2.999 ms、結果の作成0.930 msだった。原因は未調査。

### RL03 — 計算器モジュール（Mass Properties / Tensor / Rotation）

**依存:** RL02B共通I/O。**対象:** Lab/Calculators/{MassPropertiesLab,TensorLab,RotationLab}、各Panel、Root/Tests/LabCalculatorTests.cpp。再利用: PrimitiveMassProperties、CompositeMassProperties、RotateInertia、ShiftInertiaFromCenter、TensorInvariants/Decomposition、MathQuaternion/MathMatrix/Rotation（実際の座標規約は実装直前に照合）。

- Mass: sphere/box/capsule、密度または質量入力、複合パーツのrotation/translation。結果 m_Volume/m_Mass/m_CenterOfMass/m_InertiaAtCenter と妥当性。単位明示、重心と指定原点周りのテンソルを区別。
- Tensor: 対称3×3入力と座標回転、主値・主方向、J2・偏差/球形成分、必要なら任意面のtraction（σn）の既存Math演算。重複固有値は方向非一意、非対称入力は主応力計算を拒否。Mohr円は描画だけ追加。
- Rotation: Euler順序/単位、行列・Quaternionの相互変換、正規化・det、回転前後の座標軸。角度のcanonical表現とgimbal lock、qと−qの同一性を示す。
- Tests: 箱Ixx=m(b²+c²)/12（b,cは全長）、球I=2mr²/5、複合の平行軸、軸回転と主値不変、σnの手計算、回転行列RᵀR=I、q/−q、非有限/非物理入力。既存 `--test-mass-properties`、`--test-rigid-body-mass-properties`、math Tensor/Rotation suite。
**完了条件:** 数値の手計算・既存API参照と一致、単位・行列規約のUI表示、結果CSV/JSON。式の例はテスト用で計算本体の再実装にしない。

### RL04 — Math Lab / 数値解析

**依存:** RL02B。**対象:** Lab/Math/{MathLabAdapter,LabExpression}、Lab/UI/LabPlot、MathLabPanel、LabMathTests。既存Math/Calculus/AutomaticDifferentiation/Numerical/Approximation/Statistics。

- RL04A (最小): 登録済み関数（sin、exp、poly、Rosenbrock等）を型付きcallableで選択し、2Dグラフ、接線、中心差分/5点差分 vs AutoDifferentiate、Adaptive Simpson/Gauss–Kronrod、区間/step/評価数/誤差を表示。Plot軸/目盛り/対数軸、gap(非有限点)、ズーム。積分は収束/評価上限を伝える。
- RL04B (式入力): 文法を限定したtokenizer→AST→型付き評価器。許可した +,-,*,/,^,sin,cos,exp,log,sqrt,変数/定数のみ。AST深さ/ノード/演算回数/入力長上限。コンパイルやeval、任意C++/OSコマンド実行はしない。double評価とDual/HyperDualの対応関数を分け、AD非対応演算は明示。自動微分不成立点/不連続を扱う。
- RL04C (発展): 2変数z=f(x,y)の等高線/勾配/Hessian、線形系の残差、勾配最適化、RemezPolynomial近似のC++係数出力。CASや動的高次元テンソルの新設は別計画。
- Tests: sin'(x)=cos(x)、∫₀^π sin(x)dx=2、x³の二階微分、Rosenbrockの既知点、各step convergence、log(-1)/1/0/特異点、AST上限、未収束、近似区間外、固有値/真残差。既存test-windows-math.ps1、advanced-numerical suite、large-scale-optimization suite。
**完了条件:** 同一パラメータで数値結果とPlot/Export一致、失敗箇所で線を接続しない、ADと数値微分を区別、式の評価・処理時間上限。各小段階別承認。

### RL05 — Physics Lab / 既存デモの対話操作

**依存:** RL02B、RL04 Plot、RC02（共通環境ランナー）。**対象:** Lab/Physics/{LabPhysicsController,LabPhysicsScene,LabPhysicsSnapshot}、PhysicsLabPanel、LabPhysicsTests。既存: PhysicsSimulationWorld、PhysicsWorld、PhysicsDebugRenderer、AstroOrbitScene、ThermalContactScene、JouleHeatingScene、YeeWaveScene、ChargedParticleScene、DamBreakScene、SoftBodySqueezeScene。

**重要な方針:** 既存デモの意味を変えない。私有メンバやfriend testにUIを依存させず、最初はPreset選択と既存Scene作成。各デモから2回以上必要になる再利用責務だけ設定struct/Scene factory/観測Snapshotへ抽出。既存 CLI/動作を互換維持。すべてのデモのOnRenderがEditor Viewport互換と仮定しない。

- RL05A: 剛体の球/箱/床Preset、質量/重力/摩擦/反発/solver iterations、接触法線・AABB、時間・接触数・最大貫通。正規Scene固定step利用。
- RL05B: CPU SPH/布・ゼリーPreset。粒子数、密度、体積、計算時間、substep limit、Backend/Reason表示。初期はCPU、GPUのReadbackは後段。場はPhysicsFieldDebugSampler/Drawに接続。
- RL05C: 天体・熱・電磁気の既存専用Sceneを組み込み、既存Preset切替/reset、軌跡・温度Slice・電場、観測グラフ。
- 操作: Play/Pause、Reset、1 fixed-step（現行step APIをRL00で確認。専用Scene hookでstepを1つだけ許可し、Frame dtやPhysicsSimulationWorldを二重進行させない）、速度表示倍率は実行step頻度を制御しdt変更と区別。Scene切替時はFrame境界で旧Session登録解除・Job/fence完了・資源解放。
- 結果採取: 既存Scene::OnAfterPhysicsStep（protected virtual、PhysicsSimulationWorld::StepSimulationの直後）を利用。RC02でhookと出力同期後の採取点を確定し、シーンの他の処理を二重進行させない。GPU/softbody visual readbackは同期後に行う。フレーム時刻でなくsimulation tick / timeを記録。Astro診断は計算前の観測であることをタグ付け。
- Tests: 既存 `--test-astro-demo`、`--test-thermal-demo`、`--test-joule-demo`、`--test-em-wave-demo`、`--test-dam-break-demo`、`--test-softbody-squeeze` 等、既存Physics demoロードマップの閾値、Scene regression。新規はpauseで状態不変、stepが正確に1回、reset一致、切替時の古参照なし、CPU/GPU表示差、実機OpenGL。
**完了条件:** 各小段階で既存デモとの数値一致、入力とsolver state分離、描画・時間同期、パラメータ明示、性能プレイ中のp95を記録。既存物理デモはWindows目視未記録の項目があるため今回の既存成功とみなさない。VK/DX12適合は別ゲート。

### RL06 — 保存量・実験履歴・Muninn MN06連携（改訂）

**依存:** RL05A、RC04、MN06実装済み（#662）。**対象:** Lab/Physics/{LabConservationAdapter,LabRewindController}、Lab/Core/LabTimeSeries、Lab/UI/Panels/LabTimelinePanel、LabPhysicsTests。既存: Scene/Scene.{h,cpp}、SceneRewindHistory.{h,cpp}、SceneSnapshot.{h,cpp}、SceneRewindParticipant.h、Editor/Panels/RewindRavenPanel.{h,cpp}、PhysicsWorldState.cpp。共通契約は統合計画RC04。既存RewindRavenPanelを独立したSceneProviderで再利用するか表示部と共通操作部を最小限に分離し、新しい履歴バッファを作らない。

**現行実装（確認）:**

- Scene::EnableRewind は有効化時に新規履歴を生成する。無効化は破棄。SceneRewindSettings は既定60 frames・128 MiB概算（最大59 frames前）。FrameはOnUpdate成功1回につき1個、物理tickではない。
- Scene::RequestRewindPreview(framesAgo) は次回OnUpdate先頭で適用。プレビュー中にはGame Logic/Animation/Physics/Scene-owned Layer更新と履歴記録が停止、描画・DestroyQueue・Transform/Editor編集は可能。履歴の新旧を行き来できる。
- ResumeFromRewindPreview() は選択時点から進み、未来の履歴を破棄。CancelRewindPreview() は最新フレームへ戻る操作（未来を破棄しない）。同じ表示フレームの再選択・そのまま再開では復元しないため編集内容が残る。特に最新フレームを表示したままCancelする場合は元状態を再ロードするとは限らない（ApplyRequestの比較条件）。「完全Undo」ではない。Labの標準プレビューは編集不可、意図的な編集は明示分岐。
- 要求受付のbool、実際にSceneを復元したかを返すApplyRequestのbool、SceneSnapshotStatus、IsRewindPreviewing、GetSnapshotRestoreCountは別。Resume/Cancelで復元を伴わない場合も状態が変化し得る。復元拒否でScene/表示フレーム/確認モードを保ち、要求だけ消費される。
- SceneがOnSceneRewoundを呼ぶのは実際の復元成功時。外部Layerは更新され得るためLabの周期処理・AI/ログを明示停止。Applicationのキー/マウス入力遮断はScene配送の範囲であり、global Input pollingや外部Layerへの万能遮断ではない。
- PhysicsWorldState::FindUnsupportedFeature は保存量観測/monitorが存在するとConservationObservationを返し拒否する。Scene未登録の柔体、custom gravity solver、GPU流速との熱連成も拒否。GPU流体は稼働状態・backend等に制約。SceneFluidSimulation::GetRewindParticipantはCPUの場合のみthisを返す。CanRestoreRewindStateはGPU step generationの一致も確認する。停止GPUの一部状態が保存できても稼働GPUを戻せるわけではない。
- SceneSnapshotは同じScene lifetimeのみ復元、Component参照とViewは失効、一般shared_ptrの参照先状態とSolver設定は自動復元対象外。参加登録、Animation/変形/物理登録の変更で拒否し得る。MN06は全solver状態や複数Scene branchの永続保存を保証しない。

**RL06A: 観測モードとRewindモードの実装**

1. Monitor所有権と解除手順を明確化し、Observation/ConservationMonitorとの排他を維持する。設定・物理登録・backend・model version変更は新しいrunを作り、必要な場合のみScene再生成。既存監視のNotEvaluated理由・coverageを保持。
2. 既存RewindパネルのEnable、Stop、前後、Slider、Resume、Cancel、履歴量、拒否理由を再利用。Studio UIは「過去を閲覧」と「ここから実験を再開」を別ラベル。編集なしpreviewからCancelしたときログ不変を検証。
3. Capture結果・Restore結果は次の安全なScene更新後に判定。Scene更新とFrame境界で同期し、ジョブ/読み取り参照を解放。受理された操作を成功表示しない。失敗時は古い表示へ戻す必要があれば前のUI snapshotを保持する。
4. 既存時系列をRunId/branchId/epoch/decisionTick/physicsTickで区別する。Previewで表示位置だけ更新し、既存データは削除・学習利用しない。Resumeで初めて新branchを発行しparent runと分岐点を記録。過去系列の物理履歴はMuninnと同じく切られるが、外部RunStoreの不変ログは保存。Cancelで元runに復帰。復元カウント変更でEntity/View/Picking/Plot cacheを取り直す。復元なしResumeもepoch遷移・branch処理を行う。
5. 同じSceneに戻せない時はconfig+seed+action列から逐次再実行する経路を提示。信頼性フラグをNone/ResetOnly/ReplayVerified/LocalSnapshotVerifiedで表示。Muninnの部分的な成功をReplay完全一致と称さない。
6. CSV/JSONにrun、branch、tick、simTime、backend、観測状態、残差、閾値とstatusを記録。画面の時系列保持上限は10,000 sample/seriesを提案、実験記録は別budgetを設ける。監視interval、外部入力の欠落、単位を表示。

**RL06B: 実験分岐と比較**

- 例：球の落下・ばねの振動を初期状態から比較する。RavenLabはA/Bのimmutable run結果を同じ軸で描画し、AIのスコアと既存物理診断を区別する。
- パラメータ変更がSolver設定/参加構成/モデル版を変える場合は復元点を再利用せず、新規reset→replay経路で比較する。並行Scene cloneはMVP対象外。
- 保存量監視との同時利用、GPU復元、長期保存、Snapshotの永続化はMuninn本体の別承認。MN07容量削減・MN08 GPU流体は既存ロードマップの条件付き計画であり、本計画は強制的に先行しない。

**検証:** 現行test-windows-scene-rewind.ps1 Debug/Release、scripts/test-linux-scene-rewind.sh（補助検証、未解決symbolを許容するため配布用headless保証ではない）、SceneRewindHistorySelfTests、RewindRavenPanelSelfTests、SceneGameRewindSelfTests、PhysicsConservationMonitorSelfTests。新規: 0/中間/最古・連続選択、Stop/Cancel/Resume各分岐、同フレーム編集・再開、最新Cancel時編集保護、失敗/拒否、capacity eviction、復元なしモード遷移、CPU観測の非対応テスト、0〜4 catch-up、worker停止、入力遮断、Log no duplication、異なるモデル版再実行。

**完了条件:** 対応/拒否理由、メモリ推定、時刻単位、branch位置が表示される。Previewの前後選択/Cancelで正式データが改変されず、Resume後のみ新branchに追記する。旧モデル版・無効Entity参照・未収束結果を再利用しない。CPU実験のrestore/replay一致を独立テストで確認。MN06の既存テストが回帰しない。

### RL07 — Control Lab

**依存:** LabPlot、I/O。**対象:** Lab/Control/ControlLabAdapter、ControlLabPanel、LabControlTests、既存ControlPIDTests/ControlAdvancedTests/test-windows-control.ps1。

- RL07A: 1次系または質量ばねダンパのPreset。固定dtでStepPIDを1回、plantを既存ODE APIの適合範囲で積分。制御周期と評価時間を統一。Kp,Ki,Kd、出力上限、setpoint、外乱、noise seed。波形 x(t)、目標、誤差、制御入力、P/I/D、saturation、anti-windup。
- RL07B: 独立したcontroller stateでLQRとPID、Kalman推定、MPC（既存の固定次元のモデルを選択）の同一初期条件比較。現行型や制約対応の範囲はRL07A終了時に確認。任意次元の一般MPCを実装済としない。
- 指標: 立上がり時間、settling time、overshoot、定常偏差、入力飽和率、失敗/不安定の判定。目標帯に入らない場合はN/A。
- Tests: P制御の解析漸化式、既存PID testの飽和/欠測/不正dt、stateの独立性、Kalman covariance、MPCのstatus、dt半分収束、再現性。
**完了条件:** 同じplantとseedで公平比較、数値とPlot/CSV一致、暴走・NaNで停止し設定修正可能。物理実機制御向けの安全性認証は行わない。

### RL08 — Signal Lab / CSV解析・近似

**依存:** LabPlot、I/O。**対象:** Lab/Signal/SignalLabAdapter、SignalLabPanel、LabSignalTests。既存FftPlan、EstimateWelch、SignalProcessingPipeline等。test-windows-advanced-signal.ps1。
- まず生成sin/white-noise/CSVの等間隔データを入力。Hzの明示、時刻列の等間隔検証、欠測拒否/明示処理。波形、FFT振幅、Welch PSD、窓、bin幅/ENBW、フィルタ前後。
- FftPlan/Scratchの寿命とサイズを検査。FFTの正規化、DC/Nyquistと片側スペクトル、窓利得、PSDの単位を表示。GPUは既存制約とCPU参照比較ができる場合のみ拡張。
- 次の小段階でFIR/IIR、リサンプル、Wavelet、物理Labのセンサ・アニメーション測定CSVへの適用。Audio decodeや汎用編集は対象外。
- Tests: 既知周波数のピーク、DC、Nyquist、奇数長、Welch power、cross/coherence（既存AdvancedSignalSpectralTests）、不等間隔・空・不正Hz・サイズ上限、CPU参照、フィルタ遅れ。
**完了条件:** 測定されたピークと設定周波数がbin幅以内、PSD積分と検証信号のpower一致（窓・正規化の既存test契約）、入出力CSVの再読込。

### RL09 — Mesh / SDF / Volume Lab

**依存:** RL02B、3D Viewport適合。**対象:** Lab/Mesh/{MeshLabImport,MeshLabAdapter,MeshLabResult}、3D Panel、LabMeshTests。Geometry/Topology、Processing、Volumetric、Implicit、Math/DifferentialGeometry、既存Mesh/Asset入出力。

- RL09A: 既存primitiveと対応が確認できたMeshAsset/glTFの単純な三角形Meshを入力。頂点・面数、連結成分、境界、不整合・non-manifold、面積曲率。元Meshの属性（UV、normal、skin、Material等）と加工用position/index meshを区別し、初期は属性保持保証のない処理では元Asset上書き禁止。
- RL09B: Smooth/Simplify/RemeshをProcessingMesh上で適用し、前後比較・境界/面数・quality・target未達フラグ。自動修復の対象を限定（トポロジー検証の失敗を明示）。DeformArap/Cageは拘束と失敗契約を追加確認。
- RL09C: PrimitiveDistance/SampleField/VolumeAssetからSDF断面、MarchingCubes/DualContouring/四面体Mesh、既存EncodeVolume/DecodeVolume。3D格子N³の容量上限・overflow検査、初期は最大64³ cells候補、bytesと推定時間表示。メッシュ出力形式は既存Export能力を再調査し、まずLabのpoint/index JSONとEngine volume形式。OBJ/glTF出力を未実装のまま約束しない。
- Tests: GeometryProcessingTests/TopologyTests/VolumetricTests/ImplicitTests、閉じた単純Mesh、退化・穴・自己交差・非多様体、空mesh、attribute loss、SDF符号/内外、tet向き正、Volume encode/decode、前後比較、Viewport resize/resource failure。
**完了条件:** 入力の不正と修復後の検証を分離し、生成したAssetが再読込可能。CPU計算のメモリ上限、GPU resource解放、元Asset不変。

### RL10 — Scientific Lab（FEM/DEC/数値解析）

**依存:** RL03 Tensor、RL04、RL09。**対象:** Lab/Scientific/{ContinuumLabAdapter,DecLabAdapter}、ScientificLabPanel、LabScientificTests。既存VolumeRestData、LinearElasticAssembly、LinearTetElement、LinearElasticStatic、DecPoisson。

- RL10A: 小さな向き付きtet MeshとE・ν・荷重N・拘束DOF。BuildVolumeRestData→AssembleLinearElasticStiffness→SolveLinearElasticStatic。m_Solve.m_StatusがConvergedの場合のみ採用し、真残差/反力/iteration表示。値付き未収束は暫定結果として区別。ComputeElementStrainと材料の既存応力演算を確認して応力→TensorInvariants::PrincipalValues。変位を倍率表示し、実寸と区別。von Mises等は既存演算を探索し、必要な場合のみ検証済みderived metricを追加。
- RL10B: SolveDecDirichletPoissonの2D/3D、境界値とsource、解のcolor map、residual。適合条件・零空間・メッシュ向きを検査する。初期は既知Dirichlet問題。
- RL10C: 既存Numerical/LinearのsolverとMatrixFree、AMR、Stochasticを用途別に分析。SPD→PCG、対称不定値→MINRES、一般→GMRES等の採用条件を明示し、無条件にsolverを入れ替えない。
- Tests: ContinuumElasticityTests の単軸引張・反力・rhoV・manufactured convergence、DecPoissonTests/DecPoisson3DTests、拘束不足・残存剛体モード、特異行列・未収束、負ヤング率や不正νの拒否、mesh refinementで誤差傾向。既存test-windows-continuum.ps1、test-windows-dec.ps1、test-windows-advanced-numerical.ps1。
**完了条件:** 独立解析解/既存fixtureの誤差閾値を満たし、SI単位・境界・モデル適用範囲・収束状態を表示。工学的安全判断に利用できる精度保証は行わない。

### RL11 — 共通CLI / SDK候補・配布・RHI追加

**依存:** RL02B、対象Toolごとの完成。**対象:** Lab/Core/ToolRegistry（必要時）、Lab/CLI/LabCliMain（提案）、専用vcxprojまたはRoot test entry・solution、tests/script、README。初期のRoot.exe `--lab` はGUI用、CPU CLIを独立リンクする案を比較。
- 例（提案・未実装）: `RavenLabCLI.exe geometry --input points.ravenlab.json --output cells.csv`。GUIと同じAdapter/Schema、終了コードの定義、標準エラーにstatusと入力revision、GUI/GPUなし。
- 連続実験、parameter sweep、seed、計算/描画別benchmark、失敗行を省略しない。各runにrevision、config、backend、hardware、compiler、tolerancesを保存。
- SDKはC++静的libの依存が安定してから。DLL/Python bindingは別承認でABI・メモリ所有・例外境界・配布ライセンスを設計。
- DX12/Vulkan対応は既存RHIを使い、2D Canvas/Plotと3D Viewportをテストする。Backendごとの差（Shader、Offscreen Target、readback、DPI）を測る。未対応Backendは明示。
**完了条件:** GUI/CLIで同じfixtureの数値結果一致、headlessプロセス初期化テスト、invalid input/timeout/キャンセルの終了コード、Windows Debug/Releaseと対象GPUの実機確認、README・サンプル再現。

### RL12 — 応用解析ツール（スポーツ・動作・Graph・画像処理）

**依存:** RL02B / RL04 / RL07 / RL08 / RL09の該当機能。各応用は独立承認し、同時に全ツールを実装しない。**新規候補:** Lab/Applications/{SoccerAnalysis,MotionAnalysis,GraphAnalysis,ImageSignalAnalysis,PackingAnalysis} 各 .h/.cpp、Panel、Root/Tests/LabAppliedAnalysisTests.cpp。

| 小段階 | 入力・処理 | 出力・テスト |
|---|---|---|
| RL12A Soccer | CSV/JSONの選手ID、team、時刻、座標、任意速度。Voronoi/Power Diagramを既存Geometryで計算、10〜100点。時間スライダ、個人・チーム面積、隣接、パスネットワーク（記録されたパスイベントに限定） | pitch境界・単位、area総和、重複点、POS欠損、実CSV再生。Voronoiは最近傍の幾何近似、実際の到達時間や勝率と同一視しない |
| RL12B Motion | 本人の許可済みRaven内軌跡またはアニメーション。関節変換はAnimation、角度・速度・周波数はMath、既存motion-matching検索は比較基準 | 軌跡/周期/距離、座標系とsample rate、欠測、同一motion一致、左右反転は別条件。医学診断は対象外 |
| RL12C Graph | 場所・依存エッジ・job実行時間。既存Graph/JobGraph APIを使用し、未確認最短路等は別実装の要否を監査 | DAG循環検出、TopologicalSort、BFS/DFS、依存可視化、critical pathは重みと実行時間を定義して追加。JobGraph Profile有効時の結果を読み取る |
| RL12D Signal/Image | CSV波形・許可画像、FFT/フィルタ、画像2D畳み込み、輪郭解析。2D FFTや画像演算未実装箇所は別タスク | sampling間隔・窓・padding、既知正弦波、Impulse/constant image、PNG/CSV出力。音楽生成は範囲外 |
| RL12E Packing | 2D矩形から始め、境界・Collision・最適化を使用して配置比較。非凸形状、多面体は後段 | 重なり0、外部にはみ出さない、有効面積・探索失敗・初期seed。厳密最適解保証なし |

**完了条件:** 各用途で1つ以上の実用fixture、入出力schema・単位、基準との比較、失敗表示、再現コマンドを確立。GUIから結果を保存。環境/人流/交通、回路、構造最適化、ロボットは、対象モデルの追加実装・専門検証が必要なため各独立研究マイルストーンへ回す。

### RL13 — Parameter Sweep / 逆問題 / 最適化実験UI

**依存:** RL04/05、RC02/RC03、RavenAI RA06（非微分可能な目的関数の探索はまず単純なgridを共通runnerに実装してよいが、学習側に同名探索を重複させない）。**対象:** Lab/Applications/{ParameterSweepPanel,InverseProblemPanel,ExperimentComparisonPanel}、Lab/Physics/ObservationAdapter、Root/Tests/LabInverseProblemTests.cpp。

- 初期例: ばね振動の変位時系列からばね定数・減衰を推定。観測値、観測間隔、単位、既知質量、初期値、上下限、目的関数を明示。RMSE、残差、推定値、探索回数・未収束を表示。
- forward runは共通Experiment Runnerで実行。独立したreset/seed、同条件反復、数値誤差混入を管理。NelderMead等の非勾配最適化、滑らかで勾配検証済みの関数のみ既存L-BFGS/least squares/ADを利用。衝突など非連続な物理へ自動微分がそのまま通るとは仮定しない。
- 非一意性（例えば変位だけから質量とばね定数の比しか分からない場合）、感度、観測ノイズ、境界活性、初期値依存を表示。条件を満たさなければNotIdentifiable/Uncertainと区別し、推定値を真値と言わない。
- 小規模独立ケースはJobGraphでバッチ化する候補。Scene復元は所有Thread、workerは値データまたは独立環境のみ。途中cancel/stale result、計算回数・walltime・memory budgetはRC03に従う。
- テスト: synthetic ground truth、noiseなし/あり、識別不能、境界、例外、非有限、同seed再現、budget停止、比較plot一致。
**完了条件:** 一例で既知値が定義した許容内に戻る、識別不能例を明示する、計算過程を可視化・export、物理ソルバー失敗を最適化成功にしない。

### RL14 — RavenAI実験の評価・比較スタジオ

**依存:** RC01〜04、RA03（模倣学習）、RA05以降（RLを表示する場合）、RL04/05/06。**対象:** Lab/AIAnalysis/{DatasetInspector,PolicyEvaluationPanel,EpisodeTimelinePanel,PolicyComparisonPanel}、LabAIAnalysisTests。AIモデル呼出しは上位Compositionのread-only評価API経由。LabがTrainerやGPU libraryへ直接依存しない。

- 人間・baseline・学習済み方策の同じ初期seedでの比較、観測/行動/状態・成功率・経路・衝突・速度を表示。評価episode集合と学習episode集合を区別、動作目標未達は明示。
- 学習はGUI Threadで行わない。Trainerの進捗・loss/validation・停止理由をimmutable messageで受け取り、モデルhash/schemaを表示。モデル差替えは新run。データ取り込みは本人許可のRaven内操作に限定し、OS全体のキーロガーにしない。
- EpisodeTimelineでMuninnによるローカルpreviewと外部episodeログ/再構築の区別。過去時点の人間/AI行動比較はsimTime/decisionTickで整列。Replayに失敗したデータは失敗表示。
- テスト: 古いモデルの結果混入、学習データの分割漏れ、missing schema、preview取消、モデル切替、trainer cancel、read-only評価、plotの正誤。
**完了条件:** 同条件で3方策以上（人間/規則ベース/学習モデル）の評価を並べて比較、holdoutの指標とログをexport。RavenAI未導入の状態でもRavenLab単独起動・科学ツールが使える。

## 6. 性能・品質ポリシー（提案）

| 対象 | 初期検証基準 |
|---|---|
| 2D点数 | 0〜100、10/22/50/100で計測。初期同期計算でp95 5ms目標、UI含む16.7ms目標（Release・基準PCで測定） |
| 数値 | abs + rel × scale、既存testの閾値を優先。失敗契約/部分結果/未収束を独立分類 |
| 入力 | 例: 式長4096byte、AST 512nodes/深さ64、1D標本4096、2D可視化標本256²、3D格子64³、実験時系列1万点/系列（すべてRL00または各フェーズで確定） |
| 計測 | 構成、MSVC version、CPU/GPU、対象入力、warmup、反復数、p50/p95、失敗件数、allocations・bytesを記録 |
| GPU | CPUの結果と比較可能な場合のみ許容誤差を検証。GPU未対応/読み戻し不能を成功表示しない |
| リソース | 規定容量以下、停止/Reset/Scene切替で古いJob・GPU参照なし。過剰なフレーム毎allocationを避ける |
| 保存 | 原子的な読み込み/保存、unknown schema拒否、再読込、非有限値、ロケール、特別文字、上限 |
| 回帰 | normal Root.exe、Editor/UI/既存Scene/テストの挙動・既存デモ引数を変更しない |

実測のない数値を実績扱いしない。基準PCはRL00で選定。Ravenの既存PhysicsConservationMonitorやMuninnの過去ベンチマークの閾値を勝手に新しい対象へ流用しない。

## 7. Windows検証とCI

現行scriptから確認した再利用候補。実行環境に依存するため、以下は将来の検証コマンドであり、今回実行済みではない。

```powershell
# repo root、必要なVulkan SDK等は既存bootstrapに従う
./scripts/build-windows.ps1 -Configuration Debug -Platform x64 -SkipBootstrap
./scripts/build-windows.ps1 -Configuration Release -Platform x64 -SkipBootstrap
./scripts/test-windows-math.ps1 -Configuration Debug -TestsOnly
./scripts/test-windows-math.ps1 -Configuration Release -TestsOnly
./scripts/test-windows-ui.ps1 -Configuration Debug
./scripts/test-windows-ui.ps1 -Configuration Release
./scripts/test-windows-control.ps1 -Configuration Release
./scripts/test-windows-advanced-signal.ps1 -Configuration Release
./scripts/test-windows-continuum.ps1 -Configuration Release
./scripts/test-windows-dec.ps1 -Configuration Release
./scripts/test-windows-scene-rewind.ps1 -Configuration Release
# 新設後：./scripts/test-windows-lab.ps1 -Configuration Debug
```

- Test scriptsの正確な引数、実行exeのOutDir、作業Directoryは対象フェーズの基準コミットで再確認。GPUは `test-windows-gpu.ps1` とWindows GPU runner。headless UI snapshot、実機UI、CPU numericalを別集計。結果にSKIP/blocked/timeoutを区別。
- CIはwindows-build.ymlのDebug/Release x64構成と互換を維持。高速なCPU Labテストを既存CIの該当構成へ追加する候補。実GPU確認はself-hostedの既存workflowまたはWindows実機。
- 新規プロジェクト構成を採用する場合、最初の構成変更でclean buildを実施。通常はincremental、失敗時に必要なログだけ確認。テストはCIに入れる前に単独で終了コードを確認。

## 8. 主なリスク・設計上の制約

| リスク | 対応 |
|---|---|
| Labが既存EditorやRuntimeの必須依存になる | Opt-in起動、依存方向を一方通行、CPU DomainとUIを分離 |
| 大量の機能を一気に追加 | RL02Bで実用版リリース、以後1小段階ずつ承認・PR |
| 退化した入力や重複を正解データと見誤る | native Status/Completeness、入力ID対応、brute force比較、前回成功結果を明示 |
| Physicsの固定step競合 | Scene正規step経路とstep hook、時刻・出力同期、pause/step/reset試験 |
| 保存量監視とMuninnの競合 | 排他mode、対応/拒否理由、run/epoch、新規履歴と未来サンプル整理 |
| float/double・座標・単位・RHIの違い | 変換境界と単位メタデータ、視覚だけで数値の正しさを判断しない |
| 高度solverを過信する | 収束・真残差・評価範囲・材料モデル・独立解の確認。工学的認証なし |
| Mesh変換で属性を失う | 入力Asset保護、別ファイルへ書出し、属性対応表 |
| GPU数値がCPU結果と一致しない | backend/reason明示、実測・同期・読み戻しを別ゲート |
| プロジェクト構成が古くなる | SHA固定調査、RL00でHEAD再取得、既存規約に沿ってItems.props/filters/structureを同期 |

## 9. 承認、PR、完了報告

現行AGENTS.md §1.1に従い、各小段階の開始前に目的、対象ファイル、予定テスト、完了条件、既知リスクを提示し、明示承認を受ける。作業ブランチの変更をPRへまとめて停止。master直接更新・マージは別途承認。ロードマップ中の提案は実装済み/承認済みと扱わない。

PR記録テンプレート:
- Phase ID / 基準・HEAD SHA、承認ログ、対象差分。
- 追加/変更ファイル、依存方向、設定/単位/所有権、採用理由。
- ビルド構成、compiler、終了コード、テスト件数、未計測、実機操作、性能表。
- 既存回帰、既知の不具合/未確認、次Phaseの承認案。
- ロードマップのチェックを結果と証拠に紐付け、未実行をcompletionにしない。

チェックリスト（現時点ではすべて未承認/未実装）:
- [ ] RL00 基準確定
- [ ] RL01 共通基盤・2D Canvas
- [ ] RL02A 2D Geometry MVP
- [ ] RL02B 保存・比較・初期リリース
- [ ] RL03 Calculators
- [ ] RL04A/B/C Math
- [ ] RL05A/B/C Physics
- [ ] RL06 Conservation / Muninn
- [ ] RL07A/B Control
- [ ] RL08 Signal
- [ ] RL09A/B/C Mesh / Volume
- [ ] RL10A/B/C Scientific
- [ ] RL11 CLI/SDK・配布・RHI
- [ ] RL12 応用解析（スポーツ・モーション・Graph・画像・配置）
- [ ] RL13 Sweep / 逆問題
- [ ] RL14 AI評価・比較

## 10. 根拠資料と未検証項目

参照コミットを固定した代表的な一次ソース:
- [`AGENTS.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/AGENTS.md)
- [`CODEX_CLOUD.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/CODEX_CLOUD.md)
- [`Root/Root/Raven.Common.props`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Common.props)
- [`Root/Root/Raven.Editor.vcxproj`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Editor.vcxproj)
- [`Root/Root/Raven.Foundation.Items.props`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Foundation.Items.props)
- [`Root/Root/Raven.Foundation.vcxproj`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Foundation.vcxproj)
- [`Root/Root/Raven.Graphics.Items.props`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Graphics.Items.props)
- [`Root/Root/Raven.Library.props`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Library.props)
- [`Root/Root/Raven.Runtime.Items.props`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Runtime.Items.props)
- [`Root/Root/Raven.Runtime.vcxproj`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven.Runtime.vcxproj)
- [`Root/Root/Raven/Core/Application.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Application.h)
- [`Root/Root/Raven/Data/Formats/Json/JsonWriter.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Data/Formats/Json/JsonWriter.h)
- [`Root/Root/Raven/Debug/GeometryIntegration.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Debug/GeometryIntegration.h)
- [`Root/Root/Raven/Editor/EditorDockLayout.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/EditorDockLayout.h)
- [`Root/Root/Raven/Editor/EditorLayer.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/EditorLayer.cpp)
- [`Root/Root/Raven/Editor/Panels/StatisticsActions.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/Panels/StatisticsActions.h)
- [`Root/Root/Raven/Geometry/Core/GeometryResult.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Core/GeometryResult.h)
- [`Root/Root/Raven/Geometry/DEC/DecPoisson.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/DEC/DecPoisson.h)
- [`Root/Root/Raven/Geometry/Delaunay/DelaunayTriangulation2D.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Delaunay/DelaunayTriangulation2D.h)
- [`Root/Root/Raven/Geometry/Delaunay/DelaunayTriangulation2D.inl`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Delaunay/DelaunayTriangulation2D.inl)
- [`Root/Root/Raven/Geometry/Implicit/ImplicitGeometry.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Implicit/ImplicitGeometry.h)
- [`Root/Root/Raven/Geometry/Processing/SurfaceProcessing.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Processing/SurfaceProcessing.cpp)
- [`Root/Root/Raven/Geometry/Processing/SurfaceProcessing.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Processing/SurfaceProcessing.h)
- [`Root/Root/Raven/Geometry/Volumetric/Volumetric.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Volumetric/Volumetric.h)
- [`Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.cpp)
- [`Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.h)
- [`Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.inl`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Voronoi/BoundedVoronoi2D.inl)
- [`Root/Root/Raven/Geometry/Voronoi/FortuneVoronoi2D.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Geometry/Voronoi/FortuneVoronoi2D.h)
- [`Root/Root/Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h)
- [`Root/Root/Raven/Math/Control/PIDController.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Control/PIDController.h)
- [`Root/Root/Raven/Math/Signal/SpectralEstimation.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Signal/SpectralEstimation.h)
- [`Root/Root/Raven/Math/Tensor/TensorInvariants.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Tensor/TensorInvariants.h)
- [`Root/Root/Raven/Physics/Astro/Debug/AstroOrbitScene.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Astro/Debug/AstroOrbitScene.cpp)
- [`Root/Root/Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.cpp)
- [`Root/Root/Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h)
- [`Root/Root/Raven/Physics/Continuum/LinearElasticStatic.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Continuum/LinearElasticStatic.h)
- [`Root/Root/Raven/Physics/Debug/PhysicsDebugRenderer.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Debug/PhysicsDebugRenderer.h)
- [`Root/Root/Raven/Physics/Fluid/SceneFluidSimulation.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Fluid/SceneFluidSimulation.h)
- [`Root/Root/Raven/Physics/PhysicsConservationMonitor.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/PhysicsConservationMonitor.h)
- [`Root/Root/Raven/Physics/PhysicsSimulationWorld.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/PhysicsSimulationWorld.cpp)
- [`Root/Root/Raven/Physics/PhysicsWorldState.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/PhysicsWorldState.cpp)
- [`Root/Root/Raven/Renderer/Renderer.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Renderer/Renderer.h)
- [`Root/Root/Raven/Scene/Scene.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/Scene.cpp)
- [`Root/Root/Raven/Scene/SceneRewindHistory.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.h)
- [`Root/Root/Raven/Scene/SceneSnapshot.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneSnapshot.cpp)
- [`Root/Root/Raven/Scene/SceneViewportRenderer.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneViewportRenderer.h)
- [`Root/Root/Raven/UI/Core/UIDrawList.h`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/UI/Core/UIDrawList.h)
- [`Root/Root/Root.vcxproj`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Root.vcxproj)
- [`Root/Root/main.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/main.cpp)
- [`Root/Tests/AdvancedSignalSpectralTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/AdvancedSignalSpectralTests.cpp)
- [`Root/Tests/ContinuumElasticityTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/ContinuumElasticityTests.cpp)
- [`Root/Tests/ControlPIDTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/ControlPIDTests.cpp)
- [`Root/Tests/GeometryDelaunayTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/GeometryDelaunayTests.cpp)
- [`Root/Tests/GeometryProcessingTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/GeometryProcessingTests.cpp)
- [`Root/Tests/GeometryVoronoiTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/GeometryVoronoiTests.cpp)
- [`Root/Tests/README.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/README.md)
- [`Root/Tests/SceneRewindTests.cpp`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Tests/SceneRewindTests.cpp)
- [`docs/Physics/Roadmap/PhysicsSubsystemIntegrationResults.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/docs/Physics/Roadmap/PhysicsSubsystemIntegrationResults.md)
- [`docs/UI_MODERNIZATION_M6_HEADLESS.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/docs/UI_MODERNIZATION_M6_HEADLESS.md)
- [`docs/raven-editor-dock-layout.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/docs/raven-editor-dock-layout.md)
- [`roadmap/new/Raven_Computational_Geometry_Roadmap.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_Computational_Geometry_Roadmap.md)
- [`roadmap/new/Raven_Muninn_Scene_Rewind_Roadmap.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_Muninn_Scene_Rewind_Roadmap.md)
- [`roadmap/new/Raven_Physics_Demo_Roadmap.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_Physics_Demo_Roadmap.md)
- [`roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md)
- [`roadmap/new/computational_science/Raven_Engine_Integration_Usage.md`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/computational_science/Raven_Engine_Integration_Usage.md)
- [`scripts/test-windows-engine-integration.ps1`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/scripts/test-windows-engine-integration.ps1)
- [`scripts/test-windows-math.ps1`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/scripts/test-windows-math.ps1)
- [`scripts/test-windows-scene-rewind.ps1`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/scripts/test-windows-scene-rewind.ps1)
- [`structure.txt`](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/structure.txt)

### 10.1 前版の調査範囲の内訳（MN05B時点）

- Math: 18ファイル取得
- Geometry: 21ファイル取得
- Physics: 35ファイル取得
- Editor: 5ファイル取得
- Scene: 5ファイル取得
- UI: 5ファイル取得
- Renderer: 2ファイル取得
- Debug: 3ファイル取得
- Data: 2ファイル取得
- Core: 1ファイル取得
- その他: プロジェクト構成、既存ロードマップ、テスト、scriptを含む計130ファイル取得（各ファイルの関連箇所を確認、一部抽出レビュー）。

### 10.2 今回の追加確認（MN06）

- [PR #662 MN06](https://github.com/kou42/Raven/pull/662) と前版からの4 commits/29 filesの差分。新規RewindRavenPanel、SceneRewindHistory/Scene/Applicationの変更、テスト・props/filters更新を確認。
- [SceneRewindHistory.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.h)、[SceneRewindHistory.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.cpp)、[RewindRavenPanel.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/Panels/RewindRavenPanel.cpp)、[SceneRewindParticipant.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindParticipant.h)、[RewindRavenPanelSelfTests.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/Tests/RewindRavenPanelSelfTests.cpp)。
- [JobGraphExecutor.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Jobs/Graph/JobGraphExecutor.h)、[RandomEngine.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Random/RandomEngine.h)、[CharacterControllerDemoLayer.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/Debug/CharacterControllerDemoLayer.cpp) などAI共通基盤用の追加取得も実施。計81ファイルの関連箇所を検討。上記に含む非変更ファイルは前版の確認を継承。

### 10.3 未検証事項と次の行動

- 今回はGitHub Connector経由の静的調査のみ。Windows/MSBuild実行、実GPU、現行HEADのテスト再実行、性能測定は行っていない。過去の記録は当時の条件であり今回の成功とは扱わない。
- すべてのSolverについて詳細なinclude closure、公式対応モード、現行バグ、テスト網羅率を確認したわけではない。各フェーズの着手前に対象を絞り確認する。
- Labの名称、パス、優先順位、UI、ファイル形式、性能・容量目標は提案。既存コードで保証されたAPIと、新規API候補の識別を維持する。
- Notion関連の既存文書検索を行い同名の計画書は見つからなかった。リポジトリ固有の計画書なので正本はリポジトリに置く方針だが、今回は承認前のドラフトのため、リポジトリ・Notionへの書き込みは未実施。
- 奨励する次のステップ: RC00開始承認を先行し、RL00を整合。基準再確認と最小CPUリンク実証、2D Canvasと起動方式の確定、実測可能な環境・テスト対応表を用意してRC01/RL01を提案する。
