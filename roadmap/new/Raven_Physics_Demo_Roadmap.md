# Raven 物理デモ 実装計画（惑星・熱・電磁気・水）

更新日: 2026-12-27
状態: D1-1 と D1-2 を実装。Windows での目視確認の記録はない。D2-1 以降は未着手。
調査対象: `master` の `b23e6610a9850d54a1bfc6d4f289fef91eb69b26`

## 1. 目的

既存の Physics Domain を使い、1分野につき1つの専用 Scene を作る。各デモは見た目に加えて、保存量や既知の解との差を画面とテストで確認できるものにする。

実装順は D1 惑星力学 → D2 熱力学 → D3 電磁気学 → D4 液体（水）とする。

この文書の記述は次の3種類に分ける。

- **確認済み**: 上記コミットのソースを読んで確認した内容。根拠のパスを併記する。
- **計画**: これから行う設計や作業。
- **未確認**: 現時点でわかっていない内容。第9章にまとめる。

## 2. 確認済みの現状

パスは断りがない限り `Root/Root/Raven/` からの相対とする。

| 分野 | 実装済みの計算 | アプリでの利用状況 | 根拠 |
|---|---|---|---|
| 惑星 | 直接計算、Barnes–Hut、エネルギー・運動量・角運動量の診断 | 固定ステップに接続済み。`CelestialBodyComponent` を付ける処理はテスト以外にない | `Physics/Astro/AstroWorld.cpp`、`Physics/PhysicsSimulationWorld.cpp` |
| 熱 | 伝導、対流、放射、融解潜熱、剛体接触からの熱接触生成 | 固定ステップに接続済み。`ThermalBodyComponent` を付ける処理はテスト以外にない | `Physics/Thermal/` |
| 電磁気 | 電場・磁場・クーロン力、格子電位、コイル磁場、`YeeFDTD` | `--physics-field-demo` で場を静的に表示。`YeeFDTD` を進める処理はテスト以外にない | `Physics/Electromagnetism/`、`Scene/SceneGame.cpp` |
| 水 | CPU / GPU の SPH、GPU 格子流体、剛体連成 | 2,700粒子の水槽と浮力確認がある | `Physics/Fluid/` |

実装時に影響する挙動は次のとおり。

- 剛体の既定値は `LinearDamping = 0.01`、`UseGravity = true`、`AllowSleep = true`（`Scene/Components.h`）。
- 外力の速度への反映は `TransformComponent`、`RigidBodyComponent`、`ColliderComponent` を持つ Entity が対象（`Physics/PhysicsWorld.cpp` の `ApplyForces`）。天体や荷電粒子にも Collider が必要になる。
- `IsTrigger` の接触は、衝突応答と熱接触の生成から除外される（`Physics/PhysicsWorld.cpp`、`Physics/Thermal/ThermalSystem.cpp`）。
- 固定ステップの既定値は 1/60 秒（`Scene/Scene.h`）。
- 専用 Scene の前例は `Physics/Debug/DestructionWallScene`。`main.cpp` で起動引数を受け、`EnableRavenUI = false` で起動する。

## 3. 共通方針

1. **専用 Scene にする。** 既存の `SceneGame` に4分野を追加せず、起動引数で選ぶ。
2. **Solver にデモ固有の値を入れない。** 質量、色、配置などの設定は各 Scene に置く。
3. **初回の対応 Backend は OpenGL とする。** DirectX 12 / Vulkan は各デモの完了後に別の作業として扱う。
4. **共通化は2回目の利用時に行う。** 軌跡線や数値表示を D1 で汎用化せず、D2 以降で同じ処理が必要になった時点で抽出する。
5. **既定の挙動を変えない。** Solver の変更が必要な場合はオプトインとし、既存テストの結果を維持する。
6. **1マイルストーンごとに承認を得る。** `AGENTS.md` 1.1 に従い、各マイルストーンの開始前に承認を得て、完了時に Pull Request を出して停止する。

### 起動引数（計画）

