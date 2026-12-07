# TheoryReview — Phase 0 横断レビュー

基準コミット: 57febe476015a0277e4c85507053536b764fa15e
対象: 基準コミットの Conservation 配下33 Markdown 全文。理論・記述の静的レビューであり、外部文献照合・実行検証・ユーザー承認ではない。

## 修正記録
| 対象 | 修正 |
|---|---|
| README | 移動境界テンソル、運動量の系条件、熱源単位、U(1)の同定条件 |
| ConservationLaw | 保存則と閉鎖系の不変性を区別 |
| Energy | 一定質量と全力が保存力である条件 |
| Astro | 中心力だけではエネルギー保存を保証しない |
| Thermal | 孤立系の等号条件と可逆断熱を区別 |
| EnergyExchange | 重心速度・トルクと作用点仕事の区別 |
| MomentumExchange | 界面蓄積・質量移動の条件 |
| IntegralConservation | 移動セルの前後体積 |
| StructurePreservingMethods | 離散Noetherの連続群条件 |
| Fracture | 分裂瞬間の比較条件 |
| ConservativeTransfer | 熱エネルギー転送の目的・基準 |

## 横断確認
基本5量の次元、外向き流束と残差の符号、応力符号、固定慣性原点、条件付き不変量と拘束、内部交換の相殺、数値散逸と物理散逸の区別を確認。共通用語・記号・分野対応表を追加。既存文書は簡潔な初稿であり、全導出・反例・単位表・検証仕様が個別に揃っているわけではない。

## 残存課題とゲート
- 全文の外部文献による独立検証、詳細導出・境界条件・例題の拡充。
- 全リンクの機械的検証、数式レンダリング確認。
- Raven全Solver・テストの監査、既存機能との対応、許容誤差の決定。
- ユーザーによる理論体系の承認。承認前に Phase 0 完了認定や C++ API 確定を行わない。

次工程候補: Existing Implementation Audit。Architecture/ADR/Roadmap の既存責務を維持する。
