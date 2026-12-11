#pragma once
#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <optional>
#include <span>
namespace Raven::math
{
// 幾何述語の厳密な符号（-1 / 0 / +1）を返します。MathPredicate.h の Orient2D 等（float の Vec2/Vec3、近似）と同じ符号規約で、
// 入力は double です。まず double の行列式と誤差上限（Shewchuk の静的フィルタ）で符号が確定するか判定し、確定しない場合だけ
// 展開（expansion）算術で行列式を厳密に計算します（Shewchuk, "Adaptive Precision Floating-Point Arithmetic and Fast Robust
// Geometric Predicates", Discrete Comput. Geom. 18, 1997 の手法。中間精度の適応段階は省略し、フィルタ → 厳密計算の 2 段階です）。
// 前提: 入力は有限値で、途中の積がオーバーフロー・アンダーフローしないこと（座標の絶対値がおおむね 1e-140 〜 1e70 の範囲）。
// 厳密計算の経路では一時的に std::vector を確保します。
//
// G1 追記: 上記の前提を満たさない有限入力（極端な指数・非正規化数）では、展開算術の代わりに二進有理数（大整数）による
// 厳密計算へ切り替えるため、有限の double 入力であれば常に厳密な符号を返します。前提を満たす入力の結果は従来と同じです。
// 非有限入力（NaN / ±∞）では int 版は 0 を返します。無効入力を区別したい場合は *Exact / Evaluate* を使ってください。
//
// 厳密性の前提（すべての API 共通）: IEEE 754 binary64、最近接偶数丸め、正しく丸められる std::fma。
// fast-math 系の最適化、丸めモードの変更、非正規化数をゼロとして扱う設定（FTZ / DAZ）の下では保証しません。

// a, b, c が反時計回りなら +1、時計回りなら -1、同一直線上なら 0 です（(b - a) × (c - a) の符号）。
[[nodiscard]] int Orient2DSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);

// 列ベクトル b - a, c - a, d - a の行列式の符号です（MathPredicate.h の Orient3D と同じ）。
[[nodiscard]] int Orient3DSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);

// 反時計回りの三角形 a, b, c の外接円の内側に d があれば +1、外側なら -1、円周上なら 0 です（時計回りの三角形では符号が反転します）。
[[nodiscard]] int InCircleSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d);

// Orient3DSign(a, b, c, d) が正の四面体の外接球の内側に e があれば +1、外側なら -1、球面上なら 0 です
// （Orient3DSign が負の四面体では符号が反転します。MathPredicate.h の InSphere と同じ規約）。
[[nodiscard]] int InSphereSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e);

// ---------------------------------------------------------------------------------------------------------------------
// 結果型付き API（G01–G03）
// ---------------------------------------------------------------------------------------------------------------------

// 厳密な符号です。値は int 版の戻り値と同じ -1 / 0 / +1 に対応します。
enum class PredicateSign
{
    Negative = -1,
    Zero = 0,
    Positive = 1,
};

// 符号を確定させた評価段です。性能計測と回帰確認のために公開します。
enum class PredicateStage
{
    // double の行列式が Shewchuk の誤差上限を超えたため、そのまま符号を確定しました。Zero はこの段では返りません。
    StaticFilter,
    // 展開算術で行列式を厳密に計算しました。
    Expansion,
    // 展開算術の前提（オーバーフロー・アンダーフローなし）を満たさないため、二進有理数（大整数）で厳密に計算しました。
    ArbitraryPrecision,
};

// 評価結果です。m_Sign は常に厳密な符号で、m_Stage はそれを確定させた段です。
struct PredicateEvaluation
{
    PredicateSign m_Sign = PredicateSign::Zero;
    PredicateStage m_Stage = PredicateStage::StaticFilter;
};

// 以下の Evaluate* / *Exact は、入力のいずれかが非有限（NaN / ±∞）なら nullopt を返します。有限入力では必ず値を返します。
// 符号規約は同名の int 版と同じです。
[[nodiscard]] std::optional<PredicateEvaluation> EvaluateOrient2D(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);
[[nodiscard]] std::optional<PredicateEvaluation> EvaluateOrient3D(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);
[[nodiscard]] std::optional<PredicateEvaluation> EvaluateInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d);
[[nodiscard]] std::optional<PredicateEvaluation> EvaluateInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e);

