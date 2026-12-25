# Codex 実装指示書 — Physics Subsystem Integration (PSI)

基準 master: b840cce8044ab6296eb9d417b1c5ec926ec8468d（PR #591）。2026-12-25 JST。  
状態: **提案・未承認・未コンパイル**。対象は実装担当者への詳細指示であり、ここにある型名やファイル名、擬似コードは API の候補である。実装開始時に最新版を照合して確定する。

必読: [計画書](PhysicsSubsystemIntegrationRoadmap.md)、[試験仕様](PhysicsSubsystemIntegrationValidationPlan.md)、[横断設計](../Architecture/PhysicsSubsystemIntegration.md)、[保存則現状](../Conservation/Audit/ConservationImplementationStatus.md)、[AGENTS.md](../../../AGENTS.md)、[structure.txt](../../../structure.txt)。

## 1. 作業規約

1. 依頼IDを1つ確定する。PSI06A 等のサブIDも一つのマイルストーン。最新版の structure.txt、AGENTS.md、該当 API、呼出し元・所有権、既存 test/props/filters を読み、類似実装を検索する。別IDの同時実装は禁止。
2. `8の対応項目に従って「目的・非対象・実際の予定ファイル・テストコマンドと判定値・前提・リスク・成果物」を提示し、開始承認を待つ。承認前は編集、branch作成、commit、PR、mergeを行わない。
3. 承認後、feature/psiXX-目的名 等の作業branchで最小差分を実装。既存日本語コメントを維持し、関数単位で意味、単位、座標系、前提、失敗時の効果をコメントに記載する。非テンプレートは .h/.cpp、テンプレートは .h/.inl、1行1処理、名前付き struct、m_ / p 等の規約に従う。
4. コンパイル、関連回帰、試験仕様の必須ケース、性能（該当時）を実行して実測値を記録。scope拡大が必要なら停止して再承認。テスト失敗を緩い閾値や未計測のゼロで隠さない。
5. 完了時は非変更範囲も確認し、必要な仕様・ADR・進捗記録を更新。変更SHA、テストコマンド、終了コード・測定値、警告差、残課題、未検証をPRへ記載して停止。masterへの直接更新/mergeと次IDは別承認。

### 1.1 既存ファイルと所属

以下のパスの相対基準はリポジトリルート。現在の基準では Conservation/Continuum の実装は Raven.Runtime、Physics/Tests のアプリ SelfTest は Root に属する。Foundation は Math を含み Runtime を参照してはならない。

| 目的 | 現行位置 |
|---|---|
| 既存比較API | [ConservationContext.h](../../../Root/Root/Raven/Physics/Conservation/Core/ConservationContext.h)、[ConservationResidual.h](../../../Root/Root/Raven/Physics/Conservation/Diagnostics/ConservationResidual.h)、[ConservationTolerance.h](../../../Root/Root/Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h) |
| 剛体物理 | [RigidBodyDynamics.h](../../../Root/Root/Raven/Physics/RigidBodyDynamics.h)、[RigidBodyMassProperties.h](../../../Root/Root/Raven/Physics/RigidBodyMassProperties.h)、[CenterOfMassIntegration.cpp](../../../Root/Root/Raven/Physics/CenterOfMassIntegration.cpp)、[PhysicsWorld.h](../../../Root/Root/Raven/Physics/PhysicsWorld.h)、[Components.h](../../../Root/Root/Raven/Scene/Components.h) |
| 固定Stepと連成 | [PhysicsSimulationWorld.cpp](../../../Root/Root/Raven/Physics/PhysicsSimulationWorld.cpp)、[PhysicsSimulationWorld.h](../../../Root/Root/Raven/Physics/PhysicsSimulationWorld.h)、[FluidRigidBodyCoupling.h](../../../Root/Root/Raven/Physics/Coupling/FluidRigidBodyCoupling.h)、[GridThermalCoupling.h](../../../Root/Root/Raven/Physics/Coupling/GridThermalCoupling.h) |
| FEM既存入口 | [LinearElasticAssembly.h](../../../Root/Root/Raven/Physics/Continuum/LinearElasticAssembly.h)、[LinearElasticStatic.h](../../../Root/Root/Raven/Physics/Continuum/LinearElasticStatic.h)、[LinearElasticDynamics.h](../../../Root/Root/Raven/Physics/Continuum/LinearElasticDynamics.h)、[HyperelasticStatic.h](../../../Root/Root/Raven/Physics/Continuum/HyperelasticStatic.h) |
| 数値解法 | [MatrixFreeSolver.h](../../../Root/Root/Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h)、[ImplicitGridTransportOperator.h](../../../Root/Root/Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h) |
| Runtime 登録 | [Raven.Runtime.Items.props](../../../Root/Root/Raven.Runtime.Items.props)、[Raven.Runtime.vcxproj.filters](../../../Root/Root/Raven.Runtime.vcxproj.filters) |
| Application SelfTest | [main.cpp](../../../Root/Root/main.cpp)、[Raven.Root.Items.props](../../../Root/Root/Raven.Root.Items.props)、[Root.vcxproj.filters](../../../Root/Root/Root.vcxproj.filters)、[Physics/Tests](../../../Root/Root/Raven/Physics/Tests) |
| 独立テストとスクリプト | [Root/Tests](../../../Root/Tests)、[scripts](../../../scripts) |

新規 .cpp/.h/.inl は既存プロジェクト境界に合わせて Items.props と対応 .vcxproj.filters、Root/Root/Raven 以下の新規/移動/削除について structure.txt を同時更新。inlを独立コンパイルしない。同じ .cpp の二重登録を禁止。テストのみ Foundation を Runtime に依存させない。変更ファイル表の Runtime/Root 登録・structure は全新規ファイルに適用される共通タスクであり、各行では繰り返さない。

## 2. 共通データ契約（PSI00〜02）

### 2.1 CC01 を再利用する

`Raven::ph::conservation` の以下を変更なしで使うことを第一案とする。

- `ConservedQuantity::{Mass, LinearMomentum, AngularMomentum, Energy, ElectricCharge}`
- `ConservationMeasurement<double>` と `ConservationMeasurement<ConservationVector3>`
- `ConservationContext` の `m_Scope`（SystemId/SelectionId/Boundary）、`m_FrameId`、`m_AngularMomentumOrigin`、`m_Tick`、`m_TimeSeconds`
- `ConservationValidity`（Missing/Valid/InvalidInput/IncompatibleContext/NonFinite/ArithmeticOverflow）
- `ConservationVerdict`（NotEvaluated/Pass/Fail）、`EvaluateResidual`、`EvaluateConservationThreshold`、`ConservationTolerance`。

現行 ValidateConservationComparison は同tickのstage間も許すため、新層では区間とstageの意図を別に検証する。CC01 はエネルギー部分量、所有者、stage、generation、交換の完全性を認識しない。これらを上位の境界で検証した上で呼び出す。意味契約を拡張する必要が生じたら別承認とし、既存比較関数の規約を緩めない。

### 2.2 値とメタデータの候補

| 名前（候補） | 必須情報 | 不変条件 |
|---|---|---|
| ConservationObservationStamp | Context、world/run識別子、phase（Before/After/NamedStage）、state generation、必要ならsubstep/producer generation | tick/timeは同じclock由来。世代はdomainごとに定義し、異なるdomainの整数値自体を比較しない。再利用・reset後は別epoch。 |
| ConservationSelection | scope、所有者の安定ID・世代、物理自由度の種類、必要量、境界、membership 世代/明示的な移動規約 | Scene/registryの生ポインタを永続IDとしない。同じ物理自由度を一つの集計内で重複させない。 |
| ConservationQuantityCoverage | quantity、物理量定義/モデルID、単位/座標、Complete/Partial/Unsupported/Failed、理由、期待/測定件数 | Complete は選択された全寄与が定義と時刻に合うこと。Partial の数値は表示のみ。測定値自体の妥当性と独立。 |
| ConservationSnapshot | stamp、scope/selectionのidentity、M/P/L/E/Qの測定値とcoverage、エネルギー内訳（K,Uなどの定義付き）、採取結果 | 値として所有し元データの参照を保持しない。公開後不変。診断計算にのみ利用。 |
| ConservationContribution | owner、quantity、定義ID、値、validity、source stamp | 1物理寄与/1定義。集計元で重複検査。実測値と期待寄与を区別。 |
| ConservationBudgetInput/Result | before/after stamp、量別交換・完全性、tolerance/scale、Residual、評価可否と理由 | Scope/definition/selection/intervalの完全一致または明示された移動規約。欠落はNotEvaluated。 |
| ConservationExchangeRecord | `5` 参照 | 状態集計と独立した実適用証拠。 |

エネルギーは特にモデル定義を固定する。運動エネルギーのみの集計は、総エネルギーの Complete にしてはならない。K の収支を評価する場合も仕事と変換すべてが観測され、結果が「運動エネルギー収支」と明示されるときだけ。初期実装は K を部分内訳として表示し、全Eの判定を NotEvaluated とする。ポテンシャル・場・熱の相互作用エネルギーを両側に計上しない。

### 2.3 収集アルゴリズム

入力は validated selection と読み取り専用の寄与列。実際の Domain adapter は `4以降に分離。Collector の共通部は Scene、PhysicsSimulationWorld、Solver や GPU に依存しない。

