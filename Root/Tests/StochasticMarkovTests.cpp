#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/MarkovChain.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
int main()
{
    T::TestContext test;
    const auto chain = S::MarkovChain<double, 2>::Prepare({{{.8, .2}, {.3, .7}}});
    test.Check(chain.has_value(), "prepare");
    if (chain == std::nullopt)
    {
        return test.Finish("StochasticMarkovTests");
    }
    const auto stationary = chain->Stationary();
    test.Check(stationary.m_Status == S::StochasticStatus::Success && stationary.m_Value.m_Period == 1 &&
                   T::Near(stationary.m_Value.m_Distribution[0], .6),
               "stationary");
    M::DenseVector<double, 2> state{1, 0};
    for (int i = 0; i < 5; ++i)
    {
        state = chain->Advance(state).m_Value;
    }
    test.Check(T::Near(state[0], .6125), "five transitions");
    M::Pcg32 rng(20261222, 622);
    for (std::size_t start = 0; start < 2; ++start)
    {
        double count = 0;
        for (int i = 0; i < 65536; ++i)
        {
            count += chain->Sample(rng, start).m_Value == 0;
        }
        const double expected = start == 0 ? .8 : .3;
        test.Check(std::abs(count / 65536 - expected) <= 6 * std::sqrt(expected * (1 - expected) / 65536),
                   "transition sample");
    }
    M::Pcg32 paths(20261222, 623);
    double count = 0;
    for (int i = 0; i < 65536; ++i)
    {
        std::size_t value = 0;
        for (int step = 0; step < 32; ++step)
        {
            value = chain->Sample(paths, value).m_Value;
        }
        count += value == 0;
    }
    std::cout << "Markov terminal p=" << count / 65536 << " stationary=" << stationary.m_Value.m_Distribution[0]
              << '\n';
    test.Check(std::abs(count / 65536 - .6) <= 6 * std::sqrt(.24 / 65536), "terminal");
    const auto cycle = S::MarkovChain<double, 2>::Prepare({{{0, 1}, {1, 0}}});
    test.Check(cycle && cycle->Stationary().m_Value.m_Period == 2 && cycle->Step(0, 0).m_Value == 1, "periodic");
    const auto reducible = S::MarkovChain<double, 2>::Prepare({{{1, 0}, {0, 1}}});
    test.Check(reducible && reducible->Stationary().m_Status != S::StochasticStatus::Success, "reducible");
    const auto absorbing = S::MarkovChain<double, 2>::Prepare({{{.5, .5}, {0, 1}}});
    test.Check(absorbing && absorbing->Step(1, 0).m_Value == 1, "absorbing");
    const auto three = S::MarkovChain<double, 3>::Prepare({{{.5, .5, 0}, {0, .5, .5}, {.5, 0, .5}}});
    test.Check(three && three->Stationary().m_Value.m_Period == 1 &&
                   T::Near(three->Stationary().m_Value.m_Distribution[1], 1. / 3),
               "three-state stationary");
    test.Check(S::MarkovChain<double, 2>::Prepare({{{.8, .3}, {0, 1}}}) == std::nullopt, "invalid row");
    return test.Finish("StochasticMarkovTests");
}
