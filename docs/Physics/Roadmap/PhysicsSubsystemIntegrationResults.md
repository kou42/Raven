# PSI11 統合診断の結果

複数Domainの収支を、Worldの固定stepで評価する監視（`PhysicsConservationMonitor`）の範囲、判定、実測値を記録する。監視は既定で無効で、状態を変えず、Solverの制御や補正にも使わない。

## 使い方

利用者が監視を所有し、対象を登録してWorldへ設定する。破棄する前に`SetConservationMonitor(nullptr)`で外す。

```cpp
ph::PhysicsConservationMonitor monitor({}); // 既定は100 stepごと。検証では m_SamplingInterval = 1。
monitor.AddRigidBody({body.GetHandle(), ph::MonitorExternalInput::None});
monitor.AddFluid({&particles, ph::MonitorExternalInput::None});
world.SetConservationMonitor(&monitor);
// step後
const auto* pReport = monitor.GetReport(scene);
```

- `MonitorExternalInput::None`は、重力、減衰、固定物の拘束など、記録に現れない入力がないという利用者の宣言。既定の`Unmeasured`では評価しない。剛体の重力と減衰は設定を読み、宣言より優先する。
- SoftBodyの交換を測るには`SoftBodySolver::SetSphereExchangeMeasurementEnabled(true)`が必要。熱の記録は利用者が`ThermalWorld`と`GridThermalCoupling`へ設定し、`SetThermalLogs`で渡す。監視はどちらの設定も変えない。
- 監視を設定したSceneを`--physics-field-debug`で表示すると、Physics Debugパネルの上に結果が出る。アプリ自身は監視を設定しない。

## 評価する範囲

| Domain | 判定する量 | 交換の測り方 |
|---|---|---|
| 剛体、SPH、SoftBody | 質量、運動量、角運動量 | 採取するstepだけLedgerへ接続する |
| 熱（物体、格子） | 熱エネルギー | 利用者が設定した記録を読む |
| 電磁気、Astro、FEM | 登録時に指定した量 | 交換の記録はない。外部入力がない場合だけ判定する |

全エネルギーには合否を出さない。運動、内部、場、熱のうち一部しか観測しないためで、項ごとの値だけを表示する。

評価できない場合は`NotEvaluated`と理由を返し、残差が小さくても合格にしない。対象は、未計測の入力、剛体同士の接触とJoint（片方だけを選択した場合。両方を選択した系全体は内部で相殺する）、記録の欠落と容量超過、対象の破棄と増減、途中で止まったstep、収束しなかったFEMである。GPU上の状態は対象外で、読戻しを行わない。

## 許容値

`絶対許容 + 相対許容 × 尺度`で判定する。尺度は[ADR](../Architecture/PhysicsSubsystemIntegrationADR.md)の定義に従い、質点ごとの大きさの和とする。

| 対象 | 絶対 | 相対 |
|---|---|---|
| floatの質量、運動量、角運動量 | 1e-6 | 2e-5 |
| 格子の熱（double） | 1e-12 | 1e-12 |
| 物体の熱（温度はfloat） | 2.4e-7 ×（熱容量 × 温度 + 融解潜熱）× substep数 | 1e-12 |

物体の熱の絶対許容は、PSI07Cの試験で使った温度2 ulp分の値と同じ。

## 性能

承認された予算は、100 stepごとの採取で、有効時の平均増加5%以内、無効時のp95増加5%以内、採取stepの追加時間p95 2.0 ms以内（いずれも5反復の中央値）。基準sceneは剛体64、SPH 1000粒子、SoftBody 64粒子と連成。ウォームアップ100 step、測定1000 step、dt = 1/60。

Windows Release（MSVC 19.44.35229、Core i9-10900K）で`--benchmark-conservation-monitor`を3回実行した。

| 項目 | 上限 | 1回目 | 2回目 | 3回目 |
|---|---|---|---|---|
| 採取stepの追加時間 p95 | 2.0 ms | 1.5428 | 1.5717 | 1.6136 |
| 有効時の平均増加 | 5% | 0.77% | 1.15% | 0.59% |
| 無効時のp95増加 | 5% | -0.20% | -0.08% | -0.13% |

初回の測定（`c497c5d0`）では採取stepのp95が2.41、2.23、2.27 msで上限を超えた。承認を得て`ConservationCollector`の並べ替えだけを速くし、測り直した。集計の結果は変わらない。

次は判定に使わない記録値。

| 条件 | 平均増加 | 採取stepの追加時間 p95 |
|---|---|---|
| 基準scene、10 stepごと | 5.4〜6.9% | 1.22〜1.62 ms |
| 基準scene、毎step | 61.6〜66.8% | 1.46〜1.53 ms |
| 剛体64だけ、100 stepごと | 7.9〜8.8% | 0.32〜0.35 ms |
| 552件の交換が同時に起きるstep | 測定なし | 1.80〜1.93 ms |

- 剛体だけのsceneは基準stepが約0.037 msと短く、平均増加は5%を超える。予算は基準sceneだけに適用される。
- 粒子は剛体に触れると同じ速度になって離れるため、基準sceneの採取stepに現れた交換は最大2件だった。
- 割当は`-AllocationProfiling`のReleaseで測った（現在のスレッドのC++ `new`だけ）。無効時の追加は0回、0バイト。採取stepの追加は8回、2,111,288バイトで、既存の観測関数が呼出しごとに作る配列によるもの。

## 試験