```text
Collect(selection, expected, stamp, contributions, workspace):
    validate selection, context, expected quantities, stamp
    make empty local result (all Missing)
    check expected ownership keys are unique
    check contributions have expected key, quantity, definition, stamp
    reject duplicate, unexpected, mismatched or invalid contribution
    for each requested quantity in fixed deterministic owner order:
        validate finite values and all required contributions
        accumulate each scalar/component in double (compensated sum candidate)
        reject overflow; record expected/actual count and reason
        publish valid + complete only on complete measurement
    explicit empty selection: zero only if declared and verified empty
    return value snapshot, no persistent references to source
```

- 範囲: O(N) 集計。既に安定順を保証できないなら O(N log N) の sort または検証済みowner index を使用、workspaceと上限を明示。double 化は入力 float の精度を回復しない。中間積・加算のoverflowとNaN/Infを検査。補償和も無限精度ではない。
- 量ごとに失敗原因を保持する。例: 質量が測れるが慣性/姿勢が無効なら M は有効で L は無効。選択集合自体が不正なら全量を拒否する。物理的に負の質量/体積は拒否、符号付き電荷/運動量は拒否しない。
- 収集頻度は後続の opt-in 設定。初期実装はリアルタイム全Domain走査を行わず、テスト用固定データだけで成立させる。実行順や job数で結果が不必要に変動しないよう、数値再現性の契約を決める。

