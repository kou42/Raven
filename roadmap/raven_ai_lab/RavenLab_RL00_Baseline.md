# RL00 Raven Lab 実装基準

基準は kou42/Raven の master `c6c30be4964a443e3de3251ec6260e77c5c6a072`（RC01 #665）。[実装ロードマップ](RavenLab_Implementation_Roadmap.md)の調査時点 `35c86b54` から、Geometry、UI、main.cpp、math/UIテストスクリプトに差分はない。FoundationとDataの登録には追加があり、Experiment/Contracts はFoundationにある。今回の変更はこの記録のみ。

## 既存の境界

Root/Root.sln の Root が実行入口。以下のパスは Root/Root/Raven を起点とし、登録は Root/Root の各プロジェクトの Items.props と vcxproj.filters を参照する。Root は Raven.Root.Items.props を取り込む。中間ライブラリの参照だけでリンクが完結すると仮定せず、最終実行ファイルで必要なライブラリを指定する。

| 所属 | ファイルと役割 | 確認経路 |
| --- | --- | --- |
| Raven.Foundation | Math/Precision/RobustPredicate、Geometry/Core、Topology、Delaunay、Voronoi。2D計算と値契約 | Root/Tests/GeometryDelaunayTests.cpp、GeometryVoronoiTests.cpp、GeometryConvexHullTests.cpp |
| Raven.Runtime | Core/Application.cpp、Scene/Scene.cpp、UI/Core/{UIContext,UIElement,UIDrawList}、UI/Docking/UIDockSpace、UI/Rendering/{UIRenderer,OpenGLUIRenderer} | scripts/test-windows-ui.ps1 の RavenUITests |
| Raven.Editor | Editor/EditorLayer.cpp。Sceneを借用しViewportの描画先を管理 | 通常起動、Editor Scene lifetime self-tests |
| Raven.Graphics | RHIと描画資源。UIの描画実装はRuntime側 | OpenGL実機で確認 |
| Raven.Data | JSONの読み書き。RL02Bの永続化で使用 | LabExportTests（予定） |
| Root | ../main.cpp。引数と起動分岐 | 通常起動と将来の --lab |

LabSession、LabCanvas、LabCli、Plot、--lab の既存実装は検索範囲で見つからなかった。UI/Svg の SvgImporter、SvgPathImporter、UISvg は取り込みと表示に使える。RuntimeのDebug/GeometryIntegration.h にある GeometryDebugSvg は DebugGeometry を受け取る。汎用の出力APIとしての再利用は未確認。RL02Bで出力契約を確認する。

## 2D CPUリンク

インクルードルートは Root/Root。DelaunayTriangulation2D.h と BoundedVoronoi2D.h のテンプレート定義は対応する .inl から取得する。以下は scripts/test-windows-math.ps1 のソース集合と、今回リンクできた範囲。名前は .cpp を省略。

| 段階 | 追加する翻訳単位 | 対応 |
| --- | --- | --- |
| 共通 | Geometry/Core/{GeometryResult,PolygonList}、Geometry/Topology/{HalfEdgeMesh,QuadEdgeMesh,TopologyConversion,TopologyValidation}、Math/Precision/RobustPredicate | $convexHullSources |
| 分割 | Geometry/Delaunay/TriangleConnectivity2D | $delaunaySources |
| 有界セル | Geometry/Voronoi/{BoundedVoronoi2D,VoronoiPolygon2D} | 今回の計測はここまでの10単位 |
| 比較・検索 | Geometry/Voronoi/{FortuneVoronoi2D,VoronoiQueries2D} | $voronoiSources、GeometryVoronoiTests |

10単位は構築とセル生成を実行できた最小構成候補。個別の除外試験は未実施。RL02Aの最近傍検索を含むテストには既存の12単位を使う。Application、Window、GPU、EditorをCPUテストの依存に含めない。

### 入力と結果

- 0～100点の有限なdouble座標と安定PointId、正の幅・高さの矩形を受け取る。領域外はLabで拒否する。空は空の結果として扱い、1点、2点、共線、共円は既存の退化処理を個別に検証する。
- BuildDelaunayTriangulation2D<double> は完全一致を統合し Partial を返す。m_InputToVertex と m_VertexToInput を使い、元のIDと代表点の関係を保存する。非有限値は NonFiniteInput。GetTriangles、GetHullVertices、GetStatistics、Validate を使い、実三角形だけを描く。
- InsertPoint は重複時に DuplicateElement と既存番号を返す。RemoveVertex、MoveVertex は無効番号や制約端点に注意する。変更失敗時は元の状態が保たれる。初期は入力Revisionごとに全体を再構築し、動的更新は計測後に判断する。
- ComputeBoundedVoronoi2D に同じ分割と反時計回りの境界を渡す。m_Polygon、m_Area、m_Centroid、m_EdgeSources、m_IsEmpty を値として保持する。RegionEdgeBase 以上は境界辺、それ未満は隣接頂点。重複IDへの面積の二重加算を避ける。
- 面積合計は GeometryVoronoiTests の Near に合わせ、差の絶対値が 1e-9 × max(1, |合計|, |領域面積|) 以下を基準にする。空入力は面積分割の検査対象外。退化時は既存テストの契約を優先する。面積は静的な最近傍領域を示す。

