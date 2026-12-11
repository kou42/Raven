# Raven Math Geometry / Tensor G0 — Baseline

調査基準: master `75539fecc504c13e60a1d27b66d2d6c4c2f26978`  
対象: [Geometry / Tensor Roadmap](Raven_Math_Geometry_Tensor_Roadmap.md) G00  
状態: 静的調査と Linux（g++）での既存 Math テスト実行。MSVC Debug/Release は未実行。

本書はリポジトリのコードを読んで確認した事実を記録する。「方針案」と書いた項目は G1 以降の着手時に承認を得て確定する提案であり、確定事項ではない。

## G00-A. 既存 API 対応表

ロードマップの各 Phase が必要とする機能と、既に存在する API の対応。パスは `Root/Root/Raven/Math/` からの相対パス。

### 幾何述語（G01–G04 関連）

| 機能 | 既存 API | 型・精度 | 符号規約（ヘッダーコメント） |
|---|---|---|---|
| Orient2D | `MathPredicate.h` `double Orient2D(Vec2, Vec2, Vec2)` | float 入力、double 中間演算。近似値（厳密符号の保証なし） | 反時計回りで正 |
| Orient3D | `MathPredicate.h` `double Orient3D(Vec3, Vec3, Vec3, Vec3)` | 同上 | 列ベクトル b-a, c-a, d-a の行列式（符号付き6倍体積） |
| InCircle | `MathPredicate.h` `double InCircle(Vec2, Vec2, Vec2, Vec2)` | 同上 | 反時計回り三角形の外接円内で正 |
| InSphere | `MathPredicate.h` `double InSphere(Vec3 ×5)` | 同上 | Orient3D が正の四面体の外接球内で正 |
| IsCollinear / IsCoplanar / IsConvex | `MathPredicate.h` | 許容値付きの近似判定 | — |
| 厳密 Orient2D | `Precision/RobustPredicate.h` `int Orient2DSign(DenseVector<double, 2> ×3)` | double 入力、静的フィルタ → expansion 厳密計算の2段階（Shewchuk 1997 の手法、中間適応段階は省略） | MathPredicate.h と同じ |
| 厳密 Orient3D | `Precision/RobustPredicate.h` `int Orient3DSign(DenseVector<double, 3> ×4)` | 同上 | 同上 |
| 厳密 InCircle | `Precision/RobustPredicate.h` `int InCircleSign(DenseVector<double, 2> ×4)` | 同上 | 同上 |
| 厳密 InSphere | **なし** | — | — |

RobustPredicate.h のコメントに記載された前提: 入力は有限値、座標の絶対値はおおむね 1e-140〜1e70、厳密計算経路では一時的に `std::vector` を確保する。

### 基本幾何（G05–G08 関連）

| 機能 | 既存 API | 備考 |
|---|---|---|
| 三角形面積（2D/3D） | `MathGeometry.h` `SignedArea`、`TriangleArea(Vec2 ×3)`、`TriangleArea(Vec3 ×3)` | float Vec 入力、double 戻り値 |
| 多角形面積 | `MathGeometry.h` `SignedArea(span<const Vec2>)`、`PolygonArea` | 靴紐公式 |
| 四面体体積 | `MathGeometry.h` `SignedVolume(Vec3 ×4)`（= `Orient3D / 6`）、`TetrahedronVolume` | double 戻り値 |
| 重心座標 | `MathGeometry.h` `optional<array<double, 3>> Barycentric(Vec2 p, Vec2 a, Vec2 b, Vec2 c)` | **2D 三角形のみ**。3D 三角形・四面体の重心座標はなし |
| 重心・外心・内心・垂心 | `MathGeometry.h` `Centroid`、`Circumcenter`、`Incenter`、`Orthocenter` | 2D のみ。退化時は nullopt |
| 最近接点 | `MathClosestPoint.h` `ClosestPointOnLine`、`ClosestPointOnSegment`、`ClosestPointOnPlane`、`ClosestPointOnTriangle(Vec3 ×4)` | `ClosestPointOnTriangle` は点のみ返し、重心座標は返さない |
| 交差 | `MathIntersection.h` `PointInTriangle`（Barycentric 使用）、`PointInPolygon`、`LineIntersection`、`SegmentIntersection`（Orient2D 使用）、`RayPlaneIntersection` | 近似 Orient2D を使用 |
| 三角形重心座標サンプリング | `Sampling/GeometricSampling.h` `SampleUniformTriangleBarycentric` | 乱数サンプリング用途 |
| 四面体品質指標 | **なし** | — |

