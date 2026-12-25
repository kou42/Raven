# 保存則の理論体系 — Raven Physics

状態: 理論体系の Phase 0 仕様案・履歴を維持。2026-12-25 の実装照合は [ConservationImplementationStatus](Audit/ConservationImplementationStatus.md)、責務と接続は [PhysicsSubsystemIntegration](../Architecture/PhysicsSubsystemIntegration.md) を参照。

## 1. 目的と範囲
古典力学・連続体・熱・電磁気・天体を対象とし、現代物理は拡張領域とする。保存則、収支則、条件付き不変量、拘束、不等式、構成則、数値的保存性を区別する。実装状況の認定は別工程とする。

## 2. 共通定義
保存量 Q、密度 u、外向き流束 F、供給密度 s を定義する。固定検査体積 Ω に対して

$$\partial_t u+\nabla\cdot F=s$$

$$\frac{d}{dt}\int_\Omega u\,dV=-\oint_{\partial\Omega}F\cdot n\,dA+\int_\Omega s\,dV$$

移動境界では流束を F-u w（スカラー密度。ベクトル密度では F-u⊗w。w は境界速度）に置換する。ベクトル保存量の流束はテンソルとなる。閉鎖系は物質交換なし、孤立系は外部との物質・エネルギー交換なしと区別する。運動量・角運動量保存には外力・外力トルクの条件も必要。

## 3. 基本保存則
| ID | 保存量 | 定義 | 成立条件・収支 | SI |
|---|---|---|---|---|
| MASS | 質量 | Σm | 古典的質量源・境界流出入なし | kg |
| LMOM | 並進運動量 | Σmv | dP/dt=外力（固定構成員の系、場の運動量が必要な場合はそれも含む） | kg m/s |
| AMOM | 角運動量 | Σ(r×mv+Iω) | 固定慣性原点で dL/dt=外力トルク | kg m²/s |
| ENER | 全エネルギー | 運動＋位置＋内部＋場など | 外部仕事・熱・流出入を含む収支 | J |
| CHRG | 電荷 | Σq | ∂ρq/∂t+div J=0 | C |

慣性テンソル・重心は物理特性であり保存則ではない。粒子数は生成消滅のないモデルでのみ保存される。静止質量は相対論で普遍的保存量ではない。

## 4. 対称性
作用の連続対称性に Noether 電流が対応する。時間並進→エネルギー、空間並進→運動量、回転→角運動量、大域 U(1)→対応する Noether 電荷（電荷との同定は理論依存）。一般化座標が循環座標なら p=∂L/∂qdot は保存される。境界・外部場による対称性の破れを明記する。Hamilton 系ではシンプレクティック構造・位相空間体積が保存される。

## 5. 連続体の収支
Cauchy 応力 σ（引張正）、体積力加速度 b、熱流束 q、比内部エネルギー e とする。

- 質量: ∂tρ+div(ρv)=0。
- 運動量: ∂t(ρv)+div(ρv⊗v−σ)=ρb。
- 角運動量: 通常の非極性連続体では応力の対称性と運動量収支から導出。偶応力モデルは別途扱う。
- エネルギー: E=ρ(e+|v|²/2)、∂t E+div(Ev−σᵀv+q)=ρb·v+r（r は体積熱源 [W/m³]）。位置エネルギーを E に含める場合は対応する仕事項を重複計上しない。
- 電荷: ∂tρq+div J=0。

## 6. 分野別の体系
| 分野 | 保存量・収支 | 条件付き不変量・制約 |
|---|---|---|
| 剛体 | M,P,L,E | 保存力系の力学的エネルギー |
| 弾性体 | M,P,L,運動・弾性・内部エネルギー | 材料モデルに依存 |
| 破壊 | M,P,L,全エネルギー | 表面形成・散逸を含む |
| 流体 | 質量・運動量・全エネルギー | 非圧縮体積、Kelvin循環、ヘリシティ、2Dエンストロフィー、渦位（各定理の仮定下） |
| 熱 | 内部エネルギー、熱・仕事、化学種収支 | 可逆断熱のエントロピー、第二法則は不等式 |
| 電磁気 | 電荷、場と物質のエネルギー・運動量 | 理想MHDの磁束・磁気ヘリシティ（境界条件依存） |
| 天体 | 全運動量・角運動量・エネルギー | Kepler問題のRunge–Lenz、円制限三体のJacobi積分 |
| 現代物理 | 四元運動量（適切な時空条件）、局所エネルギー運動量、量子確率 | 理論・対称性依存の電荷 |

