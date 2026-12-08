# Codex 実装指示書 — MP02
参照 [詳細設計](../Design/RigidBodyMassPropertiesIntegration.md), [Mass Properties](../Design/MassProperties.md), [剛体監査](../Audit/RigidBodyConservation.md), AGENTS.md。#476 merged。
## 目的・範囲
中心一致Box/Sphereの既存逆慣性計算を#476へ接続し、形状中心基準の質量特性adapterを追加。Capsule既定円柱近似・非ゼロOffset旧経路・既存Scene契約を維持。独立COM移行(MP03)、厳密CapsuleのSolver有効化、ジャイロ項、一般逆行列、Collector、Fractureは今回禁止。
## 承認ゲート
最新master、structure.txt、AGENTS.md、#476 API、既存慣性呼び出し、ビルド/テスト入口を確認。対象ファイル、互換性方針（閾値・丸め・fallback）、性能計測方法、コマンド、完了条件、リスクを提示し明示承認を待つ。文書作成承認は実装承認ではない。
## 予定ファイル
Physics/RigidBodyMassProperties.h/.cpp、Physics/RigidBodyDynamics.h（中心一致経路のみ）、Physics/Tests/RigidBodyMassPropertiesSelfTests.h/.cpp、既存テスト入口、対応vcxproj/filters、structure.txt。必要最小限。Components/ContactSolver/PhysicsWorld/Control/Coupling/Ragdollの挙動変更なし。API名は既存規約に合わせる。
## 手順
承認後branch、旧慣性baseline、adapter、中心一致接続、MP02-T01〜08、ビルド登録、差分レビュー、関連Debug buildと新旧SelfTest、性能比較。日本語コミット・PR、実行コマンド/環境/結果/未検証を報告し停止。mergeは別承認。性能や互換性が満たせない場合は接続を強行せず報告。MP03へ自動移行禁止。
## 完了条件
新規解析値・異常系合格、既存CC01/MP01/Physics/Ragdoll/Fluid関連回帰合格、既定Capsule/Offset/Scale/Scene互換、float閾値差と性能差を説明、structure/build登録整合。実行不能は未検証。独立COMは未完了と明記。
