#pragma once
namespace Raven::math
{
template<class F, std::floating_point T, std::size_t N>
ReverseGradientResult<T, N> ReverseGradient(Tape<T>& tape, F&& f, const DenseVector<T, N>& x)
{
    tape.Clear();
    std::array<Variable<T>, N> input{};
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i] = tape.CreateVariable(x[i]);
    }
    const Variable<T> output = f(input);
    ReverseGradientResult<T, N> result{};
    result.m_NodeCount = tape.GetNodeCount();
    if (tape.Backward(output) == false)
    {
        return result;
    }
    result.m_Value = output.GetValue();
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Gradient[i] = tape.GetGradient(input[i]);
    }
    result.m_IsValid = true;
    return result;
}

template<class F, std::floating_point T, std::size_t N>
ReverseGradientResult<T, N> ReverseGradient(F&& f, const DenseVector<T, N>& x)
{
    Tape<T> tape;
    return ReverseGradient(tape, f, x);
}
}
