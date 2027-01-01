# Raven Control — CTA00 Baseline

2026-12-20 / Advanced Control 設計。基準 master `7d670df23089111e5d05f23e2f7818f75aa6a667`（PR #569 マージ後）。ユーザーは CTA00 の文書作成と PR を承認した。CTA01〜CTA07 の製品コードは各マイルストーンの開始承認後に実装する。
[Master Roadmap](Raven_Computational_Science_Roadmap.md)、[Control Roadmap](Raven_Control_Roadmap.md)、[CT00 Baseline](Raven_Control_CT00_Baseline.md)、[Phase 3](Raven_Large_Scale_Optimization_Roadmap.md) を参照。本書は CTA01〜CTA07 の追加契約と事前判定条件。CT00〜CT05 の既存契約は引き続き適用する。

## 1. 共通設計・既存資産

Root/Root/Raven/ からの相対パスで記載する。

| 既存資産 | 採用方法・既知の制約 |
|---|---|
| Math/Control/PIDController.h/.inl | P/PI/PD/PID、原子的状態更新、飽和・欠測。CTA02 の比較対象。既存 API を維持 |
| Math/Numerical/LinearAlgebra/DenseMatrix.h | DenseMatrixRect<T,R,C> は行優先の固定サイズ std::array、DenseVector、DenseMultiply、DenseTranspose、Norm1、LUDecompose/LUSolve、Cholesky/CholeskySolve。Cholesky は完全一致の対称性を要求するため積から作った行列は検証後に対称化 |
| 同 DenseSVD.h | SingularValueDecompose は Rows >= Cols、転置で広い行列に対応。Rank が利用可能だが SVD の収束状態・数値ランクの閾値を別々に扱う |
| 同 DenseEigen.h | JacobiEigenvalue は実対称行列用、PowerIteration は優勢固有対のみ。一般非対称の全固有値を提供しない。CTA01 は離散 Lyapunov 証明を用いる |
| Math/Numerical/ODE/ExplicitODE.h | ExplicitEulerStep、RK4Step。離散モデルの独立参照や刻み比較に使う |
| Math/AutomaticDifferentiation/AutoDifferentiation.h | AutoJacobian、AutoHessian、AutoHessianVectorProduct。Dual/HyperDual 対応対象に限定して CTA06 の導関数参照 |
| Math/Numerical/Optimization | DynamicObjective、LargeScaleOptimizationStatus、NewtonCG、TrustRegionNewtonCG、DynamicLbfgs。目的値・真の勾配・評価失敗・最後に受理した点の契約を再利用。既存の無制約求解は硬い入力制約の一般 QP API として使用しない |
| Math/Lie/Rotation.h、Math/Rotation/QuaternionOperations.h | SO3Exp/Log、QuaternionExp/Log、DecomposeSwingTwist。主値のノルム ≤π、q と −q の短い弧・半回転代表の規約を利用 |
| Math/Random/RandomEngine.h、RandomDistribution.h | PCG32 系と分布。CTA03 の固定シード実験で使用。異なる compiler/backend での浮動小数点完全一致は要求しない |
| Physics/Ragdoll/RagdollConstraintSolver、RagdollRuntime、RagdollPhysicsBridge | 現在の拘束は PBD に近い位置・角度 Projection。Bridge は Bone→Entity の対応を所有し、Physics Step 後に同期。モーターは Step 前の Dynamics 入力として追加 |
| Physics/PhysicsWorld.h、PhysicsWorldControl.cpp、RigidBodyDynamics.h | AddTorque は次の Step まで蓄積する World torque。Orientation 更新の角速度は World、ComputeWorldInverseInertia 等を再利用 |
| Gltf/SkinnedRagdollRuntime.cpp | 既存の SyncPhysicsToRagdoll→SolveConstraints→SyncRagdollToPhysics→Pose への反映。具体的な Step 呼出元・固定サブステップは CTA05 前に再検索 |

新規テンプレートは原則 `.h + .inl`。Math/Control は Raven.Foundation、Physics/Ragdoll のモーターは Raven.Runtime。製品の型・API 名は以下を候補とし、CTA01〜07 開始時に既存型との整合を再確認する。既存 PID の Result/Status を横断的な共通型へ置換しない。制御器の設計・状態・Workspace を分離し、呼出中の借用のみ。状態更新は成功時 commit、最適化は最後に受理した有限かつ実行可能な解を保持し、収束済みフラグと分離する。非有限、負の刻み、次元違反、特異、非正定値、反復上限、評価失敗を識別する。
固定次元 N,M,P ≥1、初期の設計・解析 fixture は N≤8、M/P≤4。倍精度を設計計算の基準とし、float は実行時の小次元と精度確認に利用する。Horizon は実行時 1≤H≤256 の範囲を候補とし、必要容量の overflow と予約失敗を処理する。制御・最適化の hot path は予約済み workspace を再利用し、再入性は独立 workspace/state 単位。
比較は double |a−b|≤1e−10+1e−9 max(|a|,|b|)、float ≤2e−6+2e−5 max(|a|,|b|)。行列の相対 Frobenius 残差は max(1,‖参照‖F) で正規化。各判定のより具体的な閾値は以下に定める。全結果の有限性を確認し、失敗判定を収束判定で覆わない。

