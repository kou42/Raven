# RC00 自由重力下の接触 Baseline

基準は PR #582 の master `8442e99a53981ca3bc814fe7254af95b15218a69`。計測対象は
`Root/Tests/EngineIntegrationAssetContactTests.cpp` の RunContact。以下の step は 0 始まりで、
初回の Step を第1フレームとする。描画フレームとは独立した固定物理ステップ。

## 条件と結果

UAL1_Standard.glb の骨盤、左右の大腿・下腿・足の7剛体と6関節を使用する。
60 Hz、1800 step、Idle_Loop → Walk_Loop → Idle_Loop を各600 step。
重力は (0, −9.81, 0) m/s²。静的 Box の中心は (0, minY − 0.35, 0) m、
半寸法は (10, 0.1, 10) m。motor 設定は (2, 0.4, 4)。関節は既定設定。
対照の支持試験は重力ゼロ、床中心 Y が minY − 0.14 m、骨盤を毎回復元する。

| 自由重力 | 床接触 step 数 | 最大速度 m/s | 原点からの最大距離 m | 最大アンカー誤差 m |
|---|---:|---:|---:|---:|
| motor 無効 | 250 | 225.186 | 3047.72 | 0.0219731 |
| motor 有効 | 343 | 212.614 | 2696.92 | 0.0178566 |

Windows x64 Debug / Release とも RavenUIGPUTests ビルド成功。支持試験は exit 0、
自由重力は exit 1。既存判定は全期間の速度 ≤ 2 m/s、距離 ≤ 2 m、アンカー誤差 ≤ 0.05 m。
自由重力では前二者が未達。両構成と Release の独立計測で共通の4段階の100,800行が一致した。

## 最初の異常と処理段階

表の数値は step。隙間は ComputeCapsule で得た下端 Y − 床上面 Y。
完全通過は上端 Y − 床下面 Y が負になった時点。法線はカプセルから床へ統一した。

| 事象 | motor 無効 | motor 有効 |
|---|---|---|
| 初めて上面を越える | 10 IntegratePositions 左足 −4.01 mm | 10 同 左足 −4.74 mm |
| 初回床接触 | 12 DetectCollisions 左足 | 11 同 右足 |
| 初回接触の Step 終了 → 関節投影の隙間 | 12 左足 −1.12 → −34.53 mm | 11 右足 +2.54 → −25.39 mm |
| 速度 2 m/s 超 | 12 ApplyForces 骨盤 | 12 同 骨盤 |
| 貫入 50 mm 超 | 13 関節投影 左足 | 13 関節投影 右足 |
| 左足の床法線反転 | 20 DetectCollisions | 20 同 |
| 初めて完全通過 | 22 SolveCollisions 右足 | 21 同 右足 |
| 書き戻し後の完全通過 | 22 左足 −6.37 mm | 22 左足 −21.61 mm |
| 最後の床接触 | 261 | 353 |
| 距離 2 m 超 | 270 IntegratePositions 右足 | 368 SolveCollisions 左大腿 |

第13フレームの骨盤 vy は重力適用直後 −2.12338 m/s、同期後 −2.12302 m/s。
13回の重力加算だけで 2.1255 m/s に達するため、速度閾値だけでは床抜けを識別できない。
有効時は既に右足が接触している。距離超過を同期後に確認した骨は無効時が右足、有効時が骨盤。

第20フレームの左足中心 Y は Step 終了から関節投影までに無効時 −0.15135 → −0.31437 m、
有効時 −0.15052 → −0.31655 m。vy は各 −0.14882、−0.07658 m/s のまま。
隙間は各 −115.73 → −286.51 mm、−120.08 → −295.74 mm。
第21フレームの検出で法線 Y が −1 から +1 に反転し、接触解決直後の中心 Y は
各 −0.42375、−0.43726 m まで下がる。床を離れた後も重力が加わり、落下が続く。

PhysicsWorld::Step は検出・接触解決の後に位置を積分する。その後の
RagdollConstraintSolver::Solve が位置を補正し、RagdollPhysicsBridge が速度同期を無効にして
姿勢を書き戻す。SkinnedRagdollRuntime にも同じ順序がある。投影後の再検出がないため、
次の Step は深い貫入から始まる。ContactSolver は A を法線の逆向きに補正する。
CapsuleCollision.cpp の Box 内部の最近接面選択は反転の候補。分岐の実行と単独の寄与は RC01 で検証する。

## 再現

リポジトリ直下で各構成をビルドし、Root/Root を作業ディレクトリにする。
実行時は構成別出力先と vcpkg の x64-windows/bin を PATH に含める。

```powershell
$c = 'Release' # Debug でも繰り返す
./scripts/build-windows.ps1 -Configuration $c -RavenUIGPUTest -SkipBootstrap
Push-Location Root/Root
& "../x64/$c/RavenUIGPUTests.exe" --integration-asset-contact
& "../x64/$c/RavenUIGPUTests.exe" --integration-asset-gravity > "../../artifacts/rc00/$c.log"
Pop-Location
```

先に `python scripts/prepare-rc00-trace.py` で artifacts/rc00 を作成する。
通常の自由重力ログは before、world、projected、synced の順に7体を記録する。
projected は書き戻し予定の姿勢。接触数・法線は最後の検出結果で、投影後の再判定値ではない。
内部段階は生成した Trace.cpp と PhysicsWorldTrace.cpp を x64 MSVC の Release
（/std:c++latest /utf-8 /EHsc /MD /O2 /DNDEBUG /DNOMINMAX /D_ENABLE_EXTENDED_ALIGNED_STORAGE）
で単独実行ファイルにする。RavenUIGPUTests と同じ include・依存ライブラリ・Raven 静的ライブラリを使い、
生成した2オブジェクトをライブラリより先にリンクする。Root/Root から Trace.exe を実行し標準出力を保存する。
追加の forces、damping、detect、contact、integrate は各処理直後。全9段階で226,800行。
各 motor 別に時系列で最初の閾値超過を検索し、最後の接触は world の contacts > 0 の最大 step を取る。
計測は実 Asset の試験経路で実施した。GUI、別機種、別時間刻みの結果は未取得。
