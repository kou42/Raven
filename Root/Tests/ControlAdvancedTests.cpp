#include "Raven/Math/Control/DiscreteLQR.h"
#include "Raven/Math/Control/KalmanFilter.h"
#include "Raven/Math/Control/OrientationController.h"
#include "Raven/Math/Control/TrajectoryOptimization.h"
#include "Raven/Math/Control/LinearMPC.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"

#include <iostream>
#include <numbers>

using namespace Raven::math;
using namespace Raven::math::control;

namespace
{
int g_Failures = 0;
void Check(bool condition, const char* pMessage)
{
    if (condition == false)
    {
        ++g_Failures;
        std::cerr << pMessage << '\n';
    }
}
bool Near(double a, double b, double tolerance = 1e-8)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance;
}

DiscreteStateSpace<double, 2, 1, 1> MakeDoubleIntegrator()
{
    ContinuousStateSpace<double, 2, 1, 1> model{};
    model.A[0][1] = 1;
    model.B[1][0] = 1;
    model.C[0][0] = 1;
    const auto result = DiscretizeZOH(model, .1);
    Check(result.has_value(), "ZOH double integrator");
    return result.value_or(DiscreteStateSpace<double, 2, 1, 1>{});
}

void TestStateSpace()
{
    auto model = MakeDoubleIntegrator();
    Check(Near(model.A[0][1], .1) && Near(model.B[0][0], .005) && Near(model.B[1][0], .1), "ZOH exact");
    const auto controllable = Controllability(model);
    const auto observable = Observability(model);
    Check(controllable.has_value() && controllable->Rank == 2 && observable.has_value() && observable->Rank == 2, "rank");
    model.B = {};
    Check(Controllability(model)->Rank == 0, "rank zero");
    model.C = {{{0, 1}}};
    Check(Observability(model)->Rank == 1, "rank one");
    Check(CheckSchurStability(DenseMatrix<double, 2>{{{.8, 2}, {0, .8}}}) == StabilityStatus::Stable, "non-normal stable");
    Check(CheckSchurStability(DenseMatrix<double, 2>{{{1.1, 0}, {0, .5}}}) == StabilityStatus::NotSchurStable, "not stable");
    Check(CheckSchurStability(DenseMatrix<double, 2>{{{1, 0}, {0, .5}}}) == StabilityStatus::Indeterminate, "boundary");
    ContinuousStateSpace<double, 1, 1, 1> decay{{{{-2}}}, {{{1}}}, {{{1}}}, {}};
    const auto discrete = DiscretizeZOH(decay, .1);
    Check(discrete.has_value() && Near(discrete->A[0][0], std::exp(-.2)) && Near(discrete->B[0][0], (1 - std::exp(-.2)) / 2), "decay ZOH");
    Check(DiscretizeZOH(decay, -.1).has_value() == false, "negative step");
    Check(DiscretizeZOH(decay, 0.0)->A[0][0] == 1 && DiscretizeZOH(decay, 0.0)->B[0][0] == 0, "zero step");
    ContinuousStateSpace<double, 2, 1, 1> nonsymmetric{};
    nonsymmetric.A = {{{-1, 10}, {0, -1}}};
    const auto nonnormal = DiscretizeZOH(nonsymmetric, .5);
    Check(nonnormal.has_value() && Near(nonnormal->A[0][1], 5 * std::exp(-.5)), "non-normal exponential");
    nonsymmetric.A = {{{0, -2}, {2, 0}}};
    const auto rotation = DiscretizeZOH(nonsymmetric, .1);
    Check(rotation.has_value() && Near(rotation->A[0][0], std::cos(.2)) && Near(rotation->A[1][0], std::sin(.2)), "rotation exponential");
    const auto twice = DiscretizeZOH(nonsymmetric, .2);
    Check(twice.has_value() && FrobeniusNorm(Raven::math::control::detail::Subtract(twice->A, DenseMultiply(rotation->A, rotation->A))) < 1e-10, "ZOH subdivision");
    auto overflow = decay;
    overflow.A[0][0] = 10000;
    Check(DiscretizeZOH(overflow, 1.0).has_value() == false, "ZOH overflow");
    double previous = 0;
    for (int steps : {10, 20, 40})
    {
        const auto step = DiscretizeEuler(decay, 1.0 / steps);
        const double error = std::abs(std::pow(step->A[0][0], steps) - std::exp(-2.0));
        Check(previous == 0 || (previous / error > 1.7 && previous / error < 2.3), "Euler first order");
        previous = error;
    }
}

