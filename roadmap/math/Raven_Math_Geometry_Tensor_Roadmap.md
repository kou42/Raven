# Raven 数学体系拡張ロードマップ — Robust Geometry / Tensor Algebra

作成日: 2026-12-12  
対象: kou42/Raven  
状態: 設計提案（全項目未検証・着手前に既存実装との重複を確認）  
配置候補: `roadmap/math/Raven_Math_Geometry_Tensor_Roadmap.md`

## 1. 目的と位置づけ

既存の `Raven_Math_Roadmap.md` の Phase 11（幾何学的述語）、Phase 12（基本幾何学）、拡張 Phase 6.2（Tensor Algebra）を具体化する。Flesh、FEM、MPM、Cloth、衝突判定、Delaunay 四面体分割の共通数学基盤を整備する。既存ロードマップの番号は変更しない。

既存 Matrix、Vector、DenseSVD、DenseEigen、Polar Decomposition、HyperDual、Hessian-Vector Product、Interval Arithmetic を優先して再利用する。これらの存在は前回の調査記録に基づく。今回の実装着手前に最新 HEAD、API、テスト結果を再確認する。

## 2. 設計原則

- C++23、`Raven::math`、テンプレートは `.h` + `.inl`、通常関数は `.h` + `.cpp` を基本とする。
- Math は純粋な演算、Geometry はメッシュ接続・生成、Physics は材料構成則・拘束・Solver を担当する。逆依存は禁止。
- float / double を基本とし、非有限入力、退化、許容誤差、失敗時の契約を明示する。
- 厳密な符号判定と、近似的な距離・体積・品質評価を区別する。固定 epsilon で厳密なトポロジー判定を代用しない。
- Tensor は既存 Vector / Matrix を置換しない。成分格納と座標変換の意味を区別する。
- 各 Phase の開始前に対象、API、テスト、リスク、完了条件を提示し承認を得る。
- 新規ファイルは AGENTS.md、structure.txt、プロジェクト設定、filters の規約を確認して登録する。

## 3. 全体計画

| Stage | Phase | 内容 | 到達点 |
|---|---|---|---|
| G0 | G00 | 棚卸し・規約 | 重複回避・基準確立 |
| G1 | G01–G04 | 幾何学的述語 | 高速・厳密な符号判定 |
| G2 | G05–G08 | 基本幾何学 | 四面体・重心座標・品質 |
| T1 | T01–T05 | Tensor 基本代数 | 型・積・縮約 |
| T2 | T06–T10 | 二階 Tensor | 分解・不変量・座標変換 |
| T3 | T11–T14 | 四階 Tensor | 材料接線・AD 連携 |
| V | V01–V02 | 統合検証 | Flesh/FEM への引き渡し |
| X | X01–X02 | 選択拡張 | Tensor Calculus 等 |

## 4. G0 — 現状調査

### G00 — API・テスト棚卸し
- [x] Math、Geometry、Physics の Orient、Volume、Barycentric、OuterProduct、SVD、Eigen、AD、Interval の実装と呼び出し元を調査。
- [ ] 行優先格納・列ベクトル規約、右手系、符号、単位、エラー型を確定。（現状の事実と方針案を記録済み。確定は G1 着手時の承認で行う）
- [ ] 既存数学テスト、MSVC Debug/Release、性能計測手順を確認。（Linux g++ の Debug/Release は 38 件成功、手順は確認済み。MSVC は未実行）

完了条件: API 対応表、重複候補、依存図、既存回帰結果が揃う。

結果: [G0 Baseline](Raven_Math_Geometry_Tensor_G0_Baseline.md)（調査基準 master `75539fe`）。

## 5. G1 — Geometric Predicates

### G01 — Orient2D / Orient3D
- [x] Orient2D(a,b,c) = det[b−a,c−a]。
- [x] Orient3D(a,b,c,d) = det[b−a,c−a,d−a]（列ベクトル）。
- [x] 正・負・ゼロ・無効入力の結果型と高速近似 API を分離。

テスト: 頂点交換で符号反転、平行移動、共線・共面、極小・極大座標。完了条件: 規約が文書化され既知解に一致する。

