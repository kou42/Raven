# RigidBody Conservation — Phase 1.2 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: 3261b10f6de8d00093568053369bf872fbb4d6e6

## 証拠
Root/Root/Raven/ 以下。structure.txt と関連ソース、KineticEnergy / AngularMomentum / LinearMomentum / Gyroscopic の検索を確認。
| 項目 | 確認結果 | 根拠 |
|---|---|---|
| 外力・重力・トルク | 速度へ陽的な増分 | Physics/PhysicsWorld.cpp:322–352 |
| Damping | v,ω を 1/(1+max(d,0)dt) 倍 | 同:358–375 |
| 位置・姿勢積分 | 更新済み速度、Quaternion正規化 | 同:380–397、Physics/RigidBodyDynamics.h:66–89 |
| 点力積 | A/Bへ逆符号、同一点の角力積 | Physics/Solver/ContactSolver.cpp:170–190 |
| 反発 | 閾値と係数clamp、累積法線力積の差分 | 同:355–382 |
| 摩擦 | world接線ベクトル差分、静止/動摩擦限界 | 同:384–416 |
| 位置補正 | 速度を変えず位置・姿勢を直接補正 | 同:231–310 |
| Warm Start | 速度反復前、Gauss-Seidel、位置反復 | 同:445–490 |
| Sleeping | 閾値以下の速度をゼロ化 | Physics/PhysicsWorld.cpp:1095–1136 |
| 診断 | 最大法線/摩擦力積、反復・warm start統計 | 同:1050–1090 |
| 外部点力積 | 線形・角速度へ即時反映 | Physics/PhysicsWorldControl.cpp:73–90 |
| Step順序 | Force→Damping→Collision→Solve→Integrate→Sleep→Clear | Physics/PhysicsWorld.cpp:1227–1272 |

## 保存性と不足
一定質量で ΔP=F dt、点力積で ΔP_A=-J, ΔP_B=J。両動的剛体、質量と逆質量の整合、共通作用点、固定姿勢、Transform原点が重心である条件下で、共通慣性原点の角運動量も力積段階では相殺する。Static/Kinematic、外部制御は外部リザーバとして区別する。Mass Properties監査の重心/Offset問題を継承する。
現行角速度更新は ω+=I_W^-1 τ dt。一般の剛体は τ=I_W ωdot+ω×(I_W ω)。ジャイロ項が当該更新経路にない。非球対称・非主軸自由回転で角運動量の方向が変化する可能性がある。球対称・主軸回転では項はゼロ。Quaternion正規化は姿勢の単位長を保つが角運動量保存を保証しない。実測は未実施。将来は角運動量を状態として積分する方式または適切な回転積分器を比較し、単純な陽的ジャイロ項追加だけで長時間安定性を保証しない。

> 2026-12-27: 角運動量を固定して姿勢を進める中点法を加えた（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

K=Σ(0.5 M|v|²+0.5 ωᵀI_Wω)、P=ΣMv、L_O=Σ[(C−O)×Mv+I_Wω]。一様定常重力なら U=−ΣM g·C。非一様場は保存力・時間非依存条件を別途確認。剛体専用のこれらの集計APIと統合残差は今回未確認（AstroのOrbitalDiagnosticsは別系）。
減衰係数 a=1/(1+d dt) なら固定質量・姿勢で ΔP=(a−1)P、ΔK=(a²−1)K（並進・回転別）。Sleepingによる速度ゼロ化も別収支。位置補正はPを直接変えないが、軌道角運動量・世界慣性・回転K・位置エネルギーを変え得る。反発係数 e の孤立摩擦なし単一点衝突では ΔK=−(1−e²)m_eff v_n²/2。多点・反復では単純な加算を保証しない。現行反発は各反復の相対速度から決定するため反復数・warm start依存性を検証する。摩擦・減衰・反発の機械損失を熱へ自動計上しない。
Warm Startと反復差分は同一stepの実適用量として記録し、過去キャッシュを新規外力と二重計上しない。最大力積統計は収支ではない。

## 既存テスト
Physics/Tests/PhysicsCollisionSelfTests.cpp: RunAngularDynamicsSelfTests (443以降)、RunAngularPositionSolverSelfTests (475以降)、RunWarmStartFrictionBasisSelfTests (610以降)、RunBoxStackStressTest (645付近)。摩擦基底テストは2 stepの保存world摩擦力積と速度を検証するコード。全剛体のP/L/E残差を網羅するテストは今回未確認。テスト実行・合格認定なし。

## Codex向け後続仕様候補（未承認）
RB01 無外力・無減衰・sleep無効の並進、RB02 外力/角力積、RB03 孤立二体のP/L、RB04 反発 e=0/1 と中間値、RB05 偏心摩擦とwarm start、RB06 非対称Boxの非主軸自由回転（Lベクトル・K・dt収束）、RB07 主軸/球対称対照、RB08 減衰解析差、RB09 位置補正前後、RB10 sleep損失、RB11 外部壁/kinematic、RB12 重力下K+Uの長時間誤差。独立集計、共通原点、段階別残差、絶対/相対許容誤差、未計測とゼロの区別。既存Solverの挙動変更前に基準測定を行う。
次工程: SoftBody Conservation。C++変更なし。
