# Raven Engine Integration — EI00 Baseline

固定基準: 616ed935db16b13d64d876b1dd759915624f10ca（PR #579 merge）。
対象: [Engine Integration Roadmap](Raven_Engine_Integration_Roadmap.md) の EI01〜EI10。
ステータス: EI00 静的確認済み。以下は実行前の固定条件。

## 1. 基本判定

既存の各 Phase Baseline と承認済み実績の数値・失敗契約を再利用する。後続の追加fixtureは以下の表で固定し、既存条件と併せて実行する。既存対象の閾値は同一の入力/精度/参照法に適用する。異なる問題に既存誤差閾値をそのまま移植しない。全結果に fixture ID、構成、pass/fail/skipped/blocked、期待値、実測値、理由を保存する。

共通誤差比較は |x-y| ≤ atol + rtol·|y|、相対RMSは ||x-y||₂/||y||₂（参照ノルム0の場合は絶対RMS）。残差は明示再計算 b-Ax を使用。失敗系は status、出力有効性、最後の受理状態、反復数、保持資源を各公開API契約に沿って確認。非有限値を合格させない。整数・ID・順序・countは厳密比較。確率試験は事前固定seed/試行数、分布許容区間を維持し、都合のよいseedへの変更を禁止する。CPU/GPUの浮動小数点ビット一致を一般要件としない。

## 2. 対象環境と実行マトリクス

Windows x64、MSVC Debug/Release、既存 Visual Studio/MSBuild、D3D12/OpenGL/Vulkan。過去の測定環境は i9-10900K、RTX 3080 driver 32.0.16.1060、CPU suite MSVC 14.51.36231、Vulkan SDK 1.4.357.0。実行時の実値を採取し差があれば記録する。

| ID | 実行スクリプト（scripts/配下） | 構成 |
|---|---|---|
| 全EI01〜08・EI09 | build-windows.ps1 -Configuration Debug/Release -Platform x64 -SkipBootstrap | 両 |
| EI01 | test-windows-graph.ps1 -Configuration Debug/Release、test-windows-scene.ps1 -SkipBootstrap | Graph両、Scene既存Debug |
| EI02 | test-windows-advanced-numerical.ps1 -Configuration Debug/Release、test-windows-math.ps1 -Configuration Debug/Release -LinearSolverBenchmark、同 -LinearSolverAllocationBenchmark | 両 |
| EI03 | test-windows-large-scale-optimization.ps1 -Configuration Debug/Release、test-windows-continuum.ps1 -Configuration Debug/Release | 両 |
| EI04 | test-windows-dec.ps1 -Configuration Debug/Release | 両 |
| EI05 | test-windows-continuum.ps1 -Configuration Debug/Release | 両 |
| EI06 | test-windows-control.ps1 -Configuration Debug/Release、既存root headless、test-windows-scene.ps1 -SkipBootstrap | CPU両、既存Debug assert、Release実行可能な明示判定 |
| EI07 | test-windows-stochastic.ps1 -Configuration Debug/Release、test-windows-gpu.ps1 -Configuration Debug/Release -SkipBootstrap、measure-windows-gpu-compute.ps1 -StochasticOnly -Repeats 3 -OutputDirectory <新規dir> | CPU/GPU両、計測Release |
| EI08 | test-windows-advanced-signal.ps1 -Configuration Debug/Release、test-windows-gpu.ps1 -Configuration Debug/Release -SkipBootstrap、measure-windows-gpu-compute.ps1 -SignalOnly -Repeats 3 -OutputDirectory <新規dir>、Scene | CPU/GPU両、計測Release |
| EI09 | 上記を固定SHAで再実行、test-windows-math.ps1 -Configuration Debug/Release（通常実行）、audit-cs0-includes.py | 両 |

Debug assert専用テストはReleaseでskipの表示を合格件数に含めない。Releaseの必須新規試験は明示失敗判定または/UNDEBUGで有効にする。既存scene scriptはConfiguration引数を持たずDebug Applicationを使うため、Releaseは新規明示判定の必要箇所を実行する。Bootstrapが必要なら既存bootstrap-windows-build.ps1を先に使用する。GPU shaderは既存gpu scriptでglslc/dxc生成を行い、backendと実機adapterを記録する。

## 3. EI01 — Graph

既存 [GT00 Baseline](Raven_Graph_Theory_GT00_Baseline.md) 全採用fixtureとGraphGltfIntegrationTests、SceneGraph/Transform/Lifecycleを再実行。

