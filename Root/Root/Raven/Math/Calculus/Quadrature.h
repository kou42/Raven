#pragma once
#include "Raven/Math/Calculus/Integration.h"
#include <algorithm>
#include <array>
#include <numeric>
namespace Raven::math
{
// 反復・適応求積の結果です。
// m_Error は近似値どうしの差から求めた経験的な推定値であり、厳密な誤差上限ではありません。
// m_Converged が false の場合も、m_Value にはそれまでの最良の近似値を格納します（入力が不正な場合は 0）。
template<std::floating_point T> struct QuadratureResult
{
    T m_Value = 0;
    T m_Error = std::numeric_limits<T>::infinity();
    std::size_t m_Evaluations = 0;
    bool m_Converged = false;
};

// Gauss-Legendre 求積を行います。次数は2,3,5,8,16に対応します。
// 節点は Legendre 多項式の根を Newton 法で求めます。非対応の次数・非有限の端点は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateGaussLegendre(F&& f, T a, T b, unsigned n);

// 局所適応 Simpson 積分です。
// 区間ごとに Simpson 則と2分割 Simpson 則の差から誤差を推定し、許容値を満たさない部分区間だけを再帰的に2分割します。
// 許容値は分割のたびに半分ずつ子区間へ配分します。再帰は固定長スタックで行い、動的確保はしません。
// maxEvaluations に達した場合、または分割深さが上限（50）に達した場合は非収束としてその時点の近似値を返します。
// 逆向き区間（a>b）は符号付きの幅でそのまま評価するため、-∫[b,a] と一致します。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateAdaptiveSimpson(F&& f, T a, T b, T tolerance, std::size_t maxEvaluations = 100000);

// 長方形領域の二重積分を中点則で評価します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateDouble(F&& f, T a, T b, T c, T d, std::size_t n);

// 直方体領域の三重積分を中点則で評価します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateTriple(F&& f, T a, T b, T c, T d, T e, T g, std::size_t n);

// 台形則と Richardson 外挿による Romberg 積分。最大20段まで評価します。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateRomberg(F&& f, T a, T b, T tolerance, unsigned levels = 12);

// 半無限区間 [a,+∞) を変数変換し、端点を含まない Gauss 求積で評価します。
// 分割数倍増による経験的誤差推定であり、発散の厳密判定は行いません。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateImproper(F&& f, T a, T tolerance, unsigned levels = 12);

// 全実数区間 (-∞,+∞) の積分を ∫[0,∞) {f(x)+f(-x)} dx に変換して IntegrateImproper で評価します。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateImproperInfinite(F&& f, T tolerance, unsigned levels = 12);

// 7点 Gauss / 15点 Kronrod の埋め込み公式で有限区間を評価します。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateGaussKronrod(F&& f, T a, T b, T tolerance);

// 大域適応 Gauss-Kronrod 積分です。
// 推定誤差が最大の部分区間を繰り返し2分割し、推定誤差の総和が許容値以下になれば収束とします。
// 節点が端点を含まないため、端点の可積分特異点（例: 1/√x）にも適用できますが、収束は遅くなります。
// 部分区間は固定長配列（最大 AdaptiveGaussKronrodMaxSubintervals 個）で保持し、動的確保はしません。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> IntegrateAdaptiveGaussKronrod(F&& f, T a, T b, T tolerance, std::size_t maxSubintervals = 128);

// IntegrateAdaptiveGaussKronrod が保持できる部分区間数の上限です。
inline constexpr std::size_t AdaptiveGaussKronrodMaxSubintervals = 256;
}
#include "Raven/Math/Calculus/Quadrature.inl"
