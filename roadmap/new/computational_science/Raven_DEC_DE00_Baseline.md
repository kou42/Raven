# DE00 — DEC Design Baseline

2026-12-17 / DE00 設計（文書のみ）。製品実装・コンパイル未実施。
基準 SHA: `8f6a5fa3b79140a5181f7b5de2d8dbc166e0eb13`。
関連: [DEC Roadmap](Raven_DEC_Roadmap.md)、[Master](Raven_Computational_Science_Roadmap.md)、[LO00 Baseline](Raven_Large_Scale_Optimization_LO00_Baseline.md)。

## 1. 決定事項

- C++23、namespace Raven::geometry、Root/Root/Raven/Geometry/DEC/。非テンプレートの `.h + .cpp`（AGENTS.md 3 章）で、スカラーは `double` のみとする。理由: (1) 隣接する曲面・体積メッシュの公開 API（Processing/SurfaceProcessing.h、Advanced/AdvancedGeometry.h、Tetrahedral、Sampling、Implicit）は `math::DVec3` のみを受け付ける。(2) float を要する呼出元が見つからない（Roadmap §1、製品コードに利用点なし）。(3) 非テンプレートにすると AGENTS.md 3 章の `.h + .cpp` で書ける。なお Geometry の ConvexHull、Delaunay、Voronoi、Core/InputNormalization.h、Topology/SelfIntersectionCandidates.h と、比較対象の `DifferentialTriangleMesh<T>` は `std::floating_point T` のテンプレートで、Geometry 全体が double のみではない。float 版は Advanced Candidates。2026-12-17 にユーザーが double のみを選択した。
- 対象は 2 次元の向き付き複体（`HalfEdgeMesh` が受け付ける、向き付け可能で境界を持ち得る多様体曲面）に限る。d0、d1 は多角形面を受け付け、Hodge star は三角形面のみを受け付ける。
- 作用素の行列は既存の `math::SparseMatrix<double>`（CSR）で保持する。cochain・chain は呼出側所有の `std::span<double>` / `std::span<const double>` とし、新しい所有型は作らない。
- 失敗は既存の `GeometryResult<T>`／`GeometryStatus` で返し、列挙は変更しない。失敗時は値を返さず、入力を変えない。
- 既存の F2 homology（`ComputeHomology`、向きなし）と符号付き作用素は関数と型を分け、互いを置き換えない。
- Raven/Graph には依存しない（Graph Theory Roadmap L82）。連結成分の判定が必要な箇所（DE03）は d0 の接続から DEC 内で求める。
- 既存の `HalfEdgeMesh`、`DifferentialTriangleMesh`、`ComputeHomology`、`SurfaceProcessing` は変更しない。

## 2. 用語と次元

| k | 単体 | 個数 | k-cochain の長さ |
|---|---|---|---|
| 0 | 頂点 | `GetVertexCount()`（孤立頂点を含む） | V |
| 1 | 辺 | `GetEdgeCount()` = 半辺数 / 2 | E |
| 2 | 面 | `GetFaceCount()` | F |

d0: Ω⁰ → Ω¹（E × V）、d1: Ω¹ → Ω²（F × E）。境界作用素は ∂1 = d0ᵀ、∂2 = d1ᵀ とし、`SparseMatrix::ApplyTranspose` で作用させる（転置行列は保持しない）。

## 3. 番号と向きの規約（DE01）

- 頂点 v と面 f の番号は `HalfEdgeMesh` と同じ。
- 辺: 半辺の組 {h, twin(h)} の代表を min(h, twin(h)) とする。`HalfEdgeMesh` は内部半辺を境界半辺より小さい番号にするため（HalfEdgeMesh.h:42〜43）、代表は必ず面を持つ半辺になる。辺番号は代表の昇順に 0 から振る。
- 辺の向き: 代表半辺の origin → target。
- d0[e, target] = +1、d0[e, origin] = −1。
- 面の向き: `HalfEdgeMesh` の面の頂点順（反時計回りなら表）。d1[f, e] は、面 f の半辺が e の代表なら +1、代表の twin なら −1。
- 半辺から辺番号と符号を引く対応表（半辺数の長さ）を保持し、DE02・DE03 と診断に使う。

## 4. DE01 の API 案

以下は設計上の宣言であり、コンパイル済みコードではない。名称は DE01 で確定する。