### G02 — InCircle / InSphere
- [x] 平行移動した座標と二乗距離を用いた行列式評価。
- [x] 向き依存の生の符号と、向きを正規化した Inside/On/Outside 判定を分離。
- [x] 退化した基準単体は無効として扱う。

テスト: 内部・外部・境界、頂点順序の変更、ほぼ共円・共球。完了条件: 向き正規化後の分類が頂点順序に依存しない。

### G03 — Robust Predicates
- [x] 高速浮動小数点評価 → 証明された誤差境界または保守的区間フィルター → 厳密符号フォールバック。
- [x] expansion arithmetic または二進有理数の厳密演算を比較し採用方式を決定。
- [x] overflow/underflow、subnormal、FMA、丸めモード、fast-math の影響を明示。既存 Interval の有限端点制約を尊重する。
- [x] 厳密性は入力された有限浮動小数点値に対するものとする。

テスト: 独立した多倍長参照、ランダム・敵対的入力、ほぼ退化した単体、広い指数範囲。完了条件: 対応範囲で符号不一致ゼロ、未確定をゼロと誤認しない。高速経路率と処理時間を記録。

### G04 — 派生述語
- [x] IsCollinear、IsCoplanar、局所凸性、境界分類。
- [x] 厳密版と許容誤差付き近似版を分離。3D 共線は必要な成分の厳密判定を行う。

完了条件: 境界・退化・頂点順序の規約が一貫する。

G1 結果: `Math/Precision/RobustPredicate.h/.cpp` を拡張した（新規ヘッダーなし）。評価は静的フィルタ（Shewchuk の誤差上限）→ 展開算術 → 二進有理数（大整数）の3段で、展開算術の前提（途中でオーバーフロー・アンダーフローしない）を入力座標の二進表現から保守的に判定し、満たさない有限入力は大整数で計算する。無効入力（非有限）は `std::optional` の nullopt。近似版 `MathPredicate.h` は変更していない。テスト `Root/Tests/MathGeometricPredicatesTests.cpp`、独立参照 `scripts/generate-predicate-reference.py`（Python fractions、4述語 × 312 件）。MSVC は未実行。

## 6. G2 — Basic Geometry

### G05 — 単体の幾何量
- [x] TriangleArea、SignedArea、SignedTetrahedronVolume、Centroid、辺長。
- [x] V = det(Dm)/6。絶対体積と符号付き体積を区別。
- [x] Circumcenter / Circumsphere は特異入力で失敗を返す。

テスト: 単位単体、剛体変換、相似変換、退化。完了条件: 長さ・面積・体積のスケーリングが正しい。

### G06 — Barycentric Coordinates / Shape Functions
- [x] 三角形・四面体の重心座標、再構成、内包分類。
- [x] 四面体では Dm = [X1−X0, X2−X0, X3−X0]、(b1,b2,b3)^T = Dm⁻¹(p−X0)、b0 = 1−Σbi。
- [x] 線形形状関数の勾配は Dm⁻¹ の各行、b0 の勾配は残りの負の和。
- [x] 退化・悪条件の単体で失敗を返す。外挿と内包を区別。

完了条件: 頂点で Kronecker delta、Σbi=1、Σ∇bi=0、アフィン場の再現、有限差分との一致。

### G07 — Closest Point / Intersection
- [x] 線分・三角形の最近接点、点と四面体の内包判定、必要な交差判定。
- [x] 境界分類には robust predicates を利用。Collider 固有の応答は Physics に残す。

完了条件: 頂点・辺・面・内部・外部・退化ケースを検証。

### G08 — Tetrahedron Quality
- [x] 最小二面角、radius ratio（3r/R）、条件数、scaled Jacobian の定義を固定。
- [x] 向きと品質を別々に返し、ゼロ体積・非有限値を検出。
- [x] メッシュ隣接構造や境界面抽出は Geometry 側の後続実装とする。

完了条件: 正四面体、sliver、反転、相似変換で期待した品質値を得る。

