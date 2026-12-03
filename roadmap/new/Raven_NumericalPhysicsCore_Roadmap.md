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

### 3.1 動的・静的ポリモーフィズムの使い分け

基本原則は「外側は実行時ディスパッチ、内側は静的ポリモーフィズムとデータ指向設計」とする。共通化による抽象化コストを数値計算の内部ループに持ち込まない。

| 層 | 採用方針 |
|---|---|
| Runtime | World管理、Solver・Backend選択は必要に応じて virtual / enum 等で実行時に選択 |
| Numerical Algorithm | 関数・クラステンプレート、Concepts、必要最小限の Policy-Based Design |
| Numerical Kernel | 非仮想関数、インライン化可能な演算、if constexpr、必要に応じた特殊化 |
| Execution | CPUのSoA・SIMD・Job並列化、GPUのCompute Shaderと一括dispatch |

- 仮想関数は Solver / Grid / Batch 単位の Step、Solve、Execute、Apply 等に限定することを基本とする。固定型で十分なら通常の関数を優先し、既存Worldに仮想基底を強制しない。
- セル、粒子、近傍粒子、拘束、行列要素ごとのHot Loopでは、virtual、関数ポインタ、std::function 等の間接呼び出しを原則回避する。線形演算子のベクトル全体への Apply は許容する。
- Grid / Field の型・配置・精度には必要に応じてクラステンプレートを使用し、微分演算やStencilには関数テンプレートまたは通常の非仮想関数を使用する。
- Concepts（C++20）は既存ビルド設定と整合する場合に型制約として使用する。Concepts自体は高速化を保証しない。
- Policy-Based Design は演算子、反復アルゴリズム、前処理等の独立した責務に適用する。Backendも契約が整合する場合に限り共有し、CPUとGPUの実行・メモリモデルを無理に統一しない。
- CRTPは共通処理を基底クラスで提供する必要がある場合に限る。単純な演算では関数テンプレートを優先する。
- if constexpr、オーバーロード、テンプレート特殊化は次元・配置・SIMD等の有効な静的差異に使用する。材料係数、境界値、時間刻み等の実行時データは通常のデータとして保持する。
- テンプレートは AGENTS.md に従い原則 .h + .inl に分離する。組み合わせの爆発、コンパイル時間、バイナリサイズ、命令キャッシュへの影響を考慮する。
- SoA、連続メモリ、作業領域の再利用、境界と内部セルの処理分離を検討する。静的ディスパッチだけでSIMD化や高速化が保証されるとはみなさない。
- Releaseビルドのベンチマーク、コンパイラのベクトル化診断、必要に応じた生成命令の確認で判断する。脱仮想化済みの呼び出しや性能上問題のない既存処理を機械的に置換しない。

既に完了したPhase 0・1の記録は維持する。追加方針との整合性は次の承認済みマイルストーンで必要範囲を確認し、既存実装の全面改修は前提としない。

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
- [ ] Phase 0・1の既存成果を参照し、対象経路の間接呼び出しと Grid / FieldView の型契約を確認。内部セルの演算は静的ディスパッチを基本とする。
- [x] Gradient、Divergence、Curl、Laplacianを配置別に実装。
- [x] Dirichlet、Neumann、Periodic、指定面流束を明示的に扱う。
- [x] MAC/Yeeで整合する離散演算子を構築。材料界面の係数補間は物理モデルに合わせる。
- 完了条件: 解析関数の収束試験、適用可能な配置で div(curl)=0、curl(grad)=0、Laplacian=div(grad) を検証。

実装契約: MAC の Gradient はセルから正軸面、Divergence は正軸面からセルへ写す。Yee の Curl は辺から面へ、双対の Curl は周囲の4面が揃う内部辺へ写す。Laplacian は係数 1 の面微分を Divergence と同じ差分で合成する。面係数は物理モデル側が選び、Gradient の呼び出しに渡す。境界値と外向き法線微分・流束の符号は `GridBoundary` で明示する。周期軸は両端で同じ面係数を渡し、両端の面が同一の継ぎ目を表す。Dirichlet 面の微分は面値と最近傍セル中心の半セル差分で評価する。

