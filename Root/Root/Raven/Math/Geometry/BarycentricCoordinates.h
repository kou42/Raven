#pragma once
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <array>
#include <optional>

// Geometry / Tensor ロードマップ G06: 三角形・四面体の重心座標と線形形状関数です。
//
// 規約:
// - 重心座標 b_i は頂点の順に並び、Σ b_i = 1、p = Σ b_i X_i を満たします（外挿された点では負の成分を持ちます）。
// - 四面体では Dm = [X1 - X0, X2 - X0, X3 - X0]、(b1, b2, b3)ᵀ = Dm⁻¹ (p - X0)、b0 = 1 - (b1 + b2 + b3) です。
// - 線形形状関数 N_i(p) = b_i(p) の勾配は Dm⁻¹ の第 i 行（i = 1, 2, 3）、∇N0 = -(∇N1 + ∇N2 + ∇N3) です。
// - 退化・悪条件の単体（SimplexGeometry.h と同じ相対許容値の判定）と非有限入力では nullopt を返します。
// - m_Location は計算した重心座標の符号から求めた位置で、浮動小数点の丸めを含む近似です。
//   境界上かどうかを厳密に判定する場合は RobustPredicate.h の ClassifyPointInTriangle / ClassifyPointInTetrahedron を使ってください。
namespace Raven::math::geometry
{
// 重心座標と、その符号から求めた単体に対する位置（Inside: 全成分が正、Boundary: 負がなく 0 を含む、Outside: 負を含む）です。
template<std::floating_point T, std::size_t VertexCount>
struct BarycentricCoordinates
{
    std::array<T, VertexCount> m_Weights{};
    SimplexLocation m_Location = SimplexLocation::Outside;
};

// 重心座標の符号から単体に対する位置を返します。
template<std::floating_point T, std::size_t VertexCount>
[[nodiscard]] SimplexLocation ClassifyBarycentric(const std::array<T, VertexCount>& weights);

// 2 次元三角形 a, b, c に対する p の重心座標です。退化三角形は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<BarycentricCoordinates<T, 3>> TriangleBarycentric(const Vector<T, 2>& p, const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 3 次元三角形 a, b, c の平面へ p を正射影した点の重心座標です（p が平面外でも、射影点の座標を返します）。退化三角形は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<BarycentricCoordinates<T, 3>> TriangleBarycentric(const Vector<T, 3>& p, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 四面体 x0..x3 に対する p の重心座標です。退化・悪条件の四面体は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<BarycentricCoordinates<T, 4>> TetrahedronBarycentric(const Vector<T, 3>& p, const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance = DefaultRelativeTolerance<T>());

// 重心座標から点を再構成します（Σ w_i X_i）。
template<std::floating_point T, std::size_t N>
[[nodiscard]] Vector<T, N> InterpolateBarycentric(const std::array<T, 3>& weights, const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c);

template<std::floating_point T, std::size_t N>
[[nodiscard]] Vector<T, N> InterpolateBarycentric(const std::array<T, 4>& weights, const Vector<T, N>& x0, const Vector<T, N>& x1, const Vector<T, N>& x2, const Vector<T, N>& x3);

// 四面体の逆辺行列 Dm⁻¹ です。退化・悪条件の四面体は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> InverseTetrahedronEdgeMatrix(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance = DefaultRelativeTolerance<T>());

// 四面体の線形形状関数 N0..N3 の勾配（定数）です。退化・悪条件の四面体は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<std::array<Vector<T, 3>, 4>> TetrahedronShapeFunctionGradients(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance = DefaultRelativeTolerance<T>());
}
#include "Raven/Math/Geometry/BarycentricCoordinates.inl"