| fixture | 入力・独立参照 | 合格 |
|---|---|---|
| EI101 | glTF forest 7nodes、root0→1,2、1→3、2→4、root5→6、root順0,5 | 全7頂点、5辺、BFS 0,1,2,3,4（root0）、2連結成分、各親が子より先の整列 |
| EI102 | 空、孤立、重複child、範囲外child、2親、自己loop、3-cycle | 既存NodeHierarchy/Graphの失敗契約に従い無効forest拒否。正常viewからの結果は元階層と一致 |
| EI103 | 1/1024/16384頂点 chain・balanced forest、同じ入力を2回 | traversalの結果一致、各頂点の訪問1回、借用元を生存させて使用し破棄前にviewを破棄 |
| EI104 | 既存Sceneの親子付替え・Transform・削除・再生成、--test-scene-graph/--test-scene-transforms/--test-scene-lifecycle | 既存 marker と exit 0、Scene内handleとsnapshotの無効化契約。旧借用への不正アクセスは行わない |

Graphの計測は既存GraphBenchmarksの次数・時間・確保を再採取し、EI103の3規模で走査時間/頂点、結果/workspace bytesを記録。

## 4. EI02 — Advanced Numerical

[AN00 Baseline](Raven_Advanced_Numerical_AN00_Baseline.md) と [AN 実施記録 §11〜13](Raven_Advanced_Numerical_Roadmap.md) の固定AC fixtureを再実行。対称/非対称/不定値/長方形/固有値のsolver契約は個別に検証。

| fixture | 入力・参照 | 合格 |
|---|---|---|
| EI201 | A=[[4,1,0],[-1,3,1],[0,-1,2]], x=[1,-2,3], b=[2,-4,8] | GMRES/BiCGSTABで double 相対残差≤1e-10、解相対RMS≤1e-9、CSR/matrix-free一致 |
| EI202 | diag(2,-3,4)、x=[1,2,3]、b=[2,-6,12] | MINRESの真残差≤1e-10（相対）、解RMS≤1e-9。CGの適用対象外として既存契約確認 |
| EI203 | [[1,0],[0,2],[1,1]]、b=[1,4,3] | LSQR/LSMRでx=[1,2]、相対残差≤1e-9、転置作用の内積一致≤1e-12 |
| EI204 | diag(1,2,4,8) の固有問題、既存初期ベクトル契約で固有値8を求める | 対応固有対の相対残差≤1e-8、λ絶対誤差≤1e-8。Lanczos/Arnoldiの実装可能な選択条件を用いる |
| EI205 | 既存closed transportの小規模fixture、同一入力で陽的安定dtと不安定dtを使用 | LU参照、真残差・質量保存・小dt照合はAN00条件。陽的UnstableStepと陰的成功を区別、失敗時出力契約 |
| EI206 | 既存非有限、前処理失敗、反復上限、restart、rank-deficient fixture | statusと反復数、最後の有効解、確保・workspace。失敗結果を収束済みとして採用しない |

既存benchmarksの行列生成、許容値、次元と反復上限を維持。CPU時間、反復、作用回数、確保、workspaceを比較する。

## 5. EI03 — Optimization

[LO00 Baseline](Raven_Large_Scale_Optimization_LO00_Baseline.md)、[LA 記録 §13〜17](Raven_Large_Scale_Optimization_Roadmap.md) の基準を再実行。

| fixture | 入力 | 合格 |
|---|---|---|
| EI301 | f(x)=.5(2x₀²+8x₁²)、x0=[4,-3]、gradient=[2x₀,8x₁]、HVP=[2v₀,8v₁] | double 目的値≤1e-10、勾配∞norm≤1e-6、受理目的値非増加、各適用solverの停止 |
| EI302 | 既存Rosenbrock・二重井戸・scaling付きfixture | LO/LAの既存収束・負曲率基準、半径更新、評価数、初期値からの改善 |
| EI303 | 既存CVT 2D fixture、同一site・領域、LBFGS/Newton-CG/TN比較 | LO04/LA04の目的値・gradient比較、siteの有限性、反復と時間 |
| EI304 | CA04の同一tet・荷重・境界条件、目的関数/gradient/HVP | CA04有限差分契約、固定DOF一致、受理エネルギー低下、非正detFの失敗 |

時間、peak workspace、gradient/HVP/目的関数評価回数を個別記録。非凸問題は既存局所最適性契約を適用。

## 6. EI04 — DEC

[DE00 Baseline](Raven_DEC_DE00_Baseline.md)、[DA00 Baseline](Raven_DEC_DA00_Baseline.md) の採用fixtureを再実行。