### 線形代数・Tensor 関連（T1–T3 関連）

| 機能 | 既存 API | 備考 |
|---|---|---|
| 固定長行列・ベクトル | `MathMatrix.h` `Matrix<T, Rows, Cols>`、`MathVector.h` `Vector<T, N>`（`Vec2/3/4`=float、`DVec2/3/4`=double、`Mat2/3/4`、`DMat2/3/4`） | 行優先格納 `T m[Rows][Cols]`、右から列ベクトルを掛ける |
| 外積（テンソル積 a⊗b） | `MathMatrix.h` `OuterProduct(Vector<T, Rows>, Vector<T, Cols>)` | PolarDecomposition、PCA、PointAlignment、TriangleMeshAnalysis が使用 |
| 成分積 | `MathMatrix.h` `HadamardProduct` | 二重縮約 A:B は専用 API なし |
| Trace / Determinant / Inverse | `Matrix::Trace`、`Matrix::Determinant`、`Matrix::Inverse`、`DenseMatrix.h` `Trace`、`Determinant`、`DenseInverse` | |
| ノルム | `DenseMatrix.h` `FrobeniusNorm`、`Norm1`、`NormInfinity` | |
| 動的でない汎用行列 | `Numerical/LinearAlgebra/DenseMatrix.h` `DenseMatrixRect<T, R, C> = array<array<T, C>, R>`、`DenseVector<T, N> = array<T, N>` | `ToDense` / `FromDense` で `Matrix` と相互変換 |
| SVD | `DenseSVD.h` `SingularValueDecompose`（片側 Jacobi、Rows >= Cols、特異値降順） | `SVDResult{m_U, m_Singular, m_V, m_Sweeps, m_Converged}` |
| 対称固有値分解 | `DenseEigen.h` `JacobiEigenvalue`（固有値昇順、第 k 列が固有ベクトル） | `SymmetricEigenResult` |
| 極分解 | `PolarDecomposition.h` `PolarDecompose`、`ClosestRotation`（3×3、`Matrix<T, 3>`） | Q は反転を含み得る。ClosestRotation は SO(3) に補正 |
| 自動微分 | `AutomaticDifferentiation/Dual.h`、`HyperDual.h`、`AutoDifferentiation.h`（`AutoGradient`、`AutoJacobian`、`AutoHessian`、`AutoHessianVectorProduct`）、`Reverse/` | |
| 区間演算 | `Precision/Interval.h` `Interval<T>`、`IntervalAdd/Subtract/Multiply/Divide` | 失敗は nullopt |
| Tensor 型、対称／偏差分解、不変量、Voigt/Mandel、四階 Tensor | **なし** | リポジトリ全体の検索で該当なし |

## G00-B. 呼び出し元と重複候補

Math 外（`Root/Root/Raven` の Math 以外）からの呼び出しを検索した結果。

| 対象 | Math 外の利用 |
|---|---|
| Orient2D/3D、InCircle、InSphere、Orient*Sign、InCircleSign | なし |
| SignedVolume、TetrahedronVolume | なし |
| OuterProduct、SingularValueDecompose、JacobiEigenvalue、PolarDecompose、ClosestRotation、HyperDual、Interval | なし |

Math 外にある、同じ責務の独自実装（重複候補）:

