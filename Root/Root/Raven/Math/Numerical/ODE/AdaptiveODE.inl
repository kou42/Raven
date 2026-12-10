#pragma once
namespace Raven::math
{
namespace detail
{
// y + h·Σ coefficients[s]·k[s] を返します（係数0の段は飛ばします）。
template<std::floating_point T, std::size_t N, std::size_t Stages>
DenseVector<T, N> RungeKuttaCombine(const DenseVector<T, N>& y, T h, const std::array<T, Stages>& coefficients, const std::array<DenseVector<T, N>, Stages>& k, std::size_t count)
{
    DenseVector<T, N> result = y;
    for (std::size_t s = 0; s < count; ++s)
    {
        if (coefficients[s] == 0)
        {
            continue;
        }
        for (std::size_t i = 0; i < N; ++i)
        {
            result[i] += h * coefficients[s] * k[s][i];
        }
    }
    return result;
}

// Dormand-Prince の段の計算です。firstStage は f(t, y)（FSAL で前ステップから再利用）です。
// 戻り値の k[6] は f(t+h, y⁺) で、受理された場合は次ステップの初段になります。
template<class F, std::floating_point T, std::size_t N>
EmbeddedStepResult<T, N> DormandPrinceStages(F& f, T t, const DenseVector<T, N>& y, T h, const DenseVector<T, N>& firstStage, DenseVector<T, N>& lastStage)
{
    // Dormand & Prince (1980) の係数です。
    constexpr std::array<T, 7> C{T(0), T(1) / T(5), T(3) / T(10), T(4) / T(5), T(8) / T(9), T(1), T(1)};
    constexpr std::array<std::array<T, 7>, 7> A{{
        {},
        {T(1) / T(5)},
        {T(3) / T(40), T(9) / T(40)},
        {T(44) / T(45), T(-56) / T(15), T(32) / T(9)},
        {T(19372) / T(6561), T(-25360) / T(2187), T(64448) / T(6561), T(-212) / T(729)},
        {T(9017) / T(3168), T(-355) / T(33), T(46732) / T(5247), T(49) / T(176), T(-5103) / T(18656)},
        {T(35) / T(384), T(0), T(500) / T(1113), T(125) / T(192), T(-2187) / T(6784), T(11) / T(84)},
    }};
    // 5次解と4次解の重みの差 b₅ - b₄ です。
    constexpr std::array<T, 7> E{T(71) / T(57600), T(0), T(-71) / T(16695), T(71) / T(1920), T(-17253) / T(339200), T(22) / T(525), T(-1) / T(40)};
    std::array<DenseVector<T, N>, 7> k{};
    k[0] = firstStage;
    for (std::size_t s = 1; s < 6; ++s)
    {
        k[s] = f(t + C[s] * h, RungeKuttaCombine(y, h, A[s], k, s));
    }
    EmbeddedStepResult<T, N> result;
    // 5次解の重みは A の最終行と同じです（FSAL の性質）。
    result.m_Value = RungeKuttaCombine(y, h, A[6], k, 6);
    k[6] = f(t + h, result.m_Value);
    lastStage = k[6];
    for (std::size_t i = 0; i < N; ++i)
    {
        T error = 0;
        for (std::size_t s = 0; s < 7; ++s)
        {
            error += E[s] * k[s][i];
        }
        result.m_ErrorEstimate[i] = h * error;
    }
    return result;
}

// 許容誤差で正規化した誤差の RMS ノルムです。非有限なら +∞ を返します。
template<std::floating_point T, std::size_t N>
T AdaptiveErrorNorm(const EmbeddedStepResult<T, N>& step, const DenseVector<T, N>& y, const AdaptiveODESettings<T>& settings)
{
    T sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        const T scale = settings.m_AbsoluteTolerance + settings.m_RelativeTolerance * std::max(std::abs(y[i]), std::abs(step.m_Value[i]));
        const T ratio = step.m_ErrorEstimate[i] / scale;
        sum += ratio * ratio;
    }
    const T norm = std::sqrt(sum / T(N));
    if (std::isfinite(norm) == false || IsFiniteVector(step.m_Value) == false)
    {
        return std::numeric_limits<T>::infinity();
    }
    return norm;
}

// 適応刻み積分の共通ドライバです。
// stepper(t, y, h, evaluations) は EmbeddedStepResult を返し、onAccept() は受理時に呼ばれます（FSAL の段の引き継ぎ用）。
template<class Stepper, class OnAccept, std::floating_point T, std::size_t N>
AdaptiveODEResult<T, N> IntegrateAdaptive(Stepper&& stepper, OnAccept&& onAccept, T t0, const DenseVector<T, N>& y0, T t1, const AdaptiveODESettings<T>& settings, const DenseVector<T, N>& initialSlope)
{
    // 刻みの拡大・縮小率の上下限と安全係数です。誤差推定のばらつきで刻みが振動するのを抑えます。
    constexpr T Safety = T(0.9);
    constexpr T MinFactor = T(0.2);
    constexpr T MaxFactor = T(5);
    // 5次（誤差推定は4次）の埋め込み型 RK なので、局所誤差は h⁵ に比例し、指数は -1/5 です。
    constexpr T Exponent = T(-1) / T(5);
    AdaptiveODEResult<T, N> result;
    result.m_Value = y0;
    result.m_Time = t0;
    result.m_Evaluations = 1;
    const T span = std::abs(t1 - t0);
    if (span == 0)
    {
        result.m_Status = IterativeStatus::Converged;
        return result;
    }
    const T direction = (t1 > t0) ? T(1) : T(-1);
    // 初期刻みの自動推定: h = 0.01·‖y₀‖/‖f₀‖（どちらかが小さすぎる場合は 1e-6）。Hairer, Nørsett & Wanner, II.4 の簡易版です。
    T h = settings.m_InitialStep;
    if (h <= 0)
    {
        DenseVector<T, N> scale{};
        for (std::size_t i = 0; i < N; ++i)
        {
            scale[i] = settings.m_AbsoluteTolerance + settings.m_RelativeTolerance * std::abs(y0[i]);
        }
        T d0 = 0;
        T d1 = 0;
        for (std::size_t i = 0; i < N; ++i)
        {
            d0 += (y0[i] / scale[i]) * (y0[i] / scale[i]);
            d1 += (initialSlope[i] / scale[i]) * (initialSlope[i] / scale[i]);
        }
        d0 = std::sqrt(d0 / T(N));
        d1 = std::sqrt(d1 / T(N));
        h = (d0 < T(1e-5) || d1 < T(1e-5)) ? T(1e-6) : T(0.01) * d0 / d1;
    }
    h = std::min({h, span, settings.m_MaxStep});
    bool wasRejected = false;
    std::size_t attempts = 0;
    while (true)
    {
        const T remaining = std::abs(t1 - result.m_Time);
        if (remaining == 0)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        if (attempts >= settings.m_MaxSteps)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        // 終端を越えないよう最後の刻みを切り詰めます。残りが刻みの 1.01 倍未満なら1ステップで終端まで進めます（極小ステップを防ぐ）。
        const bool isLast = h * T(1.01) >= remaining;
        const T magnitude = isLast == true ? remaining : h;
        const T minStep = std::max(settings.m_MinStep, T(16) * std::numeric_limits<T>::epsilon() * std::abs(result.m_Time));
        if (magnitude < minStep || magnitude == 0 || std::isfinite(magnitude) == false)
        {
            result.m_Status = IterativeStatus::StepSizeUnderflow;
            return result;
        }
        const T signedStep = direction * magnitude;
        ++attempts;
        const EmbeddedStepResult<T, N> step = stepper(result.m_Time, result.m_Value, signedStep, result.m_Evaluations);
        const T error = AdaptiveErrorNorm(step, result.m_Value, settings);
        T factor = MaxFactor;
        if (error > 0)
        {
            factor = std::clamp(Safety * std::pow(error, Exponent), MinFactor, MaxFactor);
        }
        if (std::isfinite(error) == false)
        {
            factor = MinFactor;
        }
        if (error <= T(1))
        {
            result.m_Value = step.m_Value;
            result.m_Time = (isLast == true) ? t1 : result.m_Time + signedStep;
            result.m_LastStep = signedStep;
            ++result.m_AcceptedSteps;
            onAccept();
            if (wasRejected == true)
            {
                factor = std::min(factor, T(1));
            }
            wasRejected = false;
            h = std::min(magnitude * factor, settings.m_MaxStep);
        }
        else
        {
            ++result.m_RejectedSteps;
            wasRejected = true;
            h = magnitude * std::min(factor, T(1));
        }
    }
}
}

