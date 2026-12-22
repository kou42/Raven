#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<OptimalFIRResult<T>> DesignEquirippleFIR(double sampleRate, std::size_t taps,
                                                      std::span<const EquirippleBand> bands, std::size_t maxIterations)
{
    if (std::isfinite(sampleRate) == false || sampleRate <= 0 || taps < 3 || taps > 257 || taps % 2 == 0 ||
        bands.size() < 2 || bands.size() > 3 || maxIterations == 0 || maxIterations > 64)
    {
        return {};
    }
    struct Point
    {
        double m_Angle;
        double m_Desired;
        double m_Weight;
        bool m_Start;
        bool m_End;
    };
    std::vector<Point> grid;
    double last = -1;
    for (const auto& band : bands)
    {
        if (std::isfinite(band.m_Low) == false || std::isfinite(band.m_High) == false || band.m_Low <= last ||
            band.m_Low < 0 || band.m_High <= band.m_Low || band.m_High > sampleRate / 2 ||
            std::isfinite(band.m_Weight) == false || band.m_Weight <= 0 || (band.m_Desired != 0 && band.m_Desired != 1))
        {
            return {};
        }
        last = band.m_High;
        const auto count = std::max<std::size_t>(
            2, static_cast<std::size_t>(std::ceil(64 * taps * (band.m_High - band.m_Low) / sampleRate)));
        for (std::size_t j = 0; j <= count; ++j)
        {
            const double f = band.m_Low + (band.m_High - band.m_Low) * j / count;
            grid.push_back({2 * std::numbers::pi * f / sampleRate, band.m_Desired, band.m_Weight, j == 0, j == count});
        }
    }
    const auto r = taps / 2;
    const auto n = r + 2;
    std::vector<std::size_t> extrema(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        extrema[i] = i * (grid.size() - 1) / (n - 1);
    }
    std::vector<double> nodes(n), weights(n), values(n), logs(n), errors(grid.size());
    OptimalFIRResult<T> result;
    for (std::size_t iteration = 0; iteration < maxIterations; ++iteration)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            nodes[i] = std::cos(grid[extrema[i]].m_Angle);
        }
        double maxLog = -std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; ++i)
        {
            double logWeight = 0;
            for (std::size_t j = 0; j < n; ++j)
            {
                if (i != j)
                {
                    logWeight -= std::log(std::abs(nodes[i] - nodes[j]));
                }
            }
            logs[i] = logWeight;
            maxLog = std::max(maxLog, logWeight);
        }
        double numerator = 0;
        double denominator = 0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& point = grid[extrema[i]];
            const double sign = i % 2 == 0 ? 1. : -1.;
            weights[i] = sign * std::exp(logs[i] - maxLog);
            numerator += weights[i] * point.m_Desired;
            denominator += weights[i] * sign / point.m_Weight;
        }
        const double delta = numerator / denominator;
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& point = grid[extrema[i]];
            values[i] = point.m_Desired - (i % 2 == 0 ? 1. : -1.) * delta / point.m_Weight;
        }
        const auto evaluate = [&](double angle)
        {
            const double x = std::cos(angle);
            double num = 0;
            double den = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                const double distance = x - nodes[i];
                if (std::abs(distance) < 1e-15)
                {
                    return values[i];
                }
                const double term = weights[i] / distance;
                num += term * values[i];
                den += term;
            }
            return num / den;
        };
        result.m_Iterations = iteration + 1;
        result.m_PeakError = 0;
        result.m_PassDeviation = 0;
        result.m_StopDeviation = 0;
        for (std::size_t i = 0; i < grid.size(); ++i)
        {
            const auto& p = grid[i];
            const double e = evaluate(p.m_Angle) - p.m_Desired;
            errors[i] = e * p.m_Weight;
            result.m_PeakError = std::max(result.m_PeakError, std::abs(errors[i]));
            auto& peak = p.m_Desired == 1 ? result.m_PassDeviation : result.m_StopDeviation;
            peak = std::max(peak, std::abs(e));
        }
        std::vector<std::size_t> candidates;
        for (std::size_t i = 0; i < grid.size(); ++i)
        {
            const double e = errors[i];
            const auto isMoreExtreme = [e](double other) { return e >= 0 ? e >= other : e <= other; };
            const bool isPeak =
                (grid[i].m_Start || isMoreExtreme(errors[i - 1])) && (grid[i].m_End || isMoreExtreme(errors[i + 1]));
            if (isPeak == false)
            {
                continue;
            }
            if (candidates.empty() == false && std::signbit(errors[candidates.back()]) == std::signbit(e))
            {
                if (std::abs(e) > std::abs(errors[candidates.back()]))
                {
                    candidates.back() = i;
                }
            }
            else
            {
                candidates.push_back(i);
            }
        }
        while (candidates.size() > n)
        {
            if (candidates.size() == n + 1)
            {
                if (std::abs(errors[candidates.front()]) < std::abs(errors[candidates.back()]))
                {
                    candidates.erase(candidates.begin());
                }
                else
                {
                    candidates.pop_back();
                }
                continue;
            }
            auto weakest = std::min_element(candidates.begin(), candidates.end(),
                                            [&](auto a, auto b) { return std::abs(errors[a]) < std::abs(errors[b]); });
            if (weakest == candidates.begin() || weakest + 1 == candidates.end())
            {
                candidates.erase(weakest);
            }
            else
            {
                const auto neighbor =
                    std::abs(errors[*(weakest - 1)]) < std::abs(errors[*(weakest + 1)]) ? weakest - 1 : weakest + 1;
                candidates.erase(std::min(weakest, neighbor), std::max(weakest, neighbor) + 1);
            }
        }
        result.m_Extrema = candidates.size();
        if (candidates.size() != n)
        {
            return {SignalStatus::NumericalFailure, std::move(result)};
        }
        double minimum = std::numeric_limits<double>::infinity();
        for (auto i : candidates)
        {
            minimum = std::min(minimum, std::abs(errors[i]));
        }
        result.m_AlternationSpread = (result.m_PeakError - minimum) / std::max(result.m_PeakError, 1e-30);
        if (result.m_AlternationSpread <= 1e-3)
        {
            // cos 系の直交サンプルから Type-I の対称 tap を復元する。
            result.m_Coefficients.m_Taps.assign(taps, T(0));
            result.m_Coefficients.m_GroupDelaySamples = r;
            const auto samples = r + 1;
            std::vector<double> response(samples);
            for (std::size_t i = 0; i < samples; ++i)
            {
                response[i] = evaluate(std::numbers::pi * (i + .5) / samples);
            }
            for (std::size_t j = 0; j <= r; ++j)
            {
                double coefficient = 0;
                for (std::size_t i = 0; i < samples; ++i)
                {
                    coefficient += response[i] * std::cos(std::numbers::pi * (i + .5) * j / samples) / samples;
                }
                result.m_Coefficients.m_Taps[r - j] = result.m_Coefficients.m_Taps[r + j] = static_cast<T>(coefficient);
            }
            if (detail::IsFinite<T>(result.m_Coefficients.m_Taps) == false)
            {
                return {SignalStatus::NumericalFailure, std::move(result)};
            }
            return {SignalStatus::Success, std::move(result)};
        }
        extrema = std::move(candidates);
    }
    return {SignalStatus::NumericalFailure, std::move(result)};
}
} // namespace Raven::math::signal
