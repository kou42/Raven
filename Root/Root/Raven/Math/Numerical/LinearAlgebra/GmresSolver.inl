#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void GmresWorkspace<T>::Reserve(std::size_t size, std::size_t restart)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Size = size;
    m_Restart = restart;
    m_LastBasisCount = 0;
    m_Basis.resize((restart + 1) * size);
    m_Hessenberg.resize((restart + 1) * restart);
    m_Cosines.resize(restart);
    m_Sines.resize(restart);
    m_Rhs.resize(restart + 1);
    m_Coefficients.resize(restart);
    m_Residual.resize(size);
    m_Conditioned.resize(size);
}

template<std::floating_point T>
std::size_t GmresWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Basis.capacity() + m_Hessenberg.capacity() + m_Cosines.capacity() + m_Sines.capacity() +
        m_Rhs.capacity() + m_Coefficients.capacity() + m_Residual.capacity() + m_Conditioned.capacity();
    return count * sizeof(T);
}

template<std::floating_point T>
std::size_t GmresWorkspace<T>::GetLastBasisCount() const
{
    return m_LastBasisCount;
}

template<std::floating_point T>
std::span<const T> GmresWorkspace<T>::GetBasisVector(std::size_t index) const
{
    if (index >= m_LastBasisCount)
    {
        return {};
    }
    return std::span<const T>(m_Basis).subspan(index * m_Size, m_Size);
}

namespace detail
{
template<std::floating_point T>
T GmresDot(std::span<const T> left, std::span<const T> right)
{
    T sum{};
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum = std::fma(left[i], right[i], sum);
    }
    return sum;
}

template<std::floating_point T>
struct GmresAccess
{
    // happy breakdown の判定倍率です。直交化後のノルムが直交化前の ε × この値以下なら、
    // A·M⁻¹·v_j は既存の Krylov 空間に含まれる（丸め誤差の範囲で）とみなします。
    // 誤判定しても解を更新して真残差を測り、未収束なら restart するため、収束判定は緩みません。
    static constexpr T HappyBreakdownFactor = T(16);

    // 直交化でノルムがこの比率未満に減った場合だけ MGS をもう 1 回行います（「二回で十分」の基準 1/√2）。
    static T ReorthogonalizationRatio()
    {
        return T(1) / std::sqrt(T(2));
    }