### 2.4 Budget の評価

量 Q の収支は `R = Q_after − Q_before − netExchange`、`netExchange = In + Source − Out − Sink`。流束・力・電力は実際の区間積分値へ変換してから入力する。スカラーの流入/流出等は規約に従うが、ベクトルは方向を含む。向きを絶対値へ変換しない。内部交換の対を全体系の外部交換に加算しない。

評価手順:
1. scope、frame、原点（L）、modelID、selection/epoch、before/afterのstage・clock、区間を確認。単一区間の初期版は構成員変更を拒否。移送を扱う場合は新たに対応表と事件を承認する。
2. 量ごとに Complete coverage と有効測定を要求する。閉鎖系のラベルだけで netExchange=0 としない。孤立条件を確認済みなら明示的に Valid のゼロを入力できる。交換の欠落は Missing。
3. 量別の SI に合った非負・有限 scale を caller が供給する。推奨候補は max(||before||,||after||,||交換の総規模||,物理参照尺度)。「正味交換がゼロ」でも大きな打消しを無視しない。ただし過大な尺度で誤差を隠さないよう、理由・各項と明示値を記録する。
4. 既存 EvaluateResidual を呼ぶ。threshold = absolute + relative × scale、P/Lはベクトルノルム。判定は Pass/Fail/NotEvaluated と validity、実際の値、理由を保持。収束や状態更新成功とは独立。
5. 長時間集計では一歩ごとの残差と最初/最後の独立snapshot・累積実交換の差を別に出す。無効区間が含まれれば全期間を合格にしない。

手計算例: before M=2 kg、after M=2.6 kg、実流入1.0 kg、流出0.4 kg、source/sink=0 のとき net=0.6 kg、R=0 kg（丸め誤差内）。流出が未計測なら数値例が同じでも NotEvaluated。before P=(1,0,0)、after P=(1,2,0) kg m/s、外力積 J=(0,2,0) N s なら R=(0,0,0)。J の大きさだけ2と記録しても保存収支の根拠にはならない。

## 3. 時刻・World観測契約（PSI04）

現行 PhysicsSimulationWorld::StepSimulation は入力Transform/固定dtを検証し、時間/tickを進めてから Astro/EM 外力、Rigid、Fluid（Rigid反作用）、Soft（Rigid反作用）、Transform再評価、Thermal の順に処理する。SynchronizeOutputs は描画向け等の別段階で、catch-up中の全fixed stepに対して毎回呼ばれるとは限らない。

```mermaid
flowchart TD
    A[入力検証] --> B{有効な観測区間}
    B -->|No| X[診断不成立・既存の失敗契約]
    B -->|Yes| C[Before snapshot: 旧tick/時刻]
    C --> D[既存固定Stepと連成]
    D --> E{対象結果が完了し同期済み}
    E -->|No| F[不完全区間・実適用を保存]
    E -->|Yes| G[After snapshot: 新tick/時刻]
    G --> H[Budget評価 / 値として公開]
    F --> H
```

- Before は有効な入力とworld姿勢が確定した後、時刻更新/外力適用前。After は対象全domainの反作用・必要な内部同期が終了した観測点。対象の異なる世代や古いGPU結果、描画補間値を混ぜない。
- 現行 StepSimulation は void で原子的transactionではない。入力エラー、途中のTransform失敗、各domainの不成功/unknownを区別。対象が確実に成功したと判断できる経路だけを初回採用し、全domainの成功を tick の増分から推定しない。既存制御を変更せず不完全観測を公表する。Worldの成功通知やrollback設計まで必要なら再承認。
- catch-up の fixed step ごとに interval を区別し、フレーム最後の SynchronizeOutputs を全区間のAfter代用にしない。非同期GPUは生産tick/generationを保持して完了後に評価し、診断のための強制同期・CPU readbackは禁止（採用する場合は性能と別承認）。
- ownerが消滅・再生成、Scene reset、registry再構築、component移動があれば lifetime/epoch を照合する。間接ポインタをsnapshotに保持しない。観測者の破棄/解除で未完了区間を破棄/無効化。
- 読み取り専用設定の無効時は追加集計・割当・GPU同期なしを目標とし差分を測る。有効時は固定容量または再利用workspace、失敗時の有限な件数と理由、結果の有効期限を設計。通常Stepから二重Stepしない。

## 4. Rigid と Domain adapter（PSI03/06）

### 4.1 最初の Rigid 対象

RigidBodyConservation.h/.cpp（候補）を Physics直下に配置。Conservation共通部からSceneをincludeせず、このadapter側に依存させる。最初はテスト環境の単一root Dynamic Box/Sphere/Capsule（中心一致 LegacyOrigin または既存有効 ShapeCenter）に限る。Capsule慣性は LegacyCylinder 既定のまま。それ以外の偏心Legacy、複合/mesh、無効COM、未知の外力/拘束などは理由を返す。Static/Kinematicは「物理質量ゼロ」ではないが、初回の運動系から明示的に除外し支持反力は外部交換候補とする。sleepは固定質量/状態の測定から黙って除外しない。