流体の渦度自体は一般に保存されない。非圧縮条件 div v=0 は拘束。熱力学第二法則は孤立系で dS/dt≥0。電磁場は Poynting 収支 ∂t uEM+div S=−J·E に従う（真空の場エネルギー定義）。

## 7. 連成・破壊
同じ保存量の内部交換は、交換元の減少と交換先の増加を同一時刻・単位・基準座標で照合する。外部リザーバへの移送は境界交換として記録する。摩擦・Joule熱・破壊はエネルギー形態の変換であり、全エネルギーの消滅と同一視しない。未モデル化の散逸は明示する。

分裂では Σmi=M、Σmi ri=0（元重心基準）、vi=v+ω×ri、ωi=ω。慣性の整合条件 I=Σ(Ii+mi[(ri·ri)1−ri riᵀ]) を満たす場合、追加インパルスなしの分裂で P,L を保存する。全エネルギー収支は破壊仕事等も含め別途評価する。

## 8. 離散保存性と検証
R=Qafter−Qbefore−ΔQin+ΔQout−ΔQsource+ΔQsink。流束・供給は時間積分量。許容判定は ||R||≤atol+rtol scale とし、量ごとの単位・スケールを明示する。局所残差と大域残差、1ステップ残差と累積残差を区別する。未計測はゼロと区別する。有限体積法では共有面流束の相殺、AMRでは粗細流束補正、転送では積分量の一致を検証する。シンプレクティック積分は一般に厳密なエネルギー保存を意味しない。

## 9. ドキュメント構成と管理
本書を Conservation/README.md の初期正本候補とする。詳細化時は Fundamentals/、Laws/、Symmetry/、Continuum/、Domains/、Numerical/、Multiphysics/ に分割し、各文書に ID、定義、導出、仮定、境界、単位、反例、離散化、検証を記載する。既存 Architecture を実装設計の正本とし、設計変更は ADR、実装順序は Roadmap、検証記録は ImplementationProgress に残す。

## 10. Phase 0 完了条件
基本保存則と条件付き不変量の分類、符号規約、境界・座標系・単位、収支残差、分野別適用範囲をレビューで承認する。次工程は既存実装との対応調査。C++ API、許容誤差の具体値、実装済み判定は本段階では確定しない。

## 11. 横断レビューと共通規約
- [Glossary](Glossary.md)
- [Notation](Notation.md)
- [ConservationMatrix](ConservationMatrix.md)
- [TheoryReview](TheoryReview.md)

理論初稿33件の横断レビュー実施済み（当時の記録）。その後、Phase 1 の静的監査と CC01 / MP01〜MP03 の採用範囲の実装が進んだ。理論文書の個別承認・全分野の保存性認定が完了したことを意味しない。

## 12. 現行実装への入口（2026-12-25）

基準 master: ec386e3a517dd654d96cd22752b647521c0839a2。

- [旧監査とギャップ](Audit/ConservationGapAnalysis.md)（Phase 1.10 の基準を保存）
- [最新照合と残課題](Audit/ConservationImplementationStatus.md)（CC01 / MP01〜MP03、Continuum、Numerical、連成の証拠と未検証範囲）
- [Core](Design/ConservationCore.md)、[Mass Properties](Design/MassProperties.md)、[RigidBody 接続](Design/RigidBodyMassPropertiesIntegration.md)、[重心統合](Design/CenterOfMassIntegration.md)（設計時の仕様・候補）
- [PSI 統合ロードマップ（未承認案）](../Roadmap/PhysicsSubsystemIntegrationRoadmap.md) / [Codex 実装指示書](../Roadmap/PhysicsSubsystemIntegrationImplementationGuide.md) / [検証計画](../Roadmap/PhysicsSubsystemIntegrationValidationPlan.md)
- [現行 C++](../../../Root/Root/Raven/Physics/Conservation)

Conservation の Core / Diagnostics は収支の型と残差判定、MassProperties は独立した物理質量・重心・慣性の計算を担当する。Collector、Snapshot、Budget、Ledger と World への監視接続は今後の設計候補であり、実装済みの残差判定とは区別する。Continuum の材料・要素・FEM、Numerical の保存型離散化・求解アルゴリズムをここへ移さない。採用済みの有限要素解析や陰的輸送の検証は [計算科学 Master Roadmap](../../../roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md) 配下に記録される。