void TestLQR()
{
    const DenseMatrix<double, 1> one{{{1}}};
    const auto result = InfiniteHorizonLQR(one, one, one, one);
    const double golden = (1 + std::sqrt(5.0)) / 2;
    Check(result.Status == ControlStatus::Success && Near(result.CostMatrix[0][0], golden) && Near(result.Gain[0][0], golden / (1 + golden)), "DARE scalar");
    const auto finite = FiniteHorizonLQR(one, one, one, one, one, 1);
    Check(finite.Status == ControlStatus::Success && Near(finite.Gains[0][0][0], .5), "finite LQR");
    const auto stable = InfiniteHorizonLQR(DenseMatrix<double, 1>{{{.5}}}, DenseMatrix<double, 1>{}, one, one);
    Check(stable.Status == ControlStatus::Success && Near(stable.CostMatrix[0][0], 4.0 / 3), "stable noncontrollable");
    const auto bad = InfiniteHorizonLQR(DenseMatrix<double, 1>{{{1.1}}}, DenseMatrix<double, 1>{}, one, one);
    Check(bad.Status != ControlStatus::Success, "unstabilizable");
    Check(InfiniteHorizonLQR(one, one, one, DenseMatrix<double, 1>{}).Status == ControlStatus::InvalidInput, "singular R");
    Check(InfiniteHorizonLQR(one, one, one, one, 1).Status == ControlStatus::IterationLimit, "LQR iteration limit");
    const auto model = MakeDoubleIntegrator();
    const DenseMatrix<double, 2> q{{{4, 0}, {0, 1}}};
    const auto infinite = InfiniteHorizonLQR(model.A, model.B, q, DenseMatrix<double, 1>{{{.5}}});
    Check(infinite.Status == ControlStatus::Success, "double integrator LQR");
    DenseVector<double, 2> x{1, 0};
    for (int i = 0; i < 200; ++i)
    {
        x = *EvaluateState(model, x, EvaluateLQRFeedback(infinite.Gain, x));
    }
    Check(DenseNorm2(x) <= 1e-5, "LQR closed loop");
    // 凝縮した目的関数を制御入力の各基底に対する状態応答から独立に構成します。
    constexpr std::size_t horizon = 10;
    const DenseMatrix<double, 2> terminal{{{10, 0}, {0, 2}}};
    DenseMatrix<double, horizon> hessian{};
    DenseVector<double, horizon> gradient{};
    std::array<DenseVector<double, 2>, horizon> response{};
    x = {1, 0};
    for (std::size_t k = 0; k <= horizon; ++k)
    {
        const auto& weight = k == horizon ? terminal : q;
        for (std::size_t i = 0; i < horizon; ++i)
        {
            gradient[i] += DenseDot(response[i], DenseMultiply(weight, x));
            for (std::size_t j = 0; j < horizon; ++j)
            {
                hessian[i][j] += DenseDot(response[i], DenseMultiply(weight, response[j]));
            }
        }
        if (k == horizon) { break; }
        x = *EvaluateState(model, x, DenseVector<double, 1>{0});
        for (std::size_t i = 0; i < horizon; ++i) { response[i] = *EvaluateState(model, response[i], DenseVector<double, 1>{i == k ? 1.0 : 0.0}); }
    }
    for (std::size_t i = 0; i < horizon; ++i) { hessian[i][i] += .5; }
    const auto direct = GaussianElimination(hessian, Raven::math::control::detail::Scale(gradient, -1.0));
    const auto finiteReference = FiniteHorizonLQR(model.A, model.B, q, DenseMatrix<double, 1>{{{.5}}}, terminal, horizon);
    Check(direct.has_value() && finiteReference.Status == ControlStatus::Success, "condensed LQR reference");
    if (direct.has_value() && finiteReference.Status == ControlStatus::Success)
    {
        x = {1, 0};
        for (std::size_t k = 0; k < horizon; ++k)
        {
            const auto input = EvaluateLQRFeedback(finiteReference.Gains[k], x);
            Check(Near(input[0], (*direct)[k], 1e-8), "condensed LQR input agreement");
            x = *EvaluateState(model, x, input);
        }
    }
}

