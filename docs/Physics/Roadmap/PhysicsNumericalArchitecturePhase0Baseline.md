# Physics Numerical Architecture Phase 0 ベースライン

測定日: 2026-12-05（JST）。設計基準は `0ff34ce68a266702b70ab58db92e53c9c656e2a1`、実測対象は `07416a07d109d5c8057bb5361d7f660e07f7085a`。両コミット間の差分は `docs/Physics` の文書のみ。

[従来の数値物理基盤ロードマップ](../../../roadmap/physics/Raven_NumericalPhysicsCore_Roadmap.md) と [従来の Phase 0 ベースライン](../../../roadmap/physics/Raven_NumericalPhysicsCore_Phase0_Baseline.md) は履歴として参照する。本記録は [設計修正ロードマップ](PhysicsNumericalArchitectureRoadmap.md) の Phase 0 に対応する。

実行環境は Windows 11 Home（10.0.26300）、Intel Core i9-10900K、GeForce RTX 3080（ドライバー 32.0.16.1060）、可視物理メモリ約 31.8 GiB、Visual Studio 18 Community の MSBuild、Vulkan SDK 1.4.357.0。新規作業ツリーで初回ビルドを実行し、同じツリーで GPU 統合テストターゲットを追加ビルドした。

## 再現手順

リポジトリ直下で Visual Studio C++、Vulkan SDK、GLFW を用意し、以下を実行する。ビルドスクリプトが依存関係とログの出力先を設定する。

```powershell
./scripts/build-windows.ps1 -Configuration Debug
./scripts/build-windows.ps1 -Configuration Release
./scripts/build-windows.ps1 -Configuration Release -RavenUIGPUTest
Set-Location Root/Root
```

以降のコマンドの作業ディレクトリは `Root/Root`。CPU 回帰は `../x64/Debug/Root.exe` を使い、assert を有効にする。GPU 回帰には対応するグラフィックスコンテキストが必要。Release の計測は同時に走らせず、固定ケースごとに実行する。

Vulkan と DirectX 12 の Poisson 検証用バイナリは、ビルド後に `Root/Root` から次の手順で生成する。OpenGL は同じソースの `.comp` を読み込む。

```powershell
$source = 'Raven/Assets/Shaders/Compute'
$output = '../Tests/x64/ComputeShaders'
New-Item -ItemType Directory -Force -Path $output | Out-Null
foreach ($shader in 'GridPoisson', 'Reduction') {
    & "$env:VULKAN_SDK/Bin/glslc.exe" "$source/$shader.comp" -o "$output/$shader.spv"
    if ($LASTEXITCODE -ne 0) { throw "SPIR-V: $shader" }
    & "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "$source/$shader.hlsl" -Fo "$output/$shader.dxil"
    if ($LASTEXITCODE -ne 0) { throw "DXIL: $shader" }
}
```

## 回帰テストと既存の合格条件

| 対象 | Debug の引数 | 主な判定条件 |
| --- | --- | --- |
| Grid | `--test-numerical-grid` | 非立方・異方格子の幾何、配置、stride、View の境界 |
| 微分 | `--test-grid-differential` | 周期 Laplacian の誤差比 3.8–4.2、Dirichlet 面勾配は 1.9–2.1 |
| 線形 | `--test-linear-solver` | 既知 Poisson 解への最大絶対誤差 ≤ 1e-9、停止状態と零空間の扱い |
| マルチグリッド | `--test-multigrid` | 最大絶対誤差 ≤ 1e-6、再計算した相対 L2 残差 ≤ 1.001e-9 |
| 熱 | `--test-thermal-grid` | 熱収支、移流、電熱連成、時間刻みと失敗時状態 |
| 静電・定常電流 | `--test-electromagnetism` | 電位・電流・電束収支と診断値 |
| 動的電磁気 | `--test-yee-fdtd` | 周期ケースの相対エネルギー誤差と発散の各診断値 < 1e-11、波速・境界応答 |
| MAC | `--test-mac-fluid` | 射影・移流回帰、Taylor–Green 細格子誤差 < 1e-3、粗細比 3.5–4.3 |
| Sparse / AMR | `--test-adaptive-grid` | halo と界面流束、AMR 粗格子誤差 < 0.02、細分化で誤差減少、質量ドリフト < 1e-12 |
| CPU 流体 | `--test-fluid-sph`、`--test-scene-fluid` | 粒子密度・速度・境界、Scene への統合 |
| GPU 流体 | `--test-gpu-sdf-fluid`、`--test-gpu-sph` | 既存の OpenGL 流体回帰。SDF ケースは最大侵入 0.012 m 以下と同一 GPU での再生一致 |
| World | `--test-scene-simulation PhysicsSimulationWorld` | 固定ステップ、登録・解除、連成と反作用 |