## 2. CTA01 — State Space / 離散化 / 安定性

### 2.1 公開 API と数値契約

StateSpaceModel<T,N,M,P>（A:N×N、B:N×M、C:P×N、D:P×M）を ContinuousStateSpace / DiscreteStateSpace の型または明示的なタグで区別。状態・入力・観測は列ベクトル。時刻単位は秒。連続 x'=Ax+Bu、y=Cx+Du、離散 x[k+1]=Ad x[k]+Bd u[k]、y[k]=C x[k]+D u[k]（更新前状態）。入力は各サンプル区間で一定。EvalDerivative / StepState / Observe / DiscretizeEuler / DiscretizeZOH。
h=0 は Ad=I、Bd=0、C/D はそのまま。負・非有限 h は失敗。離散モデルを再離散化しない。

ZOH は M0=h[[A,B],[0,0]] の exp の上左・上右ブロックを取得する。A の逆行列を使わないため積分器・特異 A に適用できる。初期は固定次元の行列指数、scaling and squaring。‖M0‖1≤1/2 まで2のべきで縮小し Taylor 項を前項×M/k として更新、項ノルムと和ノルムの比 ≤ 8ε を収束条件にし、縮小64回・級数128項を上限。有限性を全段で確認し、到達不能・overflow は失敗。ここでの行列指数は StateSpace 内の必要範囲だけを担当する（汎用特殊関数への昇格は別途判断）。行列 A の非正規性・大きい h での誤差を実験する。縮小反復上限と項条件は事前固定し、誤差が合格条件を超えた場合は方式を見直す。

可制御行列 [B,AB,…,A^(N−1)B]、可観測行列 [C;CA;…;CA^(N−1)]。SVD で σmax と採用ランクを返し、閾値 τ= max(Rows,Cols) ε σmax（ユーザー任意の非負絶対閾値も許容）。分解非収束は判定不能。フルランク条件は安定化可能性・検出可能性より強い条件なので、LQR/Kalman の一般の存在条件と混同しない。物理単位の異なる状態には入力側で scaling を定義。

離散安定性は Aᵀ P A − P = −I を vec の線形系（N²未知数、行優先の添字を明示）にして既存 LU で解く。P を対称化し、残差 ≤1e−8（double）、≤1e−3（float）、Cholesky(P) 成功かつ P−Aᵀ P A が SPD なら安定証明。残差不合格・特異・悪条件は Indeterminate。十分な精度で非正定値解と確認できた場合だけ NotSchurStable とする（ゼロ近傍は判定不能）。対称固有値で P の負固有値を確認する。固有値が単位円上のケースは一般固有値推定を行わず Indeterminate としてよい。この判定は連続系の Hurwitz 判定に流用しない。

### 2.2 固定 fixture

| ケース | 入力・参照 | 判定 |
|---|---|---|
| スカラー decay | A=−2,B=1,h=.1、Ad=exp(−.2), Bd=(1−exp(−.2))/2 | 基本許容差 |
| 2重積分 | A=[[0,1],[0,0]], B=[0,1]ᵀ, C=[1,0], D=0、h=.1 | Ad=[[1,.1],[0,1]], Bd=[.005,.1]ᵀ。h=0 も検証 |
| 回転行列 | A=[[0,−2],[2,0]], B=0, h=.1 | sin/cos の回転、AdᵀAd=I |
| 非正規 | A=[[-1,10],[0,−1]], B=0, h=.5 | exp(−.5)[[1,5],[0,1]] |
| 分割整合 | 二重積分および回転で h=.1,.2 | Ad(.2)=Ad(.1)²、Bd(.2)=(I+Ad(.1))Bd(.1) |
| Euler | decay、h=.1,.05,.025、共通終端 t=1 | 連続解との差の比が概ね1次（1.7〜2.3） |
| ランク | 二重積分、B=0、C=[0,1] | rank 2、0、1 の各判定 |
| 安定証明 | A=diag(.5,.8)、非正規 [[.8,2],[0,.8]] | Lyapunov 残差と SPD、安定 |
| 不安定/境界 | diag(1.1,.5)、diag(1,.5) | 非安定確認、境界は判定不能 |
| 不正・破綻 | h<0,NaN、非有限行列、exp(大きな正値) | 失敗と状態不変 |