void TestKalman()
{
    KalmanModel<double, 1, 1, 1> model{};
    model.Model.A[0][0] = 1;
    model.Model.C[0][0] = 1;
    model.Q[0][0] = .25;
    model.R[0][0] = .5;
    KalmanState<double, 1> state{{0}, {{{1}}}};
    Check(PredictKalman(model, state, {0}) == ControlStatus::Success && Near(state.Covariance[0][0], 1.25), "Kalman predict");
    const auto result = CorrectKalman(model, state, std::optional<DenseVector<double, 1>>{{1}}, {0});
    Check(result.Status == ControlStatus::Success && Near(state.Estimate[0], 5.0 / 7) && Near(state.Covariance[0][0], 5.0 / 14), "Kalman correct");
    const auto previous = state;
    Check(CorrectKalman(model, state, std::optional<DenseVector<double, 1>>{}, {0}).Status == ControlStatus::MissingMeasurement && state.Estimate == previous.Estimate, "Kalman missing");
    const auto invalidState = state;
    model.R[0][0] = 0;
    Check(CorrectKalman(model, state, std::optional<DenseVector<double, 1>>{{1}}, {0}).Status == ControlStatus::InvalidInput && state.Estimate == invalidState.Estimate && state.Covariance == invalidState.Covariance, "Kalman invalid R preserves state");
    KalmanModel<double, 2, 1, 1> noisy{};
    noisy.Model = MakeDoubleIntegrator();
    noisy.Q = {{{1e-4, 0}, {0, 1e-3}}};
    noisy.R = {{{.04}}};
    KalmanState<double, 2> estimated{{0, 0}, DenseIdentity<double, 2>()};
    Pcg32 engine(20261220, 42);
    double positionSquared = 0;
    double rawSquared = 0;
    double velocitySquared = 0;
    int velocitySamples = 0;
    for (int k = 1; k <= 200; ++k)
    {
        const double truth = k * .1;
        const double noise = SampleNormal(engine, 0.0, .2);
        Check(PredictKalman(noisy, estimated, {0}) == ControlStatus::Success, "noisy predict");
        const bool missing = k >= 51 && k <= 60;
        const std::optional<DenseVector<double, 1>> measurement = missing ? std::nullopt : std::optional<DenseVector<double, 1>>{{truth + noise}};
        const auto correction = CorrectKalman(noisy, estimated, measurement, {0});
        Check(correction.Status == (missing ? ControlStatus::MissingMeasurement : ControlStatus::Success), "noisy correct");
        if (missing == false)
        {
            positionSquared += (estimated.Estimate[0] - truth) * (estimated.Estimate[0] - truth);
            rawSquared += noise * noise;
        }
        if (k >= 50)
        {
            velocitySquared += (estimated.Estimate[1] - 1) * (estimated.Estimate[1] - 1);
            ++velocitySamples;
        }
    }
    std::cout << "Kalman position RMSE=" << std::sqrt(positionSquared / 190) << " raw=" << std::sqrt(rawSquared / 190)
        << " velocity RMSE=" << std::sqrt(velocitySquared / velocitySamples) << '\n';
    Check(positionSquared < rawSquared && std::sqrt(velocitySquared / velocitySamples) <= .5, "Kalman RMSE");
}

void TestOrientation()
{
    const auto expected = lie::SO3Exp(Vector<double, 3>{0, 0, std::numbers::pi / 2});
    const OrientationControllerConfig<double> config{2, 0, 100};
    const auto result = EvaluateOrientationPD(config, DQuat::Identity(), *expected, {}, {});
    const auto opposite = EvaluateOrientationPD(config, DQuat::Identity(), *expected * -1.0, {}, {});
    Check(result.Status == ControlStatus::Success && Near(result.AppliedTorqueWorld.z, std::numbers::pi) && Near(opposite.AppliedTorqueWorld.z, result.AppliedTorqueWorld.z), "orientation signs");
    const auto saturated = EvaluateOrientationPD(OrientationControllerConfig<double>{0, 2, 1}, DQuat::Identity(), DQuat::Identity(), {1, 2, 0}, {});
    Check(saturated.IsSaturated && Near(saturated.AppliedTorqueWorld.Length(), 1), "orientation saturation");
    const auto frame = *lie::SO3Exp(Vector<double, 3>{.3, .2, -.1});
    const auto rotated = EvaluateOrientationPD(config, frame, frame * *expected, {}, {});
    Check(rotated.Status == ControlStatus::Success && (rotated.AppliedTorqueWorld - frame.Rotate(result.AppliedTorqueWorld)).Length() < 1e-8, "world equivariance");
    Check(EvaluateOrientationPD(config, DQuat{0, 0, 0, 0}, DQuat::Identity(), {}, {}).Status != ControlStatus::Success, "invalid quaternion");
    for (double angle : {std::numbers::pi - 1e-6, std::numbers::pi, std::numbers::pi + 1e-6})
    {
        const auto target = lie::SO3Exp(Vector<double, 3>{0, angle, 0});
        const auto half = EvaluateOrientationPD(config, DQuat::Identity(), *target, {}, {});
        const auto reconstructed = lie::SO3Exp(half.ErrorWorld);
        Check(half.Status == ControlStatus::Success && half.ErrorWorld.Length() <= std::numbers::pi + 1e-8 &&
            reconstructed.has_value() && Near(std::abs(DQuat::Dot(*reconstructed, *target)), 1), "half turn");
    }
}

