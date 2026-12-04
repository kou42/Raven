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