## ビルドと回帰の結果

| ビルド | 終了コード | 警告件数（ビルドスクリプトの報告値） |
| --- | ---: | --- |
| Debug x64 アプリ | 0 | 40（C4244、LNK4098） |
| Release x64 アプリ | 0 | 20（C4244） |
| Release x64 GPU 統合テスト | 0 | 0 |

Debug の回帰は **14/14 合格**。「回帰テストと既存の合格条件」にある引数をそれぞれ別プロセスで実行した。Scene Fluid は CPU、Auto、GPU SPH、Grid、停止・再開、設定更新、Scene の寿命を検証した。GPU 格子流体は SDF 統合、GPU SPH は密度、固定ステップ、適応 CFL、フォールバックを検証した。

| 数値診断 | 実測 |
| --- | --- |
| 格子微分 | 周期 Laplacian 誤差比 3.92696、Dirichlet 面勾配の誤差比 1.99518 |
| 熱・連成 | 熱収支誤差 0 J、移流熱量 25 J。重なり領域の伝達 27 W、再開時のエネルギー増分 27 J |
| 静電・定常電流 | 電流誤差 4.4408921e-15 A、電流収支誤差 6.21724894e-15 A、電荷誤差 5.32907052e-15 C |
| Yee FDTD | 波速 1。8×6×4 周期格子で相対エネルギー誤差 3.44169138e-15、div D 1.05670311e-14、div B 9.32587341e-15 |
| MAC | Taylor–Green 誤差 0.00174968045 → 0.000470545877、比 3.71841 |
| AMR | 最大誤差 0.00103309526 → 0.000264828071、一様細格子 7.7385386e-06、質量ドリフト 0 |

## Release の計測条件

| 対象 | 実行引数 | 固定入力・測定区間 |
| --- | --- | --- |
| 静電 | `../x64/Release/Root.exe --benchmark-electrostatic-grid <32\|64\|128\|256>` | 各辺のセル数を指定して別プロセスで実行。セル幅 0.25 m、均質材料、体積電荷なし。X 方向に 4 セル間隔で 0 V と 1 V の電極を配置。相対停止閾値 1e-8、上限 500 反復、最大電位誤差 ≤ 1e-6 V。1 回のウォームアップ後、5 回のソルバー呼び出しの中央値。残差は自由セルの積分電束の最大絶対値 [C]、メモリは Windows のプロセス全体のピークワーキングセット。 |
| 線形・マルチグリッド | `../x64/Release/Root.exe --benchmark-multigrid` | 8³、32³、64³ の可変係数問題。Jacobi 前処理付き CG とマルチグリッドを比較。停止閾値は相対 L2 1e-9、上限 2,000 反復。1 回のウォームアップ後、3 回の setup・solve・total の各中央値。 |
| Sparse | `../x64/Release/Root.exe --benchmark-sparse-tiles` | 96³、8³ セルのタイル、3 種類の占有率。5 回の中央値（1 回のウォームアップ）。Dense と Sparse の出力を完全一致で検証。バイト数は入力と出力の論理容量。 |
| 粒子 SPH | `../x64/Release/Root.exe --benchmark-fluid-sph` | 既存ベンチマークの固定入力、4 ワーカー、時間刻み 1/60 s。20 ステップのウォームアップ後、300 ステップ測定。 |
| GPU Poisson | `../x64/Release/RavenUIGPUTests.exe --poisson=<opengl\|vulkan\|dx12>` | 7×5×3 の可変係数・固定電位と 2×2×1 の基準値固定を backend 別に実行。GPU–CPU 最大解差 < 2e-4、両者で評価した最大絶対残差 < 5e-4、残差の差 < 2e-4。readback は解とスカラー残差の 2 回。GPU 時間は対応するタイムスタンプの単発値。容量は論理バッファ、転送量は入力 upload と RHI readback の差分。 |

GPU Poisson の CPU 比較解は解析解と最大絶対誤差 1e-9 以下で一致することを確認する。GPU の最大絶対残差と CPU マルチグリッドの相対 L2 残差は、各ケースで定義した指標として比較する。GPU の論理バッファ容量はドライバーを含む実 VRAM 使用量とは別の指標。

## Release の計測結果

### 静電

