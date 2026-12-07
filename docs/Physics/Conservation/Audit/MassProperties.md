# Mass Properties — Phase 1.1 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: 00ede2c2a02a77de4204b78021dee1acd19c185f

## 調査範囲
structure.txt、Git tree、CenterOfMass / ParallelAxis / ComputeVolume / InertiaTensor / InverseMass / RigidBodyComponent の検索、以下の関連ソースを確認。検索で未検出は不存在の証明ではない。

## 証拠と評価
| 項目 | 確認結果 | 根拠（Root/Root/Raven/ 以下） |
|---|---|---|
| 質量・逆質量 | データと更新 | Scene/Components.h:171–235 |
| Box/Sphere 慣性 | 均質中心形状の逆慣性 | Physics/RigidBodyDynamics.h:94–130 |
| Capsule 慣性 | 全高円柱近似。厳密合成は将来項目 | Physics/RigidBodyDynamics.h:133–152 |
| 世界逆慣性 | R I_local^-1 R^T | Physics/RigidBodyDynamics.h:156–181 |
| 重心基準 | 点速度・力積は Transform::Position 基準 | Physics/RigidBodyDynamics.h:184以降、Physics/PhysicsWorldControl.cpp:75–90 |
| Collider Offset | Sphere は世界軸、Box/Capsule/StaticMesh は局所軸 | Scene/Components.h:261–279 |
| 四面体体積 | 符号付き体積と RestVolume | Physics/SoftBody/XPBDVolumeConstraint.cpp:11–52 |
| 粒子質量 | Fluid は Mass/Density、SoftBody は InverseMass | Physics/Fluid/FluidParticle.h、Physics/SoftBody/SoftBodyParticle.h |
| 粒子生成 | Cloth/Jelly は設定逆質量を使用。固定点は0 | Physics/SoftBody/SoftBodyCloth.cpp:24–51、SoftBodyJelly.cpp:136–165 |
| 重心集約 | Astro の質量加重中心・階層集約 | Physics/Astro/Spatial/AstroOctree.cpp:95–136 |
| 既存テスト | Octree 質量・重心、四面体体積復元・反転 | Physics/Astro/Tests/AstroWorldSelfTests.cpp、Physics/Tests/SoftBodyVolumeConstraintSelfTests.cpp |

Static の SetMass は質量を0にし、SetBodyType(Static) は逆質量を0にする。Kinematic は型で応答を除外する経路があり、逆質量だけで物理質量・可動性を判定しない。SoftBody 固定粒子の物理質量は逆質量0から復元できない。非有限入力・型遷移の網羅的検証は未実施。Collider 寸法は Transform Scale と分離する契約。独立した剛体重心、密度→質量、汎用体積、平行軸、複合質量特性、閉曲面積分、破片再配分は今回未確認。Offset を持つ形状での慣性・重心の整合は追加監査対象であり既存バグと断定しない。

## 理論と再利用候補
M=∫ρdV、C=∫ρx dV/M、I_C=∫ρ[(r·r)1−rrᵀ]dV。
Box V=8hxhyhz、Sphere V=4πr³/3、Capsule V=2πr²h+4πr³/3（h=HalfLength）。
合成 C=Σm_i C_i/Σm_i、I_C=Σ[R_i I_i R_iᵀ+m_i((d_i·d_i)1−d_i d_iᵀ)]、d_i=C_i−C。重複形状を単純加算しない。
AstroOctree の重心集約と XPBD の符号付き体積は再利用候補だが、重力生成対象のみの集計や四面体拘束を汎用質量特性と同一視しない。
閉曲面 Mesh は閉鎖性、向き、自己交差、退化、密度、数値精度を検証して体積・一次・二次モーメントを積分する。StaticMesh の存在は動的凸形状の質量特性を意味しない。

## 後続設計候補（未承認）
物理質量とSolver逆質量の分離、局所重心、中心慣性と逆慣性、プリミティブ体積、厳密Capsule、平行軸・回転変換、複合形状、閉曲面積分、分裂質量特性。既存 Scene/Collider 互換性を維持し、API・配置は Phase 2 で決定する。

## 検証候補
MP01 Box/Sphere 解析解、MP02 Capsule の h=0 球極限、MP03 非対称二質点重心・平行軸、MP04 回転テンソル、MP05 Offset と点速度・角力積、MP06 固定/kinematic と物理質量、MP07 非有限・退化入力、MP08 粒子解像度と総質量、MP09 閉曲面・逆向き・欠損、MP10 分裂前後 M/C/I/P/L/K。既存テストはソース確認のみ、合格認定なし。

次工程候補: RigidBody Conservation。Phase 1 全体の完了認定は行わない。