    template<MatrixFreeOperator<T> TOperator, class TPreconditioner>
    static MatrixFreeResult<T> Solve(
        const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        const TPreconditioner& preconditioner, GmresWorkspace<T>& workspace, const GmresOptions<T>& options)
    {
        MatrixFreeResult<T> result;
        const std::size_t size = op.GetSize();
        const std::less<const T*> isBefore;
        if (rhs.size() != size || solution.size() != size || detail::IsValidIterativeOptions(options.m_Base) == false ||
            options.m_Restart == 0 || detail::MatrixFreeFinite(rhs) == false || detail::MatrixFreeFinite<T>(solution) == false ||
            (size > 0 && isBefore(rhs.data(), solution.data() + size) &&
                isBefore(solution.data(), rhs.data() + size)))
        {
            return result;
        }
        const T rhsNorm = detail::MatrixFreeNorm(rhs);
        if (std::isfinite(rhsNorm) == false)
        {
            return result;
        }
        const T scale = rhsNorm == T{} ? T{1} : rhsNorm;
        // Krylov 次元は n を超えても厳密解に達した後は増えないため、基底の確保を n + 1 本までに抑えます。
        const std::size_t restart = std::max<std::size_t>(1, std::min(options.m_Restart, size));
        workspace.Reserve(size, restart);
        const std::size_t rows = restart + 1;
        auto basis = [&](std::size_t index)
        {
            return std::span<T>(workspace.m_Basis).subspan(index * size, size);
        };
        auto hessenberg = [&](std::size_t row, std::size_t column) -> T&
        {
            return workspace.m_Hessenberg[row + column * rows];
        };
        std::span<T> residual(workspace.m_Residual);
        std::span<T> conditioned(workspace.m_Conditioned);

        // 真残差 r = b - A·x を residual に計算します。A·x を一旦 residual に書いてから差し引きます。
        const auto measureResidual = [&]()
        {
            if (op.Apply(std::span<const T>(solution), residual) == false || detail::MatrixFreeFinite<T>(residual) == false)
            {
                result.m_Status = MatrixFreeStatus::OperatorFailure;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            for (std::size_t i = 0; i < size; ++i)
            {
                residual[i] = rhs[i] - residual[i];
            }
            if (detail::MatrixFreeFinite<T>(residual) == false)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            result.m_RelativeResidual = detail::MatrixFreeNorm<T>(residual) / scale;
            return true;
        };
        // Breakdown・前処理失敗の後も、最後の有限な反復値の真残差を報告します（既存 MatrixFree PCG と同じ扱い）。
        const auto finishWithFailure = [&](MatrixFreeStatus status)
        {
            if (measureResidual() == false)
            {
                return result;
            }
            result.m_Status = result.m_RelativeResidual <= options.m_Base.m_Tolerance ? MatrixFreeStatus::Converged : status;
            return result;
        };

        while (true)
        {
            // 各 cycle の開始時に真残差を直接計算します。前 cycle の推定値との差はここで吸収されます。
            if (measureResidual() == false)
            {
                return result;
            }
            if (result.m_RelativeResidual <= options.m_Base.m_Tolerance)
            {
                result.m_Status = MatrixFreeStatus::Converged;
                return result;
            }
            if (result.m_Iterations >= options.m_Base.m_MaxIterations)
            {
                result.m_Status = MatrixFreeStatus::IterationLimit;
                return result;
            }
            const T beta = detail::MatrixFreeNorm<T>(residual);
            {
                const std::span<T> first = basis(0);
                for (std::size_t i = 0; i < size; ++i)
                {
                    first[i] = residual[i] / beta;
                }
            }
            std::ranges::fill(workspace.m_Rhs, T{});
            workspace.m_Rhs[0] = beta;
            workspace.m_LastBasisCount = 1;

            std::size_t dimension = 0;
            while (dimension < restart && result.m_Iterations < options.m_Base.m_MaxIterations)
            {
                const std::size_t j = dimension;
                if (preconditioner(std::span<const T>(basis(j)), conditioned) == false ||
                    detail::MatrixFreeFinite<T>(conditioned) == false)
                {
                    return finishWithFailure(MatrixFreeStatus::PreconditionerFailure);
                }
                const std::span<T> next = basis(j + 1);
                if (op.Apply(std::span<const T>(conditioned), next) == false || detail::MatrixFreeFinite<T>(next) == false)
                {
                    result.m_Status = MatrixFreeStatus::OperatorFailure;
                    result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                    return result;
                }
                const T preNorm = detail::MatrixFreeNorm<T>(next);
                // Modified Gram-Schmidt。直交化前のノルムに比べて大きく減った場合は、消し残しが目立つため 1 回だけ再直交化します。
                for (std::size_t i = 0; i <= j; ++i)
                {
                    const std::span<const T> vector = basis(i);
                    const T coefficient = GmresDot<T>(next, vector);
                    hessenberg(i, j) = coefficient;
                    for (std::size_t k = 0; k < size; ++k)
                    {
                        next[k] = std::fma(-coefficient, vector[k], next[k]);
                    }
                }
                T postNorm = detail::MatrixFreeNorm<T>(next);
                if (postNorm < preNorm * ReorthogonalizationRatio())
                {
                    for (std::size_t i = 0; i <= j; ++i)
                    {
                        const std::span<const T> vector = basis(i);
                        const T correction = GmresDot<T>(next, vector);
                        hessenberg(i, j) += correction;
                        for (std::size_t k = 0; k < size; ++k)
                        {
                            next[k] = std::fma(-correction, vector[k], next[k]);
                        }
                    }
                    postNorm = detail::MatrixFreeNorm<T>(next);
                }
                ++result.m_Iterations;
                if (std::isfinite(postNorm) == false || std::isfinite(preNorm) == false)
                {
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
                const bool isHappy = postNorm <= preNorm * std::numeric_limits<T>::epsilon() * HappyBreakdownFactor;
                hessenberg(j + 1, j) = isHappy ? T{} : postNorm;

                // 既存の Givens 回転を新しい列に適用し、新しい回転で h_{j+1,j} を消します。
                for (std::size_t i = 0; i < j; ++i)
                {
                    const T upper = hessenberg(i, j);
                    const T lower = hessenberg(i + 1, j);
                    hessenberg(i, j) = workspace.m_Cosines[i] * upper + workspace.m_Sines[i] * lower;
                    hessenberg(i + 1, j) = -workspace.m_Sines[i] * upper + workspace.m_Cosines[i] * lower;
                }
                const T diagonal = hessenberg(j, j);
                const T subdiagonal = hessenberg(j + 1, j);
                const T radius = std::hypot(diagonal, subdiagonal);
                if (std::isfinite(radius) == false || radius == T{})
                {
                    // A·M⁻¹ が Krylov 空間上で特異（例: 特異な A、または M⁻¹ が零ベクトルを返す）です。
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
                workspace.m_Cosines[j] = diagonal / radius;
                workspace.m_Sines[j] = subdiagonal / radius;
                hessenberg(j, j) = radius;
                hessenberg(j + 1, j) = T{};
                workspace.m_Rhs[j + 1] = -workspace.m_Sines[j] * workspace.m_Rhs[j];
                workspace.m_Rhs[j] = workspace.m_Cosines[j] * workspace.m_Rhs[j];
                dimension = j + 1;
                if (isHappy == true)
                {
                    break;
                }
                const std::span<T> normalized = basis(j + 1);
                for (std::size_t k = 0; k < size; ++k)
                {
                    normalized[k] /= postNorm;
                }
                workspace.m_LastBasisCount = j + 2;
                // |g_{j+1}| は前処理なし残差 ‖b - A·x‖ の推定値です（右前処理のため）。収束の最終判定は cycle 先頭の真残差で行います。
                if (std::abs(workspace.m_Rhs[j + 1]) / scale <= options.m_Base.m_Tolerance)
                {
                    break;
                }
            }

            // 上三角系 R·y = g を後退代入で解きます。
            for (std::size_t row = dimension; row-- > 0;)
            {
                T sum = workspace.m_Rhs[row];
                for (std::size_t column = row + 1; column < dimension; ++column)
                {
                    sum = std::fma(-hessenberg(row, column), workspace.m_Coefficients[column], sum);
                }
                workspace.m_Coefficients[row] = sum / hessenberg(row, row);
            }
            if (detail::MatrixFreeFinite<T>(std::span<const T>(workspace.m_Coefficients).first(dimension)) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            // x ← x + M⁻¹·(V·y)。M⁻¹ が線形なので、基底ごとではなく線形結合に 1 回だけ掛けます。
            std::ranges::fill(residual, T{});
            for (std::size_t column = 0; column < dimension; ++column)
            {
                const std::span<const T> vector = basis(column);
                const T coefficient = workspace.m_Coefficients[column];
                for (std::size_t k = 0; k < size; ++k)
                {
                    residual[k] = std::fma(coefficient, vector[k], residual[k]);
                }
            }
            if (preconditioner(std::span<const T>(residual), conditioned) == false ||
                detail::MatrixFreeFinite<T>(conditioned) == false)
            {
                return finishWithFailure(MatrixFreeStatus::PreconditionerFailure);
            }
            // 更新後の値が非有限なら solution を書き換えず、最後の有限な反復値を残します。
            for (std::size_t k = 0; k < size; ++k)
            {
                conditioned[k] = solution[k] + conditioned[k];
            }
            if (detail::MatrixFreeFinite<T>(conditioned) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            std::ranges::copy(conditioned, solution.begin());
        }
    }
};
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
MatrixFreeResult<T> SolveMatrixFreeGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options)
{
    return detail::GmresAccess<T>::Solve(op, rhs, solution,
        [](std::span<const T> input, std::span<T> output)
        {
            std::ranges::copy(input, output.begin());
            return true;
        }, workspace, options);
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
MatrixFreeResult<T> SolveMatrixFreePreconditionedGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options)
{
    return detail::GmresAccess<T>::Solve(op, rhs, solution, preconditioner, workspace, options);
}
}