| ID | 内容 |
|---|---|
| I01 | 剛体、SPH、SoftBody、Astro、電荷を1つの報告にまとめる。同じ対象の重複登録を拒否する |
| I02 | 流体↔剛体、Soft↔剛体の運動量と、伝導・対流・ジュール熱の収支。片側の未計測、宣言の欠落、重力、剛体の接触は評価しない |
| I03 | 100、1000、10000 step、dt = 1/60と1/120。毎stepを判定する |
| I04 | 無効な時間刻み、姿勢の失敗、step中の再入・取外し・監視の破棄、容量超過、対象の破棄と再作成、FEMの未収束と、その後の回復 |
| I05 | 監視の有無で状態が全ビット一致する。無効時は観測しない |
| I06 | 採取間隔と性能（上の表） |
| I07 | 表示の文字列とProfilerの値。どちらも状態を変えない |
| I08 | 既存機能の回帰 |

長時間の試験（I03）で、系全体の残差の最大値は次のとおり。10000 stepのすべてで合格した。LinuxとWindows Releaseで同じ値になった。

| dt | 量 | 最大 | 最終 | RMS | 累積（記録のみ） | 最大 / しきい値 |
|---|---|---|---|---|---|---|
| 1/60 | 運動量 [kg·m/s] | 5.05e-7 | 0 | 7.50e-9 | 5.12e-9 | 0.0062 |
| 1/60 | 角運動量 [kg·m²/s] | 1.10e-5 | 8.33e-17 | 1.57e-7 | 7.34e-4 | 0.015 |
| 1/120 | 運動量 [kg·m/s] | 4.99e-7 | 0 | 7.45e-9 | 1.94e-7 | 0.0063 |
| 1/120 | 角運動量 [kg·m²/s] | 1.11e-5 | 8.33e-17 | 1.25e-7 | 3.61e-4 | 0.015 |

質量の残差は0。Ledgerの記録は1/60で836件、1/120で5836件。

### 実行した環境

Windowsは`0c4e9948`で実行した。以後の変更は文書だけ。

| 環境 | 結果 |
|---|---|
| Linux clang++ 18（-O2）、g++ 13（ASan/UBSan） | I01〜I05、I07と、保存量、連成、World、FEMの既存試験が合格。指摘なし |
| 監視を壊した変異29件（Linux） | 27件を検出。残る2件は、系全体の判定で内部の不一致を使う処理と、Ledgerが区間を拒否した場合の処理。今回の試験では検出できなかった |
| Windows Debug / Release のビルド | エラー0。変更したファイルの警告0（Debugの警告はリンカーのLNK4098） |
| `Root.exe`の21引数 | Debugは21件合格。Releaseは18件合格。`--test-fluid-sph`、`--test-softbody-integrated`、`--test-physics-collision`はDebugだけに含まれる |
| `test-windows-continuum`、`-advanced-numerical`、`-stochastic`、`-math` Debug / Release | 合格 |
| `test-windows-gpu` | Releaseは合格。DebugはEpic GamesオーバーレイのVulkan警告でscriptが止まり、残る8項目を直接実行して合格 |
| `audit-continuum-includes.py` | 合格 |

パネルは、Windows Release、OpenGL（RTX 3080、1920×1080）で表示し、文字が幅に収まり、Physics Debugのパネルと重ならないことを確認した。アプリは監視を設定しないため、確認の間だけ設定する処理を加え、終了後に戻した。表示したSceneは重力を使うため、見えた行はすべて`NotEvaluated`（`UnmeasuredInput`）だった。`Pass`と`Fail`の行は、文字列の試験（I07）だけで確認した。このSceneの1 stepでは、交換の記録が既定の上限を869件超えた。上限は`ConservationMonitorSettings`で変更する。

## 収支が合う条件の制限

> この章はPR #604の時点の記録。G05、G08、流体↔剛体の位置補正、荷重のないFEMは、その後に修正した（[修正の結果](../Conservation/Audit/ConservationImplementationStatus.md#8-75の修正2026-12-27)）。原点から遠ざかるSoftBody粒子の丸めは変わらない。

I02とI03は、既存の計算が収支を満たす条件で行った。次の条件では、監視が不合格を返す。計算の修正は行っていない。

| 条件 | 確認した内容 |
|---|---|
| 密度の異なるSPH粒子の粘性（G05） | 粘性0.1、125粒子の1 stepで運動量の残差0.0703 kg·m/s。I02で検出を確認する。粘性0の試験は合格する |
| 流体↔剛体で、位置補正や抗力が法線と平行でない場合 | 角運動量が合わない（PSI07Aの記録と同じ） |
| 複数のSoftBody粒子が同時に剛体へ触れる場合（G08） | 反作用を平均した1点へ加えるため、角運動量が合わない（PSI07Bの記録と同じ） |
| 原点から遠ざかるSoftBody粒子 | 速度を位置の差から求めるため、位置が2のべき乗を超えて丸めが粗くなる区間で、残差が許容値をわずかに超えた（0.5 kgの粒子、dt = 1/120で7.15e-6 kg·m/s、しきい値7.00e-6）。許容値は変えず、I03では粒子が静止する条件を使う |

荷重も拘束もない線形動的FEMのstepは、`ContinuumDynamicsParticipant`が`ResidualExceeded`で拒否した。残差の尺度に、内力と慣性力を別々にではなく合計した値を使うため、外力と反力がないと残差と尺度が同じ値になる。I04では、合力もモーメントも0の荷重を加えて確認した。
