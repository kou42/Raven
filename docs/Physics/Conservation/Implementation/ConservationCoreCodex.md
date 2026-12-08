# Codex 実装指示書 — CC01 Conservation Core
参照: [詳細設計](../Design/ConservationCore.md)、[総合監査](../Audit/ConservationGapAnalysis.md)、ルート AGENTS.md / structure.txt。
## 目的
保存量の共通型・比較条件・有効性・scalar/vector残差と許容誤差を実装。既存Solverの挙動を変えない。対象はCC01のみ。
## 承認ゲート
最初に最新master、structure.txt、AGENTS.md、既存同責務型、MathVector.h、AstroVector.h、Physics/Tests、Root/Root/main.cpp、ビルド設定を確認。目的、確定対象ファイル、ビルド/テストコマンド、完了条件、リスクを提示しユーザー明示承認まで編集・branch作成しない。本書作成承認はC++実装承認ではない。
## 予定変更
Physics/Conservation/Core と Diagnostics の詳細設計記載ファイル、Physics/Tests/ConservationCoreSelfTests.h/.cpp。既存Debug startupのテスト入口（main.cppまたは既存集約入口）へ最小接続。対応vcxprojとfilters、structure.txtを同時更新。実際のプロジェクト所属・ビルド設定を確認し必要なものだけ変更。既存の汎用double vectorがあれば再利用案を提示。公開API名の軽微な調整は既存規約に従うが意味契約を変更しない。範囲拡大は再承認。
## 手順
1. 承認後 feature/conservation-core 等の作業branch。2. Core型と検証。3. Residual/Tolerance実装。4. CC01-01〜12 SelfTests。5. ビルド登録・structure整合。6. 差分レビュー。7. 変更対象コンパイル→関連Debug target incremental build→新規SelfTest→既存Physics回帰。実際のコマンドは環境確認後に確定。GPU不要。8. 日本語コミット・PR作成、結果報告して停止。mergeは別承認。
## 完了条件
詳細設計の全ケース合格、無効値がPassにならない、単位/型/座標/時刻契約がコメントで明示、既存Solver差分なし、ビルド登録とstructure一致、既存回帰合格。ビルド不可なら理由と静的確認を報告し未検証扱い。テスト用tolを物理既定値にしない。PRにcommit、環境、コマンド、終了コード、合否、warning、残課題を記載。
## リスク
floatからdoubleへ変換しても元の精度は復元されない。IDは呼び出し側の意味保証、異なる系の誤集計を完全防止しない。overflow/相殺、時刻同期、開放系交換の未計測に注意。CoreはSolver保存性を保証しない。MassPropertiesやBalance/Collectorへの着手は次の承認まで禁止。