1. Entity identity + generation、PhysicsWorldの登録、有効姿勢、BodyType、COMブロック状態、有限正Mass、対応shape・寸法・速度を確認する。scopeをテストfixtureの明示されたbody集合に限定する。
2. `ComputeRigidBodyMassProperties` を正の物理質量と中心基準慣性に再利用する。Solverの逆慣性のゼロ/閾値から物理慣性を逆算しない。姿勢は既存Quaternion正本または既存Euler互換順を read-only で解決する（Ensure等の更新関数をcollectorで呼ばない）。
3. CenterOfMass helper と MP03設計のオフセット契約を利用。Box/Capsuleは回転local、Sphereは既存world固定offset、Legacy中心一致はO=C。v は同じCのworld速度、ωはworld角速度とする。Pose不正やframe不明は無効。
4. SIで以下を計算し、各量の有効性を分離する。共通固定慣性原点 Oref を使用。
   - M = Σ m、P = Σ m v_C
   - L = Σ ((C−Oref) × m v_C + I_world ω)
   - K = Σ (m |v_C|²/2 + ω·I_world ω/2)
   - I_world = R I_center Rᵀ。既存 `RotateInertia` を使う場合は double の正規姿勢を保証し現行 ValidateRotation の許容範囲（最大1e-8）に従う。float行列を無検証で渡す、許容値を広げる、逆慣性から逆算することは禁止。
5. 一定質量/無重力・無減衰・sleep無効・接触なしの既知孤立並進、主軸回転などで independent reference と照合。固定poseの AddImpulseAtPoint の前後で J と (x−Oref)×J を外部交換として与えて比較。任意姿勢/非主軸回転の長時間L/EはRB06の検証候補であり、実装を「修正済み」としない。Kは部分量として扱う。

### 4.2 Domain別観測の指示

| ID / Domain | 既存入口・調査対象 | 実装対象 / 定義・制限 |
|---|---|---|
| PSI06A Fluid | SPHSolver、FluidCouplingBinding、Fluid粒子、FluidWorld | CPU SPH有効粒子の Σm、Σmv、Σr×mv（必要なら）、Σmv²/2。実際の粒子質量と時点を確認。MACの速度面/密度・AMRへ暗黙に流用しない。GPUはPSI10A。 |
| PSI06B SoftBody | SoftBodySolver、SoftBodySimulationParticipant、既存World registry | 粒子の物理質量、同一座標の位置と速度。local-spaceの速度をworldへ変換する場合、動く基準frameの速度を含めるか対象外。固定粒子の逆質量ゼロからm=0を作らない。XPBD拘束や散逸をエネルギーに捏造しない。 |
| PSI06C Thermal | GridTemperatureField::GetTotalEnergy、ThermalWorld、GridThermalCoupling | 同一基準温度の m c ΔT/体積熱容量とセル体積を照合。潜熱、温度依存c、燃焼、境界熱の実装・未モデル化範囲を明記。Grid/Bodyの同一物体・coveredセルは一方を正本にする。 |
| PSI06D EM | ElectromagneticSystem、YeeFDTD::GetPeriodicDiagnostics、既存面flux/residual | 点電荷とその格子表現の同一性、Σq。場エネルギーの定義/時刻（staggered E/B）、場の運動量を含まない総P/LはPartial。Coulomb pairと場のエネルギーを二重計上しない。 |
| PSI06E Astro | AstroWorld、OrbitalDiagnostics、Direct/BarnesHutGravitySolver | Rigidに存在する同一天体をownerキーで除重複（初回は明示単独scope）。Directの対ポテンシャルは各pairを一度、clamp整合とBH近似条件/時刻を照合。O(N²)診断は明示頻度、通常リアルタイム必須にしない。 |

全adapter共通: 既存getter/診断を再利用する場合も定義、対象集合、単位、取得時刻、適用範囲、失敗判定を独立に照合する。共有住所有者・範囲が確定しない量は Partial/Missing。必要なデータの公開がSolver変更となるなら変更範囲を提示し再承認。Domain adapterは物理法則の修正を同時にしない。

## 5. Ledger（PSI05/07）

### 5.1 記録モデル

Ledger は純粋なデータ・区間検証をまず合成テストで実装する。実際の交換を適用する責務は現行Domain/Couplingに残す。IDは候補であり、実装前に既存IDと寿命を確認して命名を確定。

| 項目 | 内容 |
|---|---|
| ExchangeKey | world/run epoch + interval ID + producer ID/generation + substep + sequence。再試行で同じ処理を二重計上しない。識別子再利用・wrapを検出。 |
| Endpoint A/B | system/selection + owner key + domain または外部reservoir ID。移送の境界と物理自由度を明示。 |
| Quantity / Definition | CC01量、物理定義/エネルギー形態、SI、frame、固定原点、区間。P/Lはベクトル。必要な場合は作用点と純偶力。 |
| Intended vs Actual | 予定量は診断参考のみ。適用側ごとに実受理量（符号付き ΔQ_A、ΔQ_B）と Applied/Rejected/Missing/Partial の情報。 |
| Interval | before/after ID、tick/time、substep、各 producer完了generation。 |
| Status / Failure | Pending、Applied、Partial、Rejected、Missing等の記録状態。既存Measurement validityとの対応を定義、未計測は0ではない。 |

