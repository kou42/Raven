# Raven Muninn（Scene状態の巻き戻し）ロードマップ

- 作成日: 2026-12-30 (JST)
- 基準: `master` / `fbf299fbc7b82585bbb5479908ec6f7897759d8e`
- 承認: 名称「Muninn」とMN00、MN01、MN02、MN03、MN04、MN05A、MN05B、MN06の開始（2026-12-30、KOICHI）。MN07以降は未承認
- 記載区分: 「事実」はコードまたは実測で確認したもの、「提案」は承認前の案、「未確認」は検証していないもの

## 1. 目的と範囲

Sceneがアクティブな間、Nフレーム前のCPU側の状態へ戻せるようにする。型名は `SceneRewind` 系、作業IDは `MN00` からとする。

対象外（提案）: Texture・Mesh・音声などのResource本体、ファイル、通信、入力の記録と再生、通信対戦。

## 2. MN00で確認した事実

### 2.1 復元に必要な状態

`Root/Tests/SceneRewindTests.cpp` で、状態を保存して60ステップ進め、復元後に同じ60ステップを再計算した。比較は許容誤差なしのビット単位で、Entityの破棄と生成を1回ずつ含む。

| 復元する範囲 | 通常の剛体 | 重心モードの剛体 |
|---|---|---|
| Componentだけ | 最初のステップから不一致 | 最初のステップから不一致 |
| Component＋物理の内部状態 | 全ステップ一致 | 最初のステップから不一致 |
| 上記＋重心モードの登録状態 | 全ステップ一致 | 全ステップ一致 |

- 物理の内部状態は、BroadPhase、今回と前回の接触、関節、重心モードの登録表、物理時刻である。
- `RigidBodyComponent` のコピーは、重心モードの登録状態を意図的に引き継がない。専用の保存・復元が必要である。
- CPU SPH（1000粒子、20ステップ）とゼリー（343粒子、60ステップ）は、Solver単体では粒子配列だけの復元で一致した。
- 60フレームの履歴から、1・10・59フレーム前を直接復元できた。

結果はLinux（clang 18）とWindows（MSVC 14.44.35207）のDebug / Releaseで、すべて244項目成功である。

### 2.2 時間と容量

Windows Release、Intel Core i9-10900K、3回実行の範囲。時間の単位はms。

| 配置 | 物理1ステップ p50 | 保存 p50 | 保存 p95 | 復元 p50 | 復元 p95 | 1フレームの容量 |
|---|---|---|---|---|---|---|
| 積み重ね100体 | 0.941–0.959 | 0.0069–0.0075 | 0.0087–0.0096 | 0.0069–0.0075 | 0.0072–0.0084 | 154,213 byte |
| 平面500体 | 3.020–3.082 | 0.0580–0.0593 | 0.0649–0.0833 | 0.0514–0.0556 | 0.0611–0.0624 | 669,610 byte |
| 平面1000体 | 6.278–6.376 | 0.1188–0.1203 | 0.1307–0.1568 | 0.1134–0.1227 | 0.1223–0.1306 | 1,327,549 byte |

- 1000体の60フレーム分は約76 MiB（1フレームの容量×60）である。
- 確保済みの履歴を再利用する保存では、`operator new` の呼び出しは0回だった。
- 容量は `operator new` へ要求されたbyte数で、確保の管理領域は含まない。保存したComponentはTag・Transform・RigidBody・Colliderの4種である。描画用Componentは含まない。

### 2.3 未確認

GPU流体、布、Animator、CharacterController、熱・天体・電磁気・連続体、実際のSceneGame、`Scene::OnUpdate` を通した保存と復元。

## 3. 上限値（提案、MN03で適用）

| 項目 | 値 | 根拠 |
|---|---|---|
| 既定の履歴 | 60フレーム | 60 fpsで1秒分 |
| 履歴の容量上限 | 128 MiB / Scene | 1000体の60フレーム分は約76 MiB |
| 保存の時間 | 1000体で p95 0.25 ms以下 | 実測の最大は 0.157 ms |
| 復元の時間 | 1000体で p95 0.25 ms以下 | 実測の最大は 0.161 ms（MN04、Windows Release、5回） |
| 定常時の確保 | 1回の保存につき0回 | 実測は0回 |