検証: Debug / Release x64 で `--test-grid-differential` が成功。異方間隔の格子で 3 つの離散恒等式を絶対誤差 `1e-11` 以下で確認した。格子幅を半分にすると、周期 Laplacian の最大誤差は `3.92696` 分の1、Dirichlet 面 Gradient の最大誤差は `1.99518` 分の1になった。Debug の静電・熱・CPU SPH と Release の OpenGL 格子流体／SDF・Scene Fluid 回帰も合格した。

### Phase 3 — 線形ソルバー・Poisson基盤
- [x] 演算子・反復法・前処理の契約を定義し、必要に応じてテンプレートPolicyとConceptsで組み合わせる。実行時選択はSolve / Apply等の一括処理境界に置く。
- [x] 行列フリー `LinearOperator`、作業領域、残差・停止条件・失敗状態を定義。
- [x] Jacobi参照実装、CG、Jacobi前処理付きPCGを実装。
- [x] 可変係数の -div(a grad x)=b を面流束ベースで構築。
- [x] 純Neumannの零空間、右辺の適合条件、基準値を処理。
- 完了条件: SPD問題で解析解と一致し、残差・反復上限・不正入力を検証。非SPD問題にCGを無条件適用しない。

実装契約: CPU の `double` で行列フリー演算子を扱い、Jacobi と Jacobi 前処理は演算子から対角を取得する。CG / PCG では構築側が SPD を保証した演算子を受け付け、反復中も正の曲率と有限性を確認する。停止判定は実残差の L2 ノルムを使う。

Poisson は正の面係数を取り込み、同じ内部面流束を隣接セルに反対符号で配る。境界の既知項は右辺に移す。Dirichlet を持たない場合は、境界項込みの右辺の平均が最大絶対値に対する許容比率内であることを確認し、丸め誤差分を補正する。セル `(0,0,0)` に基準値を入れ、対称性を保ったまま対応する行と列を処理する。

検証: Debug / Release x64 のビルドと `--test-linear-solver`、`--test-numerical-grid`、`--test-grid-differential`、静電・熱の回帰が成功。CPU SPH の SelfTests は Debug で合格。可変係数・Neumann／指定流束・周期 Poisson の既知解を絶対誤差 `1e-9` 以下で確認した。

### Phase 4 — 電磁気への最初の適用
- [x] `GridElectromagnetism` の静電・定常電流を共通線形ソルバーへ段階移行。
- [x] 誘電率・伝導率の材料界面、電極、絶縁領域、連結成分を検証。
- [x] 既存Potential/Current/JouleHeat/FaceFluxの公開契約を維持。
- 完了条件: 平行平板、抵抗体、異種材料で電荷・電流収支とジュール熱を検証。旧経路との誤差・速度比較を記録。

実装契約: 電磁気が調和平均の面係数、内部電極、絶縁による連結成分を管理し、固定電位の列を右辺へ移して自由セルだけを共通 PCG に渡す。解は既存のセル順に戻し、面流束・電場・電流密度・ジュール熱を従来と同じ公開形式で生成する。最終判定と診断値には物理単位で再計算した自由セルの最大残差を使う。

