#pragma once
namespace Raven::math
{
namespace detail
{
// 黄金分割比 2 - φ = (3 - √5)/2 です。区間の短い側の比率として使います。
template<std::floating_point T>
inline constexpr T GoldenSectionRatio = T(0.38196601125010515179541316563436);

template<std::floating_point T>
bool IsValidScalarInterval(T a, T b, T tolerance)
{
    return std::isfinite(a) == true && std::isfinite(b) == true && std::isfinite(tolerance) == true && tolerance > 0;
}
}

template<class F, std::floating_point T>
ScalarMinimumResult<T> GoldenSectionMinimize(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    ScalarMinimumResult<T> result;
    if (detail::IsValidScalarInterval(a, b, tolerance) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    if (a > b)
    {
        std::swap(a, b);
    }
    constexpr T Ratio = detail::GoldenSectionRatio<T>;
    // c < d の2つの内点を保ち、f の小さい側へ区間を縮めます。残る内点は次の区間の黄金分割点と一致するため再利用できます。
    T c = a + Ratio * (b - a);
    T d = b - Ratio * (b - a);
    T fc = f(c);
    T fd = f(d);
    result.m_Evaluations = 2;
    while (b - a > tolerance)
    {
        if (result.m_Iterations >= limit)
        {
            break;
        }
        if (fc <= fd)
        {
            b = d;
            d = c;
            fd = fc;
            c = a + Ratio * (b - a);
            fc = f(c);
        }
        else
        {
            a = c;
            c = d;
            fc = fd;
            d = b - Ratio * (b - a);
            fd = f(d);
        }
        ++result.m_Evaluations;
        ++result.m_Iterations;
    }
    if (fc <= fd)
    {
        result.m_Position = c;
        result.m_Value = fc;
    }
    else
    {
        result.m_Position = d;
        result.m_Value = fd;
    }
    if (std::isfinite(result.m_Value) == false)
    {
        result.m_Status = IterativeStatus::NonFinite;
        return result;
    }
    result.m_Status = (b - a <= tolerance) ? IterativeStatus::Converged : IterativeStatus::MaxIterations;
    return result;
}

template<class F, std::floating_point T>
ScalarMinimumResult<T> BrentMinimize(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    ScalarMinimumResult<T> result;
    if (detail::IsValidScalarInterval(a, b, tolerance) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    if (a > b)
    {
        std::swap(a, b);
    }
    constexpr T Ratio = detail::GoldenSectionRatio<T>;
    const T sqrtEpsilon = std::sqrt(std::numeric_limits<T>::epsilon());
    // x: これまでの最小点、w: 2番目に良い点、v: w の直前の値。放物線は (x, w, v) の3点で当てはめます。
    T x = a + Ratio * (b - a);
    T w = x;
    T v = x;
    T fx = f(x);
    T fw = fx;
    T fv = fx;
    result.m_Evaluations = 1;
    // d: 今回の移動量、e: 前々回の移動量。放物線ステップが |e|/2 より小さくなることを要求して振動を防ぎます。
    T d = 0;
    T e = 0;
    while (true)
    {
        const T middle = T(0.5) * (a + b);
        const T tolerance1 = sqrtEpsilon * std::abs(x) + tolerance / T(3);
        const T tolerance2 = T(2) * tolerance1;
        if (std::abs(x - middle) <= tolerance2 - T(0.5) * (b - a))
        {
            result.m_Status = IterativeStatus::Converged;
            break;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            break;
        }
        bool useGolden = true;
        if (std::abs(e) > tolerance1)
        {
            // (x, w, v) を通る放物線の頂点への移動量 p/q を求めます。
            const T r = (x - w) * (fx - fv);
            T q = (x - v) * (fx - fw);
            T p = (x - v) * q - (x - w) * r;
            q = T(2) * (q - r);
            if (q > 0)
            {
                p = -p;
            }
            q = std::abs(q);
            const T previousE = e;
            e = d;
            const bool isAcceptable = std::abs(p) < std::abs(T(0.5) * q * previousE) && p > q * (a - x) && p < q * (b - x);
            if (isAcceptable == true)
            {
                d = p / q;
                const T u = x + d;
                // 区間端に近すぎる評価点は丸め誤差で区間を縮められないため、中点側へ tol₁ だけずらします。
                if (u - a < tolerance2 || b - u < tolerance2)
                {
                    d = (middle >= x) ? tolerance1 : -tolerance1;
                }
                useGolden = false;
            }
        }
        if (useGolden == true)
        {
            e = (x >= middle) ? a - x : b - x;
            d = Ratio * e;
        }
        // 同じ点の再評価を避けるため、移動量は最低でも tol₁ とします。
        const T u = (std::abs(d) >= tolerance1) ? x + d : x + ((d >= 0) ? tolerance1 : -tolerance1);
        const T fu = f(u);
        ++result.m_Evaluations;
        ++result.m_Iterations;
        if (fu <= fx)
        {
            if (u >= x)
            {
                a = x;
            }
            else
            {
                b = x;
            }
            v = w;
            fv = fw;
            w = x;
            fw = fx;
            x = u;
            fx = fu;
        }
        else
        {
            if (u < x)
            {
                a = u;
            }
            else
            {
                b = u;
            }
            if (fu <= fw || w == x)
            {
                v = w;
                fv = fw;
                w = u;
                fw = fu;
            }
            else if (fu <= fv || v == x || v == w)
            {
                v = u;
                fv = fu;
            }
        }
    }
    result.m_Position = x;
    result.m_Value = fx;
    if (std::isfinite(fx) == false)
    {
        result.m_Status = IterativeStatus::NonFinite;
    }
    return result;
}
}