時間は2.2と同じPCのReleaseで判定する。フレーム数と容量のどちらかの上限に達したら、古い履歴から捨てる。

## 4. 設計（提案）

- 1フレームは、停止中を除く `Scene::OnUpdate` 1回とする。物理は1フレームに既定で0～4回進むため、物理ステップの番号も記録する。
- 保存は `OnUpdate` の完了後に行う。復元は要求だけを受け付け、次の `OnUpdate` の先頭で実行する。
- 復元した時点より後の履歴は捨てる。Sceneの破棄前に、そのSceneの履歴をすべて解放する。別のSceneへは復元しない。
- 復元できない状態を含むSceneでは、一部だけを戻さず、理由を返して拒否する。
- 既定は無効とし、Sceneごとに有効化する。
- 生メモリの複製は使わず、型ごとのコピーで保存する。Componentが `std::string` や `std::shared_ptr` を含むためである。

| 型（仮称） | 役割 |
|---|---|
| `SceneRewindHistory` | フレーム数と容量の上限を持つ循環バッファー |
| `SceneSnapshot` | 1フレーム分のEntity表、Component、Transform（MN01で実装）と剛体物理の状態（MN02で実装） |
| `PhysicsWorldState` | 重力、接触、BroadPhase、関節、重心モードの登録、物理時刻（MN02で実装） |
| `SceneRewindParticipant` | LayerやSolverが自分の状態の保存と復元を登録する窓口 |

### 4.1 MN01の実装

- `Root/Root/Raven/Scene/SceneSnapshot.h` の `Capture` と `Restore` が、Entity表、破棄待ちの一覧、全Component、World Transformのキャッシュを扱う。まだ `Scene::OnUpdate` からは呼ばれない。
- Componentの型は登録不要である。各 `ComponentStorage<T>` が自分の型のコピーを行うため、新しいComponentも自動で対象になる。
- コピーできないComponentを保持するSceneは、保存の時点で型名を返して拒否する。
- 復元は、すべてのコピーを作ってから例外の出ない交換だけを行う。途中でコピーに失敗してもSceneは変わらない。
- 保存元とは別のScene、または `OnDestroy` 後のSceneへの復元は拒否する。

### 4.2 MN02の実装

- `Root/Root/Raven/Physics/PhysicsWorldState.h` が剛体物理の状態を写し、`SceneSnapshot` が所有する。重心モードの実行時状態と固定ステップの端数時間は `SceneSnapshot` が直接扱う。
- 前回の接触（`m_PreviousManifolds`）は保存しない。衝突検出が読み取る前に今回の接触で上書きするため、結果に影響しない。2.1の「物理の内部状態」にはMN00の試験で写した前回の接触が含まれている。
- GPU流体、または保存量の観測を使うSceneは、保存と復元の両方で機能名を返して拒否する。柔体とCPU流体はMN05A（4.5）、熱・天体・電磁気・連続体はMN05B（4.6）で対応した。
- 復元用のコピーは、呼び出し側が渡す作業領域に作れる。同じ作業領域を使い続けると、確保済みの領域を再利用できる。MN03の履歴は、作業領域を1つ所有して使う。
- `ContactSolverSettings` は調整用の設定として扱い、復元しない。
- `SceneRewindTests.cpp` は `SceneSnapshot` だけを使う。2.1の「不足した状態では一致しない」ことの確認はMN00の結果として残し、試験からは除いた。

### 4.3 MN03の実装