## 3. CTA02 — Discrete LQR

### 3.1 API・解法

FiniteHorizonLQR / InfiniteHorizonLQR / EvaluateLQRFeedback。離散 x[k+1]=A x[k]+B u[k]。基準は原点、非ゼロの平衡点 (x*,u*) では偏差 x−x* と u=u*−K(x−x*) を利用側が明示。Q,Qf は対称 PSD、R は対称 SPD。数値的非対称入力は Frobenius 相対差が基本許容差内の場合だけ対称化。PSD は既存対称 Jacobi 固有値で閾値以上（λmin≥−10ε max(1,‖Q‖1)）を検査し、固有値を勝手に切り上げない。
有限時間は P_H=Qf、k=H−1..0、
S=R+BᵀP_next B、K=S⁻¹BᵀP_next A、
P=Q+AᵀP_next A−AᵀP_next B K。
S の逆行列を明示せず CholeskySolve を右辺ごとに使う。対称化・有限性・残差を検証。結果は時刻ごとのゲインと P。有限 horizon は不安定モデルでも有限ステップで定義できる場合がある。
無限時間は P0=Q、同じ Riccati 写像で反復。変化量の相対ノルム ≤1e−10（float 1e−5）と DARE 真残差 ≤1e−8（float 1e−3）、閉ループ A−BK が CTA01 で安定証明されることを成功条件とする。上限10000回（設定可、0は不正）。変化量だけで収束認定しない。可安定化・可検出性の一般判定を実装済みとはみなさず、非フルランクでも解・証明が成立する場合は結果で判定する。反復上限時の P は設計済みゲイン扱いしない。

### 3.2 固定 fixture

| ケース | 入力・参照 | 判定 |
|---|---|---|
| スカラー DARE | A=B=Q=R=1。P=(1+√5)/2、K=P/(1+P) | 基本許容差、閉ループ 1/(1+P) |
| 有限 H=1 | A=B=Q=R=Qf=1、x0=2 | K=.5、u=−1、P=1.5、J=6 |
| 有限 H=10 | 二重積分 h=.1、Q=diag(4,1)、R=.5、Qf=diag(10,2)、x0=[1,0] | 凝縮した制御入力列の直接 Cholesky 求解と全入力・費用が相対1e−8以内 |
| 無限 | 同 Q/R、x0=[1,0]、20s | DARE 残差、安定証明、最終 ‖x‖₂≤1e−5、非負コスト |
| 不可安定化 | A=1.1,B=0,Q=1,R=1 | 成功を返さない |
| 安定な非可制御 | A=.5,B=0,Q=1,R=1 | P=4/3、K=0、成功 |
| 非正定値/不正 | R=0/負、非対称 Q、非有限入力、上限1 | 明示的な失敗または非収束 |

Application は同一二重積分の x0=[1,0]、h=.1、20s、P/PD/LQR 比較（例えば u=−4p−2v の PD を事前固定）。J、終端誤差、峰値入力を記録し、Q/R に対応する LQR の最適性を無拘束の直接参照で確認。P の一般安定性や飽和後の LQR 最適性は保証しない。

## 4. CTA03 — Linear Kalman Filter

### 4.1 公開契約

KalmanModel（Ad,Bd,C,D,Q,R）、KalmanState（推定 x、共分散 P）、PredictKalman / CorrectKalman。Q,P は PSD、R は SPD。時刻 k の入力 u で x^- = A x+B u、P^- = A P Aᵀ+Q。その後時刻 k+1 の観測 y と観測式に対応する input を明示して innovation ν=y−C x^-−D u_obs を作る。S=C P^- Cᵀ+R、K=P^- Cᵀ S⁻¹（CholeskySolve）、x^+=x^-+Kν。Joseph 形式 P^+=(I−KC)P^-(I−KC)ᵀ+K R Kᵀ。R と S の SPD、P の対称・PSD を検証し、有限性を確認して commit する。対称化は丸め誤差の抑制。PSD でない入力・出力を clamp して回復する仕様は設けない。
Predict と Correct は個別に原子的。欠測は optional 観測のない場合に Correct を実行しないか MissingMeasurement を返し、直前の予測を保持する。部分観測・非同期観測・EKF/UKF は別途。観測の外れ値ゲートは初期必須にしない。Innovation、S、NIS（νᵀS⁻¹ν）を診断用に返す。観測必須の時間契約を利用側が所有。

