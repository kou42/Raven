#pragma once
namespace Raven::math
{
template<class F, std::floating_point T>
T IntegrateGaussLegendre(F&& f, T a, T b, unsigned n)
{
    if ((n != 2 && n != 3 && n != 5 && n != 8 && n != 16) || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    const T mid = std::midpoint(a, b);
    // (b-a)/2 は a と b が逆符号の巨大値で溢れるため、個別に半分にしてから差を取ります。
    const T half = b / 2 - a / 2;
    T sum = 0;
    for (unsigned i = 0; i < n; ++i)
    {
        // Legendre 多項式 P_n の i 番目の根の初期近似です。
        T x = std::cos(std::acos(T(-1)) * (T(i) + T(0.75)) / (T(n) + T(0.5)));
        T derivative = 0;
        bool converged = false;
        for (unsigned j = 0; j < 64; ++j)
        {
            T p = 1;
            T q = x;
            for (unsigned k = 2; k <= n; ++k)
            {
                const T next = ((2 * T(k) - 1) * x * q - (T(k) - 1) * p) / T(k);
                p = q;
                q = next;
            }
            derivative = T(n) * (p - x * q) / (1 - x * x);
            const T step = q / derivative;
            if (std::abs(step) <= 4 * std::numeric_limits<T>::epsilon())
            {
                converged = true;
                break;
            }
            x -= step;
        }
        if (converged == false)
        {
            return std::numeric_limits<T>::quiet_NaN();
        }
        sum += 2 * f(mid + half * x) / ((1 - x * x) * derivative * derivative);
    }
    return half * sum;
}

namespace detail
{
// 局所適応 Simpson の未処理区間です。端点と中点の関数値を保持し、再評価を避けます。
template<std::floating_point T> struct AdaptiveSimpsonSegment
{
    T m_A = 0;
    T m_B = 0;
    T m_Fa = 0;
    T m_Fm = 0;
    T m_Fb = 0;
    T m_Whole = 0;
    T m_Tolerance = 0;
    unsigned m_Depth = 0;
};

// 局所適応 Simpson の最大分割深さです。区間幅は最大で 2^-50 倍まで縮みます。
inline constexpr unsigned AdaptiveSimpsonMaxDepth = 50;

// 端点と中点の値から単一区間の Simpson 則を評価します。
template<std::floating_point T>
T SimpsonPanel(T a, T b, T fa, T fm, T fb)
{
    return (b - a) / 6 * (fa + 4 * fm + fb);
}

// 大域適応 Gauss-Kronrod の部分区間です。
template<std::floating_point T> struct GaussKronrodSegment
{
    T m_A = 0;
    T m_B = 0;
    T m_Value = 0;
    T m_Error = 0;
};
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateAdaptiveSimpson(F&& f, T a, T b, T tolerance, std::size_t maxEvaluations)
{
    QuadratureResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false || std::isfinite(a) == false || std::isfinite(b) == false || maxEvaluations < 3)
    {
        return result;
    }
    if (a == b)
    {
        result.m_Error = 0;
        result.m_Converged = true;
        return result;
    }
    const T m = std::midpoint(a, b);
    const T fa = f(a);
    const T fm = f(m);
    const T fb = f(b);
    result.m_Evaluations = 3;
    // 深さ優先で左区間から処理するため、同時に保持する区間は最大深さ+1個で足ります。
    std::array<detail::AdaptiveSimpsonSegment<T>, detail::AdaptiveSimpsonMaxDepth + 2> stack{};
    std::size_t count = 0;
    stack[count] = {a, b, fa, fm, fb, detail::SimpsonPanel(a, b, fa, fm, fb), tolerance, 0};
    ++count;
    T value = 0;
    T error = 0;
    bool isConverged = true;
    while (count > 0)
    {
        --count;
        const detail::AdaptiveSimpsonSegment<T> segment = stack[count];
        if (result.m_Evaluations + 2 > maxEvaluations)
        {
            // 評価上限に達した区間は分割せずに現在の近似値を採用し、非収束として報告します。
            value += segment.m_Whole;
            isConverged = false;
            continue;
        }
        const T mid = std::midpoint(segment.m_A, segment.m_B);
        const T leftMid = std::midpoint(segment.m_A, mid);
        const T rightMid = std::midpoint(mid, segment.m_B);
        const T fLeft = f(leftMid);
        const T fRight = f(rightMid);
        result.m_Evaluations += 2;
        const T left = detail::SimpsonPanel(segment.m_A, mid, segment.m_Fa, fLeft, segment.m_Fm);
        const T right = detail::SimpsonPanel(mid, segment.m_B, segment.m_Fm, fRight, segment.m_Fb);
        const T delta = left + right - segment.m_Whole;
        if (std::isfinite(delta) == false)
        {
            // 非有限値（特異点など）を含む区間は以降の分割でも改善しないため打ち切ります。
            value += left + right;
            error = std::numeric_limits<T>::infinity();
            isConverged = false;
            continue;
        }
        // 2分割 Simpson の誤差は |delta|/15 で推定できます（f が4階連続微分可能な場合）。
        const bool isAccurate = std::abs(delta) <= 15 * segment.m_Tolerance;
        // 中点が端点と一致するほど区間が縮んだ場合は、浮動小数点の分解能の限界として打ち切ります。
        const bool isTooNarrow = leftMid == segment.m_A || rightMid == segment.m_B || mid == segment.m_A || mid == segment.m_B;
        if (isAccurate == true || isTooNarrow == true || segment.m_Depth >= detail::AdaptiveSimpsonMaxDepth)
        {
            value += left + right + delta / 15;
            error += std::abs(delta) / 15;
            if (isAccurate == false)
            {
                isConverged = false;
            }
            continue;
        }
        const T childTolerance = segment.m_Tolerance / 2;
        const unsigned childDepth = segment.m_Depth + 1;
        stack[count] = {mid, segment.m_B, segment.m_Fm, fRight, segment.m_Fb, right, childTolerance, childDepth};
        ++count;
        stack[count] = {segment.m_A, mid, segment.m_Fa, fLeft, segment.m_Fm, left, childTolerance, childDepth};
        ++count;
    }
    result.m_Value = value;
    result.m_Error = error;
    result.m_Converged = isConverged && std::isfinite(value) && error <= tolerance;
    return result;
}

template<class F, std::floating_point T>
T IntegrateDouble(F&& f, T a, T b, T c, T d, std::size_t n)
{
    return IntegrateMidpoint([&](T x) { return IntegrateMidpoint([&](T y) { return f(x, y); }, c, d, n); }, a, b, n);
}

template<class F, std::floating_point T>
T IntegrateTriple(F&& f, T a, T b, T c, T d, T e, T g, std::size_t n)
{
    return IntegrateMidpoint([&](T x) { return IntegrateDouble([&](T y, T z) { return f(x, y, z); }, c, d, e, g, n); }, a, b, n);
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateRomberg(F&& f, T a, T b, T tolerance, unsigned levels)
{
    QuadratureResult<T> result;
    if (levels == 0 || levels > 20 || tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    // row[j] は現在の段の j 回外挿値です。前段の値は old に退避しながら上書きします。
    T row[20]{};
    row[0] = (b - a) * (f(a) + f(b)) / 2;
    result.m_Value = row[0];
    result.m_Evaluations = 2;
    for (unsigned i = 1; i < levels; ++i)
    {
        const std::size_t n = std::size_t(1) << i;
        const T h = (b - a) / T(n);
        T sum = 0;
        for (std::size_t j = 1; j < n; j += 2)
        {
            sum += f(a + T(j) * h);
        }
        T old = row[0];
        row[0] = row[0] / 2 + h * sum;
        T factor = 4;
        for (unsigned j = 1; j <= i; ++j)
        {
            const T next = row[j];
            row[j] = row[j - 1] + (row[j - 1] - old) / (factor - 1);
            old = next;
            factor *= 4;
        }
        const T error = std::abs(row[i] - result.m_Value);
        result = {row[i], error, result.m_Evaluations + n / 2, std::isfinite(error) && error <= tolerance};
        if (result.m_Converged || std::isfinite(row[i]) == false)
        {
            break;
        }
    }
    return result;
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateImproper(F&& f, T a, T tolerance, unsigned levels)
{
    QuadratureResult<T> result;
    if (levels == 0 || levels > 16 || tolerance <= 0 || std::isfinite(tolerance) == false || std::isfinite(a) == false)
    {
        return result;
    }
    // x = a + t/(1-t) により [0,1) へ写像します。dx = dt/(1-t)² です。
    const auto transformed = [&](T t)
    {
        const T u = 1 - t;
        return f(a + t / u) / u / u;
    };
    for (unsigned i = 0; i < levels; ++i)
    {
        const unsigned n = 1u << i;
        T value = 0;
        for (unsigned j = 0; j < n; ++j)
        {
            value += IntegrateGaussLegendre(transformed, T(j) / T(n), T(j + 1) / T(n), 8);
        }
        const T error = i == 0 ? std::numeric_limits<T>::infinity() : std::abs(value - result.m_Value);
        result = {value, error, result.m_Evaluations + 8 * n, std::isfinite(error) && error <= tolerance};
        if (result.m_Converged || std::isfinite(value) == false)
        {
            break;
        }
    }
    return result;
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateImproperInfinite(F&& f, T tolerance, unsigned levels)
{
    const auto folded = [&](T x)
    {
        return f(x) + f(-x);
    };
    QuadratureResult<T> result = IntegrateImproper(folded, T(0), tolerance, levels);
    // folded は1回の呼び出しで f を2回評価します。
    result.m_Evaluations *= 2;
    return result;
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateGaussKronrod(F&& f, T a, T b, T tolerance)
{
    constexpr long double nodes[] = {0.991455371120812639206854697526329L, 0.949107912342758524526189684047851L, 0.864864423359769072789712788640926L, 0.741531185599394439863864773280788L, 0.586087235467691130294144838258730L, 0.405845151377397166906606412076961L, 0.207784955007898467600689403773245L};
    constexpr long double weights[] = {0.022935322010529224963732008058970L, 0.063092092629978553290700663189204L, 0.104790010322250183839876322541518L, 0.140653259715525918745189590510238L, 0.169004726639267902826583426598550L, 0.190350578064785409913256402421014L, 0.204432940075298892414161999234649L};
    constexpr long double gauss[] = {0.129484966168869693270611432679082L, 0.279705391489276667901467771423780L, 0.381830050505118944950369775488975L};
    if (std::isfinite(a) == false || std::isfinite(b) == false || tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return {};
    }
    const T mid = std::midpoint(a, b);
    const T half = b / 2 - a / 2;
    const T center = f(mid);
    T k = center * T(0.209482141084727828012999174891714L);
    T g = center * T(0.417959183673469387755102040816327L);
    for (unsigned i = 0; i < 7; ++i)
    {
        const T offset = half * T(nodes[i]);
        const T pair = f(mid - offset) + f(mid + offset);
        k += T(weights[i]) * pair;
        // Kronrod 節点の奇数番目が Gauss 7点公式の節点を兼ねます。
        if (i % 2 == 1)
        {
            g += T(gauss[i / 2]) * pair;
        }
    }
    const T value = half * k;
    const T error = std::abs(half * (k - g));
    return {value, error, 15, std::isfinite(value) && std::isfinite(error) && error <= tolerance};
}

template<class F, std::floating_point T>
QuadratureResult<T> IntegrateAdaptiveGaussKronrod(F&& f, T a, T b, T tolerance, std::size_t maxSubintervals)
{
    QuadratureResult<T> result;
    if (std::isfinite(a) == false || std::isfinite(b) == false || tolerance <= 0 || std::isfinite(tolerance) == false
        || maxSubintervals == 0 || maxSubintervals > AdaptiveGaussKronrodMaxSubintervals)
    {
        return result;
    }
    std::array<detail::GaussKronrodSegment<T>, AdaptiveGaussKronrodMaxSubintervals> segments{};
    std::size_t count = 0;
    // 各部分区間には全体の許容値をそのまま渡し、収束判定は総和で行います。
    const QuadratureResult<T> first = IntegrateGaussKronrod(f, a, b, tolerance);
    segments[count] = {a, b, first.m_Value, first.m_Error};
    ++count;
    result.m_Evaluations = first.m_Evaluations;
    while (true)
    {
        T value = 0;
        T error = 0;
        std::size_t worst = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            value += segments[i].m_Value;
            error += segments[i].m_Error;
            if (segments[i].m_Error > segments[worst].m_Error)
            {
                worst = i;
            }
        }
        result.m_Value = value;
        result.m_Error = error;
        result.m_Converged = std::isfinite(value) && std::isfinite(error) && error <= tolerance;
        if (result.m_Converged == true || std::isfinite(value) == false || count >= maxSubintervals)
        {
            break;
        }
        const detail::GaussKronrodSegment<T> target = segments[worst];
        const T mid = std::midpoint(target.m_A, target.m_B);
        if (mid == target.m_A || mid == target.m_B)
        {
            // 浮動小数点で区間をこれ以上分割できないため、非収束として終了します。
            break;
        }
        const QuadratureResult<T> left = IntegrateGaussKronrod(f, target.m_A, mid, tolerance);
        const QuadratureResult<T> right = IntegrateGaussKronrod(f, mid, target.m_B, tolerance);
        result.m_Evaluations += left.m_Evaluations + right.m_Evaluations;
        segments[worst] = {target.m_A, mid, left.m_Value, left.m_Error};
        segments[count] = {mid, target.m_B, right.m_Value, right.m_Error};
        ++count;
    }
    return result;
}
}