template<class F, std::floating_point T, std::size_t N>
EmbeddedStepResult<T, N> RK45Step(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    // Fehlberg (1969) の係数です。
    constexpr std::array<T, 6> C{T(0), T(1) / T(4), T(3) / T(8), T(12) / T(13), T(1), T(1) / T(2)};
    constexpr std::array<std::array<T, 6>, 6> A{{
        {},
        {T(1) / T(4)},
        {T(3) / T(32), T(9) / T(32)},
        {T(1932) / T(2197), T(-7200) / T(2197), T(7296) / T(2197)},
        {T(439) / T(216), T(-8), T(3680) / T(513), T(-845) / T(4104)},
        {T(-8) / T(27), T(2), T(-3544) / T(2565), T(1859) / T(4104), T(-11) / T(40)},
    }};
    constexpr std::array<T, 6> B4{T(25) / T(216), T(0), T(1408) / T(2565), T(2197) / T(4104), T(-1) / T(5), T(0)};
    constexpr std::array<T, 6> B5{T(16) / T(135), T(0), T(6656) / T(12825), T(28561) / T(56430), T(-9) / T(50), T(2) / T(55)};
    std::array<DenseVector<T, N>, 6> k{};
    for (std::size_t s = 0; s < 6; ++s)
    {
        k[s] = f(t + C[s] * h, detail::RungeKuttaCombine(y, h, A[s], k, s));
    }
    EmbeddedStepResult<T, N> result;
    result.m_Value = detail::RungeKuttaCombine(y, h, B4, k, 6);
    for (std::size_t i = 0; i < N; ++i)
    {
        T error = 0;
        for (std::size_t s = 0; s < 6; ++s)
        {
            error += (B5[s] - B4[s]) * k[s][i];
        }
        result.m_ErrorEstimate[i] = h * error;
    }
    return result;
}