G2 結果: `Math/Geometry/{SimplexGeometry,BarycentricCoordinates,ClosestPoint,TetrahedronQuality}.h/.inl` を新規追加した（`Vector<T,N>` / `Matrix<T,3>` 上のテンプレート、名前空間 `Raven::math::geometry`）。既存の float 専用 `MathGeometry.h` / `MathClosestPoint.h` と Physics 側の重複実装は変更・移行していない。特異・悪条件判定は相対許容値（既定 16ε）で行い、失敗は `std::optional` の nullopt。内包分類と線分–三角形の厳密交差は G1 の厳密述語を使う。品質指標の定義: 最小/最大二面角、radius ratio 3r/R、scaled Jacobian（頂点ごとの √2·|det| / 3辺長の積の最小値）、条件数 κ = ‖Dm W⁻¹‖_F‖W Dm⁻¹‖_F / 3（W は単位正四面体）。向き（符号付き体積・PredicateSign）は品質とは別フィールド。テスト `Root/Tests/MathTetrahedronGeometryTests.cpp`（線分–三角形厳密交差は int64 有理数参照と 20000 件比較）。MSVC は未実行。

## 7. T1 — Tensor 基本代数

### T01 — 型と格納規約
- [x] 固定次元・固定階数の `Tensor<T, Extents...>` を候補とする。任意階数の公開は必要性を確認して決定。
- [x] 行優先の添字順序、成分アクセス、ゼロ初期化、型制約、constexpr、Vector/Matrix 変換。
- [x] 0〜2階は既存スカラー・Vector・Matrix を優先し、重複 API を避ける。

完了条件: 添字と線形格納の往復、型制約、既存 Matrix との相互運用、範囲外アクセス契約を検証。

### T02 — 基本演算
- [x] 加減算、スカラー倍、成分積、ノルム、有限性判定。
- [x] Frobenius 内積 A:B = Σij Aij Bij。

完了条件: 線形性、ノルム、ゼロ・非有限入力、float/double を検証。

### T03 — Tensor Product
- [x] (a⊗b)ij = ai bj、(A⊗B)ijkl = Aij Bkl。
- [x] 既存 OuterProduct と整合させる。

完了条件: 成分参照実装、双線形性、異なる次元の組み合わせを検証。

### T04 — Contraction
- [x] 指定軸の縮約、二つの Tensor 間の縮約、Trace。
- [x] 軸の重複・範囲・次元不一致を拒否。

完了条件: Matrix 積、内積、Trace との一致。

### T05 — Double Contraction / Permutation
- [x] (C:A)ij = Σkl Cijkl Akl。
- [x] 軸置換、転置、対称化。添字の対応を明示する。

完了条件: 明示ループとの一致、置換と逆置換の往復。

T1 結果: `Math/Tensor/{Tensor,TensorOperations,TensorContraction}.h/.inl` を新規追加した（名前空間 `Raven::math::tensor`）。`Tensor<T, Extents...>` は固定次元・固定階数（1 以上）で、成分は `std::array` に行優先（最後の添字が最も速い）で格納し、ゼロ初期化する。要素型は既存の `VectorElement`（Dual 等を含む）、ノルム等は浮動小数点のみ。範囲外アクセスは assert の契約で、値として判定する `Contains` / `TryAt` を併設。Vector / Matrix とは `ToTensor` / `ToVector` / `ToMatrix` で明示的に変換し、既存 Vector / Matrix / OuterProduct は変更していない。任意階数（実行時階数）の Tensor は見送った。縮約・置換の軸はテンプレート引数で、軸の重複・範囲外・次元不一致は requires 制約で拒否する。二重縮約は (C:X)ij = Σkl Cijkl Xkl、(X:C)、(C:D) と Matrix 版。テスト `Root/Tests/MathTensorAlgebraTests.cpp`。MSVC は未実行。

## 8. T2 — 二階 Tensor

### T06 — Symmetric / Skew
- [x] sym(A)=(A+Aᵀ)/2、skew(A)=(A−Aᵀ)/2。
- [x] 対称性判定と直交分解。

完了条件: 再構成、対称・反対称性、Frobenius 直交性。

### T07 — Volumetric / Deviatoric
- [x] sph(A)=tr(A)I/n、dev(A)=A−sph(A)。

完了条件: dev の Trace がゼロ、等方 Tensor の dev がゼロ、再構成。