### 4.2 固定 fixture

| ケース | 入力・参照 | 判定 |
|---|---|---|
| スカラー | x=0,P=1,A=C=1,Q=.25,R=.5,u=0,y=1 | P^-=1.25、K=5/7、x^+=5/7、P^+=5/14 |
| 位置観測二重積分 | h=.1、Ad/Bd は CTA01、C=[1,0],D=0。真の初期 [0,1]、推定 [0,0]、P0=I、Q=diag(1e−4,1e−3),R=.04、u=0 | 200 step、Pcg32(seed=20261220, stream=42) から既存の正規分布関数で全200サンプルの観測雑音 σ=.2 を事前生成し、欠測でも RNG 列を消費順から外さない。観測通過時の位置 RMSE が生観測より小、全状態有限 |
| 欠測 | 上記の k=51〜60 は全観測欠測 | 予測を10回進め、補正なし、P と再開後の innovation が有限。生観測との RMSE 比較は同じ観測インデックスで実施 |
| 速度検証 | 同モデル k≥50 | 速度 RMSE を記録し、≤.5 m/s。位置・速度は別単位で評価 |
| PSD | 全予測・補正 step | 対称誤差≤基本許容差、最小固有値≥−10ε max(1,‖P‖1) |
| 失敗 | 不正 R/P/Q、NaN 観測、overflow、S 求解失敗 | 直前の状態・共分散保持 |
| 恒等退化 | C=0,R>0、P=0,Q=0 | K=0、状態・P の期待値 |

欠測/雑音のない解析参照を優先し、RNG の完全一致は同じ既存 RNG・compiler 設定・入力で評価する。状態空間制御から独立した推定器として導入し、Character や Network に依存しない。

## 5. CTA04 — SO(3) 姿勢制御

OrientationControllerConfig<T>（Kp,Kd、MaximumTorque）、OrientationControlResult<T>（Status、ErrorWorld、RawTorqueWorld、AppliedTorqueWorld、IsSaturated）。姿勢 q は Body→World、角速度は World [rad/s]。q と q_target は有限で非零、正規化可能なことを検証。q_err=q_target * conjugate(q_current) を正規化して既存 SO3Log に渡す。e=Log(q_err) は全角 [rad]。入力の積順と能動回転の convention を Math quaternion の既存テストと照合する。tau_raw=Kp e+Kd(ω_target−ω_current)、Kp [N·m/rad], Kd [N·m·s/rad]。ゲイン有限非負、限界 0 以上。ノルムによる一様縮小で ||tau||≤MaximumTorque、0 は駆動なし。安定したノルムを用い finite チェック。正規化できない入力、非有限演算は失敗結果。状態の保持は不要。Body frame の caller は既存 Quaternion 回転で World/Bodies の角速度・トルクを明示変換。単純な PD torque は inertia の異なる軸を一様に加速させる仕様を持たない。

| fixture | 参照 | 判定 |
|---|---|---|
| 恒等・同向き | q_target=q、ω同値 | 誤差、トルク0 |
| 正の Z 90° | q=I、q_target=SO3Exp([0,0,π/2])、Kp=2,Kd=0 | e_z=π/2、tau_z=π |
| 符号 | q と −q、および目標の両符号 | 同じ回転誤差・トルク（半回転は既存主値代表） |
| 半回転 | θ=π−1e−6、π、π+1e−6、任意正規軸 | ‖e‖≤π+許容差、Exp(e) と目標が同じ回転、境界で連続ベクトルを要求しない |
| frame | 固定回転 S を現在/目標/角速度に前乗算 | 180度以外で e/tau が S で回転した参照と一致 |
| damping | e=0、ω=[1,2,0]、ω_target=0、Kd=2 | raw tau=[−2,−4,0] |
| 飽和 | 上記、limit=1 と0 | ノルム≤1、向き保存、0 |
| 動的参照 | I=1 の1軸、Kp=16,Kd=8、θ0=.5、ω0=0、目標0、h=1/240、3s | RK4 独立参照、終端 |θ|≤.001 rad、|ω|≤.004 rad/s、有限性、無駆動で注入エネルギーなし |
| 異常 | ゼロ/NaN quaternion、負 gain、Inf 角速度、負 limit | 明示失敗 |

回転の力学的安定性の主張は指定慣性・積分・ゲイン・刻みの fixture に限定する。実際の Joint の慣性と投影の効果は CTA05 で検証する。

## 6. CTA05 — Ragdoll Joint Motor

### 6.1 責務・実行順

