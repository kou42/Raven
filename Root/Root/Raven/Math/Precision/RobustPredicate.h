#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 幾何述語の厳密な符号（-1 / 0 / +1）を返します。MathPredicate.h の Orient2D 等（float の Vec2/Vec3、近似）と同じ符号規約で、
// 入力は double です。まず double の行列式と誤差上限（Shewchuk の静的フィルタ）で符号が確定するか判定し、確定しない場合だけ
// 展開（expansion）算術で行列式を厳密に計算します（Shewchuk, "Adaptive Precision Floating-Point Arithmetic and Fast Robust
// Geometric Predicates", Discrete Comput. Geom. 18, 1997 の手法。中間精度の適応段階は省略し、フィルタ → 厳密計算の 2 段階です）。
// 前提: 入力は有限値で、途中の積がオーバーフロー・アンダーフローしないこと（座標の絶対値がおおむね 1e-140 〜 1e70 の範囲）。
// 厳密計算の経路では一時的に std::vector を確保します。

// a, b, c が反時計回りなら +1、時計回りなら -1、同一直線上なら 0 です（(b - a) × (c - a) の符号）。
[[nodiscard]] int Orient2DSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c);

// 列ベクトル b - a, c - a, d - a の行列式の符号です（MathPredicate.h の Orient3D と同じ）。
[[nodiscard]] int Orient3DSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d);

// 反時計回りの三角形 a, b, c の外接円の内側に d があれば +1、外側なら -1、円周上なら 0 です（時計回りの三角形では符号が反転します）。
[[nodiscard]] int InCircleSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d);
}