検証: Debug / Release x64 のビルドと、線形ソルバー・静電／定常電流・熱連成の SelfTests が成功。[ベースライン](Raven_NumericalPhysicsCore_Phase0_Baseline.md#phase-4-での再計測)に `32³` から `256³` の旧・新経路を記録した。共通 PCG で反復数と誤差は減少し、この固定入力では CPU 時間が約 26〜45% 増加した。

### Phase 5 — 輸送・拡散と熱への適用
- [x] 保存型面流束、上流差分、拡散演算を共通化。
- [x] 陽解法の安定条件を明示。陰解法は必要になった段階で追加する。
- [x] `GridTemperatureField` に接続し、熱容量・熱源・燃焼はThermal側に保持。
- 完了条件: 断熱領域の総熱エネルギー、熱源の投入量、解析的熱拡散、失敗時の状態保持を検証。

実装契約: Numerical の閉領域輸送は各内部面で一次上流移流と拡散を合成し、同じ増減を両側のセルに逆符号で加える。流出係数の合計が 1 を超えるステップは拒否し、1 ちょうどは受理する。Thermal は熱伝導率とセル熱容量から無次元拡散係数を求め、体積・粒子熱源を加えた結果が妥当な場合に温度を確定する。燃焼後の燃料の確定は既存の連成処理が行う。

検証: Debug / Release x64 のビルド、熱格子・格子基盤・離散演算・線形ソルバー・電磁気の SelfTests が成功。断熱拡散で格子幅を半分、時間刻みを 1/4 にすると最大温度誤差が `0.0270618 K` から `0.00686665 K` に減少した。正負の移流、熱源の `12 J`、安定限界の受理と直上の拒否、失敗時の温度・燃料保持を確認した。OpenGL 格子流体／SDF と熱連成の統合テストも合格し、熱収支誤差は `0 J`。

### Phase 6 — 流体への適用
- [x] 既存GPU Grid Fluidの配置・圧力解法を調査し、適合する演算のみ共有。
- [x] MAC圧力投影、速度移流、粘性拡散を参照実装で検証。
- [x] 圧力境界、固体境界、自由表面は流体側で管理。
- 完了条件: 投影後の発散ノルム、境界の非貫通、Taylor–Green vortex等の解析/収束試験を満たす。

配置の調査: 既存の `GPUGridFluid.comp` はセル中心の速度を戻り追跡して三線形補間し、近傍速度による陽的粘性を加える。SDF との衝突は粒子側で処理し、格子には圧力投影がない。Phase 6 の CPU 参照実装は面中心速度を使い、Numerical の配置、Divergence、Gradient、Poisson、PCG を圧力投影に再利用する。速度移流は面ごとの三線形半ラグランジュ法、粘性拡散は陽的中央差分とする。

境界の契約: 矩形領域の静止壁は法線速度ゼロ・接線自由すべり、周期軸は両端の重複面を一つの流束に揃える。自由表面は領域境界の指定圧力インパルスとして扱う。自由表面がない領域は右辺の適合性を検査し、基準セルの圧力を固定する。GPU 経路、領域内部の固体・自由表面、界面追跡はこの参照実装の対象外。

検証: Debug / Release x64 のビルドと `--test-mac-fluid` が成功。異方格子で発散 L2 ノルムが `15.4713 → 1.51e-14` に減少し、壁面の法線速度ゼロ、周期端の同一流束、自由表面の指定圧力を確認した。周期移流の 1 セル移動は期待値と一致。Taylor–Green 渦の粘性減衰では格子幅を半分、時間刻みを 1/4 にすると最大誤差が `0.00174968 → 0.000470546` に減った。格子・離散差分・線形解法・熱格子、OpenGL Grid Fluid／SDF および Scene Fluid の回帰は合格。

### Phase 7 — Multigrid・CPU最適化
- [x] ReleaseでHot Loopの間接呼び出し、インライン化、ベクトル化診断と生成命令を確認し、同等精度で性能を比較する。
- [x] 近傍番地の事前計算と連続配列の縮約を導入。SIMD・タイル・Job並列化は追加計測の候補とする。
- [x] Geometric Multigrid（restriction、prolongation、smoother、coarse solve）を追加。
- [x] 可変係数・境界・零空間を各レベルで整合させる。
- 完了条件: 同一誤差でPCG等との速度比較を行い、対象サイズで改善を確認。小規模問題の退行も測定。

実装契約: 幾何 V-cycle は各軸を 2 セルずつ集約し、区分一定補間とその転置により Galerkin 粗格子を作る。境界・基準セルの列消去による対角寄与と材料界面・周期端の結合を継承する。減衰 Jacobi で前後を平滑化し、最粗格子は Cholesky 分解で解く。作業領域は階層に保持する。

CPU 診断: MSVC 14.44 x64 の `/O2 /fp:precise /Qvec-report:2 /FAcs` で確認した。共通 CG/PCG の間接呼び出しは演算子・対角の一括処理境界にあり、Multigrid の平滑化には `ApplyRow` の呼び出しが残らない。階層構築時に近傍の番地を確定し、反復中のセル近傍の座標割り算を省いた。L2 ノルムは要素ごとの `hypot` をスケール付き二乗和に置き換えた。厳密な浮動小数点設定では主な縮約・平滑化ループに C5002 が出て、生成命令は主にスカラー `mulsd`。明示 SIMD、タイル化、Job 並列化は今後の計測候補。テンプレートの方式別インスタンスは追加していない。

比較: Windows、Core i9-10900K、Release x64 の `--benchmark-multigrid`。可変係数の異方格子、ゼロ初期値、相対 L2 残差 `1e-9` と既知解への最大絶対誤差 `1e-6` を共通基準とした。1 回ウォームアップ後の 3 回の中央値を記録。共通 Poisson 演算子と固定入力の作成は計測外。PCG の求解時間は作業配列の確保を含む。

| 格子 | 方式 | 準備 ms | 求解 ms | 合計 ms | 反復 / V-cycle |
| ---: | --- | ---: | ---: | ---: | ---: |
| 8³ | PCG | 0.0002 | 1.4563 | 1.4566 | 44 |
| 8³ | Multigrid | 0.0456 | 0.6118 | 0.6574 | 29 |
| 32³ | PCG | 0.0379 | 431.9782 | 432.0161 | 189 |
| 32³ | Multigrid | 2.7776 | 168.4080 | 171.1413 | 115 |
| 64³ | PCG | 0.2765 | 7300.5909 | 7300.8674 | 381 |
| 64³ | Multigrid | 23.6399 | 3908.4988 | 3932.2704 | 228 |

Debug / Release x64 のビルドと、奇数サイズの可変係数・周期端を含む純 Neumann の専用検証が成功。格子、離散差分、線形解法、MAC 流体、電磁気、熱格子の回帰も合格。V-cycle 数は今回の規模範囲で増加しており、係数比や境界条件を変えた場合の性能は別途検証する。

### Phase 8 — GPU Compute Backend
- [x] Backend選択はSolver / Batch / Dispatch単位とし、セル単位の実行時ディスパッチを避ける。GPU固有のリソース・同期契約を維持する。
- [x] 既存RHI/Computeのバッファ、dispatch、barrier、タイムスタンプを調査。
- [x] stencil、reduction、固定反復 Jacobi を GPU 化。
- [x] GPU residentな場と作業領域を維持し、不要なreadbackを除去。
- 完了条件: CPU/GPUの許容誤差内一致、GPU時間・転送量・VRAM計測、同期と寿命の検証。

実装契約: GPU 参照経路は、CPU の Poisson 演算子と整形済み右辺から FP32 のステンシルを一括作成する。Dirichlet 寄与、周期端、基準セルの列消去を CPU と同様に扱う。重み付き Jacobi の固定反復で 2 本の解バッファを交互に使い、各 dispatch 後に Storage Barrier を記録する。最後に最大絶対残差を `GPUParallelReduction` で求める。OpenGL は同一 Context、Vulkan/DX12 は Frame 前に準備し QueueFrame 内で記録する。結果の Readback は消費側が必要なときだけ要求する。

再現方法: `RavenUIGPUTest=true` でビルドし、`Root/Root` を作業ディレクトリにして `RavenUIGPUTests.exe --poisson=opengl|vulkan|dx12` のいずれかを実行する。Explicit Backend 用に `GridPoisson` と `Reduction` の `.comp` を SDK の `glslc`、`.hlsl` を `dxc -T cs_6_0 -E CSMain` でコンパイルし、`Root/Tests/x64/ComputeShaders` に同名の `.spv` と `.dxil` を置く。

検証: RTX 3080（ドライバー 610.60）で通常版・GPU テスト版の Debug / Release x64 ビルドと、OpenGL / Vulkan / DX12 の統合検証が成功した。可変係数の `7×5×3` 格子で 256 反復、周期端を含む純 Neumann の `2×2×1` 格子で 257 反復を実行。計画解放後に結果を取得し、CPU 解析解との照合、CPU で再評価した残差、反復中の Readback がゼロであることを確認した。DX12 の GPU-Based Validation を有効にした Debug 実行と既存 Reduction の 3 Backend 回帰も合格した。

| Backend | 105 セル GPU 時間 ms | 105 セル最大解差 | 105 セル GPU 最大残差 | 4 セル GPU 時間 ms |
| --- | ---: | ---: | ---: | ---: |
| OpenGL | 2.250 | 5.25e-6 | 9.35e-5 | 2.020 |
| Vulkan | 0.432 | 5.01e-6 | 8.96e-5 | 0.385 |
| DirectX 12 | 0.989 | 5.01e-6 | 8.96e-5 | 0.946 |

時刻は Release の単発 GPU timestamp（反復・残差集約のみ）。105 セルでは求解計画の直接アップロード `6,736 B`、最終 Readback `424 B`、Reduction を含む論理バッファ確保 `7,620 B`。4 セルでは順に `272 B`、`20 B`、`324 B`。WDDM 下の NVIDIA ツールはプロセス別使用量を N/A と報告したため、VRAM 常駐の実測値は得られていない。既定ソルバーは現状維持。GPU PCG、Multigrid、適応停止と大規模格子の性能評価は今後の対象。

### Phase 9 — 動的電磁場への拡張
- [x] Yee格子のE/H配置、離散curl、leapfrog、CFL条件を実装。
- [x] 1D・2D・3D FDTD、PEC、吸収境界を参照実装で検証。
- [x] 準静的電磁誘導は別モデルとして必要性を評価。
- 完了条件: 波速、反射、エネルギー、離散Gauss拘束を検証。全世界のリアルタイムFDTDを前提にしない。

実装契約: 均質・無電荷の CPU Yee FDTD。E を辺中心、H を面中心で保持し、H を `t-dt/2 → t+dt/2`、続いて E を `t → t+dt` に更新する。幅 1 の軸は一様とし、CFL は有効軸の `c·dt·sqrt(sum(1/h²)) ≤ 1` で判定する。周期端は重複面を同期し、PEC では接線 E と法線 H をゼロにする。吸収層は外周 PEC の手前で位置に応じて E/H を減衰させる。Gauss 診断と半ステップ間の H の内積を使うエネルギー診断は周期・無損失領域に適用する。

準静的誘導: 対象領域を横断する波の伝搬時間が現象の時間尺度より十分短い場合は、全波動 FDTD と別に準静的モデルを検討する。導体で変位電流を省略する際は、角周波数・誘電率の積と導電率の比も評価する。準静的誘導の求解とシーンへの組み込みは今後の対象。

検証: `--test-yee-fdtd` で、1D の波速は参照値 1 と一致し、PEC の反射ピークは `-0.999825`。32 セルの吸収層では、法線入射後の E² の総和が同時刻の PEC ケースの `1.21e-5` 倍になった。周期 2D / 3D の相対エネルギー変動は最大 `3.45e-15`、離散 `div D` / `div B` の最大絶対値は `1.06e-14` 以下。CFL 超過と時間刻み変更の拒否時に E・H・時刻を保持した。法線入射の減衰層、均質媒体、無電荷、CPU を検証範囲とする。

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
