#pragma once
namespace Raven::math
{
template<class F, std::floating_point T, std::size_t N>
OptimizationResult<T, N> NelderMead(F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& initialStep, T tolerance, std::size_t limit)
{
    constexpr T Reflection = T(1);
    constexpr T Expansion = T(2);
    constexpr T Contraction = T(0.5);
    constexpr T Shrink = T(0.5);
    OptimizationResult<T, N> result;
    result.m_Value = x;
    bool isValid = tolerance >= 0 && std::isfinite(tolerance) == true && detail::IsFiniteVector(x) == true;
    for (T step : initialStep)
    {
        if (step == 0 || std::isfinite(step) == false)
        {
            isValid = false;
        }
    }
    if (isValid == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    std::array<DenseVector<T, N>, N + 1> vertices{};
    std::array<T, N + 1> values{};
    vertices[0] = x;
    for (std::size_t i = 0; i < N; ++i)
    {
        vertices[i + 1] = x;
        vertices[i + 1][i] += initialStep[i];
    }
    for (std::size_t i = 0; i <= N; ++i)
    {
        values[i] = f(vertices[i]);
        ++result.m_FunctionEvaluations;
    }
    // 頂点を関数値の昇順に並べるための添字です。頂点自体は移動させず、添字だけを並べ替えます。
    std::array<std::size_t, N + 1> order{};
    for (std::size_t i = 0; i <= N; ++i)
    {
        order[i] = i;
    }
    auto evaluate = [&](const DenseVector<T, N>& point)
    {
        ++result.m_FunctionEvaluations;
        const T value = f(point);
        // NaN は比較が常に偽になり単体の順序を壊すため、+∞ として扱い最悪点にします。
        return std::isnan(value) == true ? std::numeric_limits<T>::infinity() : value;
    };
    for (T& value : values)
    {
        if (std::isnan(value) == true)
        {
            value = std::numeric_limits<T>::infinity();
        }
    }
    while (true)
    {
        std::sort(order.begin(), order.end(), [&values](std::size_t a, std::size_t b)
            {
                return values[a] < values[b];
            });
        const std::size_t best = order[0];
        const std::size_t worst = order[N];
        const std::size_t secondWorst = order[N - 1];
        T spread = 0;
        for (std::size_t i = 1; i <= N; ++i)
        {
            for (std::size_t j = 0; j < N; ++j)
            {
                spread = std::max(spread, std::abs(vertices[order[i]][j] - vertices[best][j]));
            }
        }
        result.m_Value = vertices[best];
        result.m_Objective = values[best];
        if (values[worst] - values[best] <= tolerance && spread <= tolerance)
        {
            result.m_Status = std::isfinite(values[best]) == true ? IterativeStatus::Converged : IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        ++result.m_Iterations;
        // 最悪点を除いた N 点の重心です。
        DenseVector<T, N> centroid{};
        for (std::size_t i = 0; i < N; ++i)
        {
            const DenseVector<T, N>& vertex = vertices[order[i]];
            for (std::size_t j = 0; j < N; ++j)
            {
                centroid[j] += vertex[j];
            }
        }
        for (T& value : centroid)
        {
            value /= T(N);
        }
        // 重心から最悪点を見た方向 centroid + t·(centroid - worst) 上の点です。
        auto along = [&](T t)
        {
            DenseVector<T, N> point{};
            for (std::size_t j = 0; j < N; ++j)
            {
                point[j] = centroid[j] + t * (centroid[j] - vertices[worst][j]);
            }
            return point;
        };
        const DenseVector<T, N> reflected = along(Reflection);
        const T reflectedValue = evaluate(reflected);
        if (reflectedValue < values[best])
        {
            const DenseVector<T, N> expanded = along(Expansion);
            const T expandedValue = evaluate(expanded);
            if (expandedValue < reflectedValue)
            {
                vertices[worst] = expanded;
                values[worst] = expandedValue;
            }
            else
            {
                vertices[worst] = reflected;
                values[worst] = reflectedValue;
            }
            continue;
        }
        if (reflectedValue < values[secondWorst])
        {
            vertices[worst] = reflected;
            values[worst] = reflectedValue;
            continue;
        }
        // 反射点が良くない場合は収縮します。反射点が最悪点より良ければ外側、そうでなければ内側へ収縮します。
        const bool isOutside = reflectedValue < values[worst];
        const DenseVector<T, N> contracted = along(isOutside == true ? Contraction : -Contraction);
        const T contractedValue = evaluate(contracted);
        const T threshold = isOutside == true ? reflectedValue : values[worst];
        if (contractedValue < threshold)
        {
            vertices[worst] = contracted;
            values[worst] = contractedValue;
            continue;
        }
        // 収縮も失敗した場合は、最良点に向かって単体全体を縮小します。
        for (std::size_t i = 1; i <= N; ++i)
        {
            const std::size_t index = order[i];
            for (std::size_t j = 0; j < N; ++j)
            {
                vertices[index][j] = vertices[best][j] + Shrink * (vertices[index][j] - vertices[best][j]);
            }
            values[index] = evaluate(vertices[index]);
        }
    }
}
}