- `Root/Root/Raven/Scene/SceneRewindHistory.h` が履歴を持ち、`Scene` が所有する。`Scene::EnableRewind()` で有効にする。既定は無効で、無効時は履歴のオブジェクト自体を作らない。
- 保存は `Scene::OnUpdate()` の最後に行う。停止中の更新は保存しない。`Scene::RequestRewind(N)` は予約だけを行い、次の `OnUpdate()` の先頭で戻す。`N` が0の場合は最後に保存した状態である。
- フレーム数（既定60）と容量（既定128 MiB）の両方を上限とし、古い順に捨てる。容量には、復元用の作業領域と、再利用のために残した領域も含む。戻した時点より後の履歴は捨てる。
- 容量は確保済みの領域から計算する概算値である。文字列など、Componentの要素がさらに確保した領域は含まない。
- 保存できないSceneになった場合は、途中の抜けた履歴を残さないために全体を捨てる。復元だけを拒否された場合は、Sceneと履歴を変えない。理由は `GetRewindHistory()` から取得できる。
- Sceneが所有するLayerには、復元の直後に `Layer::OnSceneRewound()` を呼ぶ。Application所有のLayerには届かないため、`Scene::GetSnapshotRestoreCount()` の変化で判定する。`EditorLayer` はこの方法で選択、Gizmo、Pickingの結果とUndo履歴を捨てる。
- 派生SceneとLayerが独自に持つ値は、MN03の時点では戻らない（4.4で対応）。

### 4.4 MN04の実装

- `Root/Root/Raven/Scene/SceneRewindParticipant.h` が、Sceneの外にある値を保存・復元する窓口である。`Scene::RegisterRewindParticipant()` で登録し、戻り値を破棄すると解除される。どちらが先に破棄されても安全である。
- 登録した一覧が保存時と異なる場合、またはParticipantが拒否した場合は、値の一部だけが戻ることを避けるため復元全体を拒否する。
- `AnimatorComponent` が参照するAnimatorとStateMachineは、`SceneSnapshot` が登録なしで扱う。Animatorは差し替えず、中の値だけを戻す。StateMachineは実行中に変わる値だけを保存し、State・Parameter・Transitionを追加または削除した後は、それより前への復元を拒否する。
- `CharacterControllerDemoLayer` は、移動、Dash、動く床、Cameraの角度、歩行アニメーション（BlendTreeとMotion Matching）を登録する。歩行アニメーションのModeを切り替えた後は、それより前への復元を拒否する。
- 調整用の設定（速度の設定、Threshold、検索の重みなど）と、Mouseのドラッグ状態は戻さない。
- 対象外: `CharacterRagdollRecoveryRuntime`、GPU側のデータ。`SceneGame` が独自に持つ値と `MeshDeformationInstance` の内部は、MN05Aで対応した（4.5）。

### 4.5 MN05Aの実装

- `MeshDeformer::GetRewindParticipant()` が、布・ゼリー・波の値を保存・復元する窓口を返す。`SceneSnapshot` が `MeshDeformationComponent` からたどるため、登録は不要である。窓口を持たない柔体があるSceneは拒否する。
- `SoftBodySolver::RuntimeState` は、粒子、Collider、重力、外部加速度を保存する。拘束のLambdaと探索用の表は、Stepの先頭で作り直されるため保存しない。粒子または拘束の構成を変えた後は、それより前への復元を拒否する。
- 復元すると、`SoftBodyWorld` への登録と剛体との連成の登録は空になる。次の `MeshDeformationSystem::Update()` が作り直す。Componentを介さずに登録された柔体は、値の持ち主がわからないため拒否する。
- `SceneFluidSimulation` は、CPUで計算している場合だけ粒子を保存する。所有する側が `Scene::RegisterRewindParticipant()` で登録する。未登録の流体とGPU流体は拒否する。
- `SceneGame` は、球の一覧、球を作る乱数、StateMachine検証の時刻を戻し、マウスで掴んだ状態を解除する。乱数は `static` 変数から `SceneGame` のメンバーへ移した。一時停止、画面操作、流体の設定は戻さない。
- 停止中でも表示が一致するよう、`Scene` は復元の直後に `MeshDeformationSystem::RefreshMeshes()` を呼ぶ。`SceneSnapshot::Restore()` を直接使う場合は呼ばれない。
- `Root.exe --test-scene-game-rewind` は、通常起動と同じ構成で巻き戻しと再計算の一致を確認する。
- `BroadPhase` は、衝突候補の作成とProxyの破棄を、ハッシュ表の列挙順ではなく `DynamicAABBTree` のNode番号の順に行う。ハッシュ表の列挙順は複製すると変わり得て、接触を解く順序と計算結果が変わるためである。この変更により、複数の接触がある剛体の計算結果は、変更前と一致しない場合がある。MN05Aの番号の小さい順では `Root.exe --test-thermal-demo` が不合格になったため、MN05Bで候補の作成を大きい順に変えた。
- 対象外: `HumanSkinningDebugLayer` がキー操作で変える骨の角度、流体と柔体の診断用の統計。

