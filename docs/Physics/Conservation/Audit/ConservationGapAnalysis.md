# Conservation Gap Analysis — Phase 1.10

基準 master: 25cbe43bcb132cfebc59fb802e5b99b859c83446。9監査文書を横断レビューし、structure.txt と現行treeを確認。各監査のソース基準は異なるため全ソースの最新再監査ではない。静的監査初稿完了、実行・合格・正式承認は未実施。C++変更なし。

> **履歴の扱い（2026-12-25）:** 以下は旧基準における静的監査結果であり、現在の未実装一覧ではない。CC01 / MP01〜MP03 の採用範囲や FEM・陰的輸送等の更新後の状況は [ConservationImplementationStatus](ConservationImplementationStatus.md) を参照する。旧 G01〜G13 とテストIDは比較基準として保持する。

## 評価規約
L0=未確認（不存在確認とは区別）、L1=データ、L2=計算、L3=保存性を意識した更新、L4=診断、L5=対象条件で実行合格、L6=連成収支実行合格。段階は独立した証拠タグとして扱い、L4がL3を保証しない。テストソースありと実行合格を区別。今回L5/L6認定なし。

## 横断マトリクス
| 対象 | 既存証拠 | ギャップ |
|---|---|---|
| [Mass](MassProperties.md) | 質量/逆質量、Box/Sphere慣性、Astro COM、四面体体積 L1–2 | 物理質量と可動性、独立COM、厳密Capsule、平行軸、複合/mesh |
| [Rigid](RigidBodyConservation.md) | 点力積相殺 L3、solver統計 | P/L/K/U集計、非主軸回転、位置補正、sleep、散逸 |
| [Soft](SoftBodyConservation.md) | XPBD並進対称補正 L3、体積拘束 | 固定粒子質量/支持反力、P/L/E、勾配検証 |
| [Fluid](FluidConservation.md) | SPH質量/圧力対称、MAC divergence診断 L1–4部分 | 異密度粘性非対称、移流、P/L/E、GPU経路 |
| [Thermal](ThermalConservation.md) | 熱交換、格子総熱量、燃焼 L2–4部分 | 潜熱込みU、clamp、境界熱、化学/エントロピー |
| [EM](ElectromagneticConservation.md) | 電荷、Direct pair、面flux、Yee周期診断 L1–4部分 | clamp力/電位、面Joule電力、磁気積分、場P/L、境界 |
| [Astro](AstroConservation.md) | Direct pair、OrbitalDiagnostics L2–4部分 | clamp力/U、BH/multirate残差、精度、scope、O(N²)診断 |
| [Numerical](NumericalConservation.md) | 共有面輸送、AMR reflux、重複体積転送 L3 | 単位、被覆、離散随伴、非保存移流、GPU検証 |
| [Multiphysics](MultiphysicsConservation.md) | 反作用、熱転送、tick/generation L3部分 | 実適用ベクトル、角Impulse、外部reservoir、同期、Ledger |
| Fracture | 理論文書のみ、専用実装tree未確認 | 分裂質量/COM/I/P/L/E、形状生成、bond、破壊エネルギー |
| ModernPhysics | 理論文書 | 今回実装対象外、将来拡張 |

## 優先ギャップ（仮説と検証）
G01 共通scope/単位/時刻/原点/物理量所有者・有効性。G02 独立snapshotと残差、外部流束・source・sink。G03 質量特性と重心/逆質量。G04 Rigid非主軸回転のジャイロ項欠落経路（RB06）。G05 SPH異密度粘性の対合力（FL03–04）。G06 Astro/EM距離clamp内の力とポテンシャル不整合（AS04/EM04）。G07 Jouleセル再構成電力と面電源仕事（EM08/MPX06）。G08 Soft反作用scale/clampと平均作用点（SB11–12/MPX04–05）。球法線は球中心に放射状なので各トルクゼロ、平均点で偽トルク候補。一般純偶力の消失は現行球法線の直接証拠ではない。G09 潜熱・熱境界・燃焼収支（TH02/06/11）。G10 AMR正規化/被覆/Poisson補正（NU05/09/10）。G11 World/Domain時刻ずれと実適用台帳（MPX07/11）。G12 二重計上（Astro/Rigid、AMR covered、場/pair、熱格子/Body）。G13 fracture。G04–08は静的根拠のある検証優先候補であり実測不具合認定ではない。