## OpenGL起動とCanvas

既存の起動確認は Root/Root を作業ディレクトリにして `..\x64\Debug\Root.exe --backend=opengl` を使う。Releaseは構成名を置き換える。相対Assetパスは Raven/Assets を基準にする。main.cpp はOpenGLを既定とし、Windowsのフォントを meiryo.ttc または segoeui.ttf から選ぶ。特殊DemoにはUIを無効にする分岐がある。

1. Application がWindowを生成・登録してイベントを接続し、同じBackendのRHISceneRuntimeを初期化する。UI有効時はUIRendererを設定し、フォントAtlasをApplicationが保持する。フォント失敗時は文字描画の省略を確認する。
2. 通常は SetScene の後にSceneを借用するDemoとEditorを PushLayer し、OnAttach を経て Run に入る。RL01では引数解析で --lab を認識し、Application生成後、通常Sceneの生成前にLabLayerだけを登録して Run から戻る。
3. Application::Run はSceneを列挙し、続いてApplication Layerを更新・描画し、最後にUIを重ねる。空のScene一覧でもこの順序を利用できる見込み。Sceneなしでの初回フレーム、入力、終了はRL01の実機確認項目。Window/RHI初期化失敗時は m_Running が false になる。Run の早期returnだけに頼らず、Attach前の初期化確認方法をRL01で決める。DebugではApplication自身が検証用UIを追加するため、Dockとの重なりも確認する。
4. 終了時はLayerを逆順にDetachして破棄し、SceneManager、補助Window、UI描画資源、Scene Runtimeを解放する。LabはDetach時に入力と新規処理を止め、実行中の処理を終了してからWidgetと資源を解放する。

CanvasはUIElement::OnBuildDrawListを実装し、AddCircleとAddPolygonを使う。線は太さを持つ四角形とし、ゼロ長を除く。UIElementの再帰描画でTransformと継承Clipを適用する。OpenGLのScissorは軸平行矩形。入力は論理座標で受け、Canvas内の原点、倍率、Y反転を往復変換で共有する。DPIはUIContextのフレーム境界で同期し、フォント更新は描画準備時に行う。Dockのタブ切替、キャプチャ解除、リサイズで選択とキャッシュを検証する。EditorのScene用オフスクリーンViewportから独立したUI領域を使う。

## 次の作業単位

| 段階 | ファイルと依存 | 完了確認 |
| --- | --- | --- |
| RL01 | RC01の値契約を参照。Lab/Core/{LabToolId,LabToolDescriptor,LabStatus,LabSession,LabCommand,LabResultSnapshot,LabRunMetadata}、Lab/UI/{LabLayer,LabDockLayout,LabCanvas2D,Panels/LabInspectorPanel,Panels/LabResultsPanel}。main.cpp、EditorのItems.props・filters、structure.txtを同期 | Root/Tests/LabCoreTests.cpp と scripts/test-windows-lab.ps1。CPU単独で座標往復、ID、Undo/Redo、Revisionを検証。通常起動と --lab で100%・高DPI、タブ、終了を確認 |
| RL02A | RL01後にLab/Geometry/{GeometryLabInput,GeometryLabResult,GeometryLabAdapter}、Lab/UI/Panels/GeometryLabPanel。入力から独立した結果Snapshotを作り、古いRevisionを表示上区別する | LabGeometryTests.cpp。空、退化、重複、NaN、境界、固定seed、100点、面積・隣接・最近傍を検証。22点の2チーム例とドラッグを確認 |
| RL02B | RL02A後にLab/IO/{LabSessionSerializer,LabCsvWriter,LabSvgWriter}、Lab/Geometry/GeometryLabExport。DataのJSON、比較用の既存分割・Voronoi APIを利用 | LabExportTests.cpp。再読込・再計算、未知version、破損、Unicode、CSVのID、SVG座標を検証。比較は頂点配列順より面積と幾何不変量を優先 |

初期のLab実装はEditorに登録し、CPUテストでは必要な値・変換・Adapterの翻訳単位のみ直接コンパイルする。RL02Bで同じ入力をGUI外から呼べる契約を整える。CLI実行ファイルはRL11。各段階は個別承認を要する。

## 計測基準

