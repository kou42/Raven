# SoftBody Conservation — Phase 1.3 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: 4ee2ae3b1a7a50d0588da660507683ac35eac8f7

## 証拠
structure.txt と以下の Root/Root/Raven/Physics/ 配下のソースを確認。
| 項目 | 根拠 |
|---|---|
| 粒子逆質量・固定点 | SoftBody/SoftBodyParticle.h:16–31 |
| 予測・拘束反復・速度再構築 | SoftBody/SoftBodySolver.cpp:411–441,470–525, UpdateVelocities |
| Distance / Dihedral | 同:526–675 |
| Sphere反力 | 同:680–798 |
| Plane片側拘束 | 同:SolvePlaneCollisions |
| Particle self collision | SoftBody/SoftBodyIntegratedStep.cpp:221–354 |
| Particle-triangle | 同:361–590 |
| 四面体体積 | SoftBody/SoftBodyVolumeStep.cpp:35–109,116以降 |
| Jelly減衰 | SoftBody/SoftBodyJelly.cpp:236以降 |
| 剛体反力伝達 | PhysicsSimulationWorld.cpp:758–792以降 |

## 保存性
XPBD: alphaTilde=alpha/h², deltaLambda=(-C-alphaTilde lambda)/(Σw_i|grad_i C|²+alphaTilde), deltaX_i=w_i grad_i C deltaLambda。全可動粒子で w_i=1/m_i、並進不変拘束なら Σm_i deltaX_i=0。回転不変拘束の瞬間的勾配は Σx_i×grad_i C=0 だが、逐次位置補正と最終速度再構築は離散角運動量の厳密保存を保証しない。Distance と粒子対は逆符号補正、体積勾配は g0=−(g1+g2+g3)、粒子三角形は barycentric weight の和1で並進補正が相殺する。Dihedral の勾配対称性は有限差分と残差で検証する。
固定粒子は逆質量0で速度ゼロ。物理質量・支持反力を独立保持する機能は未確認。粒子解像度変更時の総質量規約が必要。
体積拘束は符号付き四面体体積 V−V0 を抑制する。有限 compliance・反復数・退化により厳密保存ではない。体積と質量は別。局所反転・重複も独立検証。
弾性エネルギー候補 U=C²/(2 alpha) (alpha>0、対応する二次拘束モデルの場合)。Distance は J、角度拘束と体積拘束は異なる compliance 次元。硬拘束 alpha=0 にこの式を適用しない。拘束投影はエネルギー保存を保証しない。粒子 K=Σm_i|v_i|²/2、重力 U_g=−Σm_i g·x_i（定常一様場）。Jelly retention=(1−d)^(60h)、固定質量で K_after=retention² K_before。物理散逸・数値散逸・外部仕事を区別。

## Soft/Rigid 連成
Sphere は反復ごとに J_R=−Σ n deltaLambda/h を蓄積し、接触点の算術平均を保持。PhysicsSimulationWorld は local→world 変換、ReactionImpulseScale、MaximumReactionImpulse による制限、ContactCount/微小力積による除外を経て点力積を適用する。線形運動量の厳密な相殺は単位・座標・質量整合、scale=1、clamp/skipなし等が条件。平均点×総力積は Σ r_i×J_i と一般に一致しない。純偶力も総力積ゼロなら失われ得る。各反復の粒子補正位置とSphere表面点の差、変換スケール、時間同期も検証対象。独立した総角力積を集計する候補を検討。Plane は位置補正を確認したが同等の反力集計は当該関数にない。固定支持・外部境界を収支に含める。

> 2026-12-27: 総角力積を集計し、平均接触点を使わずに剛体へ渡すようにした（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

連成エネルギーは反力の等量反対だけでは保存を保証しない。仕事・時間同期・拘束散逸を計測する。

## 既存テストと後続候補
Tests/SoftBodyVolumeConstraintSelfTests.cpp は初期1/6、圧縮復元、反転復元をassert。SoftBodyParticleTriangleSelfCollisionSelfTests.cpp は三角形側反作用、SoftBodyIntegratedStepSelfTests.cpp は統合経路を確認。実行・合格認定なし。
SB01 粒子質量/解像度、SB02 距離拘束P、SB03 Dihedral勾配とP/L、SB04 四面体体積とP/L、SB05 粒子対自己衝突、SB06 粒子三角形の重みとP/L、SB07 固定点反力、SB08 弾性・重力・運動エネルギーとdt収束、SB09 Jelly減衰解析差、SB10 Sphere反力P、SB11 多点角力積・純偶力、SB12 scale/clamp/座標変換・時間同期、SB13 Plane境界収支。診断API・許容誤差・配置は未確定。
総P/L/Eの専用集計・統合残差は今回未確認。検索未検出は不存在の証明ではない。C++変更なし。次工程: Fluid Conservation。