### T08 — Tensor Invariants
- [x] I1=tr(A)、I2=((tr A)²−tr(A²))/2、I3=det(A)（3次元）。
- [x] 対称偏差 Tensor の J2=dev(A):dev(A)/2、J3=det(dev(A))。

完了条件: 既知の対角行列、回転による不変性、スケーリングを検証。

### T09 — Principal Values / Directions
- [x] 対称 Tensor の固有値・固有方向に既存 DenseEigen を利用。
- [x] 重複固有値では固有方向の非一意性を明示。

完了条件: 再構成、直交性、残差、重複固有値・ほぼ重複した固有値の検証。

### T10 — Coordinate Transformation
- [x] 直交回転 Q に対し A′=QAQᵀ（能動回転規約）。受動変換は逆変換を明示。
- [x] 四階 Tensor は各添字に Q を作用させる。一般基底・共変反変の扱いは別途設計。

完了条件: 回転往復、不変量、縮約の整合性。変形勾配の空間・物質側の変換は Physics 側で区別する。

T2 結果: `Math/Tensor/{TensorDecomposition,TensorInvariants,TensorTransform}.h/.inl` を新規追加した（名前空間 `Raven::math::tensor`）。二階 Tensor は新しい型を作らず既存 `Matrix<T, N>` で受け渡し、四階の回転のみ T1 の `Tensor` を使う。分解・I1/I2/I3・J2/J3・回転は Dual を含む要素型で使え（2 や N で割る関数は整数を除外）、許容値付き判定と主値分解は浮動小数点のみ。I3 は余因子展開、I2 は主小行列式の和で計算する。主値・主方向は既存 `JacobiEigenvalue` を使い、昇順・列が主方向・3 次元は右手系にそろえ、隣の主値との差が 64ε·max|λ| 以下なら主方向を非一意として返す（成分が完全一致しない非対称入力は既存どおり nullopt）。回転は能動 A′ = QAQᵀ と逆（受動）QᵀAQ、四階は各軸に Q を順に作用させる。Q の直交性は前提条件で `IsOrthogonal` を併設。テスト `Root/Tests/MathSecondOrderTensorTests.cpp`。MSVC は未実行。

## 9. T3 — 四階 Tensor / FEM 基盤

### T11 — Fourth-Order Tensor
- [x] 3×3×3×3 の81成分、恒等作用素、対称恒等作用素、minor/major symmetry 判定。
- [x] 対称性は材料・演算に依存するため全 Tensor に強制しない。
- [x] 線形弾性の例 Cijkl=λδijδkl+μ(δikδjl+δilδjk) をテストに利用（材料構成則は Physics）。

完了条件: 恒等作用、対称射影、既知の縮約結果。

### T12 — Voigt / Mandel Notation
- [x] 対称二階 Tensor の順序を xx, yy, zz, yz, xz, xy に固定する候補。
- [x] Voigt の応力と工学ひずみ（せん断2倍）の規約を区別。
- [x] Mandel はせん断成分を √2 倍し、内積を保存。
- [x] minor symmetry を持つ四階 Tensor の6×6表現、一般四階 Tensor の9×9表現を区別。

完了条件: 往復、内積・エネルギー・作用の保存、非対称入力の拒否。一般の ∂P/∂F を無条件に6×6へ縮約しない。

### T13 — Tangent Operator / Matrix-Free Action
- [x] 9×9 と四階 Tensor の対応を固定（例: index=3i+j）。
- [x] A:ΔF の作用を明示行列と行列非構築型で比較。
- [x] 対称性と正定値性を区別し、PCG 適用条件は Solver 側で検証。

完了条件: 成分・行列・作用の一致、メモリと実行時間を計測。

### T14 — Automatic Differentiation Integration
- [x] 既存 HyperDual / HVP の対応型・演算制約を調査し、必要な最小限の相互運用を追加。
- [x] スカラーエネルギー Ψ(F) の勾配と Hessian を9自由度で評価。
- [x] 解析微分、自動微分、中心差分による独立比較。SVD の重複特異値等、微分不能点は別扱い。

完了条件: 滑らかな既知関数で勾配・Hessian・HVP が許容誤差内で一致する。

