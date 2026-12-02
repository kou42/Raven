# Raven Numerical Physics Core — 実装ロードマップ

作成日: 2026-12-03  
対象: [kou42/Raven](https://github.com/kou42/Raven)  
状態: 設計提案（未実装の項目を含む）

## 1. 目的

流体・熱・電磁気で重複する数値計算を共通化し、精度、保存性、性能、保守性を向上させる。将来的に弾性体や天体力学にも適用可能な基盤を構築する。ただし、物理モデル固有の離散化や境界条件は各ドメインに残す。

## 2. 現状と再利用対象

前回のリポジトリ調査に基づく。今回は最新コミットの再調査、ビルド、テスト実行をしていない。以下は確認済みのファイル・APIの存在であり、性能や完全性を保証しない。

| 既存機能 | 再利用候補 |
|---|---|
| `Physics/Field/DenseSDF.h`, `SparseSDF.h`, `PhysicsField.h` | 格子形状、座標変換、場の評価 |
| `Physics/Electromagnetism/GridElectromagnetism.h` | 材料格子、静電・定常電流、面流束、ジュール熱 |
| `Physics/Thermal/GridTemperatureField.h` | 熱伝導、移流、熱源、安定性、エネルギー診断 |
| `Physics/Fluid/GPUGridFluid.h`, `SPHSolver.h`, `GPUSPH.h` | 格子・粒子計算、GPU実行経路 |
| `Physics/Coupling/GridThermalCoupling.h` | 場の連成経路の調査対象 |
| `Physics/PhysicsSimulationWorld.h` | ドメイン統合、時間更新管理 |
| `Physics/SoftBody/XPBD*`, Spatial Hash | 将来の拘束・空間探索共通化候補 |
| `Physics/Tests/` | 回帰テスト、ベンチマーク |

## 3. 設計原則

- 物理モデルと数値アルゴリズムを分離する。
- 格子の幾何情報は共有するが、セル中心・MAC面・Yee辺/面の配置は型で区別する。
- 単位、符号、境界条件、離散保存則をAPI契約に含める。
- CPU参照実装を先行し、既存経路との比較後にSIMD/GPUへ展開する。
- 不要なコピー、毎ステップの動的確保、CPU/GPU同期を避ける。
- 共通化のためだけの仮想関数や巨大な万能Solverを導入しない。

## 4. 提案ディレクトリ構成

既存の `Root/Root/Raven/Physics/` 配下への追加案。名称・配置はPhase 0で既存規約と照合する。

```text
Physics/
  Numerical/
    Grid/          # GridGeometry, Layout, FieldView
    Operators/     # Gradient, Divergence, Curl, Laplacian
    Boundary/      # Dirichlet, Neumann, Periodic, Flux
    Linear/        # LinearOperator, CG, PCG, Multigrid
    Transport/     # Advection, Diffusion, Flux
    Execution/     # CPU, SIMD, GPU dispatch
    Diagnostics/   # Residual, Conservation, Timing
    Tests/
  Fluid/           # 圧力投影、流体固有モデル
  Thermal/         # 熱容量、熱源、熱境界
  Electromagnetism/# 材料、静電・定常電流、Maxwell
  Coupling/        # ドメイン間の物理量交換
```

依存方向: 各物理ドメイン → Numerical → Math / メモリ / 実行基盤。NumericalからSceneや個別物理ドメインを参照しない。GPU実行は既存RHIの能力を調査して接続する。

## 5. 実装フェーズ

### Phase 0 — 現状調査・性能基準の確立
- [x] 格子型、インデックス、境界処理、線形ソルバー、GPUバッファの重複を棚卸し。
- [x] 静電・熱・流体の既存SelfTestsと代表シーンを実行。
- [x] CPU/GPU時間、反復数、残差、メモリ、転送量を記録。
- [Phase 0 ベースライン](Raven_NumericalPhysicsCore_Phase0_Baseline.md)に再現手順、比較基準、測定結果を記載。静電は `32³` から `256³` まで規模別に計測し、熱・流体は既存の固定ケースを使用した。
- 完了条件: 再現可能なベースラインと共通化対象一覧がある。

### Phase 1 — 格子・Field基盤
- [x] `GridGeometry`（原点、セル幅、解像度、座標変換）と非所有 `FieldView<T>` を設計。
- [x] CellCentered / FaceCentered / EdgeCentered の配置と各成分のextentを明示。
- [x] 既存DenseSDFとのアダプターを用意し、所有権を変更せず接続。
- [x] SoA、stride、境界インデックス、精度型を定義。
- 完了条件: 座標往復、境界、非立方格子、配置ごとのサイズをテストし、既存結果が変わらない。

実装契約: `GridGeometry` の座標とセル幅は `double`。整数の格子座標はセル境界、セル所属は `[原点, 上端)`。`GridLayout` は面の法線軸または辺の接線軸から成分ごとのサンプル位置と extent を求める。`FieldView<T>` は `float` / `double`（読み取り専用は `const T`）を要素単位の stride で参照し、SoA は成分ごとに span を渡す。DenseSDF アダプターは既存格子と CPU 距離配列を参照し、既存の GPU バッファ配置と 32-bit バイトオフセット制約を維持する。

検証: Debug / Release x64 の MSBuild と `--test-numerical-grid` が成功。Debug の静電・熱・CPU SPH と Release の OpenGL 格子流体／SDF・GPU SPH・Scene Fluid が合格。Debug では型変換とランタイムライブラリ競合の警告が出た。

### Phase 2 — 離散微分演算・境界条件
- [ ] Gradient、Divergence、Curl、Laplacianを配置別に実装。
- [ ] Dirichlet、Neumann、Periodic、指定面流束を明示的に扱う。
- [ ] MAC/Yeeで整合する離散演算子を構築。材料界面の係数補間は物理モデルに合わせる。
- 完了条件: 解析関数の収束試験、適用可能な配置で div(curl)=0、curl(grad)=0、Laplacian=div(grad) を検証。

### Phase 3 — 線形ソルバー・Poisson基盤
- [ ] 行列フリー `LinearOperator`、作業領域、残差・停止条件・失敗状態を定義。
- [ ] Jacobi参照実装、CG、Jacobi前処理付きPCGを実装。
- [ ] 可変係数の -div(a grad x)=b を面流束ベースで構築。
- [ ] 純Neumannの零空間、右辺の適合条件、基準値を処理。
- 完了条件: SPD問題で解析解と一致し、残差・反復上限・不正入力を検証。非SPD問題にCGを無条件適用しない。

### Phase 4 — 電磁気への最初の適用
- [ ] `GridElectromagnetism` の静電・定常電流を共通線形ソルバーへ段階移行。
- [ ] 誘電率・伝導率の材料界面、電極、絶縁領域、連結成分を検証。
- [ ] 既存Potential/Current/JouleHeat/FaceFluxの公開契約を維持。
- 完了条件: 平行平板、抵抗体、異種材料で電荷・電流収支とジュール熱を検証。旧経路との誤差・速度比較を記録。

### Phase 5 — 輸送・拡散と熱への適用
- [ ] 保存型面流束、上流差分、拡散演算を共通化。
- [ ] 陽解法の安定条件を明示し、必要に応じてBackward Euler等の陰解法を追加。
- [ ] `GridTemperatureField` に接続し、熱容量・熱源・燃焼はThermal側に保持。
- 完了条件: 断熱領域の総熱エネルギー、熱源の投入量、解析的熱拡散、失敗時の状態保持を検証。

### Phase 6 — 流体への適用
- [ ] 既存GPU Grid Fluidの配置・圧力解法を調査し、適合する演算のみ共有。
- [ ] MAC圧力投影、速度移流、粘性拡散を参照実装で検証。
- [ ] 圧力境界、固体境界、自由表面は流体側で管理。
- 完了条件: 投影後の発散ノルム、境界の非貫通、Taylor–Green vortex等の解析/収束試験を満たす。

### Phase 7 — Multigrid・CPU最適化
- [ ] プロファイルに基づきキャッシュ局所性、SIMD、タイル、Job並列化を導入。
- [ ] Geometric Multigrid（restriction、prolongation、smoother、coarse solve）を追加。
- [ ] 可変係数・境界・零空間を各レベルで整合させる。
- 完了条件: 同一誤差でPCG等との速度比較を行い、対象サイズで改善を確認。小規模問題の退行も測定。

### Phase 8 — GPU Compute Backend
- [ ] 既存RHI/Computeのバッファ、dispatch、barrier、タイムスタンプを調査。
- [ ] stencil、reduction、線形ソルバーを段階的にGPU化。
- [ ] GPU residentな場と作業領域を維持し、不要なreadbackを除去。
- 完了条件: CPU/GPUの許容誤差内一致、GPU時間・転送量・VRAM計測、同期と寿命の検証。

### Phase 9 — 動的電磁場への拡張
- [ ] Yee格子のE/H配置、離散curl、leapfrog、CFL条件を実装。
- [ ] 1D → 2D → 3D FDTD、PEC、吸収境界を段階導入。
- [ ] 準静的電磁誘導は別モデルとして必要性を評価。
- 完了条件: 波速、反射、エネルギー、離散Gauss拘束を検証。全世界のリアルタイムFDTDを前提にしない。

### Phase 10 — マルチフィジックス連成・時間管理
- [ ] JouleHeat → Thermal、速度 → 熱移流、温度 → 浮力の交換契約を定義。
- [ ] 異なる格子間の保存型転送、単位、時刻、更新世代を明示。
- [ ] PhysicsSimulationWorldでmulti-rate、dirty flag、依存順序を管理。
- 完了条件: エネルギー収支、連成の時間刻み収束、二重適用防止、無効ドメインの休止を検証。

### Phase 11 — Sparse Grid / AMR / 拡張
- [ ] 計測で必要性が確認された場合にactive tile、halo、疎格子を導入。
- [ ] AMRの粗密境界の流束整合、補間、局所時間積分を検証。
- [ ] SoftBody/FEMへの線形ソルバー再利用、粒子・格子転送を評価。
- 完了条件: 同等誤差でメモリ・処理時間が改善し、保存則を維持する。

## 6. 依存関係と優先順位

```mermaid
graph TD
  P0[0: 調査・計測] --> P1[1: Grid / Field]
  P1 --> P2[2: Operators / Boundary]
  P2 --> P3[3: Linear / Poisson]
  P3 --> P4[4: Electromagnetism]
  P3 --> P5[5: Thermal / Transport]
  P5 --> P6[6: Fluid]
  P4 --> P7[7: CPU / Multigrid]
  P6 --> P7
  P7 --> P8[8: GPU]
  P2 --> P9[9: Maxwell / Yee]
  P8 --> P10[10: Coupling / Scheduler]
  P9 --> P10
  P10 --> P11[11: Sparse / AMR]
```

Phase 9はPhase 2以降に独立した参照実装を開始できる。GPU化は必要なカーネルから先行してもよい。最初の実用マイルストーンはPhase 4、共通基盤の有効性を複数分野で示すマイルストーンはPhase 6とする。

## 7. 検証・ベンチマーク方針

| 対象 | 指標 |
|---|---|
| 微分演算 | L2/L∞誤差、格子細分化時の収束率 |
| 線形ソルバー | 相対残差、反復数、解誤差、収束失敗率 |
| 電磁気 | 電荷・電流収支、電力、Gauss拘束 |
| 熱 | 総エネルギー変化と境界流束・熱源の収支 |
| 流体 | 発散ノルム、質量、境界流束、運動エネルギー |
| 性能 | CPU/GPU ms、p50/p95、セル更新数/s、メモリ、転送量 |

格子規模は32³、64³、128³、256³を候補とし、利用可能メモリに応じて実施する。固定入力・固定精度・同一停止条件で旧実装と比較し、ウォームアップ後に複数回測定する。ハードウェア、ビルド設定、コミット、時間刻みを記録する。許容誤差は物理量と問題ごとにPhase 0で定義する。60 FPSは用途別の目標であり、全ソルバーの同時実行を保証するものではない。

## 8. 共通化しない責務・非目標

- 剛体Contact SolverやXPBDをPoisson Solverへ無理に統合しない。
- SPHカーネルと格子差分を同じ演算として扱わない。
- MACとYeeの物理量配置を同一視しない。
- 全ドメインに同一格子・同一時間刻みを強制しない。
- 初期段階でAMR、GPU、分散計算を同時実装しない。
- 既存の動作する物理ソルバーを検証なしで削除しない。

## 9. 移行ルール

各Phaseを独立した小規模PRに分割する。既存経路を保持し、参照実装 → 回帰試験 → 性能比較 → 切替 → 旧経路整理の順に進める。性能が悪化した場合は共通化の粒度を見直す。公開API変更、精度低下、保存則の変更は明示的な設計判断として記録する。

### 9.1 旧処理の廃止方針

- 重複する数値計算処理は移行期間に限り比較用として保持し、移行完了後に削除する。恒久的な二重実装を目標にしない。
- 圧力投影、材料モデル、熱源、SPH、XPBD、Yee時間発展など、物理ドメイン固有の責務は維持する。
- 計測で性能上の優位性が確認された専用処理は、共通インターフェースの特殊化として維持できる。理由と適用条件を記録する。
- 旧経路の削除条件: 解析解・回帰テスト・保存則・境界条件・機能網羅性・性能・メモリの基準を満たし、旧経路への依存が解消されていること。旧実装との一致だけを正しさの根拠にしない。
- 各実装マイルストーンは AGENTS.md の承認ゲートに従う。

## 10. 最初の実装タスク

1. DenseSDFGrid、GridElectromagnetism、GridTemperatureField、GPUGridFluidの格子・境界・演算の比較表を作る。
2. 既存テストと計測基準を確立する。
3. 最小のGridGeometryとFieldViewを追加し、既存格子とのアダプターを作る。
4. セル中心と面配置のGradient/Divergenceを実装し、解析解で検証する。
5. 可変係数Poisson演算とCPU PCGを導入し、静電場で最初の移行を行う。

この順序は提案であり、既存コードの詳細調査結果に応じて調整する。