新規 Physics/Ragdoll/RagdollJointMotor.h/.cpp（非テンプレート）。既存 Constraint の基準相対姿勢、Joint 限界、Bridge の Bone→Entity を再利用。RagdollJointMotorSettings（Enabled は false が既定、Kp,Kd,MaxTorque）、JointMotorTarget（親ローカルの子姿勢・親空間の相対角速度）、JointMotorResult（適用有無、誤差、トルク、飽和、失敗）。設定は Gameplay/Runtime が所有し、Animation Pose は一時的な目標の同期コピー、Bridge は Entity binding の所有を維持。恒久的な非所有 pointer の保持を増やさない。

親 q_p、子 q_c は Body→World、q_rel=conj(q_p)*q_c。目標 q_rel* は既存 ReferenceRelativeRotation と限界の契約（Swing/Twist の軸をどちらの frame で表すか）に従い、CTA05 の着手前に現在の SolveAngularConstraint と照合して最終確定。目標が範囲外なら制限内へ射影し、実際の目標と制限フラグを返す。角速度差は World の ω_c−ω_p、親ローカル目標 ω_rel* を q_p で World に回転。親ローカル誤差 SO3Log(q_rel* conj(q_rel)) を World に変換し CTA04 の torque を評価。子 +tau、親 −tau。固定親は反作用を拘束が支える。動的親子の慣性は既存 Physics の逆慣性を利用して応答を評価し、初期ゲインは明示設定。基準値からの自動ゲイン調整は1自由度の有効慣性 I_eff=1/(nᵀ(I_p⁻¹+I_c⁻¹)n) の照合までを対象とし、一般の coupled articulation の制御を別途扱う。

各 Physics 固定 step 前に最新 Body 状態・目標で計算し、AddTorque を1回ずつ蓄積、Step が消費。レンダーフレームを基準として重複加算しない。Step 後は既存 Bridge の同期、Constraint Projection、再同期、SkeletonPose。Motor 内で Orientation を直接書き換えない。全対象の Entity 生存・Body type・finite・目標・トルクを検証してから適用し、失敗 Joint の親子に片側だけ適用しない。既存 AddTorque は void であり、Dynamic/InverseMass と ShapeCenter/CenterOfMassBlocked の有効性により積算を黙って見送る経路がある（PhysicsWorldControl.cpp:46〜65）。両側の適用条件を事前に照合し、既存判定の再利用または同一契約のペア適用入口が必要なら CTA05 開始時に対象として明示する。累積 torque の加算後の有限性も確認する。Static/Kinematic 側は反作用を積分しないこと、動的 Body の状態と Collider の取得順・Scene destruction を着手前に確認。Projection が角運動量に与える影響と制御トルク対の相殺を別々に計測する。

Application は CPU の単一 Body、2 Body 1 Joint、3 Body 2 Joint の固定 fixture。最後に SkinnedRagdollRuntime から Animation の目標相対姿勢を受け取る opt-in パスを作る。実際の固定 Step 呼出箇所を検索して配置を確定する。RagdollDefinition、Constraint Solver、PhysicsWorld の既存 API、既定動作、Asset serialization との互換性を保つ。

### 6.2 検証条件

| ケース | 固定条件・判定 |
|---|---|
| 単体 | 単位慣性1軸の CTA04 fixture。Runtime の実際の inertia・減衰をログし、重力/衝突なしで30/60/120/240Hzを比較。120/240Hz、3sで角誤差≤.01 rad、角速度≤.05 rad/s |
| 親子 | 親固定、子の初期相対角0.5 rad、目標0、Kp=16 I_eff、Kd=8 I_eff、トルク上限=20 I_eff、h=1/120、3s、重力なし。相対角誤差≤.02 rad、anchor 誤差≤.02 m |
| 相対トルク | 両動的、外力・衝突なし、同一モーター1回前の計算 | 子・親の World torque 和の各成分≤1e−5 N·m（Projection の角運動量は別計測） |
| Joint limits | twist目標 .8 rad、許容±.5 rad。範囲内の実効目標、飽和 ≤設定上限+基本許容差。制限超過≤.03 rad（積分・Projection後） |
| チェーン | 3Body2Joint、目標0→.2rad の順次変更、h=1/120、3s、固定 anchor・重力なし | 全状態有限、各 anchor 誤差≤.03m、各角誤差≤.05rad |
| 無効化/Lifetime | 有効→無効、Entity破棄予約・再生成、未バインド、dynamic→kinematic、非有限 target | 無効時トルク追加なし、失敗時片側適用なし、既存 Ragdoll 回帰全通過 |
| Animation | 2/3Boneの合成 Pose、時間固定の目標列 | 相対姿勢・骨順・frame・状態更新の照合。既存 SkinnedRagdollRuntime の同期入口を経由 |

