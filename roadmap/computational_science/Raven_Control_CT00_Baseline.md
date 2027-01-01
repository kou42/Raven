# Raven Control — CT00 Baseline

2026-12-20 / 設計基準。
基準 master `255d2950c54e4bce312e54672fdcc7c31f0dd0a1`。
[Master Roadmap](Raven_Computational_Science_Roadmap.md) Phase 6、[Control Roadmap](Raven_Control_Roadmap.md) の CT00〜CT05 に適用する。以下は実装前の契約と試験の合格条件。実装結果は各マイルストーンの記録に追記する。

## 1. 対象とモデル

対象は World XZ の水平速度。最初に1軸の Kinematic 速度モデルを固定する。

| 記号 | 意味 | Character の単位 |
|---|---|---|
| v | 更新前の水平速度1成分、観測 y = v | m/s |
| r | 目標速度1成分 | m/s |
| e = r − y | 速度偏差 | m/s |
| u | 指令加速度1成分 | m/s² |
| d | テスト用の外乱加速度 | m/s² |
| h | サンプル時間 | s |
| z | 積分出力寄与 | m/s² |
| y_prev | 前回の有効観測値 | m/s |

連続参照は dv/dt = u + d。離散した対象は v[k+1] = v[k] + h(u[k] + d[k])。Character の位置実験には既存コードと同じ p[k+1] = p[k] + h v[k+1] を使う。h の可変性は各ステップごとに扱う。制御器の汎用 API は速度以外のスカラー量にも利用できるが、単位の整合は利用側の責務。

## 2. 離散制御則

設定のゲイン Kp、Ki、Kd は有限の非負値。Character 速度モデルでは Kp [1/s]、Ki [1/s²]、Kd [無次元]。出力上限・下限は有限値で lower ≤ 0 ≤ upper とする。CT01 では飽和なしの計算核を作り CT02 で最終出力契約を完成する。

有効な h > 0 について次の順序で処理する。

1. e = r − y。
2. P = Kp e。D = −Kd (y − y_prev)/h。最初のサンプルや Reset 後の D は 0。
3. z_trial = z + Ki h e（Ki = 0 のとき z_trial = 0）。
4. u_trial = P + z_trial + D。
5. CT02 では u_trial > upper かつ Ki e > 0、または u_trial < lower かつ Ki e < 0 の場合、積分更新を棄却し z_next = z とする。それ以外は z_next = z_trial。Ki = 0 では z_next = 0。
6. u_raw = P + z_next + D、u = clamp(u_raw, lower, upper)。wasSaturated は u_raw と u の差で判定。積分棄却は独立したフラグを返す。
7. 有限性を確認して状態を確定する。前回観測を更新し、出力と診断値を返す。

微分は測定値に対して差分を取り、目標値変更による derivative kick を避ける。差分による観測ノイズの増幅は認識する。フィルタは発展候補。積分寄与を出力単位で保持するので Ki による除算は不要。設定は状態に混在させず、変更時は利用側で Reset を行う。P/PI/PD/PID は使用しないゲインを厳密にゼロにして選択する。ゼロゲインの枝で不要な中間演算を行わない。

## 3. 公開 API 案

配置 Math/Control/PIDController.h/.inl、namespace Raven::math::control。テンプレート制約は float/double を受ける浮動小数点型とし、既存 Math の命名・include 方針に合わせる。

| 型・関数（名前案） | 契約 |
|---|---|
| PIDConfig<T> | Kp、Ki、Kd、OutputMin、OutputMax。既定値は全ゲイン0、上下限 ±numeric_limits<T>::max() |
| PIDState<T> | IntegralContribution、PreviousMeasurement、HasPreviousMeasurement。初期値は0、0、false |
| PIDStatus | Success、NoTimeAdvance、InvalidConfig、InvalidInput、InvalidState、NonFiniteResult、MissingMeasurement |
| PIDStepResult<T> | Status、Output、RawOutput、Proportional、Integral、Derivative、IsSaturated、IsIntegralHeld |
| StepPID(config, state, target, measurement, deltaTime) | const config と state の参照を受ける。成功時のみ state に commit、値で Result を返す |
| ResetPID(state) | 既定状態を代入。冪等 |