```cpp
namespace Raven::geometry
{
// HalfEdgeMesh から作る 2 次元の向き付き複体。座標は持たない。構築後は不変。
// HalfEdgeMesh は参照で受け取るが保持しない（構築中のみ借用）。
class DecComplex2D
{
public:
    // 失敗: 頂点・辺・面の個数が CSR の添字に収まらない場合 CapacityExceeded。面が 0 個の場合 EmptyInput。
    [[nodiscard]] static GeometryResult<DecComplex2D> Build(const HalfEdgeMesh& mesh);

    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetEdgeCount() const;
    [[nodiscard]] std::uint32_t GetFaceCount() const;

    // 辺 e の始点・終点（§3 の向き）、代表半辺、境界辺か。
    [[nodiscard]] DecEdge GetEdge(EdgeIndex edge) const;
    // 半辺 h が属する辺と、h が辺と同じ向きなら +1、逆なら −1。
    [[nodiscard]] DecOrientedEdge GetHalfEdgeEdge(HalfEdgeIndex halfEdge) const;

    [[nodiscard]] const math::SparseMatrix<double>& GetD0() const;
    [[nodiscard]] const math::SparseMatrix<double>& GetD1() const;
};
}
```

`DecEdge`、`DecOrientedEdge` は名前付きの struct とする（AGENTS.md 3 章、`std::pair` を公開 API に使わない）。

## 5. Hodge star（DE02）

最初の構成は既存 `DifferentialTriangleMesh` と同じ値を与える対角 Hodge star とする。

| 作用素 | 値 | 既存との対応 |
|---|---|---|
| ⋆0（V × V 対角） | 頂点に接する三角形の面積 / 3 の和 | `GetMassDiagonal()`（TriangleMesh.inl:109） |
| ⋆1（E × E 対角） | 内部辺は (cot α + cot β) / 2、境界辺は cot α / 2（α、β は辺の対角） | `GetStiffness()` は各面の角 p の cot / 2 を対辺に加える（TriangleMesh.inl:113〜117）。よって d0ᵀ⋆1d0 = K になる設計 |
| ⋆2（F × F 対角） | 1 / 面積 | — |

- ⋆1 は鈍角三角形で 0 以下になり得る（内部辺では α + β ≥ π のとき cot α + cot β ≤ 0）。このとき ⋆1 は正定値ではない。DE02 は失敗とせず、0 以下の辺の件数と最初の辺番号を結果に記録する。d0ᵀ⋆1d0 は P1 有限要素の剛性と同じ行列で、正半定値である。
- 入力: `DecComplex2D`、頂点座標 `std::span<const math::DVec3>`。
- 失敗: 座標の個数が頂点数と異なる（InvalidArgument）、非有限座標（NonFiniteInput）、三角形以外の面（InvalidArgument、m_Element は面番号）、面積が 0 または丸め誤差に近い面（DegenerateElement。判定は `DifferentialTriangleMesh::Build` と同じ式を使い、DE02 で確定）。
- ⋆0 の circumcentric 双対面積、Whitney/Galerkin の質量行列は Advanced Candidates。

## 6. Application: 曲面の Dirichlet Poisson（DE03）

- 問題: 0-form u について (d0ᵀ⋆1d0) u = ⋆0 f（内部頂点）、u = g（Dirichlet 頂点）。−Δu = f の積分形。
- Dirichlet 頂点は呼出側が指定する（既定案は全境界頂点）。Dirichlet 頂点の列を消去し、内部頂点の系を CSR で組む。Dirichlet 頂点を含まない連結成分がある場合、系は特異になるので失敗（InvalidArgument、m_Element はその成分の最小頂点番号）とする。孤立頂点は Dirichlet に指定されていなければ同じ扱い。
- 求解: 既存 `SolveMatrixFreePCG` と `MatrixFreeJacobi`。許容値・反復上限は `IterativeSolveOptions` を呼出側から受け取る。PCG の状態（Converged 以外）は結果に含めて返し、解は最後の反復値と区別できるようにする。
- 検証メッシュ（すべてテストで生成）:
  - 平面の正方形 [0, 1]² の規則三角形分割、製造解 u = sin(πx)·sin(πy)、f = 2π²u、g = 0。
  - 単位球の上半分（z ≥ 0、境界は赤道）、u = z、g = 0。z は単位球の Laplace–Beltrami 固有関数（固有値 2）なので f = 2z。
