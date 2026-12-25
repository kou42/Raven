# Physics Subsystem Integration — 検証計画・受入試験

2026-12-25 JST。基準 master b840cce8044ab6296eb9d417b1c5ec926ec8468d。  
状態: **仕様案、全新規試験未実行**。既存実績は各ロードマップを参照。テストID PSI の短縮表記は本書でのみ使用し、旧監査の RB/FL/TH/EM/MPX/NU 等のIDを上書きしない。

対応: [全体ロードマップ](PhysicsSubsystemIntegrationRoadmap.md)、[実装指示書](PhysicsSubsystemIntegrationImplementationGuide.md)、[旧監査](../Conservation/Audit/ConservationGapAnalysis.md)、[現行の保存則実装](../Conservation/Audit/ConservationImplementationStatus.md)。

## 1. B00 — 基準検証（PSI00）

### 1.1 実行環境と既存入口

Windows x64/MSVC、Debug/Release。現在の [build-windows.ps1](../../../scripts/build-windows.ps1) は MSBuild と Windows依存のbootstrapを使用する。実行時はユーザー環境の Visual Studio/MSVCバージョン・SDK・CPU/GPU・driver・依存を検証。PowerShell 7 推奨。作業ツリー/HEADを記録。既存CIの成功は個別実行試験の成功を意味しない。

以下は現行main.cppにある Test flag とスクリプトの引数を静的に照合した再実行例。全コマンド未実行。実際に使う exe 配置/カレントディレクトリは最新 .vcxproj/実行ログで確認してから実行する。timeout、非ゼロ、未生成ログ、想定マーカー欠落は失敗/blockedとして記録する。

```powershell
# リポジトリルート、clean な検証対象SHA
$ErrorActionPreference = 'Stop'
git rev-parse HEAD
git status --porcelain
foreach ($config in 'Debug', 'Release') {
    & pwsh -NoProfile -File ./scripts/build-windows.ps1 -Configuration $config
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $config" }
}
Push-Location Root/Root
try {
    foreach ($config in 'Debug', 'Release') {
        $exe = "../x64/$config/Root.exe"
        if (-not (Test-Path -LiteralPath $exe)) {
            throw "Executable not found: $exe"
        }
        foreach ($test in 'conservation-core', 'mass-properties',
            'rigid-body-mass-properties', 'center-of-mass-integration') {
            & $exe "--test-$test"
            if ($LASTEXITCODE -ne 0) { throw "$config / $test failed" }
        }
    }
    # Existing debug-only paths: releaseに同じフラグを無条件に渡さない。
    $exe = '../x64/Debug/Root.exe'
    foreach ($test in 'rigid-body-mass-properties-regression',
        'center-of-mass-domain-regression', 'scene-simulation',
        'physics-collision', 'fluid-sph', 'softbody-integrated',
        'thermal-grid', 'electromagnetism', 'adaptive-grid',
        'mac-fluid', 'linear-solver', 'numerical-grid', 'yee-fdtd') {
        & $exe "--test-$test"
        if ($LASTEXITCODE -ne 0) { throw "Debug / $test failed" }
    }
} finally { Pop-Location }
# 既存独立suite
foreach ($config in 'Debug', 'Release') {
    foreach ($suite in 'continuum', 'advanced-numerical', 'stochastic') {
        & pwsh -NoProfile -File "./scripts/test-windows-$suite.ps1" -Configuration $config
        if ($LASTEXITCODE -ne 0) { throw "$suite / $config failed" }
    }
    & pwsh -NoProfile -File ./scripts/test-windows-math.ps1 -Configuration $config -TestsOnly
    if ($LASTEXITCODE -ne 0) { throw "Math / $config failed" }
}
```

