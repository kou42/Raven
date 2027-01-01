---
schema_version: 1
id: raven-physics-standalone-phs04-implementation
title: "Raven Physics Standalone — PHS04A / PHS04B 衝突形状・接触・衝突候補のScene分離"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "衝突形状、接触計算、三角形BVH、Dynamic Tree、衝突候補の生成をScene / Entity / MeshGeometryから分離し、CPUライブラリから利用可能にする。"
status_evidence: "Linux GCC 13.3 Debug/Release × Jobs/Serial 各10 CTest＋外部Consumer、混合2構成、依存監査、ASan/UBSan、変更前後の接触・Ray・候補・World 240ステップのビット一致、Capsule/StaticMeshBVH/SceneSnapshot/Character 4件の既存自己テスト。Windowsは未実行。"
tags: [physics, standalone, cpu, collision, broad-phase, bvh]
---

# PHS04A / PHS04B — 衝突形状・接触・衝突候補のScene分離

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [master cb7915d2](https://github.com/kou42/Raven/commit/cb7915d2)、[#684](https://github.com/kou42/Raven/pull/684) マージ後。
- 承認: 2027-01-01 20:24 JST、ユーザーから「PHS04A、PHS04Bをまとめて開始」の依頼を受領。1つのPRにまとめ、commitをIDごとに分けた。
- 対象外: PHS05A以降、PHS01の追加候補24 cpp（57 cpp構成）、Capsule Sweepと接地Query（`PhysicsWorldCapsuleCast.cpp`など）の分離、衝突仕様の変更。

## 1. PHS04A — 形状・接触・三角形BVH

新規フォルダ `Physics/Collision/Geometry` に置いた。Scene、Entity、Collider、MeshGeometryをincludeしない。

| ファイル | 内容 |
| --- | --- |
| `AABBGeometry.h` / `OBBGeometry.h` / `CapsuleGeometry.h` | 形状の型と演算 |
| `ShapeGeometry.{h,cpp}` | 球、平面、位置姿勢、形状の構築と検査、AABB計算 |
| `ContactGeometry.h` | 法線、接触点、深さ、feature ID |
| `ShapeContact.h` と4 cpp | 球・Box・Capsule・平面の接触9種、球・平面・CapsuleのRay |
| `TriangleMeshView.{h,cpp,inl}` | 頂点とIndexの借用、範囲確認、入力検査 |
| `TriangleBVH.{h,cpp}` | 三角形の複製を所有するBVH |
| `TriangleMeshQuery.{h,cpp}` | 位置姿勢を適用したMeshのRay、AABB候補、Capsule接触 |

従来の入口（`AABB.h`、`OBB.h`、`Capsule.h`、`Generate…Manifold`、`StaticMeshTriangleBVH`など）は残し、`ColliderGeometry.{h,cpp}` でComponentから形状値を作って新しい入口へ渡す。計算式、eps、判定順は移動だけで変更していない。

契約:
- **法線:** 関数名の1番目から2番目の形状へ向く。Rayの法線はRayと逆へ向く。
- **Scale:** 基本形状には反映せず、三角形Meshだけに反映する（従来の仕様）。
- **所有権:** `TriangleMeshView` は配列を複製しない。参照中は元の配列を保持する必要がある。`TriangleBVH` は三角形を複製するため、構築後に元の配列を解放できる。
- **入力:** 範囲外Indexの三角形と、3個に満たない末尾は使わない。`TriangleBVH::Build` は非有限の頂点を使う三角形があれば拒否する。従来の `StaticMeshTriangleBVH` は、この検査を行わない従来の動作を維持する。
- **Meshキャッシュ:** キー、寿命、更新規則は変更していない。

## 2. PHS04B — 衝突候補

| ファイル | 内容 |
| --- | --- |
| `CollisionProxy.h` | 登録ID（番号と世代）、動的・静的、Layer / Mask、候補の組 |
| `ProxyBroadPhase.{h,cpp,inl}` | 登録、更新、削除、除外設定、候補の組、Ray / AABB Query |
| `DynamicAABBTree*` | Leafの値をEntityから `uint64_t` へ変更 |
| `BroadPhase.{h,cpp,inl}` | EntityとProxyの対応、Sceneとの同期、計測だけを持つAdapter |

- **世代:** 削除と `Clear()` で世代を進める。同じ番号を再利用しても、古いIDと古い除外設定は無効のまま。
- **Scene Adapter:** Static同士の組を返すこと、Layer / Triggerで絞らないこと、EntityのID順、走査順は従来のまま。別のSceneへ切り替えた場合だけ、対応と除外設定を消す処理を加えた。
- **接触の契約:** `ContactGeometry` は形状計算の結果だけを持つ。`ContactManifold` がBodyの組、材料係数、Solverの累積値を加える。材料係数の合成は `BuildContactManifold` の1か所にまとめた。
- **APIの変更:** `DynamicAABBTree` の `GetEntity()` は `GetUserValue()` になり、Queryのcallbackは `uint64_t` を受け取る。`BroadPhase` の非constの `GetTree()` は呼出元がないため削除した。

## 3. ライブラリの範囲

`Raven::PhysicsCPU` へ11 cpp（PHS04A 8件、PHS04B 3件）を追加した。

| Jobs | Heap | PHS03 | PHS04 |
| --- | --- | ---: | ---: |
| ON | ON | 40 | 51 |
| ON | OFF | 39 | 50 |
| OFF | ON | 33 | 44 |
| OFF | OFF | 32 | 43 |

Items.props、filters、`structure.txt`、`scripts/test-windows-math.ps1` のソース一覧を更新した。

## 4. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。変更前後の比較はClangの `-O2`、既存自己テストはClangの `-O1` または `-O2` でビルドした。

| 構成 | Root CTest | 別Consumer | 実依存数 | Scene / Renderer / RHI |
| --- | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug・Release | 各10/10 | 各1/1 | 182 | 0 |
| Serial/標準 Debug・Release | 各10/10 | 各1/1 | 154 | 0 |
| Jobs/標準 Debug・Release | 各10/10 | 各1/1 | 180 | 0 |
| Serial/Heap Release | 10/10 | 1/1 | 156 | 0 |

追加したテスト:
- `PhysicsStandalonePHS04A`: 形状の検査、各接触の法線・深さ・順序交換・接する配置・退化、Ray、Meshの範囲外・非有限・面積0・空、BVHと全走査の比較（400配置）、所有権。
- `PhysicsStandalonePHS04B`: 追加・更新・削除、番号再利用、除外、Filter、Trigger、無効AABB、総当たりとの比較（300ステップ、最大120登録）、Treeの検査、複製、交換。
- 外部Consumer: 候補の組から球の接触までと、自前の頂点・IndexからのMesh Ray。

追加の確認:
- **変更前後の一致:** 同じ比較プログラムを基準コミットと変更後でビルドし、ビット列のチェックサムが全項目で一致。内容は接触生成11関数（9関数は各60,000組、Mesh 2関数は各8,000組、接触なしの場合の出力を含む）、形状・Ray 40,000件、`BroadPhase` 300ステップの組・Query・Tree内容、90 Entityの `PhysicsWorld` 240ステップの接触・姿勢・Ray。
- **既存自己テスト:** CapsuleCollision、StaticMeshTriangleBVH、SceneSnapshot、CharacterのCapsule衝突・天井衝突・移動床・接地Queryが成功。CharacterはGLFWヘッダーと入力を空の代用品にして実行した。
- **ASan/UBSan:** 新規テスト2件で指摘なし。
- **既存の利用側:** 変更ヘッダーへ到達し、上記でビルドしていない110 cppのClang構文チェックは94件成功。残る16件は基準コミットでも失敗する。

### PhysicsCollisionの自己テスト

Linuxでは全体が成功していない。描画と入力に依存する破壊壁の項目を外して実行すると、`RunContactPersistenceWarmStartSelfTests` の `warm.TopHeight` の条件で停止する。基準コミットでも同じ位置、同じ値（`-179.004`）で停止する。それより前の項目は通過し、後の `RunBoxStackStressTest` は未実行。原因は調査していない。

### 性能（Linux、Clang -O2、7回の中央値）

| 処理 | 変更前 | 変更後 |
| --- | ---: | ---: |
| 球-球 | 8 ns | 21 ns |
| 球-平面 | 12 ns | 28 ns |
| Box-平面 | 130 ns | 173 ns |
| 球-Box | 106 ns | 129 ns |
| 球-Capsule | 111 ns | 136 ns |
| Capsule-Capsule | 208 ns | 235 ns |
| Capsule-平面 | 111 ns | 143 ns |
| Capsule-Box | 813 ns | 829 ns |
| Box-Box | 568 ns | 610 ns |
| Capsule-Mesh 全走査 | 24,865 ns | 25,329 ns |
| Capsule-Mesh BVH | 1,881 ns | 1,951 ns |
| 候補生成 2,000登録・1ステップ | 2,622 us | 2,702 us |
| 候補生成の確保済み領域 | 491,932 byte | 524,740 byte |

接触1組の時間は約2%増から約2.6倍になった。差は1組あたり13〜70 ns（全走査を除く）。従来の入口では、`ContactGeometry` を作ってから `ContactManifold` へ写す処理が加わっている。内訳は測定していない。

## 5. 未検証・残課題

- **Windows:** MSVCのビルドはPRのCIで確認する。CIは既存self-testを実行しない。Windowsでの自己テストと性能は未確認。
- **Capsule Sweepと接地Query:** `PhysicsWorldCapsuleCast.cpp` などはSceneを使うまま。PHS04Aの目的文には「Ray/Sweep幾何」とあるが、対象ファイルの一覧には含まれないため変更していない。
- **平面のRay:** 従来の `PhysicsWorld::RayCast` は `PlaneOffset` を使わず、接触計算は使う。従来の入口ではこの差を維持した。
- **Mesh Rayの同距離の三角形:** BVHと全走査では、距離が同じ場合に選ぶ三角形が異なることがある。
- PHS05Aの開始には別途承認を得る。