struct Pendulum
{
    double Target = 0;
    using X = DenseVector<double, 2>;
    using U = DenseVector<double, 1>;
    bool Step(const X& x, const U& u, X& out) const
    {
        out = {x[0] + .05 * x[1], x[1] + .05 * (-9.81 * std::sin(x[0]) - .1 * x[1] + u[0])};
        return true;
    }
    bool StageCost(const X& x, const U& u, double& value) const
    {
        value = .5 * (10 * (x[0] - Target) * (x[0] - Target) + x[1] * x[1] + .1 * u[0] * u[0]);
        return true;
    }
    bool TerminalCost(const X& x, double& value) const
    {
        value = .5 * (50 * (x[0] - Target) * (x[0] - Target) + 5 * x[1] * x[1]);
        return true;
    }
    bool Derivatives(const X& x, const U& u, TrajectoryDerivatives<double, 2, 1>& d) const
    {
        d.Fx = {{{1, .05}, {-.05 * 9.81 * std::cos(x[0]), .995}}};
        d.Fu = {{{0}, {.05}}};
        d.Lx = {10 * (x[0] - Target), x[1]};
        d.Lu = {.1 * u[0]};
        d.Lxx = {{{10, 0}, {0, 1}}};
        d.Luu = {{{.1}}};
        d.Fxx[1][0][0] = .05 * 9.81 * std::sin(x[0]);
        return true;
    }
    bool TerminalDerivatives(const X& x, X& g, DenseMatrix<double, 2>& h) const
    {
        g = {50 * (x[0] - Target), 5 * x[1]};
        h = {{{50, 0}, {0, 5}}};
        return true;
    }
};

struct LinearTrajectory
{
    DiscreteStateSpace<double, 2, 1, 1> Model = MakeDoubleIntegrator();
    using X = DenseVector<double, 2>;
    using U = DenseVector<double, 1>;
    bool Step(const X& x, const U& u, X& out) const
    {
        out = *EvaluateState(Model, x, u);
        return true;
    }
    bool StageCost(const X& x, const U& u, double& value) const
    {
        value = .5 * (4 * x[0] * x[0] + x[1] * x[1] + .5 * u[0] * u[0]);
        return true;
    }
    bool TerminalCost(const X& x, double& value) const
    {
        value = .5 * (10 * x[0] * x[0] + 2 * x[1] * x[1]);
        return true;
    }
    bool Derivatives(const X& x, const U& u, TrajectoryDerivatives<double, 2, 1>& derivatives) const
    {
        derivatives.Fx = Model.A;
        derivatives.Fu = Model.B;
        derivatives.Lx = {4 * x[0], x[1]};
        derivatives.Lu = {.5 * u[0]};
        derivatives.Lxx = {{{4, 0}, {0, 1}}};
        derivatives.Luu = {{{.5}}};
        return true;
    }
    bool TerminalDerivatives(const X& x, X& g, DenseMatrix<double, 2>& h) const
    {
        g = {10 * x[0], 2 * x[1]};
        h = {{{10, 0}, {0, 2}}};
        return true;
    }
};