```text
BeginInterval(expected stamp, required producers, selected owners):
    reserve/reset bounded workspace
RecordActual(key, endpoint outcomes, metadata):
    require matching interval and actual evidence
    reject duplicate or conflicting record; do not overwrite
    store signed actual delta per endpoint; never synthesize opposite side
SealInterval(completed producers, coverage):
    seal only once; keep partial and rejected evidence
    compute per-owner sums, observed internal imbalance, external exchange
    any missing required evidence => affected quantity not evaluable
```

- 内部交換の実測対合が成立して初めて相殺を認定する。例えば A が -3 N s、B が +3 N s なら全域内部和0、個別収支は各符号を使用。A = -3、B = +2 なら pair imbalance = -1 N s を明示し、全域の外部入力として帳尻合わせしない。B未計測は未計測。Bが拒否で実適用ゼロと確定しているなら部分適用の証拠を残す。
- 全域Budgetは外部境界/許可されたsource/sinkのみを正味交換とし、内部不一致は別の連成診断（総残差が小さくても不合格、未計測ならNotEvaluated）。省略・欠落・overflow時は以後を成功扱いせず理由を公開。診断のために既存物理更新をrollbackしない。
- 力積 J は実際に適用されたベクトル。固定原点Orefまわりの ΔL = (x−Oref)×J + 純角力積。作用点は実適用時刻の点。回転/位置補正・複数点は個別和。仕事や熱は実適用したエネルギー変換を別途測定し、Jの大きさや事後の残差から逆算しない。
- ledger の signed term、単位、coverage、外部reservoirを Budget へ渡す。ledger 本体を取得のためだけにDomainから逆依存させない。record format は値を受け取る境界で、off時は no-op。並行producerはthread-local buffer等を検討し、確定順に結合。上限・overflow・失敗時を設計してから採用。

### 5.2 実適用経路

| ID | 予定観測点（最新版で確定） | 必須事項 |
|---|---|---|
| PSI07A | FluidRigidBodyCoupling.cpp/.h、PhysicsWorldControl.cpp の AddImpulseAtPoint 等、WorldのFluid Step完了 | 統計 TotalNormalImpulse 等はスカラー規模でありベクトル収支ではない。粒子・Rigid各側の適用成功と実J、作用点を独立記録。APIがvoidで適用確認できない場合は最小結果型/通知経路を提案し再承認。固定/非対応相手は境界。 |
| PSI07B | PhysicsSimulationWorld.cpp の ApplySoftBodyReactionsToRigidBodies、SoftBodySolver の feedback、PhysicsWorldControl | scale/clamp前候補でなく後の実量、各作用点または独立に積算した角力積。平均作用点で純偶力を消さない。無効/破棄先、登録重複、SoftとRigid時刻の整合。 |
| PSI07C | GridThermalCoupling::StepScheduled/GetLastStatus/GetLastExchange、ThermalWorld、ConservativeGridTransfer、EMの面flux/Joule供給 | 成功した各substepの容量/エネルギー変化・境界熱・実適用Joule仕事を記録。単一の物理変換を熱側/電磁側で一度ずつ検証し、全域で外部源へ再加算しない。generationと適用順が不一致なら評価不可。 |

接触・外部支持、減衰、境界流出入を「内部」とみなすかは対象scopeで決める。力/トルク積分やcouplingの修正はまず独立再現と仕様化を行い別マイルストーンにする。

## 6. Continuum 接続（PSI08〜09）

現行線形FEMは静止節点・要素、集中質量、材料、CSR K、Dirichlet、Newmark を持つ。AdvanceLinearElasticNewmark は PCG非収束でも候補stateを更新して結果を返す契約である。Runtime採用前に診断のみ追加し、既存単独関数を変更しない。

### 6.1 独立診断

- 線形静的: 残差 r = Ku−f、拘束自由度の反力、自由自由度の残差、全体の力/モーメント収支を区別。時間的なP/L保存と同一視しない。体積、節点質量、材料値、荷重、拘束、座標・単位を固定し解析/参照解と比較。
- 線形動的: M = Σ m_i（各節点一回、3軸複製massを3倍しない）、P = Σm_i v_i、K = ½vᵀMv、U = ½uᵀKu を独立評価。微小変形・微小回転モデルの角運動量検証は参照座標 X_i に基づく線形化量と、変形後座標 x_i = X_i + u_i の物理Lを区別。有限回転下で同じ保存精度を保証しない。
- 拘束・外力の仕事は同じ時刻積分（Newmarkの端点力と変位増分に対応する求積）で比較する。固定Dirichletの速度ゼロは拘束仕事ゼロだが、反力/外部力積はゼロとは限らない。モデルにない減衰・接触を含む総Eを判定しない。
- 非線形静的: compressible Neo-Hookeanの Ψ、変形勾配 F、J=det F>0、P=∂Ψ/∂F（第一Piola、momentum Pとは別記号）、接線・内外力残差を利用。一致する参照体積・応力尺度で検証。有限変形動的newmark等への拡張禁止。
- Matrix-Free剛性作用とCSRは同じ線形Kxをテストできるが、現行動的/非線形の一律置換や ANP の一般化は対象外。
- 独立診断は後続のRuntime用状態の変更を行わない。既存 `ContinuumResult` のエラーと内部 `MatrixFreeResult` の収束statusを両方確認。未収束候補をPassにしない。

