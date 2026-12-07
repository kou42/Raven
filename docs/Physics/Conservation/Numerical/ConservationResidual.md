# ConservationResidual — 数値的保存性

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Integral Conservation](../Continuum/IntegralConservation.md)。

## 共通残差
R_n=Q_{n+1}−Q_n−In+Out−Source+Sink。全交換量は同一時間区間の積分値。符号付き残差、ノルム、最大局所残差、累積符号付き残差 ΣR_n、累積絶対残差 Σ||R_n|| を区別。固定範囲・連続した計測では累積符号付き残差は端点収支と一致する。
判定 ||R||≤atol+rtol scale。atol は物理量と同じ単位、rtol は無次元。scale は初期量、交換量、成分の代表値など明示した非負量。ゼロ近傍では絶対許容差を使用。未計測・非有限・無効・許容超過を区別する。ベクトル量は同一慣性座標・原点で比較。
## 誤差の分類
物理散逸（熱・摩擦等）、未モデル化エネルギー、境界交換、離散化誤差、反復解法誤差、丸め、転送誤差を分離。数値散逸は物理的熱生成と自動的に同一視しない。保存残差ゼロでも解が正確とは限らない。時間刻み・空間解像度・反復許容差を変え収束と長時間ドリフトを評価。加算順序・並列 reduction・補償和も検討。
## Raven
OrbitalDiagnostics、熱エネルギー、YeeFDTD 診断は既存候補。GridTransport の UnstableStep と無効入力は正常更新として集計しない。AMR補正・転送の範囲外量を区別する。共通診断API・閾値は後続設計。検証: 既知流束、ゼロ基準、相殺する局所誤差、長時間振動、NaN、失敗ステップ、単位変換。