| fixture | 条件 | 合格 |
|---|---|---|
| EI401 | 単一向き付き三角形と隣接2三角形、単一tetと共有面2tet | incidence integerの ∂²=0、d²=0、orientation反転の符号一致 |
| EI402 | 向き反転、退化、非manifold、孤立成分 | 既存複体構築の可否・境界契約、許容メッシュで有限Hodge係数 |
| EI403 | 既存surface Poissonと1-form Hodge decomposition | DE/DA基準の残差、再構成、直交性、境界固定値 |
| EI404 | 既存Freudenthal cube 4³/8³/16³、1次関数の再現と製造解 | DA07の誤差・収束基準、境界・質量、同じ符号規約、頂点/辺/面/tet数 |
| EI405 | 適切な正定値Hodgeで双線形形式を独立dense計算 | double 相対誤差≤1e-10（同一定義の小規模参照）、零空間への定数作用≤1e-10 |

時間と保持bytesを構築、作用、solveで別記。circumcentricの負双対等の適用条件はDA00契約。未対応のfloat APIは対象範囲に明記する。

## 7. EI05 — Continuum

[CM00 Baseline](Raven_Continuum_CM00_Baseline.md)、[CA00 Baseline](Raven_Continuum_CA00_Baseline.md) の全採用fixtureを再実行。

| fixture | 条件 | 合格 |
|---|---|---|
| EI501 | 単位tet (0,0,0),(1,0,0),(0,1,0),(0,0,1)、ρ=1000 kg/m³、E=1e5 Pa、ν=.3 | 体積1/6 m³、質量1000/6 kg、各node集中質量1000/24 kg、独立double相対誤差≤1e-10 |
| EI502 | CM01/02線形patchと剛体並進、CA03有限回転/Neo-Hookean | 既存応力、釣合い、接線有限差分基準 |
| EI503 | CM04自重柱、固定DOFとVolumeRestData、既存メッシュrefinement | CM04変位/残差、節点質量・材料番号、PCG停滞をstatusで記録 |
| EI504 | CA02 Newmarkの既存振動問題、dt/h→dt/2→dt/4の同終端時刻 | CA02時間収束・エネルギー基準、有限性 |
| EI505 | CA04有限変形、CA05 matrix-free、CA06 locking比較（ν=.3,.49,.4999） | CA00/実績の荷重・寸法・解比較、負detF拒否、matrix-free一致、locking比記録 |

Assembly/FromCOO、適用作用時間、solver時間、peak bytes、反復数を分ける。材料モデルのstress尺度（微小ひずみ/有限変形）、変位m、重力m/s²を記録。

## 8. EI06 — Control

[CT00 Baseline](Raven_Control_CT00_Baseline.md)、[CTA00 Baseline](Raven_Control_CTA00_Baseline.md) の固定条件を維持する。

| fixture | 条件 | 合格 |
|---|---|---|
| EI601 | CT既存Character target step、30/60/120Hz、同じ初期状態・Config、自由空間と停止 | CT追従・predictor・飽和の基準。既定モードの結果一致 |
| EI602 | PI/PID飽和→目標反転→reset、既存double integrator LQR/Kalmanと欠測 | CT/CTAの追従・更新・状態reset契約、入力範囲、有限性 |
| EI603 | 軸回転誤差とQuaternion符号反転、CTA05合成人型関節とScene Body | CTA04/05の姿勢誤差、motor opt-in、reset/disable、既定設定保持 |
| EI604 | CTA06 pendulum・swing-up、CTA07 H=3箱制約 | 既存勾配・終端閾値。H=3の27 active-set候補を独立solveして可行/KKT、費用差≤1e-6 |
| EI605 | 既存人型Demoが利用可能なら静止・歩行・接触・復帰を各10秒、dt 1/60、既存既定Asset/設定とmotor opt-inを比べる | NaN/Infなし、既定モードへの切替・復帰が可能、contact/motor目標・角度誤差・飽和を記録。操作/Asset/環境と未実施理由も記録 |

Root.exeの既存 --test-ragdoll-joint-motor、--test-character-velocity-control、--test-animation-runtime、--test-character-animation および Scene/Physics回帰を使用する。GUIでは自由空間の数値閾値を接触中に機械的に適用せず、有限性、破綻、状態復帰を必須確認にする。性能はcontroller更新時間と最適制御solve時間を区別する。

## 9. EI07 — Stochastic

[ST00 Baseline](Raven_Stochastic_ST00_Baseline.md)、[STA00 Baseline](Raven_Stochastic_STA00_Baseline.md) の固定seed、stream、経路数と統計区間を維持する。