### 4.6 MN05Bの実装

- `PhysicsWorldState` が4種類すべてを扱う。`PhysicsSimulationWorld` の一覧からたどれるため、Sceneやゲーム側の登録は不要である。
- 天体は、計算を省いた固定ステップで使い回す重力、更新間隔と遷移の途中経過、近似計算への切り替えの履歴を戻す。保存した後に重力計算の設定を変えた場合は、古い設定で求めた重力を使わず、次の固定ステップで計算し直す。
- 電磁気は、近似計算への切り替えの履歴を戻す。電荷、速度、位置はComponentとして戻る。
- 物体の熱は `ThermalBodyComponent` の値として戻る。`ThermalWorld` への登録は復元時に空にし、次の固定ステップが作り直す。
- 格子の熱（`GridThermalCoupling`）は、温度、熱源、流速の参照、粒子、燃料、直前の結果を戻す。
- 連続体（`ContinuumDynamicsParticipant`）は、変位・速度・加速度、荷重、時刻、公開済みの値を戻す。
- 電場・磁場・温度場、磁場と天体の対応、格子の熱、連続体の登録が保存時と異なる場合は、`PhysicsRegistrationChanged` と機能名を返して復元を拒否する。連続体を `Prepare` し直した場合も同じである。
- 場の設定値（強さや向きなど）と、`GetLastReport()` と `GetStatistics()` の診断値は戻さない。
- 対象外: 独自の重力Solver、GPU流体とつないだ格子の熱。どちらも機能名を返して拒否する。
- `AstroOrbitScene`、`ChargedParticleScene`、`YeeWaveScene`、`ThermalContactScene`、`JouleHeatingScene` は、独自に持つ値を登録する。軌道の種類を変えた後、荷電粒子の計算方法を変えた後、ジュール加熱を `R` で最初に戻した後は、それより前への復元を拒否する。
- 格子の熱は、格子の大きさに比例して容量と時間が増える。LinuxのReleaseでは、熱源がある場合の1フレームが32³で約0.5 MB、64³で約4.2 MB、96³で約14.2 MBだった。60フレームと128 MiBの既定では、64³以上で60フレーム分を保持できない。

### 4.7 MN06の実装

- `Scene::RequestRewindPreview(N)` は、次の `OnUpdate()` から確認モードに入り、`N` フレーム前を表示する。確認中は履歴を捨てないため、前後のフレームを何度でも行き来できる。
- 確認中は、ゲーム処理、アニメーション、物理、Sceneが所有するLayerの更新と、状態の保存を止める。描画と、Editorで編集した値の反映は続ける。
- `ResumeFromRewindPreview()` は、表示中のフレームから再開し、それより後の履歴を捨てる。`CancelRewindPreview()` は、最後に保存した状態へ戻して再開し、履歴を捨てない。
- 停止と、表示中のフレームからの再開では復元しない。停止前や確認中にEditorで編集した値は残り、別のフレームを選ぶと失われる。
- 復元を拒否された場合は、表示中のフレームと確認モードを保つ。最初の選択が拒否された場合は、停止しない。
- `Application` は、確認中のSceneへキーとマウスのEventを渡さない。Application所有のLayerのうち、キー入力でSceneの状態を変える `FluidBuoyancyDebugOverlayLayer`（`R`）と `CharacterPositionDebugOverlayLayer`（`F`）は、確認中の入力を無視する。画面のボタンやスライダーによる編集は止めない。
- Editorの `Rewind` パネル（`RewindRavenPanel`）で、有効化、停止、フレームの選択、再開、取り消しを操作する。フレーム数、容量、保存または復元を拒否された理由も表示する。以前に保存した画面配置ではパネルが非表示になるため、`View` メニューから表示する。
- 起動時に自動では有効にしない。有効にするとフレーム数60、容量128 MiBの既定の上限を使う。

