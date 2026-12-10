#pragma once
namespace Raven::math
{
template<class A, std::floating_point T, std::size_t N>
SecondOrderState<T, N> SemiImplicitEulerStep(A&& acceleration, const SecondOrderState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    SecondOrderState<T, N> next{};
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_Velocity[i] = state.m_Velocity[i] + h * a[i];
        next.m_Position[i] = state.m_Position[i] + h * next.m_Velocity[i];
    }
    return next;
}

template<class A, std::floating_point T, std::size_t N>
SecondOrderState<T, N> VelocityVerletStep(A&& acceleration, const SecondOrderState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    SecondOrderState<T, N> next{};
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_Position[i] = state.m_Position[i] + h * state.m_Velocity[i] + T(0.5) * h * h * a[i];
    }
    const DenseVector<T, N> nextA = acceleration(next.m_Position);
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_Velocity[i] = state.m_Velocity[i] + T(0.5) * h * (a[i] + nextA[i]);
    }
    return next;
}

template<class A, std::floating_point T, std::size_t N>
VerletState<T, N> VerletInitialize(A&& acceleration, const SecondOrderState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    VerletState<T, N> result{};
    result.m_Position = state.m_Position;
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_PreviousPosition[i] = state.m_Position[i] - h * state.m_Velocity[i] + T(0.5) * h * h * a[i];
    }
    return result;
}

template<class A, std::floating_point T, std::size_t N>
VerletState<T, N> VerletStep(A&& acceleration, const VerletState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    VerletState<T, N> next{};
    next.m_PreviousPosition = state.m_Position;
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_Position[i] = T(2) * state.m_Position[i] - state.m_PreviousPosition[i] + h * h * a[i];
    }
    return next;
}

template<class A, std::floating_point T, std::size_t N>
DenseVector<T, N> VerletVelocity(A&& acceleration, const VerletState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    DenseVector<T, N> velocity{};
    for (std::size_t i = 0; i < N; ++i)
    {
        velocity[i] = (state.m_Position[i] - state.m_PreviousPosition[i]) / h + T(0.5) * h * a[i];
    }
    return velocity;
}

template<class A, std::floating_point T, std::size_t N>
LeapfrogState<T, N> LeapfrogInitialize(A&& acceleration, const SecondOrderState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    LeapfrogState<T, N> result{};
    result.m_Position = state.m_Position;
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_HalfStepVelocity[i] = state.m_Velocity[i] + T(0.5) * h * a[i];
    }
    return result;
}

template<class A, std::floating_point T, std::size_t N>
LeapfrogState<T, N> LeapfrogStep(A&& acceleration, const LeapfrogState<T, N>& state, T h)
{
    LeapfrogState<T, N> next{};
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_Position[i] = state.m_Position[i] + h * state.m_HalfStepVelocity[i];
    }
    const DenseVector<T, N> a = acceleration(next.m_Position);
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_HalfStepVelocity[i] = state.m_HalfStepVelocity[i] + h * a[i];
    }
    return next;
}

template<class A, std::floating_point T, std::size_t N>
SecondOrderState<T, N> LeapfrogSynchronize(A&& acceleration, const LeapfrogState<T, N>& state, T h)
{
    const DenseVector<T, N> a = acceleration(state.m_Position);
    SecondOrderState<T, N> result{};
    result.m_Position = state.m_Position;
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Velocity[i] = state.m_HalfStepVelocity[i] - T(0.5) * h * a[i];
    }
    return result;
}
}