### 6.2 Runtime participant の候補

まず独立した linear dynamic FEM だけを対象に、既存 Fluid/Soft participant の登録・固定Step・出力同期契約を調査する。新規 ContinuumDynamicsParticipant.h/.cpp（仮名）と既存Scene lifecycleの最小接続案を提出、既存 SoftBody を置換しない。必要な静止Geometryの所有者、mesh asset/generation、material/constraint/load、workspace、状態、公開結果を値/非所有参照として区別し、破棄順を決める。

```text
Prepare(rest, material, constraints, dt):
    validate mesh/mass, build K and Newmark system; initialize state
StepSimulation(dt, input stamp):
    if rest/material/constraint/dt mismatch => explicit reprepare or reject
    copy current state to preallocated candidate
    call AdvanceLinearElasticNewmark(system, load, candidate, options)
    if result/error/status or independent residual fails:
        keep previous accepted state, no fresh successful output stamp
        report failure, no automatic fallback step
    else commit candidate state and new generation
SynchronizeOutputs():
    publish only accepted state and matching stamp/generation
Reset/Unregister():
    invalidate pending candidate and external views, release owned state
```

公開条件は収束status（exact enumはMatrixFreeSolver.hを確認）・独立残差・有限値・入力世代をすべて満たす。部分成功WorldにおいてFEMだけを失敗させた場合に全Worldがrollbackしたとは扱わない。initialization/reprepareの費用と失敗契約、dt変更、拘束/荷重変更、catch-up中の出力回数、寿命をテスト。最初の runtime は standalone と同じ線形FEM、外部荷重/固定拘束、接触・他domain反作用なしに限定する。実行順はPSI09開始時にWorldの既存契約を見て承認する。

## 7. Numerical・横断比較（PSI10）

### 7.1 保存性の検証

- GridTransport / ImplicitGridTransportOperator: 現行閉領域の保存形増減写像 T では 1ᵀT=0、A=I−T。正値・一定体積の保存量として検証する場合は物理密度uの総量 Q=Σu_i V_i を使用。一般の非一様格子で単純セル和を保存量としない。外側境界・面積・dt・単位を照合。行/列の取り違いを非対称例で検出。
- open境界・sourceのある既存経路は実fluxの面積・時間積分を測り、closedテストと別ケース。AMR: leaf/未被覆セルのみで総量を計算し、粗細共有面flux/reflux、prolong/restrict、欠損/重複幾何を個別テスト。固定階層と動的更新、1D GPU対応範囲を区別。
- 圧力射影/Poisson: 離散divergence、境界/零空間、圧力線形残差、物理質量/運動量収支を別報告。圧力方程式の収束から全保存性を推論しない。
- Langevin/SDE: drift/friction/熱浴があるので軌道ごとの孤立系 E保存は要求しない。seed、stream、サンプル数、統計誤差、OUの期待値/分散、時間刻みと熱浴の交換定義を報告。今回の診断範囲外の一般GPU SDEは実装しない。
- CPU/GPUは同じ入力・境界・格子・dt・精度・反復条件。読み取りは対応済みのgenerationとfenceで確認し、未完了はNotEvaluated。GPU実機なしは未検証でありCPU結果で代用しない。

### 7.2 解法の選択と共通化のゲート

| 問題 | 既存手段 | 比較条件 |
|---|---|---|
| SPD（例: 適切なDirichlet/零空間処理後Poisson、線形FEMの有効行列） | Physics/Numerical/Linear のPCG と Math Matrix-Free PCG 等 | 同じ A,b,初期値,前処理,精度。両APIで問題表現・境界/制約の契約が成立した場合のみ。 |
| 一般非対称（例: 移流＋拡散の陰的輸送） | Math GMRES等 | SPD専用Physics PCGを強制利用しない。小規模dense参照・独立 r=b−Ax を計算。 |
| 線形剛性作用 | Continuum CSR と Matrix-Free | 同じKx/拘束/材料、同じ誤差。構築時間・operator apply・全PCG・workspace・割当の差を分離。 |
| 非線形静的 | Math 最適化と Continuum Neo-Hookean | 同じエネルギー/勾配/接線・停止条件。線形 solver比較と混ぜない。 |

既存契約、エラー/途中解、preconditioner、memory ownership/workspace、CPU/GPU、停止条件の違いを表にし、独立残差、解析解または高精度参照、保存性、時間、反復数、Apply回数、build/peak bytes、割当数を計測。共通化は比較結果が採用基準を満たす場合だけ、別ADRと実装マイルストーン。今回の成果物は比較記録と判断案（維持/adapter/限定共有）、共通 solver の置換ではない。