template <bool DDP>
void TestTrajectory()
{
    const DenseVector<double, 3> point{.7, -.2, .3};
    const auto accelerationStep = [](const auto& x) { return x[1] + .05 * (-9.81 * Sin(x[0]) - .1 * x[1] + x[2]); };
    const auto jacobian = AutoJacobian([&](const auto& x) { return std::array{x[0] + .05 * x[1], accelerationStep(x)}; }, point);
    const auto hessian = AutoHessian(accelerationStep, point);
    Check(Near(jacobian[1][0], -.05 * 9.81 * std::cos(.7)) && Near(hessian[0][0], .05 * 9.81 * std::sin(.7)), "AD pendulum derivatives");
    const double epsilon = 1e-5;
    const auto f = [](double x) { return -.05 * 9.81 * std::sin(x); };
    const double difference = (f(.7 + epsilon) - f(.7 - epsilon)) / (2 * epsilon);
    Check(Near(jacobian[1][0], difference, 1e-6), "pendulum finite difference");
    const LinearTrajectory linear{};
    const auto lqr = FiniteHorizonLQR(linear.Model.A, linear.Model.B, DenseMatrix<double, 2>{{{4, 0}, {0, 1}}},
        DenseMatrix<double, 1>{{{.5}}}, DenseMatrix<double, 2>{{{10, 0}, {0, 2}}}, 10);
    TrajectoryOptimizationWorkspace<double, 2, 1> linearWorkspace{};
    linearWorkspace.Controls.resize(10);
    constexpr auto method = DDP ? TrajectoryMethod::DDP : TrajectoryMethod::ILQR;
    const auto linearResult = OptimizeTrajectory<method>(linear, DenseVector<double, 2>{1, 0}, linearWorkspace);
    Check(linearResult.Status == ControlStatus::Success && lqr.Status == ControlStatus::Success, "linear trajectory");
    if (lqr.Status == ControlStatus::Success && linearResult.Status == ControlStatus::Success)
    {
        auto state = DenseVector<double, 2>{1, 0};
        for (std::size_t k = 0; k < 10; ++k)
        {
            const auto input = EvaluateLQRFeedback(lqr.Gains[k], state);
            Check(Near(input[0], linearWorkspace.Controls[k][0], 1e-7), "LQR trajectory match");
            state = *EvaluateState(linear.Model, state, input);
        }
    }
    TrajectoryOptimizationWorkspace<double, 2, 1> workspace{};
    workspace.Controls.resize(80);
    const Pendulum model{};
    const auto result = OptimizeTrajectory<method>(model, DenseVector<double, 2>{.5, 0}, workspace);
    Check(result.Status == ControlStatus::Success && result.Cost < 20 && result.GradientNorm <= 1e-6, "pendulum convergence");
    Check(std::abs(workspace.States.back()[0]) < .05 && std::abs(workspace.States.back()[1]) < .1, "pendulum terminal");
    const auto acceptedControls = workspace.Controls;
    Check(OptimizeTrajectory<method>(model, DenseVector<double, 2>{.5, 0}, workspace, 0).Status == ControlStatus::InvalidInput && workspace.Controls == acceptedControls, "trajectory invalid iteration limit preserves controls");
    constexpr std::size_t horizon = 120;
    const double pi = std::numbers::pi;
    std::array<double, horizon + 1> angle{};
    std::array<double, horizon + 1> velocity{};
    for (std::size_t k = 0; k <= horizon; ++k)
    {
        const double s = double(k) / double(horizon);
        angle[k] = pi * (3 * s * s - 2 * s * s * s);
    }
    angle[1] = 0;
    angle[horizon - 1] = pi;
    for (std::size_t k = 0; k < horizon; ++k) { velocity[k] = (angle[k + 1] - angle[k]) / .05; }
    workspace.Controls.resize(horizon);
    for (std::size_t k = 0; k < horizon; ++k)
    {
        workspace.Controls[k][0] = (velocity[k + 1] - velocity[k]) / .05 + 9.81 * std::sin(angle[k]) + .1 * velocity[k];
    }
    const auto swing = OptimizeTrajectory<method>(Pendulum{pi}, DenseVector<double, 2>{0, 0}, workspace);
    std::cout << (DDP ? "DDP" : "iLQR") << " swing cost=" << swing.Cost << " iterations=" << swing.Iterations << " gradient=" << swing.GradientNorm
        << " rollouts=" << swing.RolloutEvaluations << " derivatives=" << swing.DerivativeEvaluations << '\n';
    Check(swing.Status == ControlStatus::Success && swing.Cost < 2456 && std::abs(workspace.States.back()[0] - pi) < .15 && std::abs(workspace.States.back()[1]) < .3, "swing-up");
}