実際の capsule の質量・慣性は固定 fixture に記録し、I_eff の算出値を設定に明示。30/60Hz に同じ安定性閾値を強制せず、軌道・誤差と失敗の有無を記録する。安定性を立証できない範囲で自動的に motor gain を変更しない。緩和・方式変更が必要なら原因と範囲を提示して再承認を得る。人型Assetの見た目・接触を含む Active Ragdoll 調整は実機確認として切り分ける。

## 7. CTA06 — iLQR / DDP

### 7.1 API・アルゴリズム

TrajectoryOptimizationModel<T,N,M> 相当の concept（離散 f(x,u)、stage cost l(x,u)、terminal cost φ(x)、導関数評価が成功したか）、TrajectoryOptimizationOptions（H、最大外側反復100、正則化初期1e−6、増減率10、下限1e−12、上限1e6、line search 係数 1,1/2,…,1/128、勾配許容値1e−6 double）、TrajectoryOptimizationWorkspace（H+1 state、H control、local derivatives、k/K、2組の軌道）、TrajectoryOptimizationResult（状態、最後の受理コスト、勾配ノルム、反復/評価回数、λ、失敗理由）。H≤256、初期軌道は x0 と入力列を rollout して作る。x/u の alias を許容しない。関数の借用は Solve 中のみ。まず固定状態・入力次元、可変 Horizon。入力拘束は CTA07 で実装するため CTA06 は無制約。

後退 pass の価値近似 V_x,V_xx を終端 φ の勾配・Hessian から初期化。Q_x=l_x+f_xᵀV_x'、Q_u=l_u+f_uᵀV_x'、Q_xx=l_xx+f_xᵀV_xx'f_x、Q_uu=l_uu+f_uᵀV_xx'f_u、Q_ux=l_ux+f_uᵀV_xx'f_x。iLQR はこの一次 dynamics 近似を用いる。DDP は各 f_i の Hessian を V_x'[i] で縮約して Q_xx/Q_ux/Q_uu に追加する。既存 AutoJacobian / AutoHessian を利用できる型について独立参照を作成し、利用側が解析導関数も指定可能とする。
K=−(Q_uu+λI)⁻¹Q_ux、k=−(Q_uu+λI)⁻¹Q_u。Cholesky で解く（不成功なら λ を増加して backward pass を再試行）。V_x/V_xx は選択された k/K を用いて正則化前の局所二次 Q に代入し、対称化する。forward rollout の u_new=u_old+α k+K(x_new−x_old)。実際の有限な目的値が減少し、予測減少に対する比が 1e−4 以上の場合に受理。予測減少が非正なら受理しない。受理時 λ を減少、棄却時は増加して制限内で再試行。受理前の軌道を上書きしない。勾配は adjoint による真の制御入力列勾配を別計算し、||grad||∞≤1e−6 を Converged とする。評価失敗、非有限、正則化上限、反復上限等の status と最後の受理点を返す。正則化や差分で費用/勾配の未検証解を成功扱いしない。

### 7.2 固定 fixture

| ケース | 固定条件 | 判定 |
|---|---|---|
| 線形二重積分 | CTA02 の H=10, x0=[1,0]、Q/R/Qf と同じ（cost 全項に1/2を付けて導関数の規約を統一）、初期u=0 | iLQR/DDP と有限 LQR の各入力・コスト相対1e−7、||grad||∞≤1e−6 |
| 導関数 | スカラー pendulum 下記、θ=.7,ω=−.2,u=.3,h=.05 | 解析式と AD（double 基本許容差）、中心差分 h_fd=1e−5 の Jacobian 相対1e−6、二階微分は勾配差分相対1e−5 |
| 非線形局所 | 離散 pendulum, x0=[.5,0], 目標0、h=.05,H=80、Q=diag(10,1),R=.1,Qf=diag(50,5)、初期 u=0 | 受理コスト非増加、J_final < J_initial、||grad||∞≤1e−6。終端 |θ|≤.05、|ω|≤.1 を Application 合格条件 |
| Swing-up | x0=[0,0]、目標[π,0]、h=.05,H=120、同 Q/R/Qf。角度 unwrapped、初期 seed は下記 | 初期 seed の有限性と到達、受理コスト非増加、||grad||∞≤1e−6。終端 |θ−π|≤.15、|ω|≤.3、制御入力最大値を記録。局所解の大域最適性は要求しない |
| 不定値 | 小さい非凸 stage（例 −u²+u⁴）と初期u=.2 | λ による SPD 回復・目的値非増加、失敗時最後の有限軌道 |
| 失敗注入 | 無効 H、非有限初期入力、rollout/導関数 callback failure、反復上限1 | 状態変更契約、有限受理解と非収束の区別 |

