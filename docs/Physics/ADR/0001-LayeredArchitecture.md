# ADR 0001: 階層設計
状態: 方針採用・実装詳細は提案
## 背景
World、Domain、数値演算、Storage、実行方式の変更理由が異なる。
## 決定
[Physics Architecture](../Architecture/PhysicsArchitecture.md) の6層を採用。GridとExecutionは独立軸。DomainからNumericalへ一方向依存。
## 代替案
平坦な共通ユーティリティ、万能Solver基底。責務混在や過剰な抽象化のため採用しない。
## 結果
再利用と段階移行が容易になる一方、契約とアダプターが必要。既存Worldの全面変更は避け、依存と回帰を確認する。
