# Execution Backend

## 責務
Numerical Algorithmは何を計算するか、Gridは何を保持するか、Executionはどう実行するかを担当する。Backend選択はSolver/Batch単位。CPUの静的PolicyとGPUの実行計画を無理に同一インターフェースにしない。

## CPU
SerialExecutionを参照実装とし、ForEach/Reduce等の最小契約を実際のJob Systemに合わせて定義する。SIMDは連続stride、alignment、tail、aliasを確認し、非対応配置はSerialへ。ParallelExecutionはタイル・範囲単位に分割し、書き込み競合を避ける。halo更新完了後にStencilを開始し、縮約順序と浮動小数点差を許容誤差で評価する。小規模入力では並列化の固定費を計測する。

## GPU
既存GPUGridPoissonはFP32固定反復Jacobi、GPUParallelReduction、RHI Computeを使用。Explicit BackendではFrame前Prepare、QueueFrame内Record。CPUとGPUの配置・境界・係数・残差契約を明示する。
GPUExecutionPlanはリソース寿命、upload、dispatch、barrier、readback、失敗状態を管理。GPU residentな作業領域を再利用し、反復中のCPU同期を避ける。GPU PCG/Multigridは別段階で実装し、適応停止と縮約の同期費用を測る。

## 検証
同一問題・同等誤差でCPU/GPUを比較。FP32/FP64差、残差定義、反復数、GPU時間、転送量、論理容量、可能なら実VRAMを記録。OpenGL/Vulkan/DX12の既存経路を維持し、寿命・barrier・validationを確認する。RHIそのものの大規模改修は初期Phaseの非目標。

## Phase 6 の CPU 内積

| 経路 | 契約 |
| --- | --- |
| Serial | 連続した `double` の span を先頭から縮約する参照実装。既存の求解入口で使用する。 |
| SIMD | x64 の SSE2 を使い、2要素ずつ2レーンで加算する。非整列ロードを使用し、末尾の1要素は逐次計算する。対応しないターゲットは Serial を使用する。 |
| Jobs | 既存の JobSystem に、重ならない連続範囲を最大ワーカー数まで割り当てる。範囲ごとの和を投入順に合成する。未指定のプール、単一範囲、投入を拒否された場合は Serial を使用する。 |

入力 span は要素 stride が1で、呼び出し中に変更しない。Jobs は呼び出し側のプールとバッファを借用し、投入済みの範囲をすべて待ってから戻る。同じプールのワーカーからこの同期入口を呼ばない。Workspace は future を格納する容量を再利用し、JobSystem のタスク確保は従来どおり各投入で行う。

`SolveStatic` の実行方式指定は CG / PCG の曲率の内積に適用する。入力検証、実残差の計算、停止条件と最後の完了解の公開は従来の逐次経路と同じ。縮約順が異なる経路の比較には浮動小数点の許容誤差を使う。

## Phase 7 の GPU Poisson 実行契約

| 状態 | 計画の動作 |
| --- | --- |
| 未準備 | `Prepare` は FP32 行データ、ping-pong 解バッファ、残差バッファと縮約を準備する。準備が成功した時点でだけ計画へリソースを移す。失敗した一時バッファを解放し、同じ計画で再試行できる。 |
| 準備済み | 準備に使った Encoder からだけ `Record` を受け付ける。異なる Encoder の拒否は計画を消費しない。 |
| 記録成功 | 固定反復の重み付き Jacobi、残差ステンシル、最大絶対残差の縮約の順で記録する。各 dispatch 後に Storage barrier を置き、計画の解と残差を公開する。 |
| 記録失敗 | 部分記録済みのコマンドがリソースを参照し得るため、リソースを保持して再記録を拒否する。解と残差の参照は公開しない。 |

Explicit RHI では Frame 前に準備し、`QueueFrame` の Recorder で記録する。Compute の記録中は読み戻しを行わない。呼び出し側が最後に BufferReadback barrier を置き、解とスカラー残差のチケットを要求する。チケットは呼び出し元の計画参照を手放した後も完了まで利用でき、Explicit RHI は記録に必要な参照を GPU 完了まで保持する。

GPU PCG を追加する際は、内積と縮約を GPU 内に保持し、正の曲率・前処理・停止判定を確認できる構成から評価する。次に同じ精度で同期費用とメモリを測定する。GPU Multigrid は平滑化と粗細格子間転送、および階層ごとのリソース費用を個別に評価する。Phase 7 の実測対象は既存の固定反復 Jacobi。

## Phase 9 の Sparse GPU リソース

`GPUSparseGridResources` は現在のアクティブ順を使い、タイル座標と内部セル値を別々のストレージバッファへ転送する。座標はタイルごとに XYZ の `uint32_t` 3要素、セル値はタイルごとに X 最速の FP32 512要素。スロットの空き領域、halo と非アクティブ領域は転送対象外で、論理容量はアクティブタイル当たり 2,060 B。

空の集合、バッファ容量超過、FP32 の有限範囲外の値は転送前に拒否する。両方のバッファを確保できた場合にだけリソースを返し、途中で失敗した場合は一時参照を解放する。タイル集合や値を更新した後は、新しい座標・値のペアを準備する。

Explicit RHI では Frame 前に準備し、記録と読み戻しには同じ Encoder を使う。DX12 はバッファを最初に使う Dispatch で初期データを転送する。GPU 使用中はフレーム記録が必要な参照を保持する。読み戻しでは呼び出し側が BufferReadback barrier を置いてチケットを要求する。OpenGL では同じ Context で操作し、その破棄前に参照を解放する。今回のリソースは演算の入力となるスナップショットを保持する。


## Phase 9 の一次元 AMR GPU リソース

`GPUAMRGridResources` は共通時刻の階層を2本のストレージバッファへ転送する。階層順のレコードは親セル先頭、セル数、FP32 要素オフセット、予約ゼロの4語（各 uint32）。値は最粗階層から順に連結する。時刻は CPU 側のスナップショットに保持する。

整数範囲、バッファ容量、FP32 の範囲を検証し、両方の確保に成功した場合だけ公開する。再配置の後は両バッファを再作成する。Explicit RHI では Frame 前に準備し、読み戻しと寿命は既存の RHI 契約に従う。DX12 は最初の Dispatch で初期データを転送する。拡散計算と流束補正の GPU 実行は後続作業とする。


## Phase 9 の一次元 AMR GPU 拡散

`GPUAMRDiffusion1D` は固定 2:1 の親子2階層と最粗セル幅を受け取る。Prepare は Frame 前に行い、同じ Encoder で Record する。安定限界と FP32 の中間値の範囲を準備時に確認する。

細格子の1回目と2回目の更新を別々に記録し、各パスの後に Storage barrier を置く。3番目のパスで、同じ初期親値と各細サブステップの開始値から粗細界面の流束を再構成し、粗側を補正する。被覆粗セルには更新済みの子セル平均を設定する。閉領域の物理端の流束はゼロ。

記録成功時に、階層順の FP32 セル値と末尾2語の左右積分流束を公開する。流束は正軸方向で、単位断面積当たり。途中で失敗した場合は記録済みコマンドが参照するリソースを保持し、結果の公開と再記録を拒否する。