Pendulum は単位慣性の下向きゼロとし f=[θ+hω, ω+h(−9.81 sinθ−.1ω+u)]、入力は N·m。Swing-up では長さ H+1 の角度列を θ_k=π(3s²−2s³)（s=k/H）で生成し、θ_0=θ_1=0 と θ_{H−1}=θ_H=π に明示修正する。ω_k=(θ_{k+1}−θ_k)/h (k<H)、ω_H=0。u_k=(ω_{k+1}−ω_k)/h+9.81 sinθ_k+.1ω_k。離散式で到達可能な seed を作るためであり、入力制限はない。この seed の費用と最適化後の費用・制御量を比較。iLQR/DDP の反復数と費用に一律の優劣を要求しない。
Physics の Scene や入力デバイスに依存せず、この非線形モデルと有限次元の数値試験で検証する。汎用 nonlinear constraints と複数 shooting は後続。

## 8. CTA07 — Linear MPC

### 8.1 API・制約・求解方式

LinearMPCProblem<T,N,M>（Ad,Bd,Q,R,Qf、reference x*,u*、horizon、成分別 uMin/uMax）、LinearMPCWorkspace（制御列、rollout、勾配、試行点、warm state、必要なら固定 Hessian）、LinearMPCResult（Status、Cost、ProjectedGradientNorm、ConstraintViolation、Iterations、IsFeasible、FirstControl、予測列を参照する契約）。
初期は時不変離散モデル、平衡参照、入力の箱制約のみを採用。Q/Qf PSD、R SPD（CTA02 の検査）、各 uMin≤uMax は有限。状態・出力の硬い拘束、general QP、nonlinear MPC、Kalman 統合は需要に応じて別スコープ。
x[k+1]=Ad x[k]+Bd u[k]、J=1/2 Σ((x−x*)ᵀQ(x−x*)+(u−u*)ᵀR(u−u*))+1/2(x_H−x*)ᵀQf(x_H−x*)。u列を U とし、凝縮二次 J(U)=1/2 UᵀHU+gᵀU+c、H は R SPD により SPD。明示 H を組み立てる小 horizon 版を独立参照とし、製品版は rollout+costate（λ_H=Qf(x_H−x*)、g_k=R(u_k−u*)+Bᵀλ_{k+1}、λ_k=Q(x_k−x*)+Aᵀλ_{k+1}）で目的と勾配を評価して O(H) の軌道メモリに抑える。
Projected gradient: U_next=Π_box(U−α g)。α=1 を初期候補（問題の単位と scaling を明示）、backtracking 率1/2、上限32、J_next≤J+1e−4 gᵀ(U_next−U) を受理条件、単調に減少する解を保持。KKT は固定参照 α_ref=1 による ||U−Π_box(U−g)||∞≤1e−6（double、float 1e−4）と最大制約違反≤基本許容差で Converged。停止に使う残差は実際の step size に依存しない。H≤256、最大外側反復1000、0回は不正。
Warm start は前の受理済み実行可能解を1step左へずらし、末尾は直前末尾または u* を射影。最初の制御のみ適用し、次の実測状態で再求解。設計変更（A,B,Q,R,h,H,bounds）で workspace/warm start を再初期化。初期制御を u* の射影で用意。反復上限なら最後の finite/feasible U を SuboptimalFeasible として区別し、利用側が採用可否を判断。評価失敗/非有限入力では新しい制御器状態を commit せず、結果の first control を成功扱いしない。Application の fallback は入力範囲内への射影を検証した u* または直前の有限入力（最新 bounds で射影）を返す。モデルの状態・出力の安全性はこの入力制約だけから保証しない。

### 8.2 固定 fixture

| ケース | 入力・参照 | 判定 |
|---|---|---|
| H=1 スカラー | A=B=Q=R=Qf=1,x0=2,ref=0 | 無拘束 u=−1。bounds=±.5 なら u=−.5、KKT 残差≤1e−6 |
| 無拘束 | CTA02 二重積分 H=10、x0=[1,0],bounds=±100 | 有限 LQR の入力列と費用、相対1e−5、KKT≤1e−6 |
| 小規模拘束 | スカラー A=B=1,Q=R=1,Qf=2,H=3,x0=2,bounds=±.5 | 全3^3 active-set候補（下限/自由/上限）の直接求解・可行/KKT 検証で得る独立最小費用との差≤1e−6、全 input 箱内 |
| 実時間追従 | 二重積分 h=.1,H=20,Q=diag(4,1),R=.5,Qf=diag(10,2),x0=[2,0],bounds=±1、200 step | 毎回 finite/feasible、|終端位置|≤.05、|終端速度|≤.05、入力違反0（許容差内）、制御費用と solve 時間を測定 |
| Warm start | 冷始動と上記閉ループ同じ状態の再求解 | 最終費用・残差一致（両方収束時）、反復数と壁時間比較。常に速いことは要求しない |
| 制約変更 | 途中 bounds を±.2 に狭め、H を変更 | 初期化または再射影、有限・新 bounds 内、古い workspace 参照なし |
| 異常/上限 | 不正 R/bounds、非有限 x、反復上限1、line search 失敗 | Status を確認、最後の可行解を区別、fallback の合法入力、未受理 warm state を破棄 |

