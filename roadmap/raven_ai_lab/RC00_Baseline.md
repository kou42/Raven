# RC00 実験基盤の基準

基準 master `020178f1061781dd3496b7c4e0ae097d105bc434`（#663）。専用worktreeで調査。structure.txtと既存プロジェクトにExperiment、RavenAI、RavenLabの実装モジュールは見当たらない。公開名は Raven::experiment に限定し、既存のData型を公開契約に露出させない。

## 所属と依存

| 所属 | 直接参照と責務 | 検証 |
|---|---|---|
| Foundation | Core/JsonLexicalReader、Jobs/Graph、Mathの共通処理。Dataを参照しない | test-windows-jobs、stochastic |
| Data | Foundation。DataDocumentが値を所有し、DataReaderは読み取り中だけ参照する。Formats/Jsonで変換 | test-windows-structured-data |
| Graphics | Diagnostics、Foundation。描画資源の寿命はbackendに依存 | test-windows-gpu |
| Runtime | Foundation、Data、Diagnostics、Graphics、Audio。SceneとCharacterの実行 | test-windows-scene、scene-rewind |
| Editor | Foundation、Data、Diagnostics、Runtime。表示中のSceneを参照 | test-windows-ui |

参照は Root/Root の各vcxproj、ソース所属はItems.propsを基準にした。DiagnosticsからNetwork、さらにDataへ到達する。Rootは全体を参照するため、main.cppで描画起動を省略しても配布時のリンク依存は残る。RC01は既存ライブラリに登録し、テストだけ必要な翻訳単位を直接リンクする。独立ライブラリとCLIの選択はRC05まで保留する。

## 更新と復元

Scene.cppでは要求を適用してPreview中は通常更新を止める。固定時間の累積値が閾値以上で上限未満の間、OnBeforePhysicsStep → StepSimulation → OnAfterPhysicsStepを繰り返し、実行回数が正なら最後にSynchronizeOutputsする。CaptureRewindFrameはフレーム単位。判断tickと物理tickを独立に保存し、入力をcatch-upの回数だけ再取得しない。

main.cppのCharacterControllerDemoLayerはruntimeSceneを参照する。OnUpdateでReadDefaultPlayerInput → ApplyCameraRelativeMovement → UpdateWithMovingPlatformsの順に実行する。注入候補はカメラ変換後のResolvedInput。入力装置・カメラ・Humanoid資産・描画を必要とするDemoの初期化はCPU試験から外す。Sceneの寿命内にLayerの参照を解放する。

SceneRewindHistoryの要求はRewind、Preview、Resume、Cancel。Previewは復元位置を保持し、Resumeはその位置から再開、Cancelは元の位置への復帰を要求する。Capture失敗や例外では履歴をClearし、欠落をまたいだフレーム番号を使わない。登録はSceneごとのリストに非所有ポインタと識別子を保持する。登録解除や再登録をまたぐ復元は識別子を照合し、失敗時は分岐を確定しない。RC04で実機確認する。

## RC01 開始仕様

| 契約 | v1の規則 |
|---|---|
| ExperimentId、RunManifest | run、episode、branchを区別する不透明な文字列。数値へ変換しない。manifestへschema version、環境、seed、固定時間、上限を保存 |
| ExperimentSchema、FeatureSpec、ActionSpec | 順序付きの名前、単位、dtype、座標frame、次元、上下限を明示。重複名、空配列、矛盾した範囲、未知versionを拒否 |
| Observation、Action | 値を所有し、schemaの順序・型・幅・有限性を検査。欠測は明示的なマスクで区別 |
| StepResult、ExperimentStatus | tick、観測、reward、terminal、truncated、statusを保持。Successは完全な有効値のみ。Partialは欠測位置が明示された読取結果に限り、学習対象外 |
| EpisodeRecord | run/branch/episode、連続index、親参照、action、結果。終端後の追加や別runの親を拒否 |

InvalidInputは形状や範囲違反、Unsupportedは未知形式、LimitReachedは予算超過、Cancelledは中断、StaleResultは古いtick、NumericalFailureは非有限値、IOFailureは保存・読取失敗。失敗したstepではindexを進めない。