| 格子 | CPU 中央値 (ms) | 反復数 | 最大絶対残差 (C) | 解析解との最大誤差 (V) | ピークワーキングセット (B) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | 99.0455 | 46 | 6.18150877e-22 | 1.37454603e-10 | 14,712,832 |
| 64³ | 891.7117 | 49 | 3.06222784e-22 | 9.29364363e-11 | 50,679,808 |
| 128³ | 7,483.7963 | 51 | 2.0852398e-22 | 4.05306899e-11 | 333,398,016 |
| 256³ | 62,637.3542 | 52 | 1.35223535e-22 | 2.79544166e-11 | 2,595,655,680 |

### 線形ソルバー

| 格子 | 解法 | Setup (ms) | Solve (ms) | Total (ms) | 反復数 | 相対 L2 残差 |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 8³ | PCG | 0.0002 | 1.4624 | 1.4627 | 44 | 8.1061409e-10 |
| 8³ | MG | 0.0471 | 0.6086 | 0.6557 | 29 | 5.66343459e-10 |
| 32³ | PCG | 0.0382 | 438.0346 | 438.0797 | 189 | 9.64835157e-10 |
| 32³ | MG | 2.7887 | 169.2948 | 172.0835 | 115 | 9.49338002e-10 |
| 64³ | PCG | 0.2567 | 7,305.1021 | 7,305.3604 | 381 | 9.60521819e-10 |
| 64³ | MG | 24.0037 | 3,947.7657 | 3,971.5429 | 228 | 9.74421378e-10 |

Setup、Solve、Total はそれぞれの中央値。全ケースが解析解との最大絶対誤差 ≤ 1e-6 を満たした。

### Sparse タイル

| Active / 全タイル | Dense Setup (ms) | Sparse Setup (ms) | Dense Apply (ms) | Sparse Apply (ms) | Dense (B) | Sparse (B) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 27 / 1,728 | 2.1779 | 0.1770 | 1.5879 | 0.0762 | 14,607,424 | 340,740 |
| 216 / 1,728 | 1.7104 | 0.7362 | 1.2022 | 0.5444 | 14,607,424 | 2,629,152 |
| 1,728 / 1,728 | 2.1475 | 6.6598 | 1.2072 | 7.7044 | 14,607,424 | 20,936,448 |

全ケースで Dense と Sparse の出力が一致した。

### CPU SPH

初回は最大負荷ケースで検証用の 240 秒制限に達した。時間制限を外した再実行は終了コード 0。表は再実行の 6 ケースの値。

| 粒子数 | 初期間隔 | 中央値 (ms/step) | p95 (ms/step) |
| ---: | ---: | ---: | ---: |
| 1,024 | 0.065 | 3.92955 | 4.0840 |
| 1,024 | 0.025 | 53.80665 | 54.5244 |
| 5,120 | 0.065 | 11.90495 | 12.1143 |
| 5,120 | 0.025 | 211.7612 | 214.1746 |
| 10,240 | 0.065 | 23.29455 | 23.6134 |
| 10,240 | 0.025 | 467.23865 | 473.4726 |

### GPU Poisson

| Backend | セル数 | 反復数 | GPU–CPU 最大解差 | GPU 最大残差 | CPU 再計算の最大残差 | GPU 時間 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| OpenGL | 105 | 256 | 5.24521e-06 | 9.34601e-05 | 9.32217e-05 | 1.89747 |
| OpenGL | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 1.62611 |
| Vulkan | 105 | 256 | 5.00679e-06 | 8.96454e-05 | 8.96454e-05 | 0.435168 |
| Vulkan | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 0.379104 |
| DirectX 12 | 105 | 256 | 5.00679e-06 | 8.96454e-05 | 8.96454e-05 | 0.98816 |
| DirectX 12 | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 0.945152 |

各 Backend の 2 ケースが合格した。転送量と論理バッファ容量は 3 Backend で同一。反復中の中間 readback は 0 回。

| セル数 | Upload (B) | Readback (B) | 論理バッファ (B) |
| ---: | ---: | ---: | ---: |
| 105 | 6,736 | 424 | 7,620 |
| 4 | 272 | 20 | 324 |

## 計測範囲

熱・MAC・Yee・AMR は固定ケースの正しさを確認した。規模別の性能、同等誤差での AMR と一様格子の計算負荷比較、GPU ドライバー込みの実 VRAM ピークは未計測。後続 Phase ではここで記録した入力、許容値、残差定義で回帰を確認し、変更する経路の性能を比較する。