Windows x64、Visual Studio 18のvcvars64、MSVC /std:c++latest /O2 /DNDEBUG /DNOMINMAX /EHsc。既存ベンチは1,000点以上の中央値なので、作業用の一時プログラムで上記10単位を直接リンクした。std::mt19937 seed 42 と uniform_real_distribution<double>(0,1) で100点を生成し、MSVCで各点のY、Xの順に乱数を取り、各軸を105、68倍した先頭N点を使用。境界は (0,0)、(105,0)、(105,68)、(0,68)。各Nで10回の予熱後100回、steady_clockで構築開始からセル生成完了までを測定。各試行でセル数と面積合計7140（絶対誤差1e-6以内）を確認した。

| 点数 | 構築 p95 ms | セル p95 ms | 合計 p95 ms |
| ---: | ---: | ---: | ---: |
| 10 | 0.0093 | 0.0118 | 0.0209 |
| 22 | 0.0262 | 0.0336 | 0.0588 |
| 50 | 0.1024 | 0.1239 | 0.2252 |
| 100 | 0.2527 | 0.3015 | 0.5428 |

p95は昇順95番目。合計は同一試行の合計を集計した。計算のみで5 ms目標内。SnapshotへのコピーとGPU描画は未計測。LabのCanvasが未実装のためUI込み16.7 msの判定は保留。RL02Bで同一入力を固定してp50/p95を区間別に記録する。

### DrawListのCPU計測

別試行で同じ入力と反復数を使い、UI/CoreのUIDrawList.cpp、UITextureView.cpp、ReleaseのGraphics、Diagnostics、Foundation、glfw3を追加し、/MDでリンクした。既存のUI依存を含むため計算単独の表とは別に扱う。セルと点を float の (x, 68-y) に変換し、既存ListのClearからAddPolygonとAddCircle（半径1）の完了までを測定。毎回2N件を確認した。線、文字、Dock、三角形化、GPU処理を除く。

| 点数 | 構築 p95 ms | セル p95 ms | 計算合計 p95 ms | DrawList p95 ms |
| ---: | ---: | ---: | ---: | ---: |
| 10 | 0.0097 | 0.0124 | 0.0218 | 0.0035 |
| 22 | 0.0235 | 0.0299 | 0.0535 | 0.0077 |
| 50 | 0.0641 | 0.0783 | 0.1399 | 0.0180 |
| 100 | 0.1353 | 0.1570 | 0.2908 | 0.0351 |

## Windows検証

Windows x64。mathは `scripts/test-windows-math.ps1 -Configuration Debug -TestsOnly` と Release で実行。UIは `scripts/test-windows-ui.ps1 -Configuration Debug` と Release を使用。GLFW 3.4の取得を再試行し、取得後は -SkipBootstrap を使用。RootはVS 2022 MSBuildで Root/Root.sln の Root を対象に /m:1 /nr:false で再試行した。並列実行時はワーカーが繰り返し起動して進まなかった。ReleaseのRootとUIを同時に実行した際の C1041 は共有PDBへの書き込み競合で、順次実行で再検証した。

| 対象 | Debug | Release |
| --- | --- | --- |
| math | 成功、終了0 | 成功、終了0。MathScalar.inl:105 の C4723 が5件 |
| Root | 標準リンクは LNK1101（MSPDB140.DLL）。/p:RavenGenerateLinkDebugInformation=false で成功。C4244 と LNK4098 あり | 標準リンクは同じ LNK1101。Debugと同じオプションで成功、終了0 |
| UI | ビルド成功、警告84件。CPUテストは終了1 | スクリプトの並列ビルド停止後、/m:1 /nr:false /p:RavenUITest=true /p:RavenGenerateLinkDebugInformation=false でビルド成功。C4244 が32件。Arial指定で RavenUITests.exe を直接実行し終了1 |

OpenGL実機での起動、GPU描画とフレーム時間は未検証。UI回帰の失敗はRL01の検証に先立って解消する必要がある。

### 既存UIテストの失敗

Root/Tests/UITextReflowTests.cpp の TestUIImageRenderTargetContract は、200×100のBottomLeftテクスチャを300×300にAspectFitしたとき、画像左上の (0,75) に対して (0,99) を期待する。UIImage::TryMapLocalPositionToTexturePixel は UITextureView::TryMapLogicalUVToImagePixel に委譲し、そこで原点をTopLeftに固定する。ヘッダーの画像座標契約では (0,0) になる。リソース原点を使う TryMapLogicalUVToPixel とは契約が異なる。EditorViewportRavenPanelのPickingは画像座標を使う。RL01前にReadPixelの呼び出し側も確認し、期待値とAPIのどちらを調整するか別作業で判断する。Canvasの論理座標にこの反転を持ち込まない。
