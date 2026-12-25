# Physics Numerical Architecture Phase 1 の責務と依存関係

棚卸し対象は `07416a07d109d5c8057bb5361d7f660e07f7085a`。ソースのパスは、特記のない限り `Root/Root/Raven/Physics` からの相対パス。[物理の階層設計](PhysicsArchitecture.md) · [数値層の目標設計](NumericalArchitecture.md) · [Execution の契約](ExecutionBackend.md)

## World・Domain・Solver の境界

| 層 | 現行経路と責務 |
| --- | --- |
| World | `PhysicsSimulationWorld` は入力時刻と姿勢を確定し、外力 → 剛体 → 流体 → ソフトボディ → 熱の順で進める。流体更新後の速度を熱連成へ渡し、tick と時刻を伝える。非所有の SoftBody Registry と出力同期を管理する。 |
| Domain | 材料と単位、境界の物理的な意味、係数・ソース・時間刻みの選択、結果の公開を担当する。 |
| Solver | Domain からステップまたは求解単位で呼ばれる入口。現行では Participant、Domain 内の具体関数、`LinearMethod` の選択などで表現される。実行時選択が必要な経路はこの粒度で委譲する。 |
| Numerical | 組み立て済みの係数・境界・配置を受け、微分、補間、輸送、線形求解を行い、状態と診断値を返す。 |
| Grid / Storage | Geometry、配置、stride、バッファの所有とアクセスを扱う。`FieldView` は span を保持する非所有ビューで、参照元の破棄や再配置で無効になる。 |
| Execution | CPU の処理順序・並列度、GPU のリソース寿命とコマンドを管理する。GPU Poisson の Explicit Backend は Frame 前に `Prepare`、`QueueFrame` の Recorder 内で `Record` を実行し、呼び出し側が readback を要求する。 |

```mermaid
flowchart TD
    W["World"] --> D["Domain"]
    D --> S["Solver"]
    S --> N["Numerical"]
    N --> G["Grid / Storage"]
    N --> E["Execution"]
```

矢印は利用方向を示す。Grid / Storage と Execution は独立した軸。Numerical から Scene や個別 Domain への逆依存は禁止する。連成時刻と世代管理は World / Coupling が担う。GPU の実行計画は RHI リソースを保持し、CPU の非所有ビューは CPU 側で扱う。

## Numerical の棚卸し

| モジュール | 現行の責務と直接依存 | 段階移行で維持する境界 |
| --- | --- | --- |
| Core | Phase 1 で共通ディレクトリを追加。現行の状態型は線形・輸送などの各モジュールにある。 | 複数モジュールに必要な型制約と共通状態を扱う。依存は標準ライブラリ。 |
| Grid | `GridGeometry`、`GridLayout`、`FieldView`、`SparseTileGrid`。Numerical 内では Grid 内で完結。 | 幾何、配置、所有、アクセスと halo の境界を明示する。 |
| Boundary | `GridBoundary` が境界種別・値と各軸の両側を表現。Grid に依存する。 | 領域外アクセス、流束符号、inactive tile の意味を定義する。物理量ごとの境界選択は Domain が行う。 |
| Operators | `GridDifferential` に勾配・発散・curl・Laplacian。Grid と Boundary に依存する。 | 配置と境界を入口で検証し、内部演算へ検証済み入力を渡す。 |
| Interpolation | Phase 1 で共通ディレクトリを追加。現行の MAC 速度補間は `Fluid/MacFluidReference.cpp` の `Sample` にある。 | Grid と Boundary を使う配置付きサンプリング。移流の時間積分は Transport が扱う。 |
| Transport | `GridTransport` が閉領域のセル差分と安定判定を返す。Grid と `Raven/Math/MathVector.h` を利用。`AMRDiffusion1D` は固定 2:1 の保存型参照経路。 | 移流・拡散・保存型面流束を扱い、必要な Operators と Interpolation を使う。 |
| Linear | `LinearOperator`、Jacobi / CG / PCG、`LinearWorkspace`、`PoissonOperator`、`GeometricMultigrid`。Poisson 経由で Operators に依存する。 | 行列フリー演算子、作業領域、停止条件。`Apply` はベクトル全体の契約を維持する。 |
| Execution | `GPUGridPoisson` は Linear の Poisson と Renderer の `GPUParallelReduction` に依存する。 | GPU の準備・記録・資源寿命と CPU 実行 Policy の境界。CPU/GPU の残差定義を比較条件に明記する。 |

```mermaid
flowchart LR
    B["Boundary"] --> G["Grid"]
    O["Operators"] --> B
    O --> G
    T["Transport"] --> G
    T --> M["Raven Math"]
    L["Linear"] --> O
    E["Execution"] --> L
    E --> R["Renderer Compute / RHI"]
```

図は現行のモジュール間の直接 include を示す。`PoissonOperator` は `GPUGridPoisson` と `GeometricMultigrid` を `friend` 宣言し、内部データへのアクセスを許可している。GPU 実行計画と Linear の内部表現の結合は、Execution の移行時に再評価する。

## Domain から数値層への経路

| 呼び出し側 | 数値層へ渡すものと返り値 |
| --- | --- |
| `Thermal/GridTemperatureField.cpp` | `ComputeClosedGridTransport` に格子、速度、温度、熱容量とコンダクタンスから算出した無次元拡散係数を渡す。セル差分と失敗状態を受け取り、成功時に熱源を加えて結果を公開する。 |
| `Electromagnetism/GridElectromagnetism.cpp` | Domain 内で材料・電極・ソースから線形演算子と右辺を組み立てて `numerical::Solve` に渡す。物理単位の診断は Domain 側で計算する。 |
| `Electromagnetism/YeeFDTD.cpp` | 辺・面の配置に合う curl を呼ぶ。媒質と時間積分、吸収境界の扱いは Yee 側にある。 |
| `Fluid/MacFluidReference.cpp` | 面速度から圧力問題を作り、`PoissonOperator` と線形求解を使用して速度を補正する。 |
| `Field/DenseSDF.h` | Numerical の `FieldView` を使う。依存方向は Field から Grid。 |

## 静的確認

Numerical の実装・ヘッダー・テンプレート定義23ファイルを起点に、引用符付きのリポジトリ内 include を相対位置と Raven の include root から解決し、到達した Raven ファイル29件を深さ優先で走査した。循環は0件、Scene・個別 Domain への逆依存も0件。対象は Raven 内の include で、型レベルの結合は上の棚卸しに記載した。

### 再検証（d05211a3）

同じ方法で Numerical 配下の .cpp、.h、.inl 計69件を起点に走査した。到達した113件のうち、Numerical 外の44件は Core、Math、Renderer に属する。循環と Scene・個別 Domain への逆依存はともに0件。上の責務表と依存図は初回の棚卸し時点を示す。


Core と Interpolation の README はソースツリーの配置を示す。C++ の Visual Studio 登録は既存の `Raven.Runtime.Items.props` と `Raven.Runtime.vcxproj.filters` を参照する。回帰の実行結果は [進捗記録](../Roadmap/ImplementationProgress.md) に記載する。
