#pragma once
namespace Raven::math
{
template<std::floating_point T>
std::optional<T> SolveLinear(T a, T b)
{
    if (a == 0 || std::isfinite(a) == false || std::isfinite(b) == false || std::isfinite(-b / a) == false)
    {
        return std::nullopt;
    }
    return -b / a;
}
template<std::floating_point T>
std::optional<std::array<T, 2>> SolveQuadratic(T a, T b, T c)
{
    const T scale = std::max({std::abs(a), std::abs(b), std::abs(c)});
    if (a == 0 || scale == 0 || std::isfinite(scale) == false)
    {
        return std::nullopt;
    }
    a /= scale;
    b /= scale;
    c /= scale;
    const T d = std::fma(b, b, -4 * a * c);
    if (d < 0 || std::isfinite(d) == false || a == 0)
    {
        return std::nullopt;
    }
    const T q = -(b + std::copysign(std::sqrt(d), b)) / 2;
    const T x = q == 0 ? -b / (2 * a) : q / a;
    const T y = q == 0 ? x : c / q;
    if (std::isfinite(x) == false || std::isfinite(y) == false)
    {
        return std::nullopt;
    }
    return std::array<T, 2>{std::min(x, y), std::max(x, y)};
}
template<class F, std::floating_point T>
RootResult<T> Bisection(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (a > b || tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    T fa = f(a);
    const T fb = f(b);
    if (std::isfinite(fa) == false || std::isfinite(fb) == false)
    {
        return result;
    }
    if (fa == 0 || fb == 0)
    {
        return {fa == 0 ? a : b, 0, 0, true};
    }
    if (std::signbit(fa) == std::signbit(fb))
    {
        return result;
    }
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T x = std::midpoint(a, b);
        const T fx = f(x);
        if (std::isfinite(fx) == false)
        {
            break;
        }
        result = {x, std::abs(fx), i + 1, std::abs(fx) <= tolerance || b - a <= tolerance};
        if (result.m_Converged || x == a || x == b)
        {
            break;
        }
        if (std::signbit(fx) == std::signbit(fa))
        {
            a = x;
            fa = fx;
        }
        else
        {
            b = x;
        }
    }
    return result;
}
template<class F, class D, std::floating_point T>
RootResult<T> NewtonRaphson(F&& f, D&& df, T x, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T y = f(x);
        if (std::isfinite(y) == false)
        {
            break;
        }
        result = {x, std::abs(y), i + 1, std::abs(y) <= tolerance};
        if (result.m_Converged)
        {
            break;
        }
        const T d = df(x);
        if (d == 0 || std::isfinite(d) == false)
        {
            break;
        }
        const T next = x - y / d;
        if (next == x || std::isfinite(next) == false)
        {
            break;
        }
        x = next;
    }
    return result;
}