| ファイル | 内容 | Math 側の対応 API |
|---|---|---|
| `Physics/SoftBody/XPBDVolumeConstraint.cpp` `ComputeSignedTetrahedronVolume` | float の三重積 / 6。`SoftBodyVolumeStep.cpp` が使用 | `SignedVolume`（double 戻り値） |
| `Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.cpp` `ComputeClosestPointOnTriangle` | Ericson 形式の領域判定で最近接点と3頂点の重心座標を返す | `ClosestPointOnTriangle`（重心座標は返さない） |
| `Physics/Collision/Capsule.h` `ClosestPointOnTriangle`、`ClosestPointsSegmentTriangle` | 最近接点 | `ClosestPointOnTriangle` |
| `Physics/SoftBody/SoftBodyJelly.h` `SoftBodyTetrahedron` | 規則格子を6四面体に分割するトポロジー | （Math の責務外。Geometry/Physics 側） |

Physics 内に SVD、極分解、固有値分解、OuterProduct の実装は見つからなかった（`Polar|SVD|Eigen|OuterProduct` の検索で該当なし）。

方針案: Physics 側の重複は G0 では変更しない。G05–G07 で Math 側 API（3D 重心座標付き最近接点など）が揃った後、Physics 側からの移行を別マイルストーンとして検討する。Math → Physics の依存は作らない。

## G00-C. 依存図

```text
Precision/RobustPredicate.h ── Numerical/LinearAlgebra/DenseMatrix.h
MathIntersection.h ─┐
MathClosestPoint.h ─┴── MathGeometry.h ── MathPredicate.h ── MathVector.h
MathMatrix.h ── MathVector.h, Numerical/LinearAlgebra/DenseMatrix.h
Numerical/LinearAlgebra/PolarDecomposition ── MathMatrix.h, DenseSVD
Statistics/PCA ── DenseEigen（JacobiEigenvalue）, MathMatrix（OuterProduct）

Physics/SoftBody, Physics/Collision ── MathVector.h（Vec3::Dot / Cross を直接使用）
```

Math から Physics・Graphics への include はない（Math 配下の検索で確認）。

## G00-D. 規約（現状の事実と方針案）

| 項目 | 現状（コードで確認した事実） | 方針案 |
|---|---|---|
| 行列格納 | `Matrix` は行優先 `m[Row][Col]`、`DenseMatrixRect` も `array<array<T, C>, R>` の行優先 | 二階 Tensor の成分 `T_ij` は `m[i][j]` に格納する |
| ベクトル規約 | 行列は右から列ベクトルを掛ける（`Matrix * Vector`） | Tensor の作用 `T·v` も列ベクトル規約に合わせる |
| 座標系 | `Cross` は標準の右手系の式。`Perspective` は gluPerspective と同形（第4行 `0, 0, -1, 0`、NDC z ∈ [-1, 1]）。`MathGraphics.h` の球面座標は +Z 天頂・+X から +Y 方向の方位角 | 幾何述語・体積は座標系に依存せず行列式の符号で定義し、「正 = 反時計回り / 正の向き」をヘッダーに明記する |
| 符号 | Orient2D: 反時計回りで正。Orient3D: det[b-a, c-a, d-a]。InCircle: 反時計回りの外接円内で正。InSphere: Orient3D 正の四面体の外接球内で正。`SignedVolume = Orient3D / 6` | G01–G04 はこの符号を維持し、近似版と厳密版の符号一致をテストする |
| 精度 | 近似述語は float 入力・double 中間演算。厳密述語は double 入力 | 新規 API は double を基本とし、float Vec 版は既存互換として維持 |
| エラー型 | 退化・失敗は `std::optional`（nullopt）。反復法は `Numerical/IterativeStatus.h` の `IterativeStatus` と `m_Converged`。`Matrix::Determinant` は失敗時 NaN、`DenseMatrix` の `Determinant` は nullopt | 直接法は `std::optional`、反復法は `IterativeStatus` を返す既存方式に合わせる |
| 単位 | 角度はラジアン（MathGeometry.h、MathGraphics.h のコメント） | 体積・面積は入力座標の単位の3乗・2乗とし、正規化はしない |

## G00-E. ビルド登録