## 5. マイルストーン

`AGENTS.md` 1.1に従い、1つずつ承認を得て進める。

| ID | 内容 | 完了条件 | 状態 |
|---|---|---|---|
| MN00 | 基準文書と一致試験の土台 | WindowsとLinuxで一致し、上限値の案がある | 実装済み |
| MN01 | Entity表と全Componentの保存・復元 | 生成、破棄、Component追加・削除をまたいで元に戻る | 実装済み |
| MN02 | 剛体物理の内部状態と重心モード | 60ステップの再計算がビット一致する | 実装済み |
| MN03 | 履歴、上限、復元要求のAPI、Sceneへの組み込み | 任意のNフレーム前へ戻る。無効時は保存と確保が0回 | 実装済み |
| MN04 | 参加者の窓口、Animator、キャラクター、Layer | 再生時刻、姿勢、操作状態が戻る | 実装済み |
| MN05A | ゼリー・布・波、CPU流体、`SceneGame` が独自に持つ値 | 対象ごとに再計算が一致し、未対応の対象は拒否する | 実装済み |
| MN05B | 熱、天体、電磁気、連続体 | 対象ごとに再計算が一致し、未対応の対象は拒否する | 実装済み |
| MN06 | デバッグ画面と実演 | 停止、フレーム選択、再開を画面で確認する | 実装済み |
| MN07 | 容量の削減 | 3章の上限を超えた場合だけ着手する | 条件付き |
| MN08 | GPU流体 | 必要になった場合だけ着手する | 条件付き |

## 6. リスク

- 復元するとEntityの世代番号も過去の値に戻る。捨てた未来のHandleと、復元後に作ったEntityのHandleが同じ値になり得る。同じ値になることはMN01の試験で確認した。`Scene::GetSnapshotRestoreCount()` をHandleと一緒に保持すれば区別できる。LayerとEditorへの通知はMN03で組み込んだ（4.3）。
- 履歴が `shared_ptr` を保持する間、MeshやMaterialは解放されない。復元で捨てたフレームの参照も、次の保存で領域を上書きするまで残る。
- `SceneGame` の乱数の種は起動ごとに変わる。巻き戻した後の再計算は一致するが（4.5）、別の起動との一致は保証しない。
- 骨を持つAnimatorが多いSceneでは、姿勢の分だけ容量と時間が増える。`SceneRewindTests` の `animated`（65本の骨を持つAnimatorが100体）で計測する。Windows Releaseの5回では、保存のp95が最大 0.152 ms、復元のp95が最大 0.254 msだった。3章の上限は剛体1000体に対する値で、この配置の上限は決めていない。

### 別件: 物理の一時領域の不足

剛体500体を1.3 m間隔で3段に置くと、復元を行わない通常の `StepSimulation` が `std::bad_alloc` で停止した（Linuxで確認）。`PhysicsFrameAllocatorCapacity` は256 KiBで固定されている。実際のSceneで起きるかは未確認で、MN00では変更していない。

## 7. 試験の実行

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-windows-scene-rewind.ps1 -Configuration Release
```

```bash
scripts/test-linux-scene-rewind.sh Release
```

Windowsは `Root/Tests/SceneRewindTests.props` でRootのエントリーポイントだけを差し替えるため、`Root.vcxproj` の変更は不要である。Linuxは描画などの未使用シンボルを未解決のままリンクする。
