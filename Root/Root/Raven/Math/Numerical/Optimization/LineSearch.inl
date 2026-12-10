#pragma once
namespace Raven::math
{
template<class F, std::floating_point T, std::size_t N>
LineSearchResult<T, N> ArmijoLineSearch(F&& f, const DenseVector<T, N>& x, T value, const DenseVector<T, N>& gradient, const DenseVector<T, N>& direction, T initialStep, T sufficientDecrease, T shrink, std::size_t limit)
{
    LineSearchResult<T, N> result;
    const T slope = DenseDot(gradient, direction);
    const bool isValid = std::isfinite(value) == true && std::isfinite(slope) == true && slope < 0
        && initialStep > 0 && std::isfinite(initialStep) == true
        && sufficientDecrease > 0 && sufficientDecrease < 1 && shrink > 0 && shrink < 1;
    if (isValid == false)
    {
        return result;
    }
    T step = initialStep;
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T candidate = f(detail::AddScaled(x, step, direction));
        ++result.m_FunctionEvaluations;
        result.m_Step = step;
        result.m_Value = candidate;
        // 非有限値は「減少しなかった」とみなして刻みを縮めます（定義域外へ出た場合の退避）。
        if (std::isfinite(candidate) == true && candidate <= value + sufficientDecrease * step * slope)
        {
            result.m_Succeeded = true;
            return result;
        }
        step *= shrink;
    }
    return result;
}

template<class F, class G, std::floating_point T, std::size_t N>
LineSearchResult<T, N> WolfeLineSearch(F&& f, G&& gradientFunction, const DenseVector<T, N>& x, T value, const DenseVector<T, N>& gradient, const DenseVector<T, N>& direction, T initialStep, T sufficientDecrease, T curvature, std::size_t limit)
{
    LineSearchResult<T, N> result;
    const T slope = DenseDot(gradient, direction);
    const bool isValid = std::isfinite(value) == true && std::isfinite(slope) == true && slope < 0
        && initialStep > 0 && std::isfinite(initialStep) == true
        && sufficientDecrease > 0 && sufficientDecrease < curvature && curvature < 1;
    if (isValid == false)
    {
        return result;
    }
    // 刻み α での f と方向微分 φ'(α) = ∇f(x+αd)ᵀd を評価します。
    struct Sample
    {
        T m_Step;
        T m_Value;
        T m_Slope;
        DenseVector<T, N> m_Gradient;
    };
    auto evaluate = [&](T step)
    {
        Sample sample{};
        sample.m_Step = step;
        const DenseVector<T, N> point = detail::AddScaled(x, step, direction);
        sample.m_Value = f(point);
        ++result.m_FunctionEvaluations;
        if (std::isfinite(sample.m_Value) == true)
        {
            sample.m_Gradient = gradientFunction(point);
            ++result.m_GradientEvaluations;
            sample.m_Slope = DenseDot(sample.m_Gradient, direction);
        }
        else
        {
            sample.m_Slope = std::numeric_limits<T>::quiet_NaN();
        }
        return sample;
    };
    auto accept = [&](const Sample& sample)
    {
        result.m_Step = sample.m_Step;
        result.m_Value = sample.m_Value;
        result.m_Gradient = sample.m_Gradient;
        result.m_Succeeded = true;
        return result;
    };
    auto isSufficient = [&](const Sample& sample)
    {
        return std::isfinite(sample.m_Value) == true && sample.m_Value <= value + sufficientDecrease * sample.m_Step * slope;
    };
    // zoom: low は Armijo を満たす刻みのうち f が最小のもの、high は low との間に条件を満たす刻みを含むもう一端です。
    // 補間ではなく二分法で縮めます。収束は線形ですが、補間点が区間端に張り付く数値的な失敗がありません。
    auto zoom = [&](Sample low, Sample high, std::size_t remaining)
    {
        for (std::size_t i = 0; i < remaining; ++i)
        {
            const Sample middle = evaluate(T(0.5) * (low.m_Step + high.m_Step));
            if (isSufficient(middle) == false || middle.m_Value >= low.m_Value)
            {
                high = middle;
                continue;
            }
            if (std::abs(middle.m_Slope) <= -curvature * slope)
            {
                return accept(middle);
            }
            if (middle.m_Slope * (high.m_Step - low.m_Step) >= 0)
            {
                high = low;
            }
            low = middle;
        }
        result.m_Step = low.m_Step;
        result.m_Value = low.m_Value;
        result.m_Gradient = low.m_Gradient;
        return result;
    };
    Sample previous{};
    previous.m_Step = 0;
    previous.m_Value = value;
    previous.m_Slope = slope;
    previous.m_Gradient = gradient;
    T step = initialStep;
    for (std::size_t i = 0; i < limit; ++i)
    {
        const Sample current = evaluate(step);
        if (isSufficient(current) == false || (i > 0 && current.m_Value >= previous.m_Value))
        {
            return zoom(previous, current, limit - i);
        }
        if (std::abs(current.m_Slope) <= -curvature * slope)
        {
            return accept(current);
        }
        if (current.m_Slope >= 0)
        {
            return zoom(current, previous, limit - i);
        }
        previous = current;
        // 条件を満たす区間に届くまで刻みを2倍に広げます。
        step *= 2;
        if (std::isfinite(step) == false)
        {
            break;
        }
    }
    result.m_Step = previous.m_Step;
    result.m_Value = previous.m_Value;
    result.m_Gradient = previous.m_Gradient;
    return result;
}
}