- Math のソース・ヘッダーは `Root/Root/Raven.Foundation.Items.props` の `RavenFoundationSource` / `RavenFoundationHeader` に列挙され、`Raven.Foundation.vcxproj` がこれを参照する。filters は `Raven.Foundation.vcxproj.filters`（Math 配下はフィルタ `Raven\Math`）。
- 新規ファイル追加時は Items.props、filters、`structure.txt` の3か所を更新する。

## G00-F. 既存回帰結果

### Linux（本調査で実行）

- 環境: g++ 13.3.0（Ubuntu 24.04）、`-std=c++23 -IRoot/Root`。Debug は `-O0 -g`、Release は `-O2 -DNDEBUG`。警告オプション（`-Wall` 等）は指定していない。
- MathStage8Tests は `scripts/test-windows-math.ps1` と同じく `SIMD/CpuFeatures.cpp`、`SIMD/SimdDispatch.cpp`、`SIMD/SimdLayout.cpp`、`Precision/ArgumentReduction.cpp`、`Precision/RobustPredicate.cpp` を一緒にコンパイル。TransformMathTests は `TransformMath.cpp` を一緒にコンパイル。

| テスト | Debug | Release |
|---|---|---|
| MathFoundationTests | 成功 | 成功 |
| MathConstantsTests | 成功 | 成功 |
| MathScalarTests | 成功 | 成功 |
| MathExpansionPhase1〜6Tests（6本） | 成功 | 成功 |
| MathStage1〜3Tests | 成功 | 成功 |
| MathStage4Tests、MathStage4LinearAlgebraTests | 成功 | 成功 |
| MathStage5〜8Tests | 成功 | 成功 |
| TransformMathTests | 成功 | 成功 |

合計 19 本 × 2 構成 = 38 件、すべてビルド成功・終了コード 0。

### MSVC（未実行）

この環境には MSVC がないため実行していない。手順は次のとおり。

- テスト: `scripts/test-windows-math.ps1 -Configuration Debug` と `-Configuration Release`。成果物とログは `artifacts/math/<Configuration>/`（`build.log`、`tests.log`）。スクリプトの対象に TransformMathTests と MathFoundationBenchmarks は含まれない。
- 性能計測: `Root/Tests/MathFoundationBenchmarks.cpp`（`Raven_Math_Roadmap.md` に `cl /O2 /DNDEBUG /std:c++latest /EHsc /I Root/Root` の手順あり）、`Root/Tests/MathStage8Benchmarks.cpp`（上記スクリプトが Stage 8 のソースと一緒にビルド）。

既知事項（プロジェクトの過去記録による。本調査では再確認していない）: GitHub Actions の Windows Build は master でも失敗している（Debug x64 の TransformMathTests が C++20 未満でビルドされ MathConstants.h でエラー、Diagnostics のテストなど）。

## G00-G. G1 以降への引き継ぎ

1. G01: 近似 `Orient2D/3D`（MathPredicate.h）と厳密 `Orient*Sign`（RobustPredicate.h）が既にある。新規 `Geometry/GeometricPredicates.h` を作らず、この2ファイルの拡張を優先するか、着手時に決める必要がある（ロードマップ §12 の注記どおり既存優先）。
2. G02/G03: 厳密 `InSphereSign` がない。RobustPredicate.cpp の expansion 算術を再利用できる。
3. G03: 厳密述語は `DenseVector<double>` 入力のみで、`DVec2` / `DVec3` 版のオーバーロードはない。
4. G06: 3D 三角形・四面体の重心座標と形状関数はない。
5. G07: Math の `ClosestPointOnTriangle` は重心座標を返さない。Physics 側に重心座標付きの実装がある。
6. G08: 四面体品質指標はない。
7. T01–T05: 二階 Tensor は `Matrix<T, 3>` と `OuterProduct` で表現可能。二重縮約、四階 Tensor、Voigt/Mandel は新規。
8. T09: `JacobiEigenvalue`（昇順）と `SingularValueDecompose`（降順）で並び順が異なる。