上は基本のアプリ4入口が両構成、既存回帰はDebugで使う保守的な例。既存フラグにはassertベース・Debug限定のものがあるため、実際に実行されたケース数と明示判定を確認する。Release で未実行の既存テストを成功に数えない。GPU は別途 `6、Scene関連は [test-windows-scene.ps1](../../../scripts/test-windows-scene.ps1)、既存 [Engine Integration suite](../../../scripts/test-windows-engine-integration.ps1) の対象 Phase を使える。全実行ログはSHAごとにコピーして既存scriptによる上書きを回避する。

PSI00で必要な最低成果物:
- CC01/MP01〜03 で対応する既存テストの実行/失敗/blocked状況、旧ID対応表。
- World、Domain、GPU世代の失敗経路・owner/状態の読取可能性、同責務型の有無。
- 診断対象の物理条件・単位・エネルギー範囲、量別 tolerance/scale、性能予算の承認提案。
- 初回 PSI01 の開始票。既存未合格や実行不可を記録し、必要なら是正/再測定の別承認前に停止。

## 2. 評価規約と許容値の候補

- 型/ID・validity・verdict・件数・stage・重複拒否・失敗時の非変更は厳密一致。
- 数値例の比較は候補として doubleの単純な合成データに atol=1e-12（当該SI単位）、rtol=1e-12。float由来の単一剛体の小規模例（m,length,velocityがオーダー1〜10）には atol=1e-6、rtol=2e-5 を初期候補とする。これはテスト専用値で物理既定値ではない。実測誤差・演算回数・尺度に基づいて各開始票で承認し、観測後の都合のよい閾値変更を禁止。
- double集計の大相殺・overflowでは独立参照と絶対許容を設定。非有限中間値を偶然の相殺で無効化しない。P/Lは成分とノルムを記録。残差のscaleはbefore/after/交換総規模/参照尺度から理由付きで承認、全量共通の無単位epsilonを使わない。
- 既存FEM/数値/確率試験は元の採用条件を維持。新規のdt収束、長時間・CPU/GPU許容は baseline の精度・次数・データ型・solver閾値から決める。全物理系へ1つの数値閾値を適用しない。
- 固定時間で dt, dt/2, dt/4 の比較、必要ならstep数100, 1000, 10000の参考系列を開始時に承認。max/終端/RMS残差、累積交換と初終snapshot、解析誤差を分ける。既知非保存経路は「検出すること」が合格条件であり、物理保存の合格ではない。
- 観測の妥当性（Missing/Invalid）、物理残差（Pass/Fail/NotEvaluated）、テストの合否、数値残差、精度・安定性・非負性を別列に記録する。例えば欠落時に NotEvaluated が返るテストはPassだが、物理保存は未評価。Releaseでも有効な明示的assert相当の比較/終了コードを採用する。

## 3. 純粋API・Rigid・World・Ledger

以下の新規IDは採用予定で未実装。具体fixtureの期待値は独立式または既存の解析referenceで検算し、対象関数自身をoracleにしない。

### 3.1 PSI01 — Snapshot / Collector（`--test-conservation-snapshot` 候補）

| ID | 入力/操作 | 期待・判定 |
|---|---|---|
| S01 | owner A,B、M=2,3 kg、P=(2,0,0),(0,3,0)、L=(0,0,2),(0,0,-1)、E定義を同じにして6,8 J、Q=+1,-2 C | M=5、P=(2,3,0)、L=(0,0,1)、E=14、Q=-1、各Complete。 |
| S02 | Empty selection 明示・検証済み vs 未取得の空vector | 前者は選択した量の既知ゼロ、後者 Missing。 |
| S03 | 同owner/同quantityを2回、別adapterから同物理自由度 | 拒否、二重加算なし。 |
| S04 | 期待ownerの一部欠落、正規owner以外の値 | Completeにしない。測れた別量は保持可能。 |
| S05 | 異scope/frame/stamp/definition・古いgeneration | 該当量 invalid または incompatible、比較不可。 |
| S06 | NaN/Inf入力、double max+max、負質量、負電荷 | 非有限/overflow/無効を区別、負電荷は有効。 |
| S07 | 順不同、桁差と正負の相殺。例 1e12 + 1 − 1e12 | 安定順・double/補償和候補の独立参照1。複数順序/反復で規約内。 |
| S08 | Kのみ既知、U/場/熱が未知 | E total Partial/NotEvaluated、K内訳を保持。 |
| S09 | snapshot後に元buffer変更/解放、owner世代再利用 | 公開snapshotは変化しない。別epochの比較を拒否。 |
| S10 | 数量上限・workspace容量超過・連続collect | 結果のエラーを明示、部分値をCompleteにせず、通常繰返しで増大しない。 |

### 3.2 PSI02 — Budget（`--test-conservation-budget` 候補）

| ID | 入力/操作 | 期待・判定 |
|---|---|---|
| B01 | before M=2、after=2.6、In=1、Out=0.4 kg、他0 | R=0（丸め内）、Pass。 |
| B02 | before=2、after=2.7、B01と同じ交換 | R=+0.1 kg、指定閾値でFail。 |
| B03 | P_before=(1,0,0)、P_after=(1,2,0)、J=(0,2,0) | R=(0,0,0)、反対向きJではR=(0,4,0)、Fail。 |
| B04 | 同じ物理量、before==after、既知0交換 vs Missing | 前者Pass、後者NotEvaluated。Closed分類だけでは既知0にしない。 |
| B05 | Before/Afterが逆時刻・tick/epoch/原点/owner異なる、未承認の集合変更 | IncompatibleContextまたは理由付き拒否。 |
| B06 | Energy Kのみ vs K+U、同じ数値 | incompatible/partialでtotal比較不可。 |
| B07 | scalar/vector型不一致、負/NaN tolerance、scale overflow、演算overflow | NotEvaluated、既存CC01のvalidityを維持。 |
| B08 | tolerance=(0.1,0.01), scale=10、R=0.2 と超過R=0.21（同SI） | 閾値0.2、境界は丸めに注意したfixtureでPass、超過Fail。 |
| B09 | 3区間の既知収支・途中欠落・累積交換 | 初終独立残差を検証、欠落区間込みの全期間はNotEvaluated。 |

### 3.3 PSI03 — RigidBody adapter（`--test-rigid-body-conservation` 候補）

| ID | 条件と独立reference | 判定 |
|---|---|---|
| R01 | m=2 kg、v=(1,2,0) m/s | M=2、P=(2,4,0)、並進K=5 J。 |
| R02 | 半径1 mの均質球 m=2、ω=(0,0,3)、C=Oref | I=0.8 kg m²、L=(0,0,2.4)、回転K=3.6 J。 |
| R03 | R01/02同時、C−Oref=(1,0,0) | L=(0,0,6.4)、K=8.6 J。独立式。全EはKだけならPartial。 |
| R04 | half extents=(1,2,3) m、m=3、Z90deg、ω=(1,0,0)、C=Oref | I_local diag(13,10,5)、I_world diag(10,13,5)、L=(10,0,0)、Krot=5 J。 |
| R05 | offset Box/CapsuleをZ90deg、sphereのworld固定offset | MP03 T02のC、角速度と世界I、基準原点変更でLが−ΔO×Pだけ変化。 |
| R06 | impulse J=(0,4,0) N s、作用点x−Oref=(1,0,0)、pose一定 | ΔP=(0,4,0)、ΔL_Oref=(0,0,4)、独立before/after。 |
| R07 | 中心一致Legacy/対応ShapeCenter、偏心Legacy、無効COM、非対応mesh | 対応のみ完全、非対応の理由、既存mode/状態不変。 |
| R08 | 孤立並進/主軸回転（重力・減衰・sleep・接触オフ） | M/P、対象のL/K収束と長時間driftを記録。 |
| R09 | 質量/姿勢/速度の非有限、static/kinematic/sleep、owner破棄 | 無効値の拒否、可動性と物理質量を混同しない、sleepの選択を明示。 |
| R10 | Capsule default legacy vs Exact計算、非主軸回転RB06/重力/減衰 | 既定維持、実測を記録し既知非保存/未測定を全E合格にしない。修正は別承認。 |

### 3.4 PSI04 — World（`--test-conservation-world` 候補）

| ID | 条件 | 判定 |
|---|---|---|
| W01 | 固定dt成功、Rigid-only孤立、同1step | before旧tick/time、after新tick/time。値は独立snapshot。 |
| W02 | dt≤0、NaN、入力World Transform失敗 | 通常経路のエラーと状態を維持。成功区間を作らない。 |
| W03 | 更新中以降のTransform/対象失敗、成功確認できない経路 | 既に適用した値をrollbackと仮定せずPartial/NotEvaluated。 |
| W04 | 一frame ≥3 fixed steps、出力同期1回 | 3個の対応区間。描画出力を混ぜない。 |
| W05 | owner破棄/再生成、registry再構築、Scene reset | epoch切替、古い値の公開/混入なし。 |
| W06 | 遅延GPUまたは異世代温度結果の模擬 | 対応完了までは未評価。強制GPU待ちなし。 |
| W07 | 観測 on/off 同一初期状態・入力 | 通常の物理結果/順序/既存ログ契約を維持、off時追加走査/alloc/syncなしを測定。 |
| W08 | 無効量混在・alias owner、異なるsubstep | 該当量のみ未評価、全域合格を表示しない。 |

### 3.5 PSI05 — Ledger（`--test-conservation-ledger` 候補）

| ID | シナリオ | 判定 |
|---|---|---|
| L01 | A→B 内部交換J、実端点 -J/+J | 個別ΔQ符号、内部和0、外部netに加えない。 |
| L02 | A→外部 reservoir -2 J、外部→B +5 J | 全域外部net=+3 J、方向の逆転なし。 |
| L03 | A -3、B +2 N s | 内部imbalance -1 N s、全域の外部netで相殺しない。 |
| L04 | B missing vs B known rejected/zero | 片側の証拠保存、missingは未評価、rejectedは部分適用不成立。 |
| L05 | 同ID再送、同ID内容異なる、interval seal後追加 | 重複/競合を明示拒否、二重計上不可。 |
| L06 | 異tick、substep、run epoch、frame/Oref、quantity/definition | 受け付けず不適合を報告。 |
| L07 | x1=(1,0,0), J1=(0,2,0)、x2=(-1,0,0), J2=(0,-2,0)、Oref=0 | ΣJ=0、ΣΔL=(0,0,4)。平均作用点によるゼロ化を禁止。 |
| L08 | 2 substepsの熱各 +1,+2 J、3番目失敗 | 実適用の合計3 Jを保持、予定量を加えない。要求 producer欠落なら部分評価。 |
| L09 | capacity超過/NaN/overflow、終了前reset、世代wrap模擬 | エラー可視化、再利用で古い交換なし、物理更新は勝手にrollbackしない。 |
| L10 | 独立source/sink/物理状態からBudget、全域R=0だが内部欠落 | 内部異常と残差を別判定、全域合格不可。 |

## 4. Domain・実適用連成

| ID（各サブIDの必須ケース） | fixture / 期待 | 既存関連監査・回帰 |
|---|---|---|
| D-FL01〜04 (PSI06A) | m=(1,2), v=(1,0,0),(0,2,0) → M=3,P=(1,4,0),K=4.5。粒子owner重複、境界・生成/消滅、非有限。異密度/粘性のpair実力の現状を記録。 | FL03〜04、[Fluid audit](../Conservation/Audit/FluidConservation.md)、Debug fluid-sph。 |
| D-SB01〜04 (PSI06B) | 既知3粒子質量・world速度、固定粒子の物理質量、非identity/動くframe、owner/拘束・減衰未測定。対応しないworld変換なら未評価。 | SB11〜12、[Soft audit](../Conservation/Audit/SoftBodyConservation.md)、Debug softbody-integrated。 |
| D-TH01〜04 (PSI06C) | m=2 kg,c=500 J/(kg K),ΔT=3 K → ΔU=3000 J。温度基準、潜熱欠落、Grid/Body重複、温度/Joule世代。 | TH02/06/11、[Thermal audit](../Conservation/Audit/ThermalConservation.md)、Debug thermal-grid。 |
| D-EM01〜04 (PSI06D) | +2,-1 C → charge=1 C、同電荷の粒子/格子二重登録を拒否、Yee stagger時刻・外部場、clampの力/ポテンシャル比較。 | EM04/08、[EM audit](../Conservation/Audit/ElectromagneticConservation.md)、Debug electromagnetism/yee-fdtd。 |
| D-AS01〜04 (PSI06E) | 2天体で距離 r>clamp のU=−Gm1m2/rを独立評価、P/Lの指定原点、Rigid所有者の重複、BH近似/距離clamp/時間ずれ。 | AS04、[Astro audit](../Conservation/Audit/AstroConservation.md)、Debug center-of-mass-domain-regression。 |
| X-FL01〜04 (PSI07A) | 1粒子-1動的Rigidで実適用ΔPとΔL、固定境界、片側拒否、複数binding/世代。総normal impulseの大きさだけでは不可。 | FL03〜04/MPX系、fluid-sph、rigid-body-mass-properties-regression。 |
| X-SB01〜04 (PSI07B) | feedback前後scale/clamp・各作用点、純偶力fixture、破棄/重複binding、対応外/拒否。実際のpair imbalanceと旧仮説を併記。 | SB11〜12/MPX04〜05、softbody-integrated、center-of-mass-domain-regression。 |
| X-TH01〜04 (PSI07C) | 既知2熱体の対熱量、Joule=電力×dtの実供給・受理差、格子転送と外部境界、substep部分成功/古いgeneration。 | TH/EM08/MPX06/07/11、thermal-grid/electromagnetism/adaptive-grid。 |

各群の4ケースを個別ログ・結果に分ける。Domain固有の測定APIが存在しない場合はテストを削除せずBlocked・理由・追加承認案を記録。旧G04〜G09の仮説が再現しない場合も、条件/結果を保存する。Domain別の新規入口は `--test-fluid-conservation`、`--test-softbody-conservation`、`--test-thermal-conservation`、`--test-electromagnetic-conservation`、`--test-astro-conservation`、連成は `--test-conservation-fluid-rigid-exchange` 等を候補とする（名称・アプリ/独立テスト所属を開始票で決定）。

## 5. PSI08/09 — FEM

| ID | fixture / 独立判定 |
|---|---|
| F01 | 単位tet（体積1/6 m³）、ρ=1000 kg/m³ → M=1000/6 kg、集中質量は各1000/24（DOF3倍禁止）。 |
| F02 | 線形静的自重。既存EI05 m1=40 kg、g=9.81 → 総鉛直反力392.4 N、free DOF残差別計測。 |
| F03 | 小規模変位 u と既知対称K、Kxと 独立 ½uᵀKu、Kinetic=½vᵀMv（剛性行列Kと運動エネルギーの記号を区別）。 |
| F04 | 無拘束の並進剛体モード、Newmark。全節点同v、M/P/線形化Lと運動エネルギー。 |
| F05 | 無減衰・外部荷重なしの線形振動、dt収束・100/1000 steps。Kinetic+Elasticを独立計測、PCG収束/残差を別記。 |
| F06 | 時間依存外力・固定Dirichlet。力積/外力仕事と反力を別測定、固定点の仕事ゼロと反力非ゼロ。 |
| F07 | 非正体積/不正節点/NaN/重複拘束、非収束（低反復上限を意図的に設定）。エラー/未収束を区別して保存判定を未評価にする。 |
| F08 | Neo-Hookean F=Iの基準と既存伸長/応力・接線試験、detF≤0を拒否。静的エネルギーと時間的保存を区別。 |
| F09 | CSR と matrix-free のKxを同じ入力で比較、ANPモデルの範囲を明示。 |
| F10 | PSI09 standaloneとWorld参加の同じmesh/material/constraints/load/dt、accepted stateと時刻一致。 |
| F11 | runtime失敗の候補stateと前成功state、未収束/NaNで新規公開なし、意図した失敗を検出。 |
| F12 | 異dt/材料/拘束/asset世代変更。検証済み再prepareまたは明示拒否、旧Kや定義を流用しない。 |
| F13 | registry重複・unregister/reset/破棄、参照切れ・寿命、pending状態解放。 |
| F14 | catch-up、SynchronizeOutputs、描画対象の最新accepted世代、既存Rigid/Soft/Fluid実行順の回帰。 |
| F15 | off/on比較、FEMなしの既存挙動、対象外接触/非線形動的を暗黙適用しない。 |

F07 は既存APIの入力エラーと PCG nonconverged を確認し、どちらも物理保存のPassにしない。PSI09では前成功state保持を追加判定。F01〜09 は `Root/Tests/ContinuumConservationTests.cpp` 候補を [test-windows-continuum.ps1](../../../scripts/test-windows-continuum.ps1) に追加。F10〜15 はアプリ `--test-continuum-runtime` 等（候補、両構成明示判定）。既存CM/CA testsの結果・拘束・停止閾値を勝手に変更しない。

## 6. PSI10 — Numerical / CPU・GPU・解法比較

| ID | fixture / 期待・判定 |
|---|---|
| N01 | 閉2セル、体積各2 m³、密度(3,1) kg/m³。初期総量8 kg。共有fluxの両側逆符号、終端総量と独立参照一致。 |
| N02 | 開境界の面流束 q=2 kg/(m² s)、A=3 m²、dt=0.5 s の外向き量3 kg、符号は流出。 |
| N03 | 非等体積セルと covered coarse。粗セルと細セルの重複不可、単純セル和と体積積分を区別。 |
| N04 | AMR粗細面flux/reflux、restrict/prolong、穴・重複・未同期、共有面の相殺と総量。 |
| N05 | Poisson/圧力射影: boundary/zero mode、独立 r=b−Ax、divergence、物理残差を別々に評価。 |
| N06 | 陰的輸送: 非対称2×2のA（例 A=[[2,0],[-1,1]]）、b=(2,0)、解=(1,1)、列和1、総和2。GMRESとdense参照、SPD判定誤用拒否。 |
| N07 | 陽的CFL超過条件と陰的、非負性・独立残差・総量・解析誤差は別判定。 |
| N08 | CPU/GPUの対応済み同じ固定格子、同一input/dt/境界/精度。実完了後に物理総量と独立残差の許容を比較。 |
| N09 | GPU遅延/世代欠落/readback失敗、resource reset、未対応階層。未完了はNotEvaluated、強制同期なし。 |
| N10 | Langevin OU、seed/stream、期待値と分散を既存独立参照で比較。個体の孤立E保存を判定しない。 |
| N11 | 同じSPD A,b,x0、前処理・独立残差でPhysics PCG/Math PCGを比較（表現できる場合）。 |
| N12 | 非SPD、singular/零空間、制約/不正入力、反復上限。適用条件・error/partial outputを比較。 |
| N13 | CSR vs Matrix-Free の構築/保持/Apply/全solve、同一Kx・拘束・精度。全体時間を優先して評価。 |
| N14 | 異規模と精度でwall time、alloc、workspace、反復、Apply回数、再現性・失敗率。 |
| N15 | 既存 API/依存/契約の維持・adapter・限定共有の採否表。性能だけの根拠で統合しない。 |

N09は stale/未完了がNotEvaluatedとなり、診断のための強制同期や未対応GPU AMRの採用なし。N01〜10 は既存Grid/AMR selftests、独立advanced-numerical/stochastic suiteと合わせて実施。N11〜15で使う既存入口:

```powershell
foreach ($config in 'Debug','Release') {
    & pwsh -NoProfile -File ./scripts/test-windows-advanced-numerical.ps1 -Configuration $config
    if ($LASTEXITCODE -ne 0) { throw "AN $config failed" }
    & pwsh -NoProfile -File ./scripts/test-windows-continuum.ps1 -Configuration $config
    if ($LASTEXITCODE -ne 0) { throw "FEM $config failed" }
    & pwsh -NoProfile -File ./scripts/test-windows-math.ps1 -Configuration $config -LinearSolverBenchmark
    if ($LASTEXITCODE -ne 0) { throw "Solver $config failed" }
    & pwsh -NoProfile -File ./scripts/test-windows-math.ps1 -Configuration $config -LinearSolverAllocationBenchmark
    if ($LASTEXITCODE -ne 0) { throw "Alloc $config failed" }
}
# GPU実機で対応backendを確認したときのみ:
& pwsh -NoProfile -File ./scripts/test-windows-gpu.ps1 -Configuration Release
if ($LASTEXITCODE -ne 0) { throw 'GPU suite failed' }
```

GPU suite の対象テストと実行backend/driverを照合し、必要な新規ケースがなければ追加指示を開始票に記載。GPU未利用・ドライバ非対応・時間切れはBlockedとなり、CPUテストで代用しない。GPU検証結果は実行された構成だけ有効。

## 7. PSI11/12 — 統合試験と終了判定

| ID | シナリオ / 受入条件 |
|---|---|
| I01 | 合格済み単一Domainを複数選択、ownerの重複と物理定義を照合。単一/全域の残差を別に記録。 |
| I02 | 連成の内部P/L交換・境界熱・外部仕事・energy coverageの組合せ。実測不足が全域Passに隠されない。 |
| I03 | 連続100/1000/10000 fixed steps候補、dt系列、初終独立量、最大/終端/RMS残差、累積net。診断の頻度をstep単位で明示。 |
| I04 | failure injection（partial apply、stale、capacity、owner消滅、FEM非収束）、正常後の回復。勝手な補正/二重適用なし。 |
| I05 | 診断無効時の同一条件CPU time p50/p95、alloc、同期、物理state/step順。 |
| I06 | 診断有効時のscope/頻度/件数に応じたCPU/GPU time、memory peak、ledger上限、GPU転送量。 |
| I07 | Debug/Profilerでqty・単位・before/after・net・norm・threshold・validity・verdict・coverage・stamp・理由を表示、状態を変更しない。 |
| I08 | 既存Physics/Scene/Math/Continuum/Advanced Numerical/Stochastic/GPU（該当時）回帰、依存/登録/structure監査。 |

### 7.1 性能評価手順

固定ハードウェア、同じbuild/config/FP設定、scene/seed/入力・dt・反復、warm-up、対象規模、診断頻度とサンプル回数を記録。初期候補は warm-up 100 step、測定1000 step、5反復。計測中にファイルI/Oを含めるかを事前に定義する。中央値とp95、最大、割当回数・bytes、peak workspace、queue wait/readback回数を報告する。診断無効時は追加の動的確保・GPU同期・全Domain走査を0にすることを設計目標とし、例えばp95増加5%以内を**候補の**性能ゲートとする。測定ノイズ・基準・機材と予算はPSI00/11開始前に承認し、未計測の保証をしない。有効時の予算は観測規模と頻度ごとに決定し、上限超過時は診断のみを欠測扱いにする選択肢を検討（通常物理を変更しない）。

### 7.2 提出する検証記録テンプレート

```text
Milestone / PR / source SHA / parent SHA:
Environment: OS, compiler, build, CPU/GPU, driver, precision, jobs, seed
Test ID / old audit ID / scope / quantity / unit / definition:
Input and domain ownership / frame / origin / tick / stage / generation:
Before / After / In / Out / Source / Sink / Net / internal imbalance:
Independent reference / expected validity / expected verdict:
Actual validity / verdict / coverage / reason:
Residual components / norm / scale / absTol / relTol / threshold:
Numerical residual / iterations / error / stability / positivity (if relevant):
Command / cwd / exit code / duration / log path / warnings:
Test result: PASS | FAIL | BLOCKED | NOT_RUN  (physical verdict separate)
Performance: N, dt, warm-up, repetitions, p50/p95, peak bytes, alloc, readback
Changed files / registration / dependency audit / unresolved and excluded scope:
```

PSI12でG01〜G13を追跡し、検証証拠をLタグへ反映。結果のない項目を完了にせず、既存ロードマップに当該試験の詳細をリンクする。G04〜G09の修正、G13 Fracture、非線形動的FEM等は採用判断・別マイルストーンを提示するのみ。今回の文書作成は新規試験やビルドを実行していない。