T3 結果: `Math/Tensor/{FourthOrderTensor,TensorNotation,TangentOperator,TensorAutoDiff}.h/.inl` を新規追加した（名前空間 `Raven::math::tensor`）。四階 Tensor は T1 の `Tensor<T, N, N, N, N>` で表し、恒等・転置・対称恒等作用素と minor / major symmetry の判定を提供する（対称性は型に強制しない）。6 成分表記の順序は xx, yy, zz, yz, xz, xy、Voigt 応力と工学ひずみ（せん断 2 倍）、Mandel（せん断 √2 倍）を区別し、非対称入力・minor symmetry のない四階 Tensor は nullopt。一般の四階 Tensor は 9×9（index = 3i + j、Tensor の行優先格納そのもの）で扱う。接線作用素は作用（関数）から 9×9 / 四階 Tensor を組み立てる関数と 9×9 の作用を提供し、正定値性は判定しない。エネルギー Ψ(F) の勾配・Hessian・Hessian の作用は既存 `AutoGradient` / `AutoHessian` / `AutoHessianVectorProduct` を 9 自由度で使う。テスト `Root/Tests/MathFourthOrderTensorTests.cpp`（neo-Hookean 型エネルギーで解析・AD・中心差分を比較）、計測 `Root/Tests/MathTensorBenchmarks.cpp`。Linux g++ -O2 の計測例: 作用 1 回あたり四階 Tensor 約 42 ns、9×9 約 34〜41 ns、行列非構築 約 21 ns、保持メモリ 648 / 648 / 16 バイト。MSVC は未実行。

## 10. V — 統合検証と Flesh への接続

### V01 — 数学統合テスト
- [ ] MSVC x64 Debug/Release、C++23、可能な範囲で /W4 /WX。（手順のみ: `scripts/test-windows-math.ps1 -Strict`。MSVC は未実行）
- [ ] Robust 判定は厳密性を保証できる浮動小数点設定（例 /fp:strict）で検証。（Linux g++ / clang++ で `-ffp-contract=off` と FMA 縮約ありの両方を確認済み。MSVC /fp:strict は `-Strict` の手順のみで未実行）
- [ ] 既存 Math、Physics、Geometry の回帰、複数翻訳単位、型・レイアウト互換性を確認。（Math・Geometry の回帰、複数翻訳単位、レイアウトは確認済み。Physics の回帰は Math API を変更していないため未実行）
- [x] 固定 seed、入力範囲、許容誤差、失敗件数、中央値を記録。精度基準は型とスケールに応じて決定。

### V02 — Flesh / FEM 接続試験
- [x] 単一四面体で Dm、F=Ds Dm⁻¹、J=det(F)=V/V0 を比較。
- [x] 剛体回転で FᵀF=I、体積比1、ひずみゼロを確認。
- [x] 既知の伸長・せん断・圧縮、反転、退化を評価。
- [x] 試験用エネルギーの勾配・Hessian を AD と比較。実材料モデルは Flesh 側で実装。
- [x] 重心座標で描画頂点のアフィン変形を再現。

完了条件: 数学 API を変更せず Physics 側から必要な演算を利用できる。未対応項目は明記する。

V 結果: テストのみ追加し、数学 API と `Root/Root/Raven` 以下は変更していない。`Root/Tests/MathTensorIntegrationTests.cpp`（V01 のレイアウト・複数翻訳単位・固定 seed 統計と V02 の接続試験）と 2 つ目の翻訳単位 `MathTensorIntegrationSecondUnit.cpp`。V02 は Math の公開 API だけで、四面体の F = Ds Dm⁻¹（G05/G06）、J = V/V0、剛体回転、一軸伸長・単純せん断・等方圧縮の F・J・Green ひずみ・主ストレッチ（T08/T09）、反転（Orient3DExact・品質評価の向き）、退化、neo-Hookean 型試験エネルギーの 12 自由度の節点力・剛性（AD と連鎖律の解析解、平行移動不変性、Hessian の作用）、重心座標による描画頂点の埋め込みを確認した（Linux で誤差の最大値はいずれも 5e-15 以下）。`scripts/test-windows-math.ps1` に統合テストを登録し、任意の `-Strict` で G/T 系テストを `/WX /fp:strict` で再ビルド・実行する手順を追加した（MSVC は未実行）。Linux では G/T 系 6 テストを g++ / clang++ の `-Wall -Wextra -Wpedantic -Werror`、`-ffp-contract=off` と FMA 縮約あり、-O0 / -O2 の全組み合わせで確認した。