| デモ | 起動引数 | 自己テスト |
|---|---|---|
| D1 惑星 | `--astro-demo` | `--test-astro-demo` |
| D2 熱 | `--thermal-demo` | `--test-thermal-demo` |
| D3 荷電粒子 | `--charged-particle-demo` | `--test-charged-particle-demo` |
| D3 電磁波 | `--em-wave-demo` | `--test-em-wave-demo` |
| D4 水 | `--water-demo` | `--test-water-demo` |

### 新規ファイル追加時に更新するもの

- `Root/Root/Raven.Runtime.Items.props`
- `Root/Root/Raven.Runtime.vcxproj.filters`
- `structure.txt`
- 自己テストは `Root/Root/Raven.Root.Items.props` と `Root/Root/Root.vcxproj.filters` に登録する。

## 4. D1 惑星力学

### 完成イメージ

恒星の周りを惑星が、惑星の周りを衛星が回り、それぞれの後ろに軌跡が残る。キー操作で、等質量の3体が8の字軌道を追いかけ合うシーンに切り替わる。画面には全エネルギーと角運動量の初期値からの差が出る。

### D1-1 軌道 Scene と数値検証

**目的:** 表示より先に、実際の Scene 経路で軌道が安定することを確認する。

**対象ファイル（計画）:**

| ファイル | 変更 |
|---|---|
| `Physics/Astro/Debug/AstroOrbitScene.h/.cpp` | 新規。配置、カメラ、天体の描画、リセット |
| `Physics/Astro/Tests/AstroOrbitSceneSelfTests.h/.cpp` | 新規。Scene 経路の軌道テスト |
| `Root/Root/main.cpp` | `--astro-demo` と `--test-astro-demo` を追加 |
| 第3章の3ファイル | 新規ファイルの登録 |

**天体の設定:**

- `UseGravity = false`、`LinearDamping = 0`、`AngularDamping = 0`、`AllowSleep = false`。
- Collider は Sphere、`IsTrigger = true` とし、衝突応答を起こさない。
- 重力定数と最小距離は `AstroWorld::SetGravitySolverSettings` で Scene 用の値を設定する。
- 物理量は Scene 用の無次元単位とし、SI 単位の太陽系の値は使わない。位置と速度は `math::Vec3`（float）で保持されるため。

**初期値の案:**

| シーン | G | 天体（質量、位置、速度） |
|---|---|---|
| 恒星・惑星・衛星 | 1 | 恒星: 400、原点、全運動量がゼロになる速度。惑星: 4、(12, 0, 0)、(0, 0, 5.8023)。衛星: 0.01、(12.6, 0, 0)、(0, 0, 8.3843) |
| 8の字 | 31.25 | 3体とも質量1。文献の初期値の位置を5倍、速度を2.5倍にする |

