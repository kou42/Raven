# Conservation Implementation Status — 2026-12-25

基準 master: ec386e3a517dd654d96cd22752b647521c0839a2（PR #590、2026-12-25 JST）。状態: 静的な差分照合・既存検証記録の参照。新規の保存性合格認定ではない。

> **PSI00〜PSI12の終了監査（2026-12-26）は[第7章](#7-psi00psi12-終了監査2026-12-26)にある。** 第1〜6章は2026-12-25時点の照合で、当時の未完了項目を含む。その後に修正した6件は[第8章](#8-75の修正2026-12-27)にある。現在の状態は第8章、第7章、第1〜6章の順に優先する。

## 1. 目的・評価規約

[旧監査 (Phase 1.10)](ConservationGapAnalysis.md) の G01〜G13、および各監査のテスト ID を維持し、CC01 / MP01〜MP03 と計算科学分野の後続実装を追記した現行の入口とする。旧監査のソース基準・結果は書き換えない。

旧監査の L0〜L6 は独立した証拠タグ（未確認、データ、計算、保存性を意識した更新、診断、対象条件実行合格、連成実行合格）。本書の「確認」はファイル・公開 API・代表実装／既存記録の照合を指す。テストソース、過去の実行記録、今回のテスト実行を区別する。L5/L6 は新規認定しない。「未確認」は全リポジトリに不存在だと断定するものではない。

## 2. CC01 / MP01〜MP03

| 採用範囲 | 実装証拠（基準 SHA のファイル） | 実装コミット・設計 | 状態・残課題 |
|---|---|---|---|
| CC01 | [ConservationContext](../../../../Root/Root/Raven/Physics/Conservation/Core/ConservationContext.h)、[ConservationResidual](../../../../Root/Root/Raven/Physics/Conservation/Diagnostics/ConservationResidual.h)、[Core selftest](../../../../Root/Root/Raven/Physics/Tests/ConservationCoreSelfTests.cpp) | [514e39ce](https://github.com/kou42/Raven/commit/514e39cedbba64f887dbc0387bd31e0bd8bd8c0e)、[CC01設計](../Design/ConservationCore.md) | L1/L2/L4 の基盤。5種類、scope / frame / 時刻、有効性、scalar/vector residual と tolerance。呼び出し側の before/after/netExchange の測定・所有・完全性は未解決。 |
| MP01 | [MassProperties](../../../../Root/Root/Raven/Physics/Conservation/MassProperties/MassProperties.h)、[Primitive](../../../../Root/Root/Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h)、[Composite](../../../../Root/Root/Raven/Physics/Conservation/MassProperties/CompositeMassProperties.h)、[MassProperties selftest](../../../../Root/Root/Raven/Physics/Tests/MassPropertiesSelfTests.cpp) | [419bef39](https://github.com/kou42/Raven/commit/419bef399f4d9400f3986711d0d2c5986ca413f9)、[MP01設計](../Design/MassProperties.md) | L1/L2。プリミティブ解析式・複合形状の重心・慣性合成。任意 mesh や破片、すべての複合形状の実 Solver 統合は範囲外。 |
| MP02 | [RigidBodyMassProperties](../../../../Root/Root/Raven/Physics/RigidBodyMassProperties.cpp)、[RigidBodyDynamics](../../../../Root/Root/Raven/Physics/RigidBodyDynamics.h)、[RigidBodyMassProperties selftest](../../../../Root/Root/Raven/Physics/Tests/RigidBodyMassPropertiesSelfTests.cpp) | [31fa4a9d](https://github.com/kou42/Raven/commit/31fa4a9db80d7dc855967a46bac2dcb9c225bd55)、[be1b9e30](https://github.com/kou42/Raven/commit/be1b9e30656af06282e269d40f4586b4e7c40d0b)、[MP02設計](../Design/RigidBodyMassPropertiesIntegration.md) | L1/L2 と既存 Solver の対応経路。形状中心の質量特性を利用。LegacyCylinder 既定 / Exact 明示の互換契約を維持。非主軸回転や全 P/L/E 収支は別検証。 |
| MP03 | [CenterOfMassIntegration](../../../../Root/Root/Raven/Physics/CenterOfMassIntegration.cpp)、[CenterOfMassIntegration selftest](../../../../Root/Root/Raven/Physics/Tests/CenterOfMassIntegrationSelfTests.cpp) | [2bf96939](https://github.com/kou42/Raven/commit/2bf9693998e51ff0da51d051ba0cb040e96bb0f6)、[29a663f7](https://github.com/kou42/Raven/commit/29a663f78a518a6eb65350ddce81ba6090e4fc44)、[MP03設計](../Design/CenterOfMassIntegration.md) | 管理生成された対応 Dynamic Box/Sphere/Capsule の ShapeCenter opt-in、重心速度と接触キャッシュ・失敗時の状態確認。既存は LegacyOrigin。任意 Scene / 複合 mesh、永続化・全連成・長時間の保存性認定は未確認。 |

CC01 では既知ゼロの交換量も Valid として渡す。R = after − before − netExchange、netExchange = In + Source − Out − Sink。量ごとの SI、scope、frame、時刻、角運動量原点の適合性を検証し、未計測や不整合を Pass にしない。残差計算の実装は正しい測定データの供給を保証しない。

MP01 の Exact Capsule の計算と、既存 Solver の LegacyCylinder 互換性を混同しない。MP03 の COM モードは新しい管理生成入口の対応条件に限定され、任意の既存 Entity の自動移行ではない。新たな保存量 Collector をこの作業で追加するものではない。

## 3. G01〜G13 の現在の追跡

旧 G04〜G09 の仮説は当時の静的根拠に基づく検証候補である。新基準ですべて再現・再監査したわけではなく、不具合が現在も存在すると認定しない。

| 旧 ID | 証拠と更新 | 残作業・判断 |
|---|---|---|
| G01 | CC01 の量種別・scope / frame / clock / validity が実装済み | 物理自由度の所有者・範囲、単位換算、世代と識別子管理を各 Domain で接続 |
| G02 | CC01 の scalar/vector residual・tolerance が実装済み | 独立 Snapshot / Collector / Budget、実適用交換の測定、長時間累積 |
| G03 | MP01〜03 の質量特性・慣性計算・限定 COM 接続 | 任意 mesh / 複合 Solver、厳密 Capsule の採否、全利用条件、P/L/E の独立比較 |
| G04 | Ragdoll の半陰的 motor・関節接触速度 solve・慣性更新の発展は確認（[RC18](../../../../roadmap/new/computational_science/Raven_Ragdoll_Contact_Roadmap.md)） | 非主軸自由回転のジャイロ項を含む旧 RB06 は別問題。解析解・長時間 L/E を再検証 |
| G05 | 旧 SPH/MAC 監査・共有面経路を維持 | 異密度 SPH 粘性の対合力を CPU/GPU の現行経路で再確認 |
| G06 | 旧 Astro / EM 監査・OrbitalDiagnostics 等を維持 | 距離 clamp で力とポテンシャルの整合を再確認。観測時刻・近似とエネルギーの定義 |
| G07 | 旧 EM / Thermal の面 flux・Joule 熱経路 | 面仕事と体積熱源の積分量の照合・実適用時刻 |
| G08 | MP03 の重心基準と SoftBody 連成の更新・破棄時の修正 | scale / clamp / 作用点・角力積を実際に計測し旧仮説を再検証 |
| G09 | 既存熱・燃焼、格子伝導 | 潜熱・境界熱・化学・外部仕事・エントロピー収支の範囲と測定 |
| G10 | 旧 AMR reflux・転送の試験、AN02 の陰的輸送の保存性試験記録（[Advanced Numerical](../../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)） | 被覆・正規化・零空間・境界・Poisson 補正、同じ物理条件の CPU/GPU 収支。汎用動的多次元/GPU AMR は未認定 |
| G11 | 既存 World の tick / generation、更新順と連成、MP03 の対応経路 | 実適用の Ledger と時刻・stage の照合、部分失敗の公開規約 |
| G12 | 旧監査の二重計上論点を維持 | Astro/Rigid、場/粒子、AMR 被覆、熱格子/Body、外部 reservoir の所有者別集計 |
| G13 | Fracture の理論・質量特性・FEM は前提資産 | 分裂機構の新規採用・破面仕事・散逸・各破片の独立収支は未認定 |

## 4. 新規領域の保存診断候補

| 領域 | 現行の関連証拠 | 診断候補（未承認・未認定） |
|---|---|---|
| Continuum / 線形 FEM | CM01〜05、CA02、CA05〜06 の材料、要素、剛体モード、反力、集中質量、剛性作用、Newmark、locking の実施記録 | 独立した質量・反力・P/L/E の収支、外力・拘束仕事、時間刻み収束。不正要素や未収束を保存 Pass としない。 |
| Continuum / 非線形 FEM | CA03〜04 の Neo-Hookean、静的エネルギー最小化、応力・接線、荷重増分 | 応力尺度・体積の基準を揃え、静的平衡と時間的保存を区別。非線形動的 FEM、接触、破壊への接続は別候補。 |
| Numerical / 陰的輸送 | AN02 で I−T の列和と GMRES による解の検証 | 閉領域の物理単位に換算した総量、境界流束、実残差と誤差・非負性を分離。既存 Runtime の全輸送への採用を仮定しない。 |
| Stochastic / Langevin | ST / STA、自由粒子・OU 遷移と統計検証、GPU アンサンブルの採用範囲 | 熱浴との交換または統計的収支、確率的な許容範囲を別途設計。軌道ごとの孤立系 E 保存を要求しない。 |

既存の実行記録は [Continuum](../../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md)、[Advanced Numerical](../../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)、[Stochastic](../../../../roadmap/new/computational_science/Raven_Stochastic_Roadmap.md)、[Engine Integration](../../../../roadmap/new/computational_science/Raven_Engine_Integration_Roadmap.md) にある。FEM の反力検証は全物理分野を統合した保存則実行合格ではない。Ragdoll RC18 の数値基準合格は固定条件の安定性・性能の採用判定であり全 P/L/E の保存性認定ではない。

## 5. 次の作業候補と検証ゲート

具体的な分割・実装手順・検証ケースは [PSI 統合ロードマップ](../../Roadmap/PhysicsSubsystemIntegrationRoadmap.md)、[Codex 実装指示書](../../Roadmap/PhysicsSubsystemIntegrationImplementationGuide.md)、[検証計画](../../Roadmap/PhysicsSubsystemIntegrationValidationPlan.md) を参照（未承認案）。

既存の [Gap Analysis](ConservationGapAnalysis.md) の依存順序を前提とし、実装済みの CC01 / MP01〜MP03 を再実装しない。具体的な次のマイルストーン（承認前）は、まず実行証拠を揃えた後、G01/G02 の未完了部分である独立 Snapshot / Collector / Budget を設計する。Ledger の実適用記録と World 接続は観測点・寿命・失敗時契約を決めた上で行う。関係は [横断設計](../../Architecture/PhysicsSubsystemIntegration.md) §4〜5 を参照。

基準 SHA の [main.cpp](../../../../Root/Root/main.cpp) にある保守用テスト入口を照合した。以下は今後の Windows 再実行手順であり、今回実行していない。

```powershell
# リポジトリルートで実行。既存スクリプトの出力先・依存を利用。
foreach ($config in 'Debug', 'Release') {
    & ./scripts/build-windows.ps1 -Configuration $config
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $config" }
}
Push-Location Root/Root
try {
    foreach ($config in 'Debug', 'Release') {
        $exe = "../x64/$config/Root.exe"
        foreach ($test in 'conservation-core', 'mass-properties', 'rigid-body-mass-properties', 'center-of-mass-integration') {
            & $exe "--test-$test"
            if ($LASTEXITCODE -ne 0) { throw "Regression failed: $config / $test" }
        }
    }
} finally { Pop-Location }
```

対象条件、対象 SHA、試験構成、終了コード、許容値、前後の量・符号付き交換・残差を記録する。旧監査の個別テスト ID と対応を取り、全件実行の証拠がない限り完了にしない。FEM / AMR / GPU / Ragdoll の専用試験はそれぞれの最新ロードマップに従う。GitHub の基準 SHA の Debug / Release x64 チェック成功は確認したが、上記4テストが今回個別に実行合格したことを意味しない。

## 6. 今回の照合の限界

この同期は代表 API、現行ツリー、Conservation / Continuum / Numerical の C++ 計110ファイルの直接 include、既存コミット・実装試験記録に基づく。旧 G04〜G13 の全コード経路・実行条件の再監査、全現行テストの実行、GPU 実機測定、外部文献の再レビューを行っていない。実装済みの範囲と検証済みの条件は別々に管理する。

## 7. PSI00〜PSI12 終了監査（2026-12-26）

基準: master ddf7f4ae（PR #603）にPSI11の変更を加えた版。[PSI11の結果](../../Roadmap/PhysicsSubsystemIntegrationResults.md)と各PRの検証記録を照合した。旧監査の本文は変更していない。

証拠タグの意味は旧監査と同じ。L5は「記載した条件での実行合格」、L6は「記載した連成条件での収支の実行合格」を表し、条件の外を保証しない。

### 7.1 実施したPR

| ID | PR | マージ | 主な試験 |
|---|---|---|---|
| PSI00 | [#594](https://github.com/kou42/raven/pull/594) | b4de4fa3 | 既存試験の再実行 |
| PSI01 | [#595](https://github.com/kou42/raven/pull/595) | 31d87626 | S01〜S10 |
| PSI02 | [#596](https://github.com/kou42/raven/pull/596) | a00e1e96 | B01〜B09 |
| PSI03 | [#597](https://github.com/kou42/raven/pull/597) | a570e532 | R01〜R10 |
| PSI04 | [#598](https://github.com/kou42/raven/pull/598) | c9a6d379 | W01〜W08 |
| PSI05 | [#599](https://github.com/kou42/raven/pull/599) | 9933fdb6 | L01〜L10 |
| PSI06A〜E | [#600](https://github.com/kou42/raven/pull/600) | 7219c4cc | D-FL、D-SB、D-TH、D-EM、D-AS |
| PSI07A〜C | [#601](https://github.com/kou42/raven/pull/601) | 71b6bfbb | X-FL、X-SB、X-TH |
| PSI08 | [#602](https://github.com/kou42/raven/pull/602) | 62e03cb0 | F01〜F09 |
| PSI09、10A、10B | [#603](https://github.com/kou42/raven/pull/603) | ddf7f4ae | F10〜F15、N01〜N09、N11〜N14、既存の確率過程の試験 |
| PSI11、12 | [#604](https://github.com/kou42/raven/pull/604) | 114daf8a | I01〜I08 |

### 7.2 G01〜G13の状態

| 旧ID | 証拠タグ | 確認できたこと | 残ること |
|---|---|---|---|
| G01 scope・所有者・有効性 | L1、L4、L5 | Snapshotが所有者、世代、時刻、原点、定義を照合し、欠落と重複を拒否する（S01〜S10、I01） | 所有者の登録と外部入力の宣言は利用者が行う。自動では確かめられない |
| G02 独立した集計と収支 | L4、L5 | Collector、Budget、Ledgerを分離した。長時間の収支も合格した（B、L、I03） | 全エネルギーの収支は対象外 |
| G03 質量特性と重心 | L1、L2、L5 | MP01〜MP03の範囲を剛体の観測で利用する（R01〜R10） | 任意のmesh、複合形状のSolver、厳密Capsuleの採否 |
| G04 非主軸回転 | L4 | RB06を再現した。角運動量の変化は最大20.78 kg·m²/s（PR #597）。**収支は合わない** | 原因の特定とSolverの修正 |
| G05 SPHの異密度粘性 | L4 | 合力が0にならないことを再現した（PR #600、I02）。**収支は合わない** | 粘性の式の修正。GPU経路は未確認 |
| G06 距離clamp | L4 | 最小距離の内側で、ポテンシャルが一定でも力が0にならないことを確認した（PR #600） | 力とポテンシャルのどちらを合わせるかの判断 |
| G07 ジュール熱 | L4、L5、L6（熱だけ） | 体積の発熱と格子の熱量が一致する（X-TH、I02） | 面を通る電力の仕事との照合 |
| G08 Softの反作用 | L4、L6（1点の接触だけ） | 1粒子の正面接触では収支が合う（I02、I03）。複数の接触、倍率、上限では**合わない**ことを再現した（PR #601） | 作用点ごとの反作用と、減らした分の扱い |
| G09 熱の境界と潜熱 | L4、L5、L6（伝導、対流、発熱） | 潜熱を含む物体の熱と、環境との交換を記録する（D-TH、X-TH、I02） | 化学エネルギー、エントロピー。格子を環境とした熱は格子側へ反映されない |
| G10 AMRと転送 | L3、L4、L5 | 被覆を除いた総量と流束の収支が合格した。GPUの固定2階層も総量が許容内だった（PR #603） | 動的な多次元・GPUのAMR |
| G11 時刻と適用の照合 | L4、L6（7.3の範囲） | 実際に適用した量をstep単位で照合する。途中で止まったstepは評価しない（PSI04、05、07、I04） | GPUの粒子と流体の状態 |
| G12 二重計上 | L4、L5 | 所有者と自由度の重複を拒否する（S、D-AS、D-EM、I01） | 利用者が別の名前で登録した同じ対象は検出できない |
| G13 破壊 | L0 | この計画では実装していない | 別計画。質量特性と剛体の収支が前提になる |

### 7.3 連成収支の合格を認める範囲

- SPH↔剛体、SoftBody↔剛体: 運動量と角運動量。粘性0、抗力0で、接触の法線と運動が平行な配置。10000 step、dt = 1/60と1/120。
- 物体間の伝導、環境との対流、格子のジュール熱: 熱エネルギー。60 step。

次は連成収支の合格に含めない。角運動量が合わないことを確認した配置、放射と燃焼（個別の記録だけを試験した）、FEMと他のDomainの連成（力をやり取りしない）、GPU上の状態、全エネルギー。

### 7.4 実施していないこと

- G04〜G08の計算の修正、G13の破壊、非線形の動的FEM、FEMの接触。
- GPUの粒子と流体の状態の観測。監視は読戻しを行わない。
- 実際のゲームのSceneでの長時間の収支。I03は試験用のSceneで行った。
- 複数の機種での性能測定。予算はCore i9-10900Kの1台で判定した。
- リポジトリの外にある利用箇所の確認。

### 7.5 次に承認を求める候補

6件は2026-12-27に承認され、修正した。内容と確認した範囲は[第8章](#8-75の修正2026-12-27)にある。次の表は終了監査の時点の記録。

| 候補 | 確認に使う試験 | 完了の目安 |
|---|---|---|
| G05 SPH粘性の対称化 | D-FL、I02 | 密度の異なる対で合力が0。I02の「不合格になること」の試験を合格の試験へ変える |
| G08 SoftBodyの反作用 | X-SB、I03 | 複数の接触で角運動量が一致する |
| 流体↔剛体の位置補正 | X-FL、I03 | 粒子の位置補正に対応する角運動量の変化を剛体側で扱う |
| G04 非主軸の自由回転 | R10のRB06 | 角運動量の変化が時間刻みとともに小さくなる |
| G06 距離clamp | D-EM、D-AS | 力がポテンシャルの勾配と一致する |
| 荷重のない線形動的FEM | F10〜F15 | 外力と反力のない物体のstepを採用できる（[PSI11の結果](../../Roadmap/PhysicsSubsystemIntegrationResults.md)の最後を参照） |

## 8. 7.5の修正（2026-12-27）

基準: master 114daf8a（PR #604）。7.5の6件を1つのPRで修正した。第7章のG04、G05、G06、G08の「合わない」という記録は、修正前の結果を表す。

### 8.1 変更と結果

| 対象 | 変更 | 修正前 | 修正後 |
|---|---|---|---|
| G04 非主軸の自由回転 | 角運動量を固定し、中間の姿勢の角速度で1 step進める（中点法）。DynamicのBoxとCapsuleで常に有効。等方的な慣性とKinematicの計算は変えない | 角運動量の変化は最大20.8 kg·m²/s（初期値28.2） | 最大0.0032、0.0065、0.0133 kg·m²/s（dt = 1/60、1/120、1/240、10秒）。運動エネルギーの変化は最大0.0079、0.0175、0.0361 J（初期値49） |
| G05 SPHの粘性 | 係数を両粒子の`1/ρ`の平均にする。CPUと`GPUSPH.comp`の両方 | 試験の2粒子で合力0.00955 N | 0 |
| G06 距離clamp | 最小距離`a`の内側の電位を`kq(2/a − r/a²)`、重力の位置エネルギーを`−Gm₁m₂(2/a − r/a²)`にする。力は変えない | 内側で電位が一定、力は0でない | 力が負の勾配と一致する（外側と同じ相対差1.6e-4以内） |
| G08 SoftBodyの反作用 | 接触ごとの角力積を集計し、球の中心への力積と合わせて剛体へ渡す。倍率と上限は両方へ同じ比で掛ける | 角運動量の残差2.56 kg·m²/s | 2.0e-5 |
| 流体↔剛体の位置補正 | 力積の作用点を粒子の位置へそろえ、位置補正で変わった粒子の角運動量を剛体へ逆符号の角力積として渡す | 角運動量の残差0.050と0.122 kg·m²/s（2つの配置） | 9.0e-8と1.5e-7 |
| 荷重のない線形動的FEM | 残差の許容値（力の尺度 × 1e-8）に、丸めの分として`1e-12 ×（有効行列 × 変位の大きさ）`を加える | 7条件で600 step中0 step採用 | 600 stepすべて採用 |

G04の完了の目安は、開始票の承認時に「角運動量と運動エネルギーの変化が、3つの時間刻みのどれでも初期値の0.1%以内」へ変えた。修正後の角運動量の変化は時間刻みを小さくしても減らず、step数とともに増える。軸対称の剛体では、歳差運動の厳密解との差が時間刻みの2乗に比例して小さくなることを確認した。

### 8.2 追加した試験

| 試験 | 内容 |
|---|---|
| R10 | 自由回転の角運動量と運動エネルギーの判定、歳差運動の厳密解との比較、Kinematicの角速度の維持 |
| D-FL04、I02 | 密度の異なるSPH粒子の粘性で運動量の収支が合う |
| D-EM04、D-AS | 最小距離の内側で、力がポテンシャルの負の勾配と一致する |
| X-SB | 中心をずらした剛体、偶力、拡大と鏡映を含む座標系で角運動量の収支が合う |
| X-FL01、I03 | 位置補正が力積と平行でない接触で角運動量の収支が合う（I03は流体5粒子とSoftBody 8粒子が同時に触れる20 step） |
| F16 | 荷重も拘束もない物体のstepを採用する |

### 8.3 残ること

- 粘性の力は2粒子を結ぶ線と平行ではないため、粘性のあるSPHの角運動量は保存しない。運動量だけを判定する。
- 流体↔剛体の修正後は、運動エネルギーが増える接触がある。抗力のない無作為な接触20000件のうち2105件で増え、最大0.0138 Jだった（修正前は0件）。平均の変化は−0.0428 Jで、修正前と同じ。
- 接触ごとの交換量が非常に小さいstepでは、監視が`Fail`を返すことがある。斜めの接触を300 step続けた試験では22 step目に、交換した力積の合計0.0074 kg·m/sに対して粒子側と剛体側の差が1.51e-6 kg·m/sとなり、許容値の約1.15e-6を超えた。許容値は変えていない。
- 重力、電場、磁場の反作用、Barnes–Hutの近似誤差、静止した流体の境界、SoftBodyと平面の接触、有限変形の動的FEMは対象外。
- 7.4のうち、G04〜G08の計算の修正以外は変わらない。

### 8.4 実行した環境

`6a1d9ec`で実行した。以後の変更は文書だけ。

| 環境 | 結果 |
|---|---|
| Linux clang++ 18（-O2）、g++ 13（ASan/UBSan） | 保存量、連成、監視、World、FEMの試験が合格。ASan/UBSanの指摘なし。衝突の`RunContactPersistenceWarmStartSelfTests`はLinuxで不合格（G04と連成の変更を無効にしても同じ）。Windowsでは合格 |
| Windows Debug / Release のビルド | エラー0、変更したファイルの警告0 |
| `Root.exe` | Debugは27件、Releaseは21件が合格。CPU/GPUのSPH比較（`--test-gpu-sph`）を含む |
| `test-windows-continuum.ps1` Debug / Release | 合格 |
| ラグドール12条件（RC18） Debug / Release | 安定性と速度の判定がすべて合格。最大速度3.00 m/s（上限3.5） |
| ラグドール60 Hzの時間（Windows Release、i9-10900K、各6回の中央値） | 1 stepの合計は114daf8aに対して4条件の和で+2.29%、条件別の最大で+3.58%（条件は+5%以内）。内訳のWorldの時間は、重力ありモーターなしの条件で+9.41% |