比較は同じ積分・入力制限の P/PD、無拘束 LQR の入力飽和版、MPC（すべて同じ x0 と目的）で行う。飽和後 LQR の最適性を主張しない。Releaseで H=10,20,40、state 2,input 1 を各100 warm solves×5、時間の中央値/p95/最大、反復数、KKT・費用、割当数を記録する。初期用途の目標時間予算 16.67ms/step（60Hz）に対する割合を報告。測定対象 CPU 以外の実時間保証や無条件の達成判定は行わない。計測時の h=.1 はモデル刻みであり solve 時間予算とは別。

## 9. Build / Verification / Completion

- CTA01〜04、06、07 の Math 実装は `scripts/test-windows-control.ps1 -Configuration Debug/Release` を延長。各専用 Root/Tests の数値 fixture は Release で有効な明示失敗判定を使用する。既存の Math/PID/CharacterVelocityControlTests を再実行する。
- CTA05 は Root.exe の headless self-test を追加し、Debug の既存 CharacterCapsule、MovingPlatform、RagdollRecovery、CharacterLocomotion、BlendTree、PhysicsCollision 等と新規 motor fixture を実施。実際の Animation 目標を受け取る入口は Debug/Release で明示テスト。対話 Demo・GPU 実機は実行可否と結果を記録。
- 各 milestone で変更された Foundation/Runtime と依存先を MSVC x64 Debug/Release にて incremental build。新規 Raven ファイルは Items.props と vcxproj.filters、structure.txt に同一差分で登録。独立ヘッダーが単独で compile できることも確認。
- `scripts/audit-cs0-includes.py --commit <SHA>` を再実行。Math/Foundation→Runtime の禁止依存なし、追加ファイルの登録欠落なし、プロジェクト参照循環なし。既存の HandlePool/WeakHandle のファイル循環は別課題。
- 計測は固定 SHA、MSVC version、CPU、構成、/fp、コマンド、h、N/M/P/H、初期状態、seed、閾値、終了コード、最大誤差、残差・制約違反、評価/反復数、時間・workspace保持容量・計測中の通常 allocation を記録。数学的失敗・上限・不成立は明記し、成功条件を満たしたことと区別する。
- CTA01〜CTA07 の開始・完了条件は [Control Roadmap](Raven_Control_Roadmap.md) の Advanced 計画を参照。CTA00 は設計文書のレビュー・差分照合で完了。コード、実機動作、数値精度・性能はまだ未検証。閾値の調整は実装前の本書の判定を起点とし、根拠と必要な追加範囲を提示して承認を得る。

## 10. CTA00 の予備数値照合

本書の閾値を実装前に確認する目的で、JavaScript の独立した倍精度スカラー/2状態の参照計算を実行した。Raven の製品 API を使用した試験ではない。RNG・Physics・MSVC バージョン差を含む本実装の合否は各 milestone で確定する。

| fixture | 予備結果 |
|---|---|
| CTA06 pendulum 局所 iLQR | J 241.672056→17.2640595、4反復、終端 θ=1.0901e−4、ω=3.2744e−4、勾配∞ノルム6.92e−8 |
| 同 DDP | 同程度の費用、3反復、勾配∞ノルム1.77e−11 |
| CTA06 swing-up iLQR | J 2456.275807→594.517125、9反復、終端 θ≈3.141592566、ω≈4.01e−8、勾配∞ノルム1.50e−9 |
| 同 DDP | 同程度の費用、49反復、勾配∞ノルム1.44e−9 |
| CTA07 box MPC | H=20、200制御step、終端 p≈2.22e−8 m、v≈1.10e−8 m/s、各求解の最大反復140、最大投影残差9.993e−7 |

この予備計算では CTA06 の正則化下限1e−12と入力列 seed、CTA07 の projected gradient の設定を用いた。実測値は判定閾値の置換や性能保証として扱わない。CTA00 の成果物は本書と詳細 Roadmap の文書差分である。