RunStoreがrun直下の保存先と単一のactive writerを管理する。書込は同じディレクトリの一時ファイルから確定名へ移し、確定済みmanifestとepisodeは上書きしない。Readerは確定済みの値を返し、未完了ファイルは明示的な復旧時だけ検査する。同期処理の終了後に呼び出し元のバッファを参照しない。JSONLは行長、総量、次元、整数変換、UTF-8を検査してから確保する。CSVは固定locale、引用符と改行のエスケープ、識別子の文字列保持、表計算向けの式解釈対策を検証する。

RandomEngine.hのXoshiro256StarStarは4語の状態を保存できる。全ゼロは再初期化されるため復元前に拒否する。PCGはstateとincrementの両方が必要。v1ではseedと方式を保存し、分布の内部状態を含むcheckpointはRC02以降で扱う。JobGraphはRC03の独立workerに限定し、完了まで参照先を保持する。Math/Reverse/Tape、Control、Optimizationは後続の計算側に置く。

### 対象と合格条件

Root/Root/Raven/Experiment/Contractsに上記の値型、RecordingにEpisodeRecord、EpisodeWriter、EpisodeReader、RunStoreを配置する。値型はFoundation、記録はDataのItems.propsと各filtersへ登録し、structure.txtを更新する。Root/Tests/ExperimentContractTests.cppから直接リンクし、Debug/Release双方で終了コード0、未解決シンボルなし、全検査成功を要求する。正規化前のラベルと単位、識別子、数値の往復一致を確認する。未知version、空入力、NaN、上限超過、破損、書込拒否、混在run、形状違い、部分書込の復旧を個別に検査する。

RC01からRL01とRA01へschemaを渡す。RC02Aでは減衰振動の観測を位置[m]、速度[m/s]、目標位置[m]の3次元、作用を軸方向の力[N]の1次元とする。RA00向けの小規模Navigation案は水平面の目標相対位置と速度の各2成分、行動は同じframeの移動入力2成分。目標到達でterminal、時間上限でtruncated、距離の減少量を報酬候補とする。Characterの軸と入力変換はRC02Bで実測する。LabのGeometryは最大100点を基準にする。RC03はRC02Aの後、RC04はRC02BとRL02B、RA02の接続後に検証する。

## 基準検証

Windows、VS 2022 MSBuild 17.14.60、v143、x64。Root/Root.slnを /m /p:Platform=x64 /p:Configuration=Debug または Release でビルドした。

Debug初回は専用worktreeにglfw3.libがなくLNK1104で終了コード1。既存のローカル環境からRoot/Root/lib/glfw3.libとRoot/Root/include/GLFW/glfw3native.hを同じ相対位置にコピーした。新規環境ではscripts/bootstrap-windows-build.ps1で準備する。Debug再実行とReleaseは終了コード0。Debug初回にAstroWorldSelfTests.cppのdoubleからfloatへの変換警告C4244が9件。Debug再実行は既定ライブラリMSVCRTの競合警告LNK4098が1件。Releaseの警告は0件。

CPU単独の既存JsonParserTestsは両構成で各276件、失敗0。x64 Native Toolsでリポジトリ直下から次を実行する。Releaseは /Od /MDd を /O2 /MD /DNDEBUG に置換する。

```powershell
$flags = '/std:c++latest','/EHsc','/utf-8','/I','Root/Root','/Od','/MDd'
$r = 'Root/Root/Raven'
cl @flags /c "$r/Core/JsonParser.cpp" /FoCoreParser.obj
cl @flags /DRAVEN_JSON_TEST_MAIN CoreParser.obj "$r/Core/JsonLexicalReader.cpp" "$r/Data/DataDocument.cpp" "$r/Data/DataElement.cpp" "$r/Data/DataReader.cpp" "$r/Data/DataWriter.cpp" "$r/Data/DataUtf8.cpp" "$r/Data/Formats/Json/JsonParser.cpp" "$r/Data/Formats/Json/JsonWriter.cpp" "$r/Data/Tests/JsonParserTests.cpp" /Fe:json.exe
./json.exe
```

初回は同名のJsonParser.objが衝突しLNK4042、LNK2019となった。Core側を別名にして解消した。RC01では比較用のCore/JsonParser.cppと既存テストを外し、残り8翻訳単位に記録実装と契約テストを加える。追加分のリンクはRC01で検証する。Linuxのtest-linux-scene-rewind.shは未解決シンボルを許容するため単独リンクの証拠に使わない。Linux、Scene実行、GUI、GPUは未検証。