| fixture | 条件 | 合格 |
|---|---|---|
| EI701 | PCG/Xoshiro と既存Brownian/OU過程、同seed・同streamで再初期化2回 | RNGの既存完全一致契約、過程・参照分布はST基準 |
| EI702 | Euler-Maruyama/Milstein・相関・適応SDEの既存fixture、同Brownian pathの比較 | STA基準のstrong/weak、理論平均・分散・共分散、step/error記録 |
| EI703 | MCMC/GP/variance reductionの既存数値試験 | STAの固定診断範囲・独立参照・失敗契約 |
| EI704 | STA08 GPU OUの既存各batch/step/seed、OpenGL/Vulkan/DX12 | STA08数値・統計閾値、再初期化、capacity、readback後のCPU照合 |
| EI705 | 同一GPU planの準備→実行→fence→readback→破棄を3回、各backend | 既存結果契約、有限性、storage/resource lifetime、同期と結果一致を確認 |

CPU timingsは経路数、乱数生成とstep、および確保を明示。GPUは既存measurement workload、3回の独立run、各内部試行の条件をSTA00とscriptから記録する。別vendor/driverは利用可能な場合の追加測定。

## 10. EI08 — Advanced Signal

[SG00 Baseline](Raven_Advanced_Signal_SG00_Baseline.md)、[SGA00 Baseline](Raven_Advanced_Signal_SGA00_Baseline.md) の採用fixtureを再実行。

| fixture | 条件 | 合格 |
|---|---|---|
| EI801 | 既存SG/SGAのKaiser/Remez、Chebyshev/Elliptic、Lanczos/variable/multistage、Welch、DWT | SG/SGA閾値・単位、失敗、chunk/backpressure、DC/alias/phase |
| EI802 | 既存OLA/OLS/partitioned M33/513/4095/16384/65536、N48000、chunk/output容量はSGA §7 | full length N+M−1、double RMS≤1e-9（長いkernel）、prepared処理確保0、Drain |
| EI803 | N256 batch129 同一入力・同一backend、通常dispatchとmaxGroups=7をそれぞれ実行 | CPU参照相対RMS≤5e-5、各出力差相対RMS≤5e-5、bitwise同一可否を記録（差がある場合は原因調査）、batch干渉0 |
| EI804 | 既存RHI test seamが使用可能なら GPU FFT convolutionのbuffer allocation拒否・Record途中失敗を独立注入。invalid長/容量/unsupportedも再実行 | 失敗status、有効結果の公開禁止、既存資源の解放、未完了commandの破棄/fence、再prepare後成功。seamが無ければtest-only実装の範囲を確認し、未注入を合格扱いしない |
| EI805 | SGA fixture871の2s 120→30Hz position、241→61 keys、既存Animator/Sceneの再生入口へbaked clipを渡す合成fixture | gain .98〜1.02、alias≤.005、constant誤差≤1e-5、phase≤.01rad、先頭/終端・rotation/scale・source保持。再生時刻/Loop/破棄の既存契約を確認 |
| EI806 | SGA fixture872/873、線形/退化/Step/non-grid/bone/property | SGA00の明示評価・拒否、失敗時source保持、Scene終了とclip破棄 |

GPUのN256×256/4096/65536、各backend、resident/readback、warmup5、30測定試行を3外部runで計測。CPU batch N256/1024×256/4096、Scalar/Simdとforce scalarを実行。CPU forwardとGPU forward+inverseの時間を区別。GPU convolutionはN≤256の独立circular（linearはzero pad）、Animationは単一Transform positionの採用範囲。

## 11. EI09 — 性能・集約 runner

- 新規 scripts/test-windows-engine-integration.ps1 は Configuration、対象Phase選択、ログ出力先を受け、デフォルト全EI対象。既存scriptを子プロセスで順次起動してexit、marker、実行対象、構成、時刻、ログを記録。任意対象選択は全体passと区別。失敗しても独立suiteは継続し、全必須試験の集約exitは一つでも失敗/未実施なら非0。子プロセス終了・timeout・ログ欠落も結果に記録する。GPU各backendは独立項目。
- baselineとcandidateは同一PC、toolset、flags、workload、seed、実行順、電源設定、driver、GPU shader/validation設定で計測。可能なら基準SHAを別checkoutで再ビルドし、同一条件の比較を採取。以前の実績表は参考値。測定元commit、dirty状態、実行ファイル・shader SHA256・入力、CPU/GPU/driver/SDKを記録する。
- CPUは既存benchのwarmup/回数を優先し、新規workloadは1回full workload warmup＋5回独立測定、median/max、ns/frame、確保数、workspace bytes、問題規模、checksum。再現条件が異なる場合は同一条件でbaselineも測定し直す。CPU SGの10000 sample/10 block warmupとSGAのfull workload warmupは区別する。
- 比較基準: 同一条件のcandidate medianがbaselineより10%超かつ10 μs超増加した場合は別セッションで3組の再計測。再計測3組中2組以上で同じ閾値を超えた場合は性能回帰として原因調査・修正または根拠付き判定。GPUはmedian 15%超かつ20 μs超を同様に扱う。p95、CPU record、fence完了、転送bytesは併記し、異なるデバイス間を直接回帰判定しない。これらは新規性能調査閾値で、既存の数値/確保契約は全て適用する。確保0契約は1回でも追加確保があれば失敗。
- GPU測定のreadback総bytes/試行とper-run値を区別。CPU/GPUが異なる演算数の場合は速度倍率を算出しない。時間だけの改善に数値精度低下や未完了処理が含まれないことを確認する。

