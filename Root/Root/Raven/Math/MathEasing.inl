#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] inline T EaseInSine(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{2} * Square(std::sin(PiV<T> * t / T{4}));
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutSine(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInSine(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutSine(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInSine(T{2} * t) / T{2} : T{0.5} + EaseOutSine(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInQuad(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t * t;
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuad(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInQuad(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuad(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInQuad(T{2} * t) / T{2} : T{0.5} + EaseOutQuad(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInCubic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t * t * t;
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutCubic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInCubic(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutCubic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInCubic(T{2} * t) / T{2} : T{0.5} + EaseOutCubic(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInQuart(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return Square(Square(t));
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuart(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInQuart(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuart(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInQuart(T{2} * t) / T{2} : T{0.5} + EaseOutQuart(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInQuint(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return Square(Square(t)) * t;
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuint(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInQuint(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuint(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInQuint(T{2} * t) / T{2} : T{0.5} + EaseOutQuint(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInExpo(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return std::exp2(T{10} * (t - T{1}));
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutExpo(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInExpo(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutExpo(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInExpo(T{2} * t) / T{2} : T{0.5} + EaseOutExpo(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInCirc(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t * t / (T{1} + std::sqrt(T{1} - t * t));
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutCirc(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInCirc(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutCirc(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInCirc(T{2} * t) / T{2} : T{0.5} + EaseOutCirc(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInBack(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    const T overshoot = static_cast<T>(1.70158L);
    return t * t * ((overshoot + T{1}) * t - overshoot);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutBack(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInBack(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutBack(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInBack(T{2} * t) / T{2} : T{0.5} + EaseOutBack(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInElastic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return -std::exp2(T{10} * (t - T{1})) * std::sin((T{10} * t - static_cast<T>(10.75L)) * TwoPiV<T> / T{3});
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutElastic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseInElastic(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutElastic(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInElastic(T{2} * t) / T{2} : T{0.5} + EaseOutElastic(T{2} * t - T{1}) / T{2};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInBounce(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return T{1} - EaseOutBounce(T{1} - t);
}

template <std::floating_point T>
[[nodiscard]] inline T EaseOutBounce(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    const T scale = static_cast<T>(7.5625L);
    const T divisor = static_cast<T>(2.75L);
    if (t < T{1} / divisor)
    {
        return scale * t * t;
    }
    if (t < T{2} / divisor)
    {
        t -= T{1.5} / divisor;
        return scale * t * t + T{0.75};
    }
    if (t < T{2.5} / divisor)
    {
        t -= T{2.25} / divisor;
        return scale * t * t + T{0.9375};
    }
    t -= T{2.625} / divisor;
    return scale * t * t + T{0.984375};
}

template <std::floating_point T>
[[nodiscard]] inline T EaseInOutBounce(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    if (t == T{0} || t == T{1})
    {
        return t;
    }
    return t < T{0.5} ? EaseInBounce(T{2} * t) / T{2} : T{0.5} + EaseOutBounce(T{2} * t - T{1}) / T{2};
}

} // namespace Raven::math