- 記録: ⋆0 で重み付けした L2 誤差と最大誤差、メッシュ幅を半分にしたときの誤差比、PCG 反復数。収束次数の判定閾値は DE03 開始時に固定する。
- 独立参照: 同じメッシュで `DifferentialTriangleMesh<double>` の K と集中質量から組んだ系の解との差。

API 案（DE03 で名称確定）:

```cpp
struct DecPoissonResult
{
    std::vector<double> m_Solution;      // 頂点ごと。Dirichlet 頂点は g の値
    math::MatrixFreeResult<double> m_Solve;
};
[[nodiscard]] GeometryResult<DecPoissonResult> SolveDecDirichletPoisson(
    const DecComplex2D& complex, const DecHodgeStar2D& star,
    std::span<const double> source, std::span<const std::uint32_t> dirichletVertices,
    std::span<const double> dirichletValues, const math::IterativeSolveOptions<double>& options = {});
```

## 7. ファイル計画（後続段階のみ）

- DE01: Geometry/DEC/DecComplex.h/.cpp、Root/Tests/DecExteriorDerivativeTests.cpp、scripts/test-windows-dec.ps1
- DE02: Geometry/DEC/DecHodgeStar.h/.cpp、Root/Tests/DecHodgeStarTests.cpp
- DE03: Geometry/DEC/DecPoisson.h/.cpp、Root/Tests/DecPoissonTests.cpp
- DE04: Root/Tests/DecBenchmarks.cpp、scripts/audit-dec-includes.py
- .cpp は Root/Root/Raven.Foundation.Items.props の `RavenFoundationSource` に、.h/.cpp は Raven.Foundation.vcxproj.filters の Raven\Geometry\DEC に登録し、structure.txt を同期する。DE00 ではこれらを変更しない。ファイル名は各段階の開始時に再確認する。

## 8. 検証計画

- DE01: d1·d0 = 0（全要素が厳密に 0）。離散 Stokes ⟨d0 u, c⟩ = ⟨u, ∂1 c⟩、⟨d1 ω, σ⟩ = ⟨ω, ∂2 σ⟩（固定 seed の整数値 cochain・chain）。全面の向きを反転したメッシュで、各面の周回和の符号が反転し d1·d0 = 0 が保たれる。境界辺は d1 の列に非ゼロが 1 個、内部辺は 2 個（符号が逆）。d0・d1 の mod 2 が `ComputeHomology` に渡した同じ複体の F2 境界と一致し、実数上の rank から求めた Betti 数が `ComputeHomology` の Betti 数と一致（四角形、穴あき平面、球、トーラス。トーラスは GeometryAdvancedTests.cpp:126〜127 と同じ構成で (1, 2, 1)）。多角形面、孤立頂点、空入力。
- DE02: d0ᵀ⋆1d0 と ⋆0 が `DifferentialTriangleMesh<double>` の K・集中質量と相対誤差内で一致（許容値は DE02 開始時に固定。組立順が異なるため完全一致は要求しない）。定数ベクトルが d0 の零空間。鋭角のみのメッシュで ⋆1 > 0、鈍角三角形を含むメッシュで 0 以下の辺の件数が期待どおり。非三角形面、非有限座標、退化面、座標数の不一致の失敗。
- DE03: §6 の 2 メッシュ族の誤差と収束、`DifferentialTriangleMesh` 系との解の差、Dirichlet のない成分・孤立頂点の失敗、反復上限 0 などでの非収束の伝播。
- DE04: 既存の Geometry Topology／Advanced、Math DDG（MathExpansionPhase4Tests）の回帰、MSVC x64 Debug/Release（Remote Control）、Linux g++／clang／ASan、include 解析（Geometry/DEC が Physics・Runtime・Graph を include しないこと）、組立・求解の時間と CSR の `GetStorageBytes`。
- DE01〜DE03 も Linux g++／clang／ASan と、作成した scripts/test-windows-dec.ps1 による MSVC x64 Debug/Release で実行する。

## 9. DE00 完了記録

2026-12-17 ユーザーが着手を承認。Application の Dirichlet Poisson 採用と Geometry/DEC への配置は本書の PR レビューで確定する。DE01 以降は未着手で別途開始承認を要する。文書のみのためビルド・テストは対象外。API のコンパイル適合性、数値結果、性能は未検証。
