# Grid / Storage Policy

## 現状
GridGeometry、GridLayout、FieldView<T>を維持する。GridLayoutはCell/Face/Edge配置と軸を明示。FieldViewは非所有でstrideを持つ。SparseTileGridは固定8³ active tile、1セル面halo、ゼロ背景、double、7点Laplacianを持つCPU参照実装。AMRDiffusion1Dは固定2:1パッチの保存型参照実装。

## 目標
Geometry（原点、幅、解像度）、Layout（配置、stride）、Storage（所有）、View（非所有）、Boundary（領域外とinactive）、Stencil（演算）を分離する。Viewの寿命は所有側が保証し、再確保・regrid時に無効化する。Read/Write/Tile/Haloの能力を小さなConceptで表現し、全格子に同じ機能を強制しない。

Denseは連続アクセスを優先し、Sparseはタイル内の連続ループを利用する。SparseTileGrid::ApplyLaplacianを互換Wrapperとして維持しつつ、halo準備とStencilを分離する。inactiveゼロと物理Dirichletを同一視しない。面haloだけで足りない補間には辺・角の契約を追加する。

## Phase 2 の契約

| 役割 | 実装と前提 |
| --- | --- |
| 形状と配置 | `GridGeometry` が原点・セル幅・解像度を持ち、`GridLayout` がサンプルの extent・オフセット・連続 stride を定義する。 |
| 非所有参照 | `FieldView<T>` は span と配置、要素単位の stride を持つ。`DenseGridView<T>` は `FieldView` の連続配置用検証を再利用し、X 最速で連続したストレージだけを受け付ける。 |
| 格子の能力 | `GridFieldValue` は float・double とその const 版に限定する。`ReadableGrid` は配置情報と範囲検査付きのポインタ取得を要求する。`WritableGrid` は要素が書き込み可能なビューに限定する。 |
| タイルストレージ | `SparseTileGrid` は固定 active 集合、タイルインデックスとデータを所有する。`TileView` は参照専用で、8³ の内部と周囲に1セル分の領域がある固定長バッファを参照する。 |
| Halo・背景 | Halo 準備は隣接 active タイルの面をコピーする。inactive タイルと領域外に接する面は互換経路のゼロ背景で埋める。物理モデルの Dirichlet 境界条件は、その呼び出し側で扱う。 |
| Stencil | `ApplyLaplacian` は出力数とセル幅を検証し、面 halo を準備して `ApplyLaplacian7Point` を呼ぶ。演算は X 最速の内部セル順に、active タイル入力順の出力へ書き込む。辺・角は読み取らない。 |

所有側はビューと取得済みポインタを使っている間、バッファの生存とアドレスを保証する。再確保や所有領域の破棄が起きた場合は、次に参照する前にビューを作り直す。`const FieldView<T>` や `const DenseGridView<T>` はビュー自体の const 性を表す。要素を読み取り専用にする場合は `T` に const を付ける。

7点ステンシルに渡すタイルは、最後のセル更新後に面 halo を準備したものを使用する。出力は入力と重複させない。互換入口は不正なセル幅や出力タイル数を検出すると、halo 準備と出力の書き込みより前に失敗を返す。

## Sparse拡張
active追加削除 → pool → index → halo → gradient/divergence → advection → Poisson → GPU resource → Fluid統合。更新前に必要な隣接領域を確保し、並列実行中はactive集合を固定する。占有率、halo費用、再配置費用を測定しDense切替を判断する。

### Phase 9 の動的タイル

`AddTile` と `RemoveTile` はセル座標と区別してタイル座標を受け取る。追加は末尾にゼロ初期化し、削除は残るタイルを同じ相対順で詰める。範囲外、重複追加、inactive タイルの削除は失敗を返す。追加時は座標列とデータ列が揃った後に索引を確定する。