template<class F, std::floating_point T>
RootResult<T> SecantMethod(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    T fa = f(a);
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T fb = f(b);
        if (std::isfinite(fa) == false || std::isfinite(fb) == false)
        {
            break;
        }
        result = {b, std::abs(fb), i + 1, std::abs(fb) <= tolerance};
        if (result.m_Converged || fb == fa)
        {
            break;
        }
        const T next = b - fb / (fb - fa) * (b - a);
        if (std::isfinite(next) == false || next == b)
        {
            break;
        }
        a = b;
        fa = fb;
        b = next;
    }
    return result;
}
template<class F, std::floating_point T>
RootResult<T> RegulaFalsi(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (a > b || tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    T fa = f(a);
    T fb = f(b);
    if (std::isfinite(fa) == false || std::isfinite(fb) == false)
    {
        return result;
    }
    if (fa == 0 || fb == 0)
    {
        return {fa == 0 ? a : b, 0, 0, true};
    }
    if (std::signbit(fa) == std::signbit(fb))
    {
        return result;
    }
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T scale = std::max(std::abs(fa), std::abs(fb));
        const T u = std::abs(fa) / scale;
        const T v = std::abs(fb) / scale;
        const T x = std::lerp(a, b, u / (u + v));
        const T fx = f(x);
        if (std::isfinite(fx) == false)
        {
            break;
        }
        result = {x, std::abs(fx), i + 1, std::abs(fx) <= tolerance};
        if (result.m_Converged || x == a || x == b)
        {
            break;
        }
        if (std::signbit(fx) == std::signbit(fa))
        {
            a = x;
            fa = fx;
        }
        else
        {
            b = x;
            fb = fx;
        }
    }
    return result;
}
template<class F, class D, class DD, std::floating_point T>
RootResult<T> HalleyMethod(F&& f, D&& df, DD&& ddf, T x, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T y = f(x);
        if (std::isfinite(y) == false)
        {
            break;
        }
        result = {x, std::abs(y), i + 1, std::abs(y) <= tolerance};
        if (result.m_Converged)
        {
            break;
        }
        const T d = df(x);
        const T dd = ddf(x);
        if (d == 0 || std::isfinite(d) == false || std::isfinite(dd) == false)
        {
            break;
        }
        const T step = y / d;
        const T denominator = 1 - step * (dd / d) / 2;
        if (denominator == 0 || std::isfinite(denominator) == false)
        {
            break;
        }
        const T next = x - step / denominator;
        if (next == x || std::isfinite(next) == false)
        {
            break;
        }
        x = next;
    }
    return result;
}
template<class F, class D, std::floating_point T>
RootResult<T> SafeguardedNewton(F&& f, D&& df, T a, T b, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (a > b || tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    T fa = f(a);
    const T fb = f(b);
    if (std::isfinite(fa) == false || std::isfinite(fb) == false)
    {
        return result;
    }
    if (fa == 0 || fb == 0)
    {
        return {fa == 0 ? a : b, 0, 0, true};
    }
    if (std::signbit(fa) == std::signbit(fb))
    {
        return result;
    }
    T x = std::midpoint(a, b);
    for (std::size_t i = 0; i < limit; ++i)
    {
        const T y = f(x);
        if (std::isfinite(y) == false)
        {
            break;
        }
        result = {x, std::abs(y), i + 1, std::abs(y) <= tolerance || b - a <= tolerance};
        if (result.m_Converged)
        {
            break;
        }
        if (std::signbit(y) == std::signbit(fa))
        {
            a = x;
            fa = y;
        }
        else
        {
            b = x;
        }
        const T d = df(x);
        const T candidate = d == 0 ? std::numeric_limits<T>::quiet_NaN() : x - y / d;
        const T left = std::lerp(a, b, T(0.1));
        const T right = std::lerp(a, b, T(0.9));
        const T next = std::isfinite(candidate) && candidate > left && candidate < right ? candidate : std::midpoint(a, b);
        if (next == x)
        {
            break;
        }
        x = next;
    }
    return result;
}

namespace detail
{
// モニック多項式（最高次係数1）を Horner 法で評価します。coefficients は高次から順に並べます。
template<std::floating_point T, std::size_t N>
T EvaluateMonic(const std::array<T, N>& coefficients, T x)
{
    T value = 1;
    for (const T coefficient : coefficients)
    {
        value = std::fma(value, x, coefficient);
    }
    return value;
}

// モニック多項式の導関数を評価します。
template<std::floating_point T, std::size_t N>
T EvaluateMonicDerivative(const std::array<T, N>& coefficients, T x)
{
    T value = T(N);
    for (std::size_t i = 0; i + 1 < N; ++i)
    {
        value = std::fma(value, x, T(N - 1 - i) * coefficients[i]);
    }
    return value;
}

// 閉形式で求めた根を元の多項式の Newton 法で補正します。
// 残差が悪化する更新は採用しないため、補正で根が別の根へ移ることはありません。
template<std::floating_point T, std::size_t N>
T PolishMonicRoot(const std::array<T, N>& coefficients, T x)
{
    for (unsigned i = 0; i < 2; ++i)
    {
        const T value = EvaluateMonic(coefficients, x);
        const T derivative = EvaluateMonicDerivative(coefficients, x);
        if (value == 0 || derivative == 0 || std::isfinite(derivative) == false)
        {
            break;
        }
        const T next = x - value / derivative;
        if (std::isfinite(next) == false || std::abs(EvaluateMonic(coefficients, next)) > std::abs(value))
        {
            break;
        }
        x = next;
    }
    return x;
}

// モニック二次式 y²+by+c=0 の実根を out へ追加します。
// 判別式が丸め誤差の範囲で負の場合は重根として扱い、Ferrari 法で重根を取りこぼさないようにします。
template<std::floating_point T, std::size_t N>
void AppendMonicQuadraticRoots(T b, T c, PolynomialRoots<T, N>& out)
{
    T discriminant = std::fma(b, b, -4 * c);
    const T scale = b * b + 4 * std::abs(c);
    if (discriminant < 0 && std::abs(discriminant) <= 64 * std::numeric_limits<T>::epsilon() * scale)
    {
        discriminant = 0;
    }
    if (discriminant < 0 || std::isfinite(discriminant) == false || out.m_Count + 2 > N)
    {
        return;
    }
    const T q = -(b + std::copysign(std::sqrt(discriminant), b)) / 2;
    const T first = q == 0 ? -b / 2 : q;
    const T second = q == 0 ? first : c / q;
    out.m_Roots[out.m_Count] = first;
    ++out.m_Count;
    out.m_Roots[out.m_Count] = second;
    ++out.m_Count;
}
// 有効な根（先頭 m_Count 個）を昇順に並べます。要素数は最大4のため挿入ソートで十分です。
template<std::floating_point T, std::size_t N>
void SortRoots(PolynomialRoots<T, N>& roots)
{
    for (std::size_t i = 1; i < roots.m_Count; ++i)
    {
        const T value = roots.m_Roots[i];
        std::size_t j = i;
        while (j > 0 && roots.m_Roots[j - 1] > value)
        {
            roots.m_Roots[j] = roots.m_Roots[j - 1];
            --j;
        }
        roots.m_Roots[j] = value;
    }
}
}

template<std::floating_point T>
std::optional<PolynomialRoots<T, 3>> SolveCubic(T a, T b, T c, T d)
{
    if (a == 0 || std::isfinite(a) == false || std::isfinite(b) == false || std::isfinite(c) == false || std::isfinite(d) == false)
    {
        return std::nullopt;
    }
    const std::array<T, 3> coefficients{b / a, c / a, d / a};
    for (const T coefficient : coefficients)
    {
        if (std::isfinite(coefficient) == false)
        {
            return std::nullopt;
        }
    }
    const T bb = coefficients[0];
    const T shift = bb / 3;
    // x = t - b/3 で二次の項を消し、t³ + p·t + q = 0 に変換します。
    const T p = coefficients[1] - bb * shift;
    const T q = (2 * bb * bb * bb / 27 - bb * coefficients[1] / 3) + coefficients[2];
    const T halfQ = q / 2;
    const T thirdP = p / 3;
    const T cubeThirdP = thirdP * thirdP * thirdP;
    T discriminant = halfQ * halfQ + cubeThirdP;
    // 重根付近では判別式の符号が丸め誤差で反転するため、相対的に小さい値は0とみなします。
    const T scale = halfQ * halfQ + std::abs(cubeThirdP);
    if (std::abs(discriminant) <= 64 * std::numeric_limits<T>::epsilon() * scale)
    {
        discriminant = 0;
    }
    PolynomialRoots<T, 3> roots;
    if (discriminant > 0)
    {
        // 実根1個。桁落ちを避けるため、絶対値の大きい側の立方根を先に求めます。
        const T u = -std::copysign(std::cbrt(std::abs(halfQ) + std::sqrt(discriminant)), q);
        const T t = u == 0 ? T(0) : u - thirdP / u;
        roots.m_Roots[0] = t - shift;
        roots.m_Count = 1;
    }
    else if (p == 0)
    {
        // p=0 かつ判別式0なら q=0 であり、三重根です。
        roots.m_Roots = {-shift, -shift, -shift};
        roots.m_Count = 3;
    }
    else
    {
        // 実根3個（重根を含む）。三角関数による Viète の解法を用います。
        const T radius = 2 * std::sqrt(-thirdP);
        const T argument = std::clamp(halfQ / thirdP * std::sqrt(-1 / thirdP), T(-1), T(1));
        const T angle = std::acos(argument) / 3;
        const T twoPiOver3 = T(2.0943951023931954923084289221863L);
        for (std::size_t k = 0; k < 3; ++k)
        {
            roots.m_Roots[k] = radius * std::cos(angle - twoPiOver3 * T(k)) - shift;
        }
        roots.m_Count = 3;
    }
    for (std::size_t i = 0; i < roots.m_Count; ++i)
    {
        roots.m_Roots[i] = detail::PolishMonicRoot(coefficients, roots.m_Roots[i]);
        if (std::isfinite(roots.m_Roots[i]) == false)
        {
            return std::nullopt;
        }
    }
    detail::SortRoots(roots);
    return roots;
}

template<std::floating_point T>
std::optional<PolynomialRoots<T, 4>> SolveQuartic(T a, T b, T c, T d, T e)
{
    if (a == 0 || std::isfinite(a) == false || std::isfinite(b) == false || std::isfinite(c) == false
        || std::isfinite(d) == false || std::isfinite(e) == false)
    {
        return std::nullopt;
    }
    const std::array<T, 4> coefficients{b / a, c / a, d / a, e / a};
    for (const T coefficient : coefficients)
    {
        if (std::isfinite(coefficient) == false)
        {
            return std::nullopt;
        }
    }
    const T bb = coefficients[0];
    const T cc = coefficients[1];
    const T dd = coefficients[2];
    const T ee = coefficients[3];
    const T shift = bb / 4;
    const T bb2 = bb * bb;
    // x = y - b/4 で三次の項を消し、y⁴ + p·y² + q·y + r = 0 に変換します。
    const T p = cc - T(3) / 8 * bb2;
    const T q = (dd - bb * cc / 2) + bb2 * bb / 8;
    const T r = ((ee - bb * dd / 4) + bb2 * cc / 16) - T(3) / 256 * bb2 * bb2;
    PolynomialRoots<T, 4> depressed;
    const T qScale = std::abs(dd) + std::abs(bb * cc) / 2 + std::abs(bb2 * bb) / 8;
    if (std::abs(q) <= 16 * std::numeric_limits<T>::epsilon() * qScale)
    {
        // 複二次式 z² + p·z + r = 0（z = y²）として解きます。
        PolynomialRoots<T, 4> squares;
        detail::AppendMonicQuadraticRoots(p, r, squares);
        for (std::size_t i = 0; i < squares.m_Count; ++i)
        {
            T z = squares.m_Roots[i];
            // 丸め誤差で僅かに負になった0は、y=0 の重根として扱います。
            if (z < 0 && std::abs(z) <= 64 * std::numeric_limits<T>::epsilon() * (std::abs(p) + std::sqrt(std::abs(r))))
            {
                z = 0;
            }
            if (z < 0)
            {
                continue;
            }
            const T y = std::sqrt(z);
            depressed.m_Roots[depressed.m_Count] = y;
            ++depressed.m_Count;
            depressed.m_Roots[depressed.m_Count] = -y;
            ++depressed.m_Count;
        }
    }
    else
    {
        // Ferrari の分解式 8m³ + 8p·m² + (2p² - 8r)·m - q² = 0 は q≠0 のとき正の実根を必ず持ちます。
        const std::optional<PolynomialRoots<T, 3>> resolvent = SolveCubic(T(8), 8 * p, 2 * p * p - 8 * r, -q * q);
        if (resolvent.has_value() == false || resolvent->m_Count == 0)
        {
            return std::nullopt;
        }
        const T m = resolvent->m_Roots[resolvent->m_Count - 1];
        if (m <= 0 || std::isfinite(m) == false)
        {
            return std::nullopt;
        }
        // (y² + p/2 + m)² = (s·y - q/(2s))², s = √(2m) により2つの二次式へ分解します。
        const T s = std::sqrt(2 * m);
        const T base = p / 2 + m;
        const T offset = q / (2 * s);
        detail::AppendMonicQuadraticRoots(-s, base + offset, depressed);
        detail::AppendMonicQuadraticRoots(s, base - offset, depressed);
    }
    PolynomialRoots<T, 4> roots;
    for (std::size_t i = 0; i < depressed.m_Count; ++i)
    {
        const T x = detail::PolishMonicRoot(coefficients, depressed.m_Roots[i] - shift);
        if (std::isfinite(x) == false)
        {
            return std::nullopt;
        }
        roots.m_Roots[roots.m_Count] = x;
        ++roots.m_Count;
    }
    detail::SortRoots(roots);
    return roots;
}

template<class F, std::floating_point T>
RootResult<T> BrentMethod(F&& f, T a, T b, T tolerance, std::size_t limit)
{
    RootResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return result;
    }
    T fa = f(a);
    T fb = f(b);
    if (std::isfinite(fa) == false || std::isfinite(fb) == false)
    {
        return result;
    }
    if (fa == 0 || fb == 0)
    {
        return {fa == 0 ? a : b, 0, 0, true};
    }
    if (std::signbit(fa) == std::signbit(fb))
    {
        return result;
    }
    // b: 現在の最良近似、a: 直前の近似、c: b と符号が異なる区間の反対端です。
    T c = b;
    T fc = fb;
    T step = b - a;
    T previousStep = step;
    for (std::size_t i = 0; i < limit; ++i)
    {
        if (std::signbit(fb) == std::signbit(fc))
        {
            c = a;
            fc = fa;
            step = b - a;
            previousStep = step;
        }
        if (std::abs(fc) < std::abs(fb))
        {
            a = b;
            b = c;
            c = a;
            fa = fb;
            fb = fc;
            fc = fa;
        }
        const T bound = 2 * std::numeric_limits<T>::epsilon() * std::abs(b) + tolerance / 2;
        const T halfWidth = (c - b) / 2;
        result = {b, std::abs(fb), i + 1, std::abs(halfWidth) <= bound || fb == 0};
        if (result.m_Converged == true)
        {
            break;
        }
        if (std::abs(previousStep) >= bound && std::abs(fa) > std::abs(fb))
        {
            // 補間候補（a==c なら割線法、そうでなければ逆二次補間）を p/q の形で求めます。
            const T s = fb / fa;
            T p = 0;
            T q = 0;
            if (a == c)
            {
                p = 2 * halfWidth * s;
                q = 1 - s;
            }
            else
            {
                const T qa = fa / fc;
                const T rb = fb / fc;
                p = s * (2 * halfWidth * qa * (qa - rb) - (b - a) * (rb - 1));
                q = (qa - 1) * (rb - 1) * (s - 1);
            }
            if (p > 0)
            {
                q = -q;
            }
            p = std::abs(p);
            const T limit1 = 3 * halfWidth * q - std::abs(bound * q);
            const T limit2 = std::abs(previousStep * q);
            // 候補が区間の内側にあり、前々回の刻みの半分より小さく縮む場合だけ補間を採用します。
            if (2 * p < std::min(limit1, limit2))
            {
                previousStep = step;
                step = p / q;
            }
            else
            {
                step = halfWidth;
                previousStep = step;
            }
        }
        else
        {
            step = halfWidth;
            previousStep = step;
        }
        a = b;
        fa = fb;
        if (std::abs(step) > bound)
        {
            b += step;
        }
        else
        {
            b += std::copysign(bound, halfWidth);
        }
        fb = f(b);
        if (std::isfinite(fb) == false)
        {
            break;
        }
    }
    return result;
}
}