8の字の初期値は Chenciner と Montgomery の論文に載る Simó の値を使う（[arXiv:math/0011268](https://arxiv.org/abs/math/0011268)）。

- 位置: (0.97000436, −0.24308753)、その符号を反転した点、原点。
- 速度: 原点の天体が (−0.93240737, −0.86473146)、残りの2体はその −1/2 倍。
- 周期: 6.32591398。上の倍率では時間が2倍になり、約12.65秒。

**事前計算の結果:** Raven の積分順（力は double、位置と速度は float、速度更新後に位置更新、1/60 秒）を再現した単独のプログラムで600秒を計算した。Raven 本体での実行結果ではない。

| シーン | 全エネルギーの最大相対差 | 角運動量の最大差 | 距離 |
|---|---|---|---|
| 恒星・惑星・衛星 | 2.4e-4 | 1.2e-5（相対） | 惑星と衛星 0.528〜0.634 |
| 8の字 | 1.8e-3 | 4.0e-5（絶対、初期値はほぼ0） | 原点からの最大距離 5.43 |

**テストと合格条件:**

- [x] 600秒（36,000 step）を通常の Scene の固定ステップ経路で進め、全エネルギーの相対差が 1% 以内。
- [x] 角運動量の差が、恒星・惑星・衛星で相対 1e-4 以内、8の字で絶対 1e-3 以内。
- [x] 惑星と衛星の距離が 0.5〜0.7 に収まる。
- [x] 8の字の3体が、原点から 6 以内に収まる。
- [x] リセット後の位置、速度、保存量の基準値が初期状態と一致する。
- [x] すべての位置と速度が有限値である。
- [x] 既存の Astro テストが合格する。

**実測値:** `--test-astro-demo` と同じテストを、Linux の GCC 13.3（最適化あり、描画なし）でビルドして実行した。Windows での実行と目視確認は未実施。

| シーン | 全エネルギーの最大相対差 | 角運動量の最大差 | 距離 |
|---|---|---|---|
| 恒星・惑星・衛星 | 2.2e-4 | 4.0e-6（相対） | 惑星と衛星 0.527〜0.634 |
| 8の字 | 1.7e-3 | 5.3e-5（絶対） | 原点からの最大距離 5.43 |

**完了条件:** 上のテストが合格し、`--astro-demo` で2つのシーンの天体が動くことを目視で確認できる。

### D1-2 軌跡と数値表示

- 軌跡は固定長のリングバッファに保持する。描画は `DestructionWallScene::DrawEffects` と同じく `Renderer::Draw` を使い、物理 Entity は作らない。
- 全エネルギー、角運動量、経過時間を画面に出す。値は `AstroWorld::GetLastDiagnostics()` から取得する。この値は各 step の力を計算する前の状態を示すため、表示の説明にも明記する。
- 操作は Tab でシーン切り替え、R でリセット、Space で一時停止、T で軌跡の表示切り替えとする。
- 文字表示はデバッグ用のビットマップ文字を使う。このデモは Raven UI を無効にして起動し、`PhysicsDebugRenderer` は T キーなどを監視して操作が重なるため、文字の線分生成だけを `DebugTextOverlay` で共用する。

**完了条件:**

- [x] 軌跡の点数が上限を超えない。リセットと切り替えで古い軌跡が残らない。
- [x] 一時停止中は保存量と経過時間が変わらない。
- [ ] ウィンドウサイズの変更後も数値が読める。文字の画素数が 320×240 と 1920×1080 で変わらず、最小幅に収まることはテスト済み。実画面では未確認。

## 5. D2 熱力学

### 完成イメージ

高温の箱と低温の箱が接触し、温度に応じた色が近づいていく。隣では氷に見立てた物体が熱を受け、融点で温度が止まったまま液相率だけが増える。

### D2-1 接触伝導と融解

**対象ファイル（計画）:** `Physics/Thermal/Debug/ThermalContactScene.h/.cpp`、`Physics/Tests/ThermalContactSceneSelfTests.h/.cpp`、`Root/Root/main.cpp`、登録用の3ファイル。

- 箱には `ThermalBodyComponent` と `ThermalRigidContactComponent` を付け、剛体の接触から熱接触を作る。
- 氷に見立てた物体には `LatentHeatOfFusion` を設定する。
- 温度を色に変換し、温度と液相率を数値でも表示する。
- 液相率は色と大きさで表す。物体が液体として流れる表現は含めない。

**テストと合格条件:**

- [ ] 外部との熱交換がない2物体で、熱エネルギーの合計が保たれる。許容値は `docs/Physics/Roadmap/PhysicsSubsystemIntegrationResults.md` の物体の熱の値を使う。
- [ ] 2物体の温度が、熱容量で重み付けした平均温度へ単調に近づく。
- [ ] 液相率が 0 と 1 の間にあるとき、温度が融点と一致する。
- [ ] 箱を離すと、次の固定ステップ以降は接触伝導が止まる。

### D2-2 格子温度の表示とジュール熱

- 温度の断面表示は4種類の解析的な場だけを描画する（`Physics/Debug/PhysicsDebugRenderer.cpp`）。`GridTemperatureField` を対象に加える。
- 既存の `SolveElectromagneticPotential` と `GridThermalCoupling::SetJouleHeating` を使い、電流が流れる導体の発熱を表示する。
- **合格条件:** 供給したジュール熱と格子の熱エネルギーの増加が、既存の格子の熱の許容値以内で一致する。既存の4種類の表示が変わらない。

## 6. D3 電磁気学

### 完成イメージ

磁気双極子の周りで、荷電粒子が磁力線に巻き付きながら往復し、少しずつ横へずれていく。別のシーンでは、電磁波が断面上を広がる。

双極子磁場での旋回、往復、ドリフトの3運動は Öztürk の解説を参照する（[arXiv:1112.3487](https://arxiv.org/abs/1112.3487)）。

### D3-1 磁場中の速度更新

**確認済みの課題:** 磁気力は step 開始時の速度から求め、`v += a * dt` で反映される（`Physics/Electromagnetism/ElectromagneticSystem.cpp`、`Physics/PhysicsWorld.cpp`）。一様磁場に垂直な運動では、速さが毎 step √(1 + (ωdt)²) 倍になる。ω は旋回の角速度。

事前計算（減衰なし、単独のプログラム）で1周後の速さを比べた。

| ωdt | 現行の更新式 | Boris 法 |
|---|---|---|
| 0.02 | 1.065 倍 | 1.000 倍 |
| 0.10 | 1.368 倍 | 1.000 倍 |

**計画:** Boris 法をオプトインで追加する。Boris 法は位相空間の体積を保存し、エネルギー誤差が有界とされる（[Qin et al. 2013](https://www.osti.gov/biblio/22220706)）。

`ApplyMagneticFieldForces` は時間刻みを受け取らず、クーロン力と一様重力はその後に加わる。このため、開始前に次の点を設計して承認を得る。

- 磁場以外の力を前後半分ずつ適用する位置。
- 既存の `Force` への蓄積を使う経路との切り替え方法。
- 複数の磁場、減衰、接触がある場合の扱い。

**テストと合格条件:**

- [ ] 一様磁場、ωdt = 0.1 で1,000周しても、速さの相対差が 1e-3 以内。
- [ ] 旋回半径 `mv/(|q|B)` との相対差が 1% 以内。
- [ ] オプションを使わない場合、既存の `--test-electromagnetism` の結果が変わらない。

### D3-2 荷電粒子 Scene

- `DipoleMagneticField` と少数の荷電粒子を配置する。D1 の軌跡処理を使い、この時点で共通化する。
- 粒子は D1 と同じく重力、減衰、休眠を無効にし、`IsTrigger = true` とする。
- **合格条件:** 60秒の計算で速さの相対差が 1e-3 以内。磁気赤道面を2回以上横切る往復が確認できる。リセットで同じ初期状態に戻る。

### D3-3 電磁波 Scene

- `YeeFDTD` には途中で波源を加える API がない（`Physics/Electromagnetism/YeeFDTD.h`）。初回は初期値として波を置き、API を変更しない。
- 幅1セルの軸を使って2次元の断面とし、電場を色で表示する。境界は周期、完全導体、吸収を切り替える。
- **合格条件:** 周期境界で、`GetPeriodicDiagnostics()` のエネルギーの相対差が既存テストの許容値以内。`GetMaximumTimeStep()` を超える時間刻みを使わない。

## 7. D4 液体（水）

### 完成イメージ

片側に寄せた水柱が崩れ、反対側の壁に当たって跳ね返る。粒ではなく、つながった水面として見える。浮く箱と沈む箱を置ける。

**方式:** SPH を使う。GPU 格子流体のシェーダーは移流、粘性、一様加速度を計算し、圧力の計算を含まない（`Assets/Shaders/GPUGridFluid.comp`）。

### D4-1 ダムブレイク Scene

- `SceneFluidSimulation` を使い、専用の配置と水槽を持つ Scene を作る。既存の `FluidSPHDemoLayer` は変更しない。
- 現在のデモの静止密度は初期配置から測った平均値で、1000 kg/m³ に固定されていない（`Physics/Fluid/Debug/FluidSPHDemoLayer.cpp`）。専用 Scene では粒子質量を「目標密度 × 粒子間隔³」から決め、測った密度との差を記録する。
- 比較対象には Lobovský らの実験を使う（[arXiv:1308.0115](https://arxiv.org/abs/1308.0115)）。水槽の内寸は 1610 × 600 × 150 mm、初期水深は 300 mm と 600 mm で、水位と波の先端位置が測定されている。

**テストと合格条件:**

- [ ] 粒子数と全質量が変わらず、位置と速度が有限値である。
- [ ] 粒子が水槽の外に出ない。
- [ ] 波の先端位置を時刻ごとに記録し、実験値との差を報告する。初回は差を合否に使わず、測定後に許容値を決める。
- [ ] CPU で 2,700粒子の固定ステップ時間を記録する。

### D4-2 水面の描画

- 粒子の奥行きを画面上で平滑化し、そこから法線を求めて水面を描く。ポリゴンを作らない方式で、van der Laan らの手法を参照する（[Screen Space Fluid Rendering with Curvature Flow](https://wstahw.win.tue.nl/edu/2IV05/andrei/particle_rendering/provided/p91-van_der_laan.pdf)）。
- 奥行き、平滑化、合成のパスに分け、粒子表示との切り替えを残す。
- **合格条件:** 手前の不透明な物体に隠れる。ウィンドウサイズの変更後も正しく表示される。計算結果は粒子表示のときと同じになる。GPU の描画時間を記録する。

## 8. 実装順と検証

| 順 | マイルストーン | 前提 |
|---|---|---|
| 1 | D1-1 軌道 Scene と数値検証 | なし |
| 2 | D1-2 軌跡と数値表示 | D1-1 |
| 3 | D2-1 接触伝導と融解 | なし |
| 4 | D2-2 格子温度の表示とジュール熱 | なし |
| 5 | D3-1 磁場中の速度更新 | 設計の承認 |
| 6 | D3-2 荷電粒子 Scene | D1-2、D3-1 |
| 7 | D3-3 電磁波 Scene | なし |
| 8 | D4-1 ダムブレイク Scene | なし |
| 9 | D4-2 水面の描画 | D4-1 |

各マイルストーンで次を行う。

- [ ] `./scripts/build-windows.ps1` で Debug x64 と Release x64 をビルドする。
- [ ] 追加した自己テストと、変更した Domain の既存テストを実行する。
- [ ] デモを起動し、表示、操作、リセット、終了を目視で確認する。
- [ ] 実行できなかった確認は、未検証として Pull Request に記載する。

### 後続候補

- 惑星の動きに双極子磁場を追従させ、荷電粒子を加えるデモ。追従処理は `PhysicsSimulationWorld` の `CelestialDipoleMagneticFieldBinding` にある。
- 4デモで `PhysicsConservationMonitor` の結果を表示する。
- DirectX 12 / Vulkan への対応。

## 9. リスクと未確認事項

| 項目 | 内容 | 対応 |
|---|---|---|
| D1 の数値 | Linux でビルドした Scene のテストは合格。Windows では未実行 | Windows で `--test-astro-demo` を実行する |
| D1 の近接距離 | 最小距離の内側では力の式が変わる | 初期配置では最小距離 0.01 に近づかない。変更時は距離も検査する |
| D3-1 の影響範囲 | 剛体の共通の積分経路に関わる | オプトインとし、設計の承認後に着手する |
| D4 の SPH 設定 | 目標密度、剛性、時間刻みの組み合わせで安定するかは未確認 | D4-1 で測定してから値を決める |
| フレームレート | 4デモとも未測定 | 各マイルストーンで測定環境とともに記録する |
| 見た目 | 完成時の見え方は未確認 | 目視確認の結果を Pull Request に記載する |

## 10. 次の作業

D1-2 の目視確認と Pull Request のマージ後に、D2-1 の開始承認を得る。承認の範囲は、第5章 D2-1 の内容と完了条件とする。