`GetActiveTiles` は非所有の参照。追加・削除の後は取得し直し、その順序と件数で `ApplyLaplacian` の出力を用意する。利用中にアクティブ集合を変更しない。集合の変更後は、次の演算開始時に面 halo を取り直す。削除された隣接タイルの面にはゼロ背景を使い、再追加したタイルの内部セルもゼロから始まる。

ストレージは既存の連続配列と密なタイル索引を使う。削除コストは詰めるタイル数に依存する。タイルプールと疎な索引の契約は次節を参照。

### Phase 9 のタイルプールと索引

`SparseTileGrid` は出力順のタイル座標と、各座標に対応するプールのスロットを並べて保持する。索引は active 座標だけを `FlatHashMap` で引く。格子全域を覆う索引配列の確保を避けるため、索引の容量はアクティブ数と更新履歴に依存する。

削除時はスロットを空きリストへ戻し、出力順の座標とスロット番号を詰める。タイル本体は移動しない。再追加時にスロット全体をゼロにし、面 halo は演算前に現在の索引から更新する。プールの再確保やアクティブ集合の変更をまたいで非所有参照を保持しない。削除後もプールの容量は次の追加に備えて保持する。

`FlatHashMap` が借用するアロケータは索引と同じオブジェクトに所有する。コピー時は独立した索引を再構築し、移動時は索引とアロケータをまとめて移す。索引とプールの論理容量は個別に取得できる。

### Phase 9 の面 halo 更新

最初の `ApplyLaplacian` と、アクティブタイルの追加・削除後は全アクティブタイルの面を再準備する。その後は、`Set` が面上の内部セルに書き込んだときだけ、アクティブな隣接タイルの反対側の面を更新対象にする。角の内部セルは最大3面へ通知する。タイルの面に接しない内部セルの書き込みは halo に影響しない。

面の更新対象はプールのスロットごとに保持する。入力検証に成功した `ApplyLaplacian` で、更新対象の面を実際の隣接値またはゼロ背景で埋める。変更のない呼び出しは halo の走査を省く。部分更新ではアクティブスロットを走査し、面フラグのないスロットのコピーを省く。

タイル集合を編集した後は全アクティブ面を更新するため、削除・再追加でスロット番号が再利用されても、前の内容を読まない。

### Phase 9 の Sparse 勾配・発散

`ApplyGradient` はセル中心の値から、各面で正軸方向の差分を求める。面 halo を `ApplyLaplacian` と共有し、inactive と領域外のセルには既存のゼロ背景を使う。

`FaceTileValues` は X・Y・Z の成分順で、各成分は X 最速。その成分の軸に9面、残る2軸に8サンプルずつを持つ。共有面は両タイルに同じ向きで格納する。勾配は共有面の両コピーに同じ値を出力する。

`ApplyDivergence` は呼び出し側が用意した面から、各セルの正側と負側の差をセル幅で割り、3軸分を加える。共有面の両コピーには同じ値を渡すと、隣接セルで寄与が相殺される。inactive や領域外に接する面の値は呼び出し側が用意する。

入出力のタイル数と順序は現在の `GetActiveTiles` に合わせ、集合変更後は面入力も詰め直す。セル幅が正の有限値で逆数も有限であることと、入出力の件数を出力前に検証する。発散のセル出力は X 最速。

## AMR拡張
AMRHierarchyは実行時のLevel/Patch管理、AMRPatchは局所格子、Refinementは細分化判定、Transferはprolongation/restriction、FluxRegisterは積算界面流束、HaloExchangeは境界交換を担当。粗細格子のセル平均、体積重み、時間同期、覆われた粗セルの二重計上防止を契約化する。
固定1D回帰 → Patch分離 → Transfer整理 → 固定2D → 固定3D → FluxRegister/Refluxing共通化 → 多階層 → refinement/coarsening → regridding → Thermal/Fluid → GPU。保存則は固定Patch段階から検証する。

Sparseは計算領域削減、AMRは局所解像度変更が目的。単一万能Gridへ統合しない。AMRの性能は同等誤差の一様格子と比較する。