template<class F, std::floating_point T, std::size_t N>
EmbeddedStepResult<T, N> DormandPrinceStep(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    DenseVector<T, N> lastStage{};
    return detail::DormandPrinceStages(f, t, y, h, DenseVector<T, N>(f(t, y)), lastStage);
}

template<class F, std::floating_point T, std::size_t N>
AdaptiveODEResult<T, N> IntegrateRK45(F&& f, T t0, const DenseVector<T, N>& y0, T t1, const AdaptiveODESettings<T>& settings)
{
    const DenseVector<T, N> initialSlope = f(t0, y0);
    auto stepper = [&f](T t, const DenseVector<T, N>& y, T h, std::size_t& evaluations)
    {
        evaluations += 6;
        return RK45Step(f, t, y, h);
    };
    auto onAccept = []()
    {
    };
    return detail::IntegrateAdaptive(stepper, onAccept, t0, y0, t1, settings, initialSlope);
}

template<class F, std::floating_point T, std::size_t N>
AdaptiveODEResult<T, N> IntegrateDormandPrince(F&& f, T t0, const DenseVector<T, N>& y0, T t1, const AdaptiveODESettings<T>& settings)
{
    // FSAL: 受理されたステップの最終段 f(t+h, y⁺) を次ステップの初段として再利用します。棄却時は初段を変えません。
    DenseVector<T, N> firstStage = f(t0, y0);
    DenseVector<T, N> pendingStage{};
    auto stepper = [&f, &firstStage, &pendingStage](T t, const DenseVector<T, N>& y, T h, std::size_t& evaluations)
    {
        evaluations += 6;
        return detail::DormandPrinceStages(f, t, y, h, firstStage, pendingStage);
    };
    auto onAccept = [&firstStage, &pendingStage]()
    {
        firstStage = pendingStage;
    };
    return detail::IntegrateAdaptive(stepper, onAccept, t0, y0, t1, settings, firstStage);
}
}