## 再利用と責務
OrbitalDiagnostics、GridTemperatureField::GetTotalEnergy、YeeFDTD::GetPeriodicDiagnostics、GridElectromagnetism面flux/residualをadapterで利用し、定義/時刻/範囲を保持。GridTransport、AMRFluxRegister、ConservativeGridTransferはNumerical/Couplingに残す。PhysicsSimulationWorldの固定stepとgenerationを利用。既存scalar impulse統計は性能・規模指標でベクトル収支に代用しない。Solverが状態の正本、Collectorが独立集計、Ledgerが実交換、Budgetが収支、Diagnosticsが判定、Debugが表示。共通ConservationSolverを作らない。質量特性APIの配置はPhase2で決定。

## 共通規約案
Q_after−Q_before−In+Out−Source+Sink=R。全項は同一単位・区間・scope。内部交換は全体で相殺し外部sourceに再加算しない。P/Lはベクトル、Lは共通慣性原点、Eは相互作用ごと一回。許容値 ||R||≤absTol+relTol*scale、scaleは初期/終端量・交換規模等から量別に定義、ゼロ近傍は絶対値。補正量は測定して分類し、未説明残差を補正として捏造しない。未計測/無効/時刻不一致はPassにしない。物理散逸、数値誤差、外部仕事を区別。保存性、精度、安定性、非負性は別判定。

## Codex向け依存順序（未承認）
A Phase2: scope、所有権、型、API、配置、依存関係、既存互換性、テスト設計を決定。
B Phase3: Core quantity/context/validity、scalar/vector residual、tolerance、独立集計テスト。既存Solver変更なし。
C Phase4: snapshot/budget/ledger、固定step観測点、外部reservoir、失敗時状態、二重計上防止。最小の実Domain接続で検証。
D Phase5: Mass PropertiesとRigid baseline（MP01–10/RB01–12）、COM互換性、非主軸回転修正候補。既存テストを実行してから変更。
E Phase6: Soft/Fluid/Thermal/EM/Astro collectorとbaseline。G05–09を小さな個別milestoneで修正検討。力/ポテンシャル変更は既存契約・テスト互換性を明示。
F Phase7: 連成Ledger実適用、P/L/E交換、時刻、reservoir、MPX01–12。
G Phase8: Numerical/AMR/GPU、NU01–12。基礎flux検証は依存先の前に実施、全面改修は後。
H Phase9: Debug/Profiler、長時間drift、CPU/GPU精度と性能、診断頻度。
I Phase10: Fracture。質量特性と剛体P/L/E検証が前提。破片生成は別承認。
各milestoneは目的・対象ファイル・build/test・完了条件・リスクを提示し承認後に実装。CodexがC++/build/test、ChatGPTが理論・設計・レビュー。並列実装を前提にしない。

## 完了判定
各監査のMP/RB/SB/FL/TH/EM/AS/NU/MPXテストIDを追跡し既存テスト重複を確認。解析解・孤立系・開放系・失敗時・長時間・dt収束・CPU/GPU（該当時）を分離。実行環境、commit、設定、単位、許容値、最大/終端残差、合否を保存。意図的散逸は全エネルギーまたは外部収支で説明。数値誤差の許容値はPhase2以降に設定し、今回固定しない。実行未確認を合格扱いしない。
Phase1の10工程は静的初稿として完了。正式承認、最新全ソース再確認、既存テスト実行、外部理論文献レビューは残る。Phase2へはユーザー承認後に進む。
