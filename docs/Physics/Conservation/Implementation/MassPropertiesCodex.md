# Codex 実装指示書 — MP01 Mass Properties
参照 [詳細設計](../Design/MassProperties.md), [監査](../Audit/MassProperties.md), [Core](../Design/ConservationCore.md), AGENTS.md。PR #475 mergedを確認済み。最新masterを再確認。
## 目的・承認
独立した倍精度質量特性計算、厳密Capsule、平行軸・回転・複合。既存Solver挙動不変。実装前にstructure.txt、AGENTS.md、既存同責務型、Core、RigidBodyDynamics、Components、テスト/ビルド設定を確認し、対象ファイル・目的・ビルド/テストコマンド・完了条件・リスクを提示して明示承認を待つ。
## 予定ファイル
Root/Root/Raven/Physics/Conservation/MassProperties/{MassProperties.h,InertiaTensor.h/.cpp,PrimitiveMassProperties.h/.cpp,CompositeMassProperties.h/.cpp}、必要最小限の回転値型、Physics/Tests/MassPropertiesSelfTests.h/.cpp、既存テスト入口、対応vcxproj/filters、structure.txt。実際の所属を確認。Core既存型再利用、Core API変更は原則なし。新規メンバーm_、日本語コメント、h/cpp規約。API名は既存規約に合わせて確定。
## 手順・完了
承認後 feature/mass-properties 等のbranch。プリミティブ→テンソル→合成→MP01-T01〜11。解析値・異常入力・単位・座標・非対角符号・Capsule軸を検証。既存Solver/Scene/Collider差分なし。ビルド登録/structure一致。変更対象コンパイル→関連Debug incremental build→新規SelfTest→CC01/Physics回帰。環境に応じ実コマンドを提示。ビルド不可は未検証として報告。日本語コミット、差分確認、PR作成、結果と残課題を報告して停止。mergeは別承認。
## リスク
複合重複、巨大座標相殺、微小形状、半球COMと軸、行列規約、非有限、物理質量と逆質量混同。既存Capsule近似をこのPRで置換しない。MP02以降でCOM/逆慣性/点速度/力積/位置補正/Scene互換を一体で検討。今回の合格は質量特性計算の検証でありSolver保存性の証明ではない。
