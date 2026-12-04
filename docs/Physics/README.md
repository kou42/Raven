# Raven Physics 設計ドキュメント

基準コミット: 0ff34ce68a266702b70ab58db92e53c9c656e2a1
更新日: 2026-12-05

## 設計仕様
- [PhysicsArchitecture](Architecture/PhysicsArchitecture.md)
- [NumericalArchitecture](Architecture/NumericalArchitecture.md)
- [StaticPolymorphism](Architecture/StaticPolymorphism.md)
- [GridStoragePolicy](Architecture/GridStoragePolicy.md)
- [ExecutionBackend](Architecture/ExecutionBackend.md)

## 計画・進捗
- [設計修正ロードマップ](Roadmap/PhysicsNumericalArchitectureRoadmap.md)
- [実装進捗](Roadmap/ImplementationProgress.md)

## ADR
- [0001 階層設計](ADR/0001-LayeredArchitecture.md)
- [0002 静的ポリモーフィズム](ADR/0002-StaticPolymorphism.md)
- [0003 Execution分離](ADR/0003-ExecutionBackendSeparation.md)

Architecture を設計仕様の正本、Roadmap を実装順序、ImplementationProgress を検証記録、ADR を判断理由とする。設計変更時は仕様とADRを更新し、実装完了時は進捗にコミット・テスト結果を記録する。ADRの変更は後続ADRで履歴を残す。実装は AGENTS.md の承認ゲートに従う。

[従来の数値物理基盤ロードマップ](../../roadmap/new/Raven_NumericalPhysicsCore_Roadmap.md) は既存機能の履歴として維持する。新ロードマップの Phase 番号とは独立している。
