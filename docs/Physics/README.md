# Raven Physics 設計ドキュメント

設計修正の基準コミット: 0ff34ce68a266702b70ab58db92e53c9c656e2a1（2026-12-05）
現行実装の照合基準: ec386e3a517dd654d96cd22752b647521c0839a2（PR #590 まで、2026-12-25 JST）

## 設計仕様
- [PhysicsArchitecture](Architecture/PhysicsArchitecture.md)
- [PhysicsSubsystemIntegration — Conservation / Continuum / Numerical の責務と接続](Architecture/PhysicsSubsystemIntegration.md)
- [NumericalArchitecture](Architecture/NumericalArchitecture.md)
- [StaticPolymorphism](Architecture/StaticPolymorphism.md)
- [GridStoragePolicy](Architecture/GridStoragePolicy.md)
- [ExecutionBackend](Architecture/ExecutionBackend.md)

## 利用ガイド
- [物理ライブラリの利用（インストール、公開API、版と互換）](PhysicsStandaloneGuide.md)
- [物理ライブラリのGPU利用（OpenGL / Vulkan / DirectX 12）](PhysicsGPUGuide.md)

## 保存則と質量特性
- [保存則の理論体系](Conservation/README.md)
- [保存則の現行実装・未完了事項](Conservation/Audit/ConservationImplementationStatus.md)
- [旧監査の横断分析（Phase 1.10）](Conservation/Audit/ConservationGapAnalysis.md)
- 詳細設計: [CC01](Conservation/Design/ConservationCore.md) / [MP01](Conservation/Design/MassProperties.md) / [MP02](Conservation/Design/RigidBodyMassPropertiesIntegration.md) / [MP03](Conservation/Design/CenterOfMassIntegration.md)

## 計画・進捗
- [物理サブシステム統合ロードマップ（PSI00〜PSI12）](Roadmap/PhysicsSubsystemIntegrationRoadmap.md) / [Codex 実装指示書](Roadmap/PhysicsSubsystemIntegrationImplementationGuide.md) / [検証計画](Roadmap/PhysicsSubsystemIntegrationValidationPlan.md)
- [統合診断の結果（PSI11）](Roadmap/PhysicsSubsystemIntegrationResults.md) / [G01〜G13の終了監査（PSI12）](Conservation/Audit/ConservationImplementationStatus.md#7-psi00psi12-終了監査2026-12-26)
- [数値物理基盤の設計修正ロードマップ](Roadmap/PhysicsNumericalArchitectureRoadmap.md)（採用範囲の Phase 0〜10 完了）
- [実装進捗・検証記録](Roadmap/ImplementationProgress.md)
- [計算科学 Master Roadmap](../../roadmap/computational_science/Raven_Computational_Science_Roadmap.md)
- [高度数値解析](../../roadmap/computational_science/Raven_Advanced_Numerical_Roadmap.md) / [大規模最適化](../../roadmap/computational_science/Raven_Large_Scale_Optimization_Roadmap.md) / [連続体力学・FEM](../../roadmap/computational_science/Raven_Continuum_Roadmap.md)
- [制御](../../roadmap/computational_science/Raven_Control_Roadmap.md) / [確率過程](../../roadmap/computational_science/Raven_Stochastic_Roadmap.md) / [信号処理](../../roadmap/computational_science/Raven_Advanced_Signal_Roadmap.md)
- [Engine Integration](../../roadmap/computational_science/Raven_Engine_Integration_Roadmap.md) / [利用ガイド](../../roadmap/computational_science/Raven_Engine_Integration_Usage.md) / [Ragdoll 接触検証（RC18）](../../roadmap/computational_science/Raven_Ragdoll_Contact_Roadmap.md)

## ADR
- [0001 階層設計](ADR/0001-LayeredArchitecture.md)
- [0002 静的ポリモーフィズム](ADR/0002-StaticPolymorphism.md)
- [0003 Execution分離](ADR/0003-ExecutionBackendSeparation.md)

## 文書の管理規約

Architecture を設計仕様の正本、Roadmap を実装順序、ImplementationProgress を検証記録、ADR を判断理由とする。保存則の理論・監査は Conservation、計算科学の各分野の詳細計画・実測値は computational_science を正本とし、本ディレクトリで複製しない。横断文書はコード位置、採用範囲、接続と未接続を明示する。

設計変更時は仕様とADRを更新し、実装完了時は進捗にコミット・テスト結果を記録する。ADRの変更は後続ADRで履歴を残す。旧監査・基準コミットは履歴として維持し、新しい照合結果と区別する。実装は AGENTS.md の承認ゲートに従う。

[従来の数値物理基盤ロードマップ](../../roadmap/physics/Raven_NumericalPhysicsCore_Roadmap.md) は既存機能の履歴として維持する。設計修正 Phase 0〜10、保存則 Phase / CC / MP、計算科学 Phase 1〜9 / CM / CA 等の番号は独立した計画であり、互いに読み替えない。採用範囲の完了は全候補の実装・全条件の検証を意味しない。