状態・設定・結果は値型、借用は呼出中だけ、ヒープ確保なし O(1)。状態を共有した並行更新は利用側で同期する。状態の独立コピーは同じ入力で決定的な結果を得られる。例外による通知を使用せず状態で失敗を表す。テンプレート定義は .inl とし、.h の末尾から include する。

CT02 の欠測入口は観測有無の明示値を StepPID に渡す（例えば optional<T> の overload）。入力欠落を数値のゼロに置き換えない。欠測時は state を維持し結果 Status=MissingMeasurement、Output=0。次の有効サンプルでは微分の前回観測が古い可能性があるため、利用側は欠測からの復帰前に ResetPID を呼ぶ。独立実験では欠測区間の入力を安全な 0 とする。欠測前後の状態保持とリセットを試験する。Character は CT03 の P 制御なので微分履歴は使用しない。

## 4. 異常入力・停止契約

- Config、状態、target/measurement、deltaTime の有限性を先に検証。ゲイン負値、上下限不正、負刻みを失敗とする。状態は HasPreviousMeasurement の真偽に応じた履歴の妥当性を確認する。
- h = 0 は NoTimeAdvance、出力と診断は0、状態変更なし。呼出側は対象の時刻を進めない。
- NaN、∞、演算途中の overflow は失敗。失敗結果の数値フィールドは0、IsSaturated/IsIntegralHeld は false。状態変更なし。呼出側は Status を確認してから結果を適用する。
- 有限だが極端な刻み・ゲインでも出力の有限性と原子的更新を検査する。一般対象の安定性はモデルとゲインに依存するため、全設定で収束する契約は設けない。
- 検証順は Config → State → target・h → 観測有無 → measurement → h=0 → 演算。入力不正を NoTimeAdvance で隠さない。
- finite チェックは有効な floating-point 設定で実行し、MSVC の /fp オプションを記録する。浮動小数点の完全一致は同じ型・構成・入力列に限定する。

## 5. Character Application の境界

### 5.1 既存のデータフロー

CharacterController.cpp L527〜627 では Config・h を検証し、Move を正規化、Sprint/Run/Walk の優先順で速度を求める。Override または Dash なら即時速度を採用、それ以外は World X,Z の各成分を MoveTowards で更新する。向き、鉛直速度、移動判定はその後に行われる。Animation/CharacterTrajectoryPredictor.cpp L90〜176 は同じ速度設定を使い、現在速度から未来時刻まで小刻みに積分する。ただし Dash は現在速度を予測区間で維持し、実際の衝突や未来入力を予測するモデルではない。

### 5.2 導入方式

- CharacterControllerConfig の末尾への追加候補は HorizontalVelocityMode（LegacyMoveTowards が既定、Proportional が選択値）、HorizontalVelocityGain = 8.0f [1/s]。既存の集成体初期化・シリアライズ・UI・Profile・Config コピーを CT03 前に検索し、必要な範囲を確定する。
- 共通の値入力を受ける Runtime 水平制御核は現在速度、目標速度、加速/減速率、h、mode、gain を引数とし、次の XZ 速度を名前付き結果で返す。Legacy は既存 MoveTowards と同じ演算順・float 精度を保持し、Proportional は軸ごとに PID の P のみを用いる。
- P モードの各軸について rate = hasMoveInput ? Acceleration : Deceleration。u = clamp(Kp(r−v), −rate, rate)。次速度は v + h u を目標方向の区間 [min(v,r), max(v,r)] に制限する。実効加速度は (次速度−v)/h。h=0 は速度維持。速度が目標を超えないことと加速度飽和の双方を保証する。実効出力制限は Character 側の離散運動の契約。
- 既存の成分単位制限を採用するため、斜め入力時のベクトル加速度ノルムは最大 √2 rate となり得る。球状制限への変更は別途扱う。
- CT03 は P のみのため履歴状態は各ステップで初期状態から計算可能。Controller が mode、gain、現在速度を所有し、Predictor はそれらを値で取得する。将来 PI/PD を採用する場合は PIDState の X/Z 各コピーを追加し、リセット境界を設計する。
- Override、Dash、デフォルトの即時速度、回転、Gravity、Jump、Capsule Cast、Ground Probe、Moving Platform、Ragdoll 回復は既存の判定経路を使用。Proportional の導入で入力無効化や部分的状態変更が発生する場合は成功前に新しい値を検証する。
- Predictor は Runtime と同じ核を使い、同じ時刻分割・初期状態・固定入力で自由空間を比較する。異なる刻み、衝突、移動床、Dash の終了時刻、未来入力などの差は予測誤差として明示する。Predictor の出力座標は既存 WorldToRootYawSpace のまま。

## 6. Verification — 固定 fixture と合格条件

比較の基本許容差は double |a−b| ≤ 1e−10 + 1e−9 max(|a|,|b|)、float は 2e−6 + 2e−5 max(|a|,|b|)。特記があるものは個別閾値を適用する。すべての比較前に有限性を検証する。fixture は決定的入力であり乱数を使わない。

### CT01 — 単体の recurrence

| 試験 | 入力 | 期待 |
|---|---|---|
| P | Kp=2、r=3、y=1、h=.1 | P=4、I=D=0 |
| PI | Kp=2、Ki=3、r=3、y=1、h=.1 を2回 | I=.6、1.2、出力4.6、5.2 |
| PD | Kp=2、Kd=.5、r=3、y=1→1.2、h=.1 | 初回 D=0、次 D=−1、u=2.6 |
| PID | Kp=2、Ki=3、Kd=.5、同じ2サンプル | 第2回 I=1.14、D=−1、u=3.74 |
| Setpoint jump | y 一定、r を1から10 | D=0 |
| Reset/zero h | 非初期 state | Reset は再現、zero h は状態・時刻を維持 |
| 異常 | gain/limits/state/input/h の NaN、Inf、負値（許可されない場合）、overflow | 非成功、全 state フィールド不変、結果0 |
| コピー | 独立コピーで同じ入力列 | 同一構成で結果と状態が一致 |

### CT02 — 飽和・閉ループ

| 試験 | 条件 | 合格 |
|---|---|---|
| 上下飽和 | limit ±2、Kp=4、Ki=2、r=±10、y=0、h=.1 を100回 | u=±2、積分=0、両フラグ true |
| 解除・積分復帰 | 初期 z=1.0、Kp=4、Ki=2、r=−.1、y=0、h=.1、limit ±2 | z=.98、u=.58、フラグ false |
| 飽和同方向/逆方向 | limit ±2、P=0（Kp=0）、z=3、Ki=1、h=.1、e=1 または−1 | 同方向は z=3 を保持、逆方向は z=2.9 へ減少、u=2 |
| P 離散解析 | Kp=4、r=1、v0=0、d=0、limit ±100、h=1/30,1/60,1/120、2s | v_n=1−(1−4h)^n に基本許容差内、単調、最終速度誤差≤4e−4 |
| P 連続参照 | 同上、t=.5s、v(t)=1−exp(−4t) | 120Hz誤差 < 60Hz誤差 < 30Hz誤差、30Hz誤差≤.025 |
| PI 外乱 | Kp=4、Ki=4、Kd=0、r=1、v0=0、d=−.5、limit ±100、h=1/60、10s | 最終 |v−1|≤1e−5、|u−.5|≤1e−5 |
| PD/PID 独立 recurrence | Kp=4、Ki=0/2、Kd=.05、r=1、v0=0、d=0、limit ±100、h=1/60、5s | テスト内の数式による別実装と基本許容差内、有限、最大 |v|≤1.5、終端 |v−1|≤.05 |
| 可変刻み | h=1/30,1/120 を交互に40組、P 条件 | v_n=1−∏(1−4h_k) と一致 |
| 欠測 | 有効2回→欠測3回→Reset→有効 | 欠測の状態維持、出力0、復帰初回 D=0 |
| 大刻み | Kp=4、h=.5、P 無飽和 | 解析式の符号反転を再現。収束条件外の例として記録。有限性と状態契約のみ必須 |

