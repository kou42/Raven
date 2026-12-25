# PSI00　基準検証 B00

基準は master b934e4b3569d24e76f25a6161000e2cebf0944fc（PR #593）。検証開始時の作業ツリーはclean。Windows x64、Visual Studio Community 18、v143指定、Windows SDK 10.0指定、Core i9-10900K。ログはローカルの D:/Engine/b934e4b3 に構成別に保存。初回は両構成ともbootstrapでGLFW取得時の名前解決に失敗し、ネットワーク許可後に再試行した。

[観測契約とADR案](../Architecture/PhysicsSubsystemIntegrationADR.md) · [検証計画](PhysicsSubsystemIntegrationValidationPlan.md) · [旧監査](../Conservation/Audit/ConservationGapAnalysis.md)

## 旧IDと検証範囲

| 旧ID | 既存の入口（--test- を省略） | 今後の確認 |
|---|---|---|
| CC01 / G01・G02 | conservation-core | PSI01〜05で収集と区間収支 |
| MP01 / G03 | mass-properties | PSI03で形状別の適用範囲 |
| MP02 / G03・G04 | rigid-body-mass-properties、rigid-body-mass-properties-regression | PSI03・11でRB06の非主軸回転 |
| MP03 / G03・G11 | center-of-mass-integration、center-of-mass-domain-regression | PSI03〜05で重心と所有者 |
| G05 | fluid-sph | PSI06A・07Aで異密度対合力 |
| G06・G07 | electromagnetism、yee-fdtd、thermal-grid | PSI06C〜E・07Cで近似、面仕事、熱への移送 |
| G08 | softbody-integrated | PSI06B・07Bで受理された反作用 |
| G09 | thermal-grid | PSI06C・07Cで熱源・境界・潜熱 |
| G10 | adaptive-grid、mac-fluid、linear-solver、numerical-grid | PSI10A・10Bで共有面、AMRと残差 |
| G11・G12 | scene-simulation、physics-collision、Scene・GPU | PSI04〜07・11で同期と交換の欠落 |
| G13 | 対応する独立試験なし | PSI12で再監査。破壊は別計画 |

入口の成功は旧仮説の解消を意味しない。旧IDの実績は元資料に保持し、ここでは今回の起動と確認可能な判定だけを記録する。

## 実行結果

| 検証 | Debug | Release |
|---|---|---|
| build-windows.ps1 | 終了0、警告20行（再掲を除くとC4244が9件、LNK4098が1件） | 終了0、警告0 |
| CC01・MP01〜03 | 4/4入口合格 | 4/4入口合格 |
| 既存回帰 | 13/13入口合格 | 計画上対象外 |
| Continuum | 終了0、合格表示12件 | 終了0、合格表示12件 |
| Advanced Numerical | 終了0、合格表示7件 | 終了0、合格表示7件 |
| Stochastic | 終了0、合格表示3件 | 終了0、合格表示3件 |
| Math -TestsOnly | 終了0、合格表示36件 | 終了0、合格表示36件 |
| EI08 初回 | 6/7合格、GPU停止 | 3/4合格、GPU停止 |
| EI08 全体再実行 | 8/8合格 | 6/6合格 |

アプリは Root/Root を作業ディレクトリとし、各構成の Root.exe に上表のフラグを渡した。各入口の終了0と合格表示を確認。CC01は01〜11、MP01はT01〜T10、MP02はT01〜T05の範囲を明示。MP03と既存回帰は入口単位の判定で、内部ケース数は未確定。独立試験の件数は tests.log の passed 行数で、ベンチマークの表示は含めない。

Debugの型変換はAstroWorldSelfTests.cpp、リンク警告はMSVCRTの競合。いずれも基準時点の警告として記録した。EI08は既存ビルドを使用し、性能測定を省略した。EI08は終了1。Scene（Debug）、Advanced Signal、Ragdoll Motor、Character Velocity、DebugのAnimation RuntimeとCharacter Animationは合格。両構成のGPUは test-windows-gpu.ps1 の62行目でCIMへのアクセスを拒否され、試験開始前に停止した。制限外で同じGPUスクリプトを単独再実行し、RTX 3080、driver 32.0.16.1060を確認した。Debugは終了0、PASS表示11件。Releaseは終了0、PASS表示11件。
### EI08 全体再実行

CIMを利用できる環境で、作業ツリーがcleanの f23b8558（基準からの差分は本記録とADR案）を対象に `scripts/test-windows-engine-integration.ps1 -Phase EI08` を実行した。ビルド・性能測定ともに省略なし。終了コード0、summary.json の Succeeded は true。両構成のアプリビルドとGPU試験を含む全14項目が合格した。GPU試験では両構成ともRTX 3080とドライバー 32.0.16.1060 を取得した。

ReleaseのSignalOnlyは3反復で、signal.csv の測定行数は期待値どおり54行（OpenGL・Vulkan・DX12各18行）。この測定は信号処理を対象とするため、保存量診断の性能予算は引き続き未測定。再実行ログは D:/Engine/b934e4b3/EI08-full に保存した。

独立試験のビルドではAdvanced Numericalの両構成にC4324各3件（FlatHashMap.hのパディング）、Math ReleaseにC4723が5件（MathScalar.inlの逆数）があった。MathScalarTestsには負のゼロの逆数を検証するケースがある。GPU用ビルドの警告行数はDebug 20、Release 0。既存警告は本作業で修正していない。

## PSI01 開始票（別途承認）

目的は、同一観測点の5量を所有者単位で決定的に集計し、量ごとの欠落と適用範囲を保持すること。対象は Root/Root/Raven/Physics/Conservation/Observation の ConservationSnapshot、ConservationCollector、必要なObservationStamp、Physics/Tests/ConservationSnapshotSelfTests の各 .h・.cpp、Root/Root/main.cpp、該当プロジェクトとfilters、structure.txt。Domain、World、Budgetは対象外。

Windows x64 Debug・Releaseをビルドし、両構成で --test-conservation-snapshot とCC01・MP01〜03の4入口を実行する。受入は検証計画S01〜S10の明示判定、既存回帰、構成一致。空集合と未取得の区別、所有者重複、世代再利用、桁落ち、容量超過、入力解放後の寿命が主なリスク。合成例はADR案の許容値を用い、状態・件数は厳密一致とする。未解決の基準試験は是正または再測定を別途承認してから進める。
