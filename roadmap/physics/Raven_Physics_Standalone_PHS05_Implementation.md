---
schema_version: 1
id: raven-physics-standalone-phs05-implementation
title: "Raven Physics Standalone — PHS05A / PHS05B 剛体計算の分離と独立RigidBodyWorld"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "剛体の積分・質量・接触・関節の計算をSceneから分離し、Sceneなしで動くRigidBodyWorldをCPUライブラリへ加える。"
status_evidence: "Linux GCC 13.3 Debug/Release × Jobs/Serial 各12 CTest＋外部Consumer、混合2構成、依存監査、ASan/UBSan、変更前後のPhysicsWorld 900ステップ×3場面のビット一致、PhysicsWorldとRigidBodyWorldの900ステップ×4場面のビット一致、既存自己テスト7件、Scene Rewind 751項目、Character 4件。Windowsは未実行。"
tags: [physics, standalone, cpu, rigid-body, constraint, world]
---

# PHS05A / PHS05B — 剛体計算の分離と独立RigidBodyWorld

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [master c4151338](https://github.com/kou42/Raven/commit/c4151338)、[#685](https://github.com/kou42/Raven/pull/685) マージ後。
- 承認: 2027-01-01 21:06 JST、ユーザーから「PHS05A、PHS05Bをまとめて開始」の依頼を受領。1つのPRにまとめ、commitをIDごとに分けた。
- 対象外: PHS06A以降、57 cpp構成、剛体の計算式・既定値・反復回数の変更、既存 `PhysicsWorld` の内部を `RigidBodyWorld` へ置き換えること。

## 1. PHS05A — 剛体・接触・関節の計算

新規フォルダ `Physics/RigidBody` に置いた。Scene、Entity、Componentをincludeしない。

| ファイル | 内容 |
| --- | --- |
| `RigidBodyState.h` / `RigidBodyShape.h` | 速度・質量・姿勢・力・Sleepの値と、形状の寸法 |
| `RigidBodyKernel.{h,cpp}` | 慣性、質量中心、力の適用、減衰、位置と姿勢の積分、Sleep、力積、入力検査 |
| `ContactConstraint.h` / `ContactConstraintSolver.{h,cpp}` | 接触の値と、Warm Start・速度・位置の反復計算 |
| `ContactPersistence.{h,cpp,inl}` | 前のStepの接触から累積した力積を引き継ぐ処理 |
| `JointConstraintSolver.{h,cpp}` | 関節のアンカー速度と可動域、静的な支えとの接触、アンカー位置の補正 |
| `../RigidBodyMassProperties.{h,cpp}` | 質量特性。引数をComponentから上の2つの値へ変更 |

- **Scene側:** `RigidBodyComponent` は `RigidBodyState`、`ColliderComponent` は `RigidBodyShape` を継承する。メンバー名と既定値は変えていないため、利用側のコードは変更していない。`PhysicsWorld`、`ContactSolver`、`JointVelocitySolver` は、EntityからComponentの参照を求めて新しい計算へ渡す。
- **計算:** 式、eps、反復順は移動だけで変更していない。LegacyOriginとCapsuleのLegacyCylinderは既定のまま。
- **無効な入力:** 各計算は毎回の検査をしない。`IsValidRigidBodyState()`、`IsValidRigidBodyShape()`、`HasValidInertia()` で先に確認する。dtが0以下の接触・関節、Trigger、接触点なし、番号が範囲外の関節では何も変更しない。
- **新しい計算:** `CorrectJointAnchors()` だけは新規で、`RigidBodyWorld` が使う。SceneのRagdollは従来の位置補正を使う。
- **MSBuild:** Debugで最適化する対象へ、計算の移動先である `ContactConstraintSolver.cpp` と `RigidBodyKernel.cpp` を加えた。

## 2. PHS05B — RigidBodyWorld

| ファイル | 内容 |
| --- | --- |
| `RigidBodyHandle.h` | 剛体と関節のID（番号、世代、World番号） |
| `RigidBodyMesh.{h,cpp}` | 静的な三角形Mesh。頂点、Index、BVHを所有 |
| `RigidBodyWorld.h` と3 cpp | 作成・破棄・変更、Step、Query |

Worldは剛体、形状、衝突候補、接触、関節、作業領域を所有する。

| 項目 | 契約 |
| --- | --- |
| ID | 破棄で世代を進める。破棄済みのIDと別のWorldのIDは拒否する |
| 変更する関数 | 無効なID、非有限値、対象外の種別、Step中の呼び出しでは `false` か無効なIDを返し、何も変えない |
| Step | 完了、dt無効、再入、非有限の結果を区別する。完了以外では、剛体、接触、蓄積した力、時刻が呼ぶ前のまま残る。重力場の例外でも同じ |
| 力 | 次の完了したStepで1回だけ働く |
| 破棄 | つながる関節、除外設定、接触も取り除き、触れていた剛体を起こす |
| 複数World | 別々のThreadで同時に使える。1つのWorldを同時に使うことはできない |

対応範囲:
- **形状:** 球、Box、Capsule、平面、静的な三角形Mesh。Meshと接触するのはCapsuleだけで、これは既存の `PhysicsWorld` と同じ。
- **種別:** Static、Kinematic、Dynamic。Trigger、Layer / Mask、組ごとの除外。
- **関節:** 1点の拘束とSwing / Twistの可動域。
- **Query:** Ray、AABB。
- **未対応:** SDFとの衝突、Capsule Sweep、接地Query、Mesh形状のDynamic / Kinematic、保存と復元、関節モーター。

既存の `PhysicsWorld` はComponentを正本とし、`RigidBodyWorld` とは同期しない。意図した違いは次のとおり。

| 項目 | PhysicsWorld | RigidBodyWorld |
| --- | --- | --- |
| Static同士の組 | 接触を作る（Solverは解かない） | 作らない |
| 平面との除外設定 | 使わない | 使う |
| 平面のRay | `PlaneOffset` を使わない | 使う |
| Kinematicの姿勢 | 毎StepでEuler角から作り直す | 姿勢をそのまま進める |
| 関節の位置補正 | Ragdoll側で行う | Worldが行う（既定4回、0で無効） |

## 3. ライブラリの範囲

`Raven::PhysicsCPU` へ9 cpp（PHS05A 5件、PHS05B 4件）を追加した。下の表は#686の時点の数で、§5の修正で各構成に1件（`RigidBodySleep.cpp`）が加わった。

| Jobs | Heap | PHS04 | PHS05 |
| --- | --- | ---: | ---: |
| ON | ON | 51 | 60 |
| ON | OFF | 50 | 59 |
| OFF | ON | 44 | 53 |
| OFF | OFF | 43 | 52 |

## 4. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。変更前後の比較はClangの `-O2`、既存自己テストはClangの `-O1` または `-O2` でビルドした。

| 構成 | Root CTest | 別Consumer | 実依存数 | Scene / Renderer / RHI |
| --- | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug・Release | 各12/12 | 各1/1 | 209 | 0 |
| Serial/標準 Debug・Release | 各12/12 | 各1/1 | 181 | 0 |
| Jobs/標準 Debug・Release | 各12/12 | 各1/1 | 207 | 0 |
| Serial/Heap Release | 12/12 | 1/1 | 183 | 0 |

追加したテスト:
- `PhysicsStandalonePHS05A`: 一定の力とトルク、力積、角運動量と姿勢の正規化、重心のOffset、Sleep、入力検査、反発と摩擦、力積の引き継ぎ、関節と可動域。
- `PhysicsStandalonePHS05B`: 作成と破棄、古いIDと別WorldのID、無効な入力とdt、力、Kinematic、積み重ね、Filter、Trigger、除外、関節、Mesh、Query、再入、失敗時の復元、複数Worldの並行実行、乱数による作成と破棄400ステップ。
- 外部Consumer: 床と球の作成、180ステップ、接触、Ray、破棄。

追加の確認:
- **変更前後の一致:** 同じ比較プログラムを基準コミットと変更後でビルドし、ビット列のチェックサムが一致。力・力積・Kinematicを含む3場面（従来の重心、形状中心、関節）各900ステップの姿勢・速度・Sleep・接触・統計と、PHS04の比較項目。
- **Worldの一致:** 同じ作成順と入力で `PhysicsWorld` と `RigidBodyWorld` を900ステップ進め、全剛体の位置・Euler角・速度・Sleepがビット単位で一致。場面は混在形状、形状中心、関節（位置補正は無効）、三角形Meshの4つ。
- **既存自己テスト:** RigidBodyMassProperties、RigidBodyConservation、CenterOfMassIntegration、PhysicsConservationMonitor、RagdollJointMotor、CapsuleCollision、SceneSnapshotが成功。CharacterのCapsule衝突・天井衝突・移動床・接地Queryも成功。CharacterはGLFWヘッダーと入力を空の代用品にして実行した。
- **Scene Rewind:** `scripts/test-linux-scene-rewind.sh Release` の751項目が成功。
- **ASan/UBSan:** 新規テスト2件で指摘なし。
- **既存の利用側:** 変更ヘッダーへ到達し、比較用のビルドに含まれない114 cppのClang構文チェックは96件成功。残る18件は基準コミットでも失敗する。

`PhysicsCollision` の自己テストは、Linuxでは変更前後とも異常終了する。描画と入力に依存する破壊壁の項目をリンクできないためで、この自己テストの全体はLinuxで確認できていない。

### 性能（Linux、Clang -O2）

`PhysicsWorld` の変更前後。40個の動く剛体を600ステップ進めた時間で、21回の中央値。

| 場面 | 変更前 | 変更後 |
| --- | ---: | ---: |
| 混在形状 | 128.5 ms | 117.4 ms |
| 形状中心 | 133.3 ms | 126.9 ms |
| 関節 | 244.8 ms | 239.2 ms |

同じ場面での `PhysicsWorld` と `RigidBodyWorld` の1ステップの時間。300ステップの平均を3回測った中央値。

| 場面 | PhysicsWorld | RigidBodyWorld | RigidBodyWorldの領域 |
| --- | ---: | ---: | ---: |
| 混在形状 120個 | 0.696 ms | 0.587 ms | 290,220 byte |
| 関節 120個 | 1.195 ms | 1.078 ms | 337,864 byte |
| Mesh 100個 | 0.843 ms | 0.717 ms | 295,208 byte |

`PhysicsWorld` の時間には、Scene Transformの更新と計測を含む。

## 5. 変更前からあった動作の修正（#686マージ後）

PHS05では計算を変えないことを条件にしたため、次の2つを残してマージした。ユーザーの依頼（2027-01-01 21:51 JST）を受け、別のPRで修正した。`PhysicsWorld` と `RigidBodyWorld` の両方に効く。

| 項目 | 修正前 | 修正後 |
| --- | --- | --- |
| 反発係数 | 速度の反復が2回以上（既定は8回）だと働かない | 反復回数によらず働く |
| 接触中のSleep | Sleepした次のStepで起きる | Sleepを続ける |

反発係数0.5の球を1.5 m落とし、10秒間進めた結果:

| 反復 | はね返る速度の最大値（前 → 後） | Sleepから起きた回数（前 → 後） |
| ---: | ---: | ---: |
| 1 | 2.770 → 2.770 m/s | 16 → 0 |
| 2 | 0 → 2.770 m/s | 18 → 0 |
| 8 | 0 → 2.770 m/s | 18 → 0 |

- **反発:** 反復のたびに現在の速度から反発を求めていたため、2回目の反復が離れる速度を0へ戻していた。力積を加える前の近づく速さから、離れる速さを接触点ごとに一度だけ決める。関節と一緒に解き直すときも同じ値を使う。
- **Sleep:** 剛体ごとに判定していたため、前の力積を適用する処理がSleep中の剛体を起こしていた。`RigidBodySleep.{h,cpp,inl}` を加え、接触と関節でつながるDynamicを1つの組として、全員が静止した場合だけまとめてSleepにする。Sleep中の剛体の接触は解かない。
- **起きる条件:** 組の誰かが起きた、起きている剛体や動いているKinematicが触れた、支えが動いた・消えた・形が変わった、重力を変えた、速度や力を書き込んだ場合に、組の全員が起きる。

確認した内容:
- 反発係数が0でSleepも使わない3場面は、修正前後の900ステップがビット単位で一致。
- 新旧Worldは、反発とSleepを含む4場面の900ステップでビット単位で一致。
- `PhysicsCollision` の自己テストは、破壊壁とSDFを除く17項目を1件ずつ実行した。16項目は修正前後で結果が同じ（14件成功、2件失敗）。今回加えた1件は修正後に成功。
- 失敗する2件は `RunContactPersistenceWarmStartSelfTests` と `RunBoxStackStressTest`。8個の箱の積み重ねが、Linuxでは修正前から崩れる。原因は調べていない。

## 6. 未検証・残課題

- **Windows:** #686の独立テストはWindowsとLinuxの8件とも成功した。CIは既存self-testを実行しない。Windowsでの自己テストと性能は未確認。
- **接触の引き継ぎ:** 前後のStepの接触を総当たりで対応付ける従来の方法を維持した。接触数が増えると時間は接触数の2乗で増える。
- **関節の位置補正:** `CorrectJointAnchors()` は可動域を越えた角度を戻さない。
- 平面との組とRayの違い（§2の表）は、既存の `PhysicsWorld` では変更していない。
- PHS06AとPHS06Bの開始には別途承認を得る。
