#pragma once
namespace Raven::math
{
template<class R, std::floating_point T, std::size_t N>
NonlinearLeastSquaresResult<T, N> SolveNonlinearLeastSquares(R&& residual, const DenseVector<T, N>& x, T jacobianStep, T tolerance, std::size_t limit)
{
    constexpr std::size_t M = JacobianRowCount<R, T, N>;
    if (jacobianStep <= 0 || std::isfinite(jacobianStep) == false)
    {
        NonlinearLeastSquaresResult<T, N> result;
        result.m_Value = x;
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    // 数値 Jacobian のための評価回数を数え、結果の評価回数に加算します。
    std::size_t jacobianEvaluations = 0;
    auto jacobian = [&residual, &jacobianEvaluations, jacobianStep](const DenseVector<T, N>& point)
    {
        jacobianEvaluations += 2 * N;
        return DenseMatrixRect<T, M, N>(Jacobian(residual, point, jacobianStep));
    };
    NonlinearLeastSquaresResult<T, N> result = LevenbergMarquardt(residual, jacobian, x, tolerance, limit);
    result.m_Evaluations += jacobianEvaluations;
    return result;
}
}