## 8. マイルストーン実装票（対象・作業順・成果物）

基本パスを略記: P=Root/Root/Raven/Physics、T=P/Tests、U=Root/Tests。`.h/.cpp` は2ファイルの候補。既存コード変更は表に指定した狭い箇所のみ。実際の配置が異なる場合、開始票で置換・根拠を示す。

| ID | 追加/変更予定（共通登録を除く） | 作業順（各番号は同ID内） | 完了/停止 |
|---|---|---|---|
| PSI00 | docs/Physics/Architecture の契約詳細・新ADR案、Roadmap の基準記録。C++変更なし。 | 1. 最新SHAで旧Gと同責務/呼出しを調査。2.既存Windows回帰・独立テスト。3.所有者/量・coverage分類、観測点、予算、失敗表確定。4.PSI01開始票。 | B00試験結果を記録できること。未実行は継続条件を明示し停止。 |
| PSI01 | P/Conservation/Observation/ConservationSnapshot、ConservationCollector、必要なObservationStamp型（.h/.cpp）、T/ConservationSnapshotSelfTests、main.cpp。 | 1.型・単位・epoch。2.純粋集計とcoverage。3.重複・overflow・missing検証。4.テスト。 | S01〜S10。Conservation→Domain/Scene依存なし。 |
| PSI02 | P/Conservation/Balance/ConservationBudget.h/.cpp、T/ConservationBudgetSelfTests、main.cpp。 | 1.区間/交換値/完全性。2.既存EvaluateResidual wrapper。3.モデル/尺度/欠落検証。4.例題。 | B01〜B09。状態の変更なし、診断未成立をPassにしない。 |
| PSI03 | P/RigidBodyConservation.h/.cpp、T/RigidBodyConservationSelfTests、main.cpp。既存helperを呼ぶ。 | 1.scopeとread-only入力。2.M/P/L/Kを既存慣性で計算。3.解析fixture/力積。4.対応外・長時間参考計測。 | R01〜R10。既存Scene、Solver、COM既定変更なし。 |
| PSI04 | P/PhysicsSimulationWorld.h/.cpp、必要なら P/ConservationObservationController.h/.cpp（Runtime側）、T/PhysicsSimulationWorldSelfTestsまたは同責務テスト、main.cpp。 | 1.現行step/registry/失敗経路。2.opt-in・stamp/区間管理。3.Rigid-only観測点。4.catch-up/寿命/off回帰。 | W01〜W08。対象外Domainは未計測と明記。World制御の変更が必要なら停止。 |
| PSI05 | P/Conservation/Balance/ConservationLedger.h/.cpp、Budgetの入力adapter、T/ConservationLedgerSelfTests、main.cpp。 | 1.キー/endpoint/interval。2.Actualの記録とseal。3.外部/内部/partial/duplicate。4.Budget連携。 | L01〜L10。実Domainのforce/impulse変更なし。 |
| PSI06A | P/Fluid/FluidConservation.h/.cpp、T/FluidConservationSelfTests、main.cpp。 | 1.粒子mass/owner/time。2.独立集計、3.異質量/境界/失敗。 | D-FL群。CPU SPH限定。 |
| PSI06B | P/SoftBody/SoftBodyConservation.h/.cpp、T/SoftBodyConservationSelfTests、main.cpp。 | 1.粒子mass/固定条件/座標。2.集計。3.拘束・変換・寿命。 | D-SB群。XPBD式変更なし。 |
| PSI06C | P/Thermal/ThermalConservation.h/.cpp、T/ThermalConservationSelfTests、main.cpp。 | 1.熱容量・基準温度・owner。2.既存総熱との独立比較。3.境界/潜熱/世代。 | D-TH群。未モデル化エネルギーをPartial。 |
| PSI06D | P/Electromagnetism/ElectromagneticConservation.h/.cpp、T/ElectromagneticConservationSelfTests、main.cpp。 | 1.点/格子charge owner。2.場snapshotとtime。3.既存Yee/静電検証。 | D-EM群。場のP/Lの捏造なし。 |
| PSI06E | P/Astro/AstroConservation.h/.cpp、T/AstroConservationSelfTests、main.cpp。 | 1.天体とRigidの同一性。2.既存OrbitalDiagnosticsと独立小系。3.clamp/BH条件/コスト。 | D-AS群。forceモデル変更なし。 |
| PSI07A | P/Coupling/FluidRigidBodyCoupling.h/.cpp、P/PhysicsSimulationWorldの該当経路、必要時PhysicsWorldControl.cpp（再承認条件`5）、T/FluidRigidBodyCouplingSelfTests、Ledger接続テスト。 | 1.適用の全分岐。2.opt-in実測両端。3.P/L相殺・境界/partial。4.既存coupling回帰。 | X-FL群。統計値で代用不可。 |
| PSI07B | P/PhysicsSimulationWorld.cpp、P/SoftBody の反作用適用経路（開始時確定）、T/SoftBodyIntegratedStepSelfTests、Ledger接続テスト。 | 1.適用点/scale/clamp特定。2.両端の実測。3.多点/破棄/再試行。4.回帰。 | X-SB群。反作用式の修正は別承認。 |
| PSI07C | P/Coupling/GridThermalCoupling.h/.cpp、ConservativeGridTransfer の必要な観測点、Thermal/EM該当経路、T/ThermalWorldSelfTests、Ledger接続テスト。 | 1.熱/電力/実substep。2.成功stamp。3.外部reservoir・内部熱。4.Joule/保存転送照合。 | X-TH群。未観測仕事はNotEvaluated。 |
| PSI08 | P/Continuum/ContinuumConservation.h/.cpp、U/ContinuumConservationTests.cpp、scripts/test-windows-continuum.ps1。 | 1.M/P/K/U・静的反力仕様。2.独立計測関数。3.Newmark/静的非線形・未収束対照。4.既存CM/CA回帰。 | F01〜F09。World/既存解法変更なし。 |
| PSI09 | P/Continuum/ContinuumDynamicsParticipant.h/.cpp、P/PhysicsSimulationWorld.h/.cpp、Scene側owner/登録は開始票で確定、T/ContinuumRuntimeSelfTests、main.cpp。 | 1.所有/lifetime・stamp。2.候補state+commit。3.World opt-in。4.standalone同値・未収束/寿命。 | F10〜F15。線形動的・固定拘束のみ、既存SoftBody維持。 |
| PSI10A | U/ConservationNumericalTests.cpp（候補）、P/Numerical 内の必要な診断adapter、既存AMR/Transportテストとscript（開始票で確定）。 | 1.物理積分量の定義。2.閉/開/AMR/transfer。3.同条件CPU/GPU/非同期。4.独立残差と誤差。 | N01〜N10。GPU対応範囲以外未検証。 |
| PSI10B | U/PhysicsNumericalComparisonTests.cpp または既存benchmark拡張、既存 advanced-numerical/continuum script、比較報告。 | 1.A,b,境界,preconditionerと停止条件。2.独立解/残差。3.計算量・時間・メモリ計測。4.維持/adapter/共有採否。 | N11〜N15。solver置換は別承認。 |
| PSI11 | P/PhysicsSimulationWorld の診断公開境界、既存 Physics/Debug・Diagnostics の表示/Profiler adapter、T/PhysicsSimulationWorldSelfTestsと測定入口、結果記録。 | 1.各合格scopeの統合。2.長時間/失敗/重複。3.頻度と予算を測定。4.表示/回帰。 | I01〜I08。通常経路と診断経路の分離。 |
| PSI12 | docs/Physics/Roadmap/ImplementationProgress.md、Conservation/Audit/ConservationImplementationStatus.md、必要に応じ後続ADR・次計画。C++変更なし。 | 1.全PR/test evidenceとG01〜G13を追跡。2.Lタグ/未実施/対象外を明記。3.次の個別修正ゲート案。 | 旧監査を書き換えず、採用範囲の終了レビュー。 |

サブIDのPRは分離する。追加SelfTestのフラグ候補とケースIDは [試験仕様](PhysicsSubsystemIntegrationValidationPlan.md)。ログとベンチマーク値は既存のImplementationProgressまたは分野別ロードマップを正本として相互参照する。

## 9. 新規型/API の決定理由・停止条件

- 固定の型付き測定（double/ConservationVector3）を優先し、物理量名を文字列キーのみで処理する設計は避ける。既存 ConservedQuantityInfo と残差APIを使う。型を増やす場合の理由は「既存の値・比較契約では所有/世代/完全性を表現できない」こと。
- 抽象baseのvirtual dispatchと全Domain registryをCoreへ導入する代わりに、独立した値型と集計関数、各domain adapterを選ぶ。Worldは登録/観測順だけを管理。未使用の抽象化や大規模コード移動を禁止。
- Energyのcoverage、実適用通知、失敗状態、選択owner、非同期GPUの世代が確定できない場合、その量/経路を未評価とし、対象範囲を狭めるか再設計を要求する。成功値を捏造・暗黙fallbackしない。
- Solverの既存挙動変更、Mass/COMの既定変更、見つかった物理不具合の修正、Scene serialization/API破壊、実行順の変更、FEM接触、GPU実装拡大は今回の各指示票から独立した承認を必要とする。

## 10. 最初の作業開始票（PSI00・承認前）

**目的:** 基準コードと再現可能な試験、第一段階の確定仕様を作る。  
**対象:** docs/Physics/Architecture、Roadmap、関連Conservation設計・既存テストおよび build script の読み取り。C++変更なし。  
**試験:** [B00](PhysicsSubsystemIntegrationValidationPlan.md) に記載の Windows Debug/Release build、CC01・MP01〜03の4入口、関連回帰、独立数値suiteのベースライン。GPUは機材と範囲を記録。  
**完了:** 実行結果、対象SHA、scope/ownership/interval/energy coverageと失敗時の設計、有限な性能予算の決定手順、PSI01対象ファイル・合格条件が提示されること。Windows未利用なら実行できなかった理由と再実行条件を記録し、実行合格とはしない。  
**リスク:** 旧監査の条件と現行実装が異なる、テスト入口が構成別、固定step内部のpartial failure、CC01の既存契約との差。  
**停止:** ユーザーの開始承認前。PSI00の完了報告後はPSI01の承認を別途得る。