## 11. X — 選択拡張（初期必須ではない）

- [ ] X01: Tensor Calculus（勾配、発散、共変微分、計量）。曲線座標や連続体の具体的要件が生じてから設計。
- [ ] X02: 高階 Tensor、異方性材料向け補助演算、SIMD・GPU。性能測定と利用要件に基づいて選択。

## 12. 配置候補

```text
Raven/Math/
  Geometry/
    GeometricPredicates.h/.inl
    RobustPredicates.h/.cpp
    TriangleGeometry.h/.inl
    TetrahedronGeometry.h/.inl
    BarycentricCoordinates.h/.inl
  Tensor/
    Tensor.h/.inl
    TensorOperations.h/.inl
    TensorContraction.h/.inl
    TensorDecomposition.h/.inl
    TensorInvariants.h/.inl
    TensorTransform.h/.inl
    TensorNotation.h/.inl
Root/Tests/
  MathGeometricPredicatesTests.cpp
  MathTetrahedronGeometryTests.cpp
  MathTensorAlgebraTests.cpp
  MathTensorIntegrationTests.cpp
```

既存の MathPredicate.h / MathGeometry.h の計画や実装が存在する場合はそれを優先し、上記の新規ディレクトリを強制しない。

G0 の調査で、`MathPredicate.h`（近似 Orient2D/3D、InCircle、InSphere）、`Precision/RobustPredicate.h`（厳密 Orient2DSign、Orient3DSign、InCircleSign）、`MathGeometry.h`（SignedVolume、TetrahedronVolume、2D Barycentric）、`MathClosestPoint.h`、`MathMatrix.h`（OuterProduct）の実在を確認した。詳細は [G0 Baseline](Raven_Math_Geometry_Tensor_G0_Baseline.md) の G00-A、G00-G を参照。

## 13. Flesh ロードマップとの依存関係

| Flesh Phase | 必要な数学基盤 |
|---|---|
| 00–02 Diagnostics / Benchmark | 既存 Math、G05（必要に応じて） |
| 03–07 Tetrahedral Mesh | G01、G03、G05–G08 |
| 08–12 Continuum Mechanics | 既存 Matrix、G06、T06–T10 |
| 13–17 XPBD / Elasticity | 既存 SVD、Polar、T2、必要な AD 検証 |
| 18–22 Collision / Binding | G03、G06–G07 |
| 23–28 VBD / Implicit FEM | T11–T14、既存 Sparse/PCG |
| 29–33 任意形状四面体分割 | G02–G04、G08 |
| 34–39 高度な Flesh | T3、必要に応じ X |

推奨順序: G00 → G01–G08 → T01–T14 → V01–V02 → Flesh。早期デモを優先する場合は G 系と T2 の必要範囲で Flesh に着手し、T3 を FEM 前に完了してもよい。汎用 Tensor 型や InSphere は規則格子ベースの初期デモの絶対条件ではない。

## 14. 参照資料・制約

- 既存計画: `roadmap/math/Raven_Math_Roadmap.md`、Flesh ロードマップ Ver.2（会話中の設計案）。
- J. R. Shewchuk, Adaptive Precision Floating-Point Arithmetic and Fast Robust Geometric Predicates (1997): https://www.cs.cmu.edu/~quake/robust.html
- 既存 API 候補: MathMatrix.h、Numerical/LinearAlgebra/PolarDecomposition.h、DenseSVD.h、DenseEigen.h、AutomaticDifferentiation/HyperDual.h、Precision/Interval.h。

本書は前回の GitHub 調査と会話中の設計方針に基づく提案であり、今回の最新 HEAD の再取得、全 API の確認、ビルド、テスト、リポジトリへのコミットは実施していない。参照論文の本文も今回再取得していない。Phase 番号、型名、配置、厳密演算の方式は着手時に承認・確定する。
