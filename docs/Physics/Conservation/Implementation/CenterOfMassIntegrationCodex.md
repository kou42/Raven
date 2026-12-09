# Codex 実装指示書 — MP03
参照 [詳細設計](../Design/CenterOfMassIntegration.md)、[MP02](../Design/RigidBodyMassPropertiesIntegration.md)、[剛体監査](../Audit/RigidBodyConservation.md)、AGENTS.md。#477 merged。
## 承認前
最新master、structure.txt、AGENTS.md、全LinearVelocity/AngularVelocity/Force/Torque/Transform直接利用、GetVelocityAtPoint/ComputeWorldInverseInertia/AddImpulseAtPoint、接触cache、Scene world/local、serialization/editor/undo/clone、Ragdoll/Character/Astro/EM/Animationの制御経路を確認。目的、確定ファイル、opt-in対象制限の実効性、モード変更/無効入力/キャッシュ無効化、保存形式、ビルド/テストコマンド、性能基準、リスクを提示し明示承認を待つ。制限を安全に実現できない場合は範囲縮小または再設計を提案し停止。
## 実装対象候補
Scene/Components.h、Physics/RigidBodyDynamics.h、RigidBodyMassProperties.h/.cpp（必要時）、PhysicsWorld.h/.cpp、PhysicsWorldControl.cpp、Solver/ContactSolver.cpp、Coupling/FluidRigidBodyCoupling.cpp、接触cache/Scene設定経路の必要最小限、Physics/Tests/CenterOfMassIntegrationSelfTests.h/.cpp、テスト入口、vcxproj/filters、structure.txt。既存Sceneの既定Legacyを維持。単一均質Dynamic形状の明示opt-inのみ。Capsule厳密慣性有効化、ジャイロ項、複合、Fracture、Collectorは禁止。
## 手順
承認後feature/center-of-mass等のbranch。旧baseline→共通COM helper/opt-in検証→点速度/力積/重力→位置積分/接触補正/anchor→Fluid/SoftBody連成→設定変更/キャッシュ/保存互換→MP03-T01〜12→関連Debug build/新旧SelfTests/性能比較→差分確認、日本語commit、PR作成。実行環境/コマンド/終了コード/合否/性能/未検証/制限を報告し停止。merge別承認。次milestone自動着手禁止。
## 完了条件
Legacy回帰、opt-inのCOM/点速度/力積/位置積分/接触/連成解析テスト、無効入力と切替の安全性、Scene契約、ビルド登録とstructure整合、性能差説明。実行不可は未検証扱い。全剛体のP/L/E保存を保証しない。