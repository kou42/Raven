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
