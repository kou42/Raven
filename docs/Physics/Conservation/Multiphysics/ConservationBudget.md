# ConservationBudget — 連成物理の保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Conservation Residual](../Numerical/ConservationResidual.md)。

## 統合収支
各系 a の Q_after−Q_before=In−Out+Source−Sink+Σ_b X_{b→a}−Σ_b X_{a→b}+R_a。交換 X は符号・方向・単位を明示した区間積分量。内部交換は全体系の和で相殺する。外部境界・外部リザーバは相殺対象外。質量・電荷移動では移動物質の運動量・角運動量・エネルギーも整合させる。質量移動の ΔP=∫v dm、ΔL=∫(x−O)×v dm（内部自転は別途）、電荷は連続式に従う。粒子生成・消滅や化学種反応はモデルに応じた source/sink とし、基本保存量の物理的生成を安易に仮定しない。
## Exchange Ledger の論理契約
交換ID、送受信系ID、物理量と単位、区間開始終了、tick/substep、座標系・原点、作用点、交換種別、実際に受理された量、状態（予定・適用済み・失敗・未計測）を記録候補とする。一つの交換記録に両端点の実受理量を別々の符号付き値で保持し、片側から反対側を導出しない。交換IDの照合で二重計上を防ぐ。記録だけで保存を保証せず、独立した状態集計と比較する。部分成功時は実際に適用された側を記録し、不整合を隠さない。未計測はゼロではない。具体的な型/APIは後続設計。
## 時間同期
共通固定区間 [t_n,t_{n+1}] で Before→各domain更新と交換→After→残差評価。subcycling の交換量は区間積分して同期点で比較。遅延GPU結果は対応tick/generationへ紐付け、異時刻の状態を混ぜない。再試行・重複イベント・失敗・トポロジ変更の扱いを定義する。全domainの原子的更新を既存機能と仮定しない。
## Ravenとの対応
PhysicsSimulationWorld.cpp は StepSimulation と SynchronizeOutputs を分離し、Fluid coupling と SoftBody反力を固定step内で処理。GridThermalCoupling は StepScheduled と成功時 stamp/generation を持つ。Fluid coupling measurement は固定時間・回数とスカラー統計を蓄積する。これらを同期・診断の接続候補とし、共通 ledger や全域収支の実装済み判定は行わない。
## 検証
内部交換相殺、外部流入出、質量・電荷移動、複数domain、非同期、substep、失敗・再試行、重複ID、未計測、座標変換、分裂・合体、局所と全域残差。
