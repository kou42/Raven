# ADR 0003: Execution Backendの分離
状態: 方針採用・実装詳細は提案
## 背景
CPUとGPUはメモリ、同期、寿命、実行方式が異なる。
## 決定
[Execution Backend](../Architecture/ExecutionBackend.md) に従い、Grid/StorageとExecutionを独立。CPUはSerial/SIMD/JobsのPolicy、GPUはRHI実行計画。数値契約を共有し、実装は分離する。
## 代替案
GridにBackendを埋め込む、CPU/GPU共通の万能実行API。組み合わせ増大や同期契約の隠蔽を避けるため不採用。
## 結果
CPU参照とGPU専用最適化を両立できる。対応組み合わせ、転送、barrier、残差・精度差を検証する必要がある。