[[nodiscard]] std::optional<PredicateSign> Orient2DExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);
[[nodiscard]] std::optional<PredicateSign> Orient3DExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);
[[nodiscard]] std::optional<PredicateSign> InCircleExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d);
[[nodiscard]] std::optional<PredicateSign> InSphereExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e);

// DVec2 / DVec3（MathVector.h の double ベクトル）版です。DenseVector 版へ成分をそのまま渡します。
[[nodiscard]] std::optional<PredicateSign> Orient2DExact(const DVec2& a, const DVec2& b, const DVec2& c);
[[nodiscard]] std::optional<PredicateSign> Orient3DExact(const DVec3& a, const DVec3& b, const DVec3& c, const DVec3& d);
[[nodiscard]] std::optional<PredicateSign> InCircleExact(const DVec2& a, const DVec2& b, const DVec2& c, const DVec2& d);
[[nodiscard]] std::optional<PredicateSign> InSphereExact(const DVec3& a, const DVec3& b, const DVec3& c, const DVec3& d, const DVec3& e);

// ---------------------------------------------------------------------------------------------------------------------
// 向きを正規化した外接円・外接球判定（G02）
// ---------------------------------------------------------------------------------------------------------------------

// 外接円・外接球に対する点の位置です。
enum class CircumsphereLocation
{
    Inside,
    On,
    Outside,
};

// 三角形 a, b, c の外接円に対する d の位置を、三角形の頂点順序（向き）に依存せずに返します。
// InCircle の生の符号に三角形の向き Orient2D の符号を掛けて正規化します。
// 三角形が退化（a, b, c が同一直線上）している場合は外接円が定まらないため nullopt です。非有限入力も nullopt です。
[[nodiscard]] std::optional<CircumsphereLocation> ClassifyInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d);

// 四面体 a, b, c, d の外接球に対する e の位置を、頂点順序に依存せずに返します。
// 四面体が退化（4 点が同一平面上）している場合と非有限入力では nullopt です。
[[nodiscard]] std::optional<CircumsphereLocation> ClassifyInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e);

// ---------------------------------------------------------------------------------------------------------------------
// 厳密な派生述語（G04）。許容誤差付きの近似版は MathPredicate.h の IsCollinear / IsCoplanar / IsConvex です。
// いずれも非有限入力では nullopt です。
// ---------------------------------------------------------------------------------------------------------------------

// 2 次元の 3 点が同一直線上にあるか（Orient2D が厳密に 0 か）を返します。重複点を含む場合も true です。
[[nodiscard]] std::optional<bool> AreCollinearExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);

// 3 次元の 3 点が同一直線上にあるか（(b - a) × (c - a) が厳密にゼロベクトルか）を返します。
// 外積の各成分は xy・yz・zx 平面への射影の Orient2D に等しいため、3 つの射影すべてが厳密に 0 かで判定します。
[[nodiscard]] std::optional<bool> AreCollinearExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c);

// 4 点が同一平面上にあるか（Orient3D が厳密に 0 か）を返します。
[[nodiscard]] std::optional<bool> AreCoplanarExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);

// 多角形の連続する 3 頂点の回転方向（Orient2D の符号）が、0 を除いてすべて一致するかを返します。
// MathPredicate.h の IsConvex と同じ規約です: 3 頂点未満と全頂点が共線の場合は false、共線の連続 3 頂点は無視します。
// 単純多角形（自己交差なし）であることは呼び出し側の前提で、ここでは検査しません。
[[nodiscard]] std::optional<bool> IsConvexExact(std::span<const DenseVector<double, 2>> points);

// 単体（三角形・四面体）に対する点の位置です。Boundary は辺・面・頂点上を含みます。
enum class SimplexLocation
{
    Inside,
    Boundary,
    Outside,
};

// 三角形 a, b, c に対する p の位置を、頂点順序に依存せずに返します。退化三角形（共線）は nullopt です。
[[nodiscard]] std::optional<SimplexLocation> ClassifyPointInTriangle(const DenseVector<double, 2>& p, const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);

// 四面体 a, b, c, d に対する p の位置を、頂点順序に依存せずに返します。退化四面体（共面）は nullopt です。
[[nodiscard]] std::optional<SimplexLocation> ClassifyPointInTetrahedron(const DenseVector<double, 3>& p, const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);
}
