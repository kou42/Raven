#pragma once
#include "Raven/Math/Calculus/Gradient.h"
#include "Raven/Math/Calculus/Quadrature.h"
namespace Raven::math
{
// 解析的に与えた場（callable）に対するベクトル解析です。
// スカラー場は DenseVector<T,N> → T、ベクトル場は DenseVector<T,N> → DenseVector<T,N> の callable とします。
// 微分演算子は成分ごとの中心差分 O(h²) です。格子上の場・境界条件付きの演算子は Physics/Numerical/Operators の責務です。
// 勾配は Gradient.h の GradientND / Gradient2D / Gradient3D を使います。

// 曲線上の点です。m_Tangent は位置のパラメータ微分 dr/dt で、単位ベクトルである必要はありません。
template<std::floating_point T, std::size_t N> struct CurvePoint
{
    DenseVector<T, N> m_Position{};
    DenseVector<T, N> m_Tangent{};
};

// 曲面上の点です。m_TangentU = ∂r/∂u、m_TangentV = ∂r/∂v で、面積要素の向きは m_TangentU × m_TangentV です。
template<std::floating_point T> struct SurfacePoint
{
    DenseVector<T, 3> m_Position{};
    DenseVector<T, 3> m_TangentU{};
    DenseVector<T, 3> m_TangentV{};
};

// 発散 ∇·F = Σ ∂F_i/∂x_i です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] T Divergence(F&& field, const DenseVector<T, N>& x, T h);

// 3次元の回転 ∇×F です。右手系 (x,y,z) を前提とし、
// (∂F_z/∂y - ∂F_y/∂z, ∂F_x/∂z - ∂F_z/∂x, ∂F_y/∂x - ∂F_x/∂y) を返します。
template<class F, std::floating_point T>
[[nodiscard]] DenseVector<T, 3> Curl(F&& field, const DenseVector<T, 3>& x, T h);

// スカラー場のラプラシアン ∇²f = Σ ∂²f/∂x_i² です。f の評価回数は 2N+1 回です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] T Laplacian(F&& f, const DenseVector<T, N>& x, T h);

// ベクトル場のラプラシアンを直交座標の成分ごとに求めます（∇²F)_i = ∇²F_i。曲線座標系の補正項は含みません。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> VectorLaplacian(F&& field, const DenseVector<T, N>& x, T h);

// ベクトル場の線積分 ∫ F(r(t))·r'(t) dt を t ∈ [t0,t1] で求めます（仕事・循環の向きはパラメータの増加方向）。
// curve(t) は CurvePoint<T,N> を返す callable です。積分には IntegrateAdaptiveGaussKronrod を使います。
template<class F, class C, std::floating_point T>
[[nodiscard]] auto LineIntegral(F&& field, C&& curve, T t0, T t1, T tolerance, std::size_t maxSubintervals = 128);

// ベクトル場の面積分（流束）∬ F(r(u,v))·(r_u × r_v) du dv を矩形パラメータ領域で求めます。
// 法線の向きは r_u × r_v です。u・v の各方向で IntegrateAdaptiveGaussKronrod を入れ子に適用し、
// 外側の結果が収束かつ内側の全評価が収束した場合に m_Converged を true にします。
// m_Error は外側積分の推定値のみ（内側の誤差は収束判定にだけ使用）、m_Evaluations は surface の評価回数です。
template<class F, class S, std::floating_point T>
[[nodiscard]] QuadratureResult<T> SurfaceIntegral(F&& field, S&& surface, T u0, T u1, T v0, T v1, T tolerance, std::size_t maxSubintervals = 64);

// スカラー場の体積分 ∭ f dV を直方体 [lower,upper] で求めます。入れ子の適応 Gauss-Kronrod で評価します。
// m_Error・m_Converged の意味は SurfaceIntegral と同じで、m_Evaluations は f の評価回数です。
template<class F, std::floating_point T>
[[nodiscard]] QuadratureResult<T> VolumeIntegral(F&& f, const DenseVector<T, 3>& lower, const DenseVector<T, 3>& upper, T tolerance, std::size_t maxSubintervals = 32);
}
#include "Raven/Math/Calculus/VectorCalculus.inl"