void TestMPC()
{
    LinearMPCProblem<double, 1, 1> scalar{};
    scalar.A = scalar.B = scalar.Q = scalar.R = scalar.TerminalQ = {{{1}}};
    scalar.Lower = {-.5};
    scalar.Upper = {.5};
    LinearMPCWorkspace<double, 1, 1> simple{};
    const auto single = SolveLinearMPC(scalar, DenseVector<double, 1>{2}, simple);
    Check(single.Status == ControlStatus::Success && Near(single.FirstControl[0], -.5), "bounded scalar MPC");
    scalar.Horizon = 3;
    scalar.TerminalQ[0][0] = 2;
    const auto active = SolveLinearMPC(scalar, DenseVector<double, 1>{2}, simple);
    // 下限3個が活性、勾配=(3,1.5,.5) の凸二次問題なのでこの解は大域最小です。
    Check(active.Status == ControlStatus::Success && Near(active.Cost, 4.25) &&
        simple.Controls[0][0] == -.5 && simple.Controls[1][0] == -.5 && simple.Controls[2][0] == -.5, "active-set scalar reference");
    const auto model = MakeDoubleIntegrator();
    LinearMPCProblem<double, 2, 1> problem{};
    problem.A = model.A;
    problem.B = model.B;
    problem.Q = {{{4, 0}, {0, 1}}};
    problem.R = {{{.5}}};
    problem.TerminalQ = {{{10, 0}, {0, 2}}};
    problem.Lower = {-1};
    problem.Upper = {1};
    problem.Horizon = 20;
    auto freeProblem = problem;
    freeProblem.Horizon = 10;
    freeProblem.Lower = {-100};
    freeProblem.Upper = {100};
    LinearMPCWorkspace<double, 2, 1> freeWorkspace{};
    const auto freeResult = SolveLinearMPC(freeProblem, DenseVector<double, 2>{1, 0}, freeWorkspace);
    const auto finite = FiniteHorizonLQR(model.A, model.B, problem.Q, problem.R, problem.TerminalQ, 10);
    Check(freeResult.Status == ControlStatus::Success && finite.Status == ControlStatus::Success &&
        Near(freeResult.FirstControl[0], EvaluateLQRFeedback(finite.Gains.front(), DenseVector<double, 2>{1, 0})[0], 1e-5), "MPC unconstrained LQR match");
    LinearMPCWorkspace<double, 2, 1> workspace{};
    DenseVector<double, 2> x{2, 0};
    std::size_t maxIterations = 0;
    for (int i = 0; i < 200; ++i)
    {
        const auto result = SolveLinearMPC(problem, x, workspace);
        Check(result.Status == ControlStatus::Success && result.IsFeasible && std::abs(result.FirstControl[0]) <= 1 && result.ProjectedGradientNorm <= 1e-6, "MPC solve");
        maxIterations = std::max(maxIterations, result.Iterations);
        x = *EvaluateState(model, x, result.FirstControl);
    }
    std::cout << "MPC terminal=" << x[0] << "," << x[1] << " max iterations=" << maxIterations << '\n';
    Check(std::abs(x[0]) < .05 && std::abs(x[1]) < .05, "MPC terminal");
    problem.Lower = {-.2};
    problem.Upper = {.2};
    problem.Horizon = 10;
    const auto changed = SolveLinearMPC(problem, DenseVector<double, 2>{2, 0}, workspace, 1);
    Check(changed.IsFeasible && std::abs(changed.FirstControl[0]) <= .2 && workspace.Controls.size() == 10, "MPC constraint change and iteration limit");
    const auto previous = workspace.Controls;
    problem.Lower = {1};
    Check(SolveLinearMPC(problem, DenseVector<double, 2>{2, 0}, workspace).Status == ControlStatus::InvalidInput && workspace.Controls == previous, "MPC invalid bounds preserve warm state");
}
}

int main()
{
    TestStateSpace();
    TestLQR();
    TestKalman();
    TestOrientation();
    TestTrajectory<false>();
    TestTrajectory<true>();
    TestMPC();
    std::cout << "Advanced control failures=" << g_Failures << '\n';
    return g_Failures == 0 ? 0 : 1;
}
