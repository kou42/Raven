# ADR 0002: 静的ポリモーフィズム
状態: 方針採用・実装詳細は提案
## 背景
既存LinearOperatorは粗粒度virtual、微分演算は具体型。Hot Loopの柔軟性と性能を両立したい。
## 決定
[Static Polymorphism](../Architecture/StaticPolymorphism.md) のConcepts、関数テンプレート、Policyを優先。実行時選択はSolver/Batch境界。CRTPは共通実装が必要な場合のみ。
## 代替案
全面virtual、全面CRTP、全組み合わせのテンプレート生成。間接呼び出しや保守・ビルド負荷のため採用しない。
## 結果
インライン化の機会を増やすが高速化は保証されない。Release計測、数値回帰、組み合わせ制限を必須とする。既存粗粒度virtualは必要に応じ維持。