P の無飽和モデルでは誤差が e[k+1]=(1−Kp h)e[k]。漸近安定は 0<Kp h<2、単調収束は 0<Kp h≤1。これは指定の1軸モデル内の条件。PI/PID は指定ゲインと離散化による数値応答を検証する。

### CT03 — Character と Predictor

| 試験 | 固定条件・期待 |
|---|---|
| 基準挙動 | 旧モード、初期速度0、既定 Walk/Run/Sprint、停止、方向反転、斜め入力、Override、Dash、h=1/60。基準 SHA の自由空間速度・位置・Yaw 列を比較し、基本許容差内 |
| P 制御 | 既定 gain=8、rate=14/18、目標5.5、1.8、8、0、−5.5。30/60/120 Hz、各目標を3s保持。成分加速度≤rate+2e−4、目標超過≤2e−5、終端偏差≤.001 m/s |
| 刻み比較 | 同じステップ目標、初期速度0から2s、30/60/120 Hz。各時点の応答と整定時間・最大誤差を記録。終端速度間差≤.001 m/s |
| 休止 | h=0、Move=0、加速率0、目標反転を個別検証。h=0またはrate=0で速度保持。停止命令の減速率に従う |
| Predict | 自由空間、固定入力、同じ初期速度・Yaw・h、未来時刻 h,2h,10h,30h を比較。root yaw space に変換した位置各成分の絶対誤差≤1e−4 m。Forward 各成分≤2e−5。Runtime の state/config/transform が Predict 前後で不変 |
| 既存回帰 | 壁、段差、床、移動床、天井、ジャンプ、Dash、速度 Override、Ragdoll 回復、Motion Matching の既存試験を再実行。旧モードで既存判定が全通過 |
| 新モードの安全性 | 壁方向速度除去、移動床相対速度、Override 命令、Ragdoll 回復直後の有限性。従来の衝突試験の幾何許容差を用いて別実行 |
| 不正値 | 無効 mode、負 gain、非有限 gain、非有限 Move、非有限速度、負刻み。新モードの水平更新は失敗前の値を保持、エラーを伝播 |

旧モードの既存保存データを読み込んだ場合の既定モードと、Config の往復をテストする。保存対象であることが確認できなければその事実を記録する。

### CT04/CT05 — 統合と計測

1. ステップ応答の10–90%立ち上がり、±2% 整定時間、最大超過量、終端偏差、飽和サンプル数を、サンプル時刻と共に記録。ゼロ目標なら絶対帯域0.02 m/sとする。
2. 同一 CPU/compiler x64 Release、ウォームアップ1万回、10万 step を5回計測し中央値を ns/step で記録。出力を checksum に反映し、最適化による処理除去を防ぐ。PID および水平制御核の実行中の動的確保は0件。既存 Legacy の時間比を記録する。初回の時間結果に一律の性能改善率を要求しない。
3. MSVC x64 Debug/Release の単体・Character/Animation 関連テスト、変更された Foundation/Runtime と依存ターゲットをビルド。include 解析は CS0 の手順を再利用し ProjectReference と include を別々に確認する。
4. Editor/Demo を実行できる場合、P モードの歩行、走行、停止、斜め、急反転、Dash、壁、移動床を確認。実行できない場合は静的・SelfTest の結果と区別し未検証と記録する。
5. 詳細ログは保存し、結果、コマンド、固定 SHA、実行条件、失敗理由、未実行事項を本 Roadmap のマイルストーン記録に残す。

## 7. 制約・リスク

- Kinematic 速度モデルの実験は動力学 Joint の安定性を保証しない。質量・慣性・トルクを持つ対象は CTA05 にて別契約を定義する。
- 微分のノイズ、ゲイン変更時の transient、欠測からの復帰、非有限演算は明示的に扱う。
- Character の速度と衝突後の補正、予測モデルとの差を区別する。PI/PID を Character に適用する場合は、壁などで観測が飽和したときの積分対策と状態リセットを再設計する。
- Config の保存・反映経路、特定 Demo だけの運用・実機確認は CT03 開始前に再照合する。
- CT00 は文書レビューで完了。製品コンパイル・数値応答・性能は未検証。CT01〜CT05 の実装、各マイルストーンの追加範囲、Advanced Candidates は個別承認を得て進める。