## 12. EI09 — 固定SHA依存監査

実行コマンド（EI00実行済み、EI09で最終実装SHAに置換して再実行）。

    python scripts/audit-cs0-includes.py --commit 616ed935db16b13d64d876b1dd759915624f10ca --report artifacts/engine-integration/ei00-include-audit.md --json artifacts/engine-integration/ei00-include-audit.json

| 監査項目 | EI00観測 | EI09条件 |
|---|---:|---|
| C/C++対象 | 1646 | 最終treeとの差分説明 |
| include（conditional） | 7333（97） | 増減と追加依存の根拠 |
| 未登録・対象欠落 | 0/0 | 0/0 |
| Math→Physics | 0 | 0（直接・到達） |
| Foundation→Runtime 専有ソース / ProjectReference | 0/0 | 0/0 |
| ProjectReference循環 | 0 | 0 |
| 非同名header/inlファイル循環 | 1（HandlePool/WeakHandle） | 新規0 |
| Math→Renderer（直接・到達） | 0/0（JSON graph追加走査） | 0/0 |

標準/外部候補3606、Raven内部3681、追跡済み範囲外46。静的include解析はプリプロセッサの実行結果・リンクの証明と区別する。追加ファイルの実在、structure.txt、Items.props/vcxproj/filtersを確認し、MSBuildと実行の結果も照合する。既存循環解消は関連問題が再現した場合に範囲を確認する。

## 13. EI10 — 完了判定・成果物

EI01〜09の各PR、fixture結果、実行SHA、ビルド、性能、依存の実績を本Roadmapに追記。Usage文書に各Phaseの入口、前提次元/単位、所有・準備/実行/破棄、成功/失敗契約、実行コマンドと再現例を掲載する。例は既存テスト/製品入口から照合する。

| 判定 | 必要条件 |
|---|---|
| 採用範囲完了 | 必須fixture全合格、両構成build、関連CPU/GPU/Scene回帰、確保契約、依存監査、性能回帰の解決または根拠付き承認、利用例 |
| 検証保留 | 実機・環境・tooling不足、未実施fixture、未解決回帰。具体理由、影響する公開契約と再実行手順を記録 |
| 発展候補 | 未採用の規模・構成・アルゴリズム・新規Application。需要と再評価条件を記録 |

必須項目を未実施のまま成功扱いしない。実使用上の制限（独立実験、GPU上限、Animation対象、実機adapter）を列挙し、Phase 1〜8の採用範囲と最終結果をMasterに反映。EI10のPRでレビューに提出する。

## 14. EI00 の結果

基準SHAのmerge確認、線形解EI201〜203と体積EI501の独立手計算、既存パス・コマンド・Baselineリンクの照合、§12の静的include監査を実行。正式C++ build、GPU実行、性能測定はEI01〜10で行う。

## 15. EI09 実行時の補足（EI01〜EI10）

Debugの通常Math scriptは39件の数値テスト終了後に既存10万点Voronoi計測が長時間継続した。Release通常scriptは全数値・全ベンチ終了。Debugでは39件全ての終了コード0を個別再実行で確認し、既存scriptの任意 -TestsOnly による発生条件と既存テスト列を照合した。Debugの残りの旧Geometry性能測定は未実施。EI09集約runnerのDebug通常Mathは -TestsOnly で全数値テストを実行し、Releaseで従来通り全性能測定を実行する。Phase別・LinearSolverのDebug/Release検証は別途実施した。性能基準の数値・各Phase数値閾値は維持。実績と残る検証事項は [Engine Integration Roadmap §7](Raven_Engine_Integration_Roadmap.md) を参照。
