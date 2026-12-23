#include "Raven/Math/Control/DiscreteLQR.h"
#include "Raven/Math/Control/KalmanFilter.h"
#include "Raven/Math/Control/OrientationController.h"
#include "Raven/Math/Control/TrajectoryOptimization.h"
#include "Raven/Math/Control/LinearMPC.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"

#include <array>
#include <limits>
#include <iostream>
#include <numbers>

namespace Math = Raven::math;
namespace Control = Raven::math::control;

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

Control::DiscreteStateSpace<double, 2, 1, 1> MakeDoubleIntegrator()
{
    Control::ContinuousStateSpace<double, 2, 1, 1> model{};
    model.A[0][1] = 1;
    model.B[1][0] = 1;
    model.C[0][0] = 1;
    const auto result = Control::DiscretizeZOH(model, .1);
    Check(result.has_value(), "ZOH double integrator");
    return result.value_or(Control::DiscreteStateSpace<double, 2, 1, 1>{});
}

void TestStateSpace()
{
    auto model = MakeDoubleIntegrator();
    Check(Near(model.A[0][1], .1) && Near(model.B[0][0], .005) && Near(model.B[1][0], .1), "ZOH exact");
    const auto controllable = Control::Controllability(model);
    const auto observable = Control::Observability(model);
    Check(controllable.has_value() && controllable->Rank == 2 && observable.has_value() && observable->Rank == 2, "rank");
    model.B = {};
    Check(Control::Controllability(model)->Rank == 0, "rank zero");
    model.C = {{{0, 1}}};
    Check(Control::Observability(model)->Rank == 1, "rank one");
    Check(Control::CheckSchurStability(Math::DenseMatrix<double, 2>{{{.8, 2}, {0, .8}}}) == Control::StabilityStatus::Stable, "non-normal stable");
    Check(Control::CheckSchurStability(Math::DenseMatrix<double, 2>{{{1.1, 0}, {0, .5}}}) == Control::StabilityStatus::NotSchurStable, "not stable");
    Check(Control::CheckSchurStability(Math::DenseMatrix<double, 2>{{{1, 0}, {0, .5}}}) == Control::StabilityStatus::Indeterminate, "boundary");
    Control::ContinuousStateSpace<double, 1, 1, 1> decay{{{{-2}}}, {{{1}}}, {{{1}}}, {}};
    const auto discrete = Control::DiscretizeZOH(decay, .1);
    Check(discrete.has_value() && Near(discrete->A[0][0], std::exp(-.2)) && Near(discrete->B[0][0], (1 - std::exp(-.2)) / 2), "decay ZOH");
    Check(Control::DiscretizeZOH(decay, -.1).has_value() == false, "negative step");
    Check(Control::DiscretizeZOH(decay, 0.0)->A[0][0] == 1 && Control::DiscretizeZOH(decay, 0.0)->B[0][0] == 0, "zero step");
    Control::ContinuousStateSpace<double, 2, 1, 1> nonsymmetric{};
    nonsymmetric.A = {{{-1, 10}, {0, -1}}};
    const auto nonnormal = Control::DiscretizeZOH(nonsymmetric, .5);
    Check(nonnormal.has_value() && Near(nonnormal->A[0][1], 5 * std::exp(-.5)), "non-normal exponential");
    nonsymmetric.A = {{{0, -2}, {2, 0}}};
    const auto rotation = Control::DiscretizeZOH(nonsymmetric, .1);
    Check(rotation.has_value() && Near(rotation->A[0][0], std::cos(.2)) && Near(rotation->A[1][0], std::sin(.2)), "rotation exponential");
    const auto twice = Control::DiscretizeZOH(nonsymmetric, .2);
    Check(twice.has_value() && Math::FrobeniusNorm(Raven::math::control::detail::Subtract(twice->A, Math::DenseMultiply(rotation->A, rotation->A))) < 1e-10, "ZOH subdivision");
    auto overflow = decay;
    overflow.A[0][0] = 10000;
    Check(Control::DiscretizeZOH(overflow, 1.0).has_value() == false, "ZOH overflow");
    double previous = 0;
    for (int steps : {10, 20, 40})
    {
        const auto step = Control::DiscretizeEuler(decay, 1.0 / steps);
        const double error = std::abs(std::pow(step->A[0][0], steps) - std::exp(-2.0));
        Check(previous == 0 || (previous / error > 1.7 && previous / error < 2.3), "Euler first order");
        previous = error;
    }
}

void TestLQR()
{
    const Math::DenseMatrix<double, 1> one{{{1}}};
    const auto result = Control::InfiniteHorizonLQR(one, one, one, one);
    const double golden = (1 + std::sqrt(5.0)) / 2;
    Check(result.Status == Control::ControlStatus::Success && Near(result.CostMatrix[0][0], golden) && Near(result.Gain[0][0], golden / (1 + golden)), "DARE scalar");
    const auto finite = Control::FiniteHorizonLQR(one, one, one, one, one, 1);
    Check(finite.Status == Control::ControlStatus::Success && Near(finite.Gains[0][0][0], .5), "finite LQR");
    const auto stable = Control::InfiniteHorizonLQR(Math::DenseMatrix<double, 1>{{{.5}}}, Math::DenseMatrix<double, 1>{}, one, one);
    Check(stable.Status == Control::ControlStatus::Success && Near(stable.CostMatrix[0][0], 4.0 / 3), "stable noncontrollable");
    const auto bad = Control::InfiniteHorizonLQR(Math::DenseMatrix<double, 1>{{{1.1}}}, Math::DenseMatrix<double, 1>{}, one, one);
    Check(bad.Status != Control::ControlStatus::Success, "unstabilizable");
    Check(Control::InfiniteHorizonLQR(one, one, one, Math::DenseMatrix<double, 1>{}).Status == Control::ControlStatus::InvalidInput, "singular R");
    Check(Control::InfiniteHorizonLQR(one, one, one, one, 1).Status == Control::ControlStatus::IterationLimit, "LQR iteration limit");
    const auto model = MakeDoubleIntegrator();
    const Math::DenseMatrix<double, 2> q{{{4, 0}, {0, 1}}};
    const auto infinite = Control::InfiniteHorizonLQR(model.A, model.B, q, Math::DenseMatrix<double, 1>{{{.5}}});
    Check(infinite.Status == Control::ControlStatus::Success, "double integrator LQR");
    Math::DenseVector<double, 2> x{1, 0};
    for (int i = 0; i < 200; ++i)
    {
        x = *Control::EvaluateState(model, x, Control::EvaluateLQRFeedback(infinite.Gain, x));
    }
    Check(Math::DenseNorm2(x) <= 1e-5, "LQR closed loop");
    // 凝縮した目的関数を制御入力の各基底に対する状態応答から独立に構成します。
    constexpr std::size_t horizon = 10;
    const Math::DenseMatrix<double, 2> terminal{{{10, 0}, {0, 2}}};
    Math::DenseMatrix<double, horizon> hessian{};
    Math::DenseVector<double, horizon> gradient{};
    std::array<Math::DenseVector<double, 2>, horizon> response{};
    x = {1, 0};
    for (std::size_t k = 0; k <= horizon; ++k)
    {
        const auto& weight = k == horizon ? terminal : q;
        for (std::size_t i = 0; i < horizon; ++i)
        {
            gradient[i] += Math::DenseDot(response[i], Math::DenseMultiply(weight, x));
            for (std::size_t j = 0; j < horizon; ++j)
            {
                hessian[i][j] += Math::DenseDot(response[i], Math::DenseMultiply(weight, response[j]));
            }
        }
        if (k == horizon) { break; }
        x = *Control::EvaluateState(model, x, Math::DenseVector<double, 1>{0});
        for (std::size_t i = 0; i < horizon; ++i) { response[i] = *Control::EvaluateState(model, response[i], Math::DenseVector<double, 1>{i == k ? 1.0 : 0.0}); }
    }
    for (std::size_t i = 0; i < horizon; ++i) { hessian[i][i] += .5; }
    const auto direct = Math::GaussianElimination(hessian, Raven::math::control::detail::Scale(gradient, -1.0));
    const auto finiteReference = Control::FiniteHorizonLQR(model.A, model.B, q, Math::DenseMatrix<double, 1>{{{.5}}}, terminal, horizon);
    Check(direct.has_value() && finiteReference.Status == Control::ControlStatus::Success, "condensed LQR reference");
    if (direct.has_value() && finiteReference.Status == Control::ControlStatus::Success)
    {
        x = {1, 0};
        for (std::size_t k = 0; k < horizon; ++k)
        {
            const auto input = Control::EvaluateLQRFeedback(finiteReference.Gains[k], x);
            Check(Near(input[0], (*direct)[k], 1e-8), "condensed LQR input agreement");
            x = *Control::EvaluateState(model, x, input);
        }
    }
}

void TestKalman()
{
    Control::KalmanModel<double, 1, 1, 1> model{};
    model.Model.A[0][0] = 1;
    model.Model.C[0][0] = 1;
    model.Q[0][0] = .25;
    model.R[0][0] = .5;
    Control::KalmanState<double, 1> state{{0}, {{{1}}}};
    Check(Control::PredictKalman(model, state, {0}) == Control::ControlStatus::Success && Near(state.Covariance[0][0], 1.25), "Kalman predict");
    const auto result = Control::CorrectKalman(model, state, std::optional<Math::DenseVector<double, 1>>{{1}}, {0});
    Check(result.Status == Control::ControlStatus::Success && Near(state.Estimate[0], 5.0 / 7) && Near(state.Covariance[0][0], 5.0 / 14), "Kalman correct");
    const auto previous = state;
    Check(Control::CorrectKalman(model, state, std::optional<Math::DenseVector<double, 1>>{}, {0}).Status == Control::ControlStatus::MissingMeasurement && state.Estimate == previous.Estimate, "Kalman missing");
    const auto invalidState = state;
    model.R[0][0] = 0;
    Check(Control::CorrectKalman(model, state, std::optional<Math::DenseVector<double, 1>>{{1}}, {0}).Status == Control::ControlStatus::InvalidInput && state.Estimate == invalidState.Estimate && state.Covariance == invalidState.Covariance, "Kalman invalid R preserves state");
    Control::KalmanModel<double, 2, 1, 1> noisy{};
    noisy.Model = MakeDoubleIntegrator();
    noisy.Q = {{{1e-4, 0}, {0, 1e-3}}};
    noisy.R = {{{.04}}};
    Control::KalmanState<double, 2> estimated{{0, 0}, Math::DenseIdentity<double, 2>()};
    Math::Pcg32 engine(20261220, 42);
    double positionSquared = 0;
    double rawSquared = 0;
    double velocitySquared = 0;
    int velocitySamples = 0;
    for (int k = 1; k <= 200; ++k)
    {
        const double truth = k * .1;
        const double noise = Math::SampleNormal(engine, 0.0, .2);
        Check(Control::PredictKalman(noisy, estimated, {0}) == Control::ControlStatus::Success, "noisy predict");
        const bool missing = k >= 51 && k <= 60;
        const std::optional<Math::DenseVector<double, 1>> measurement = missing ? std::nullopt : std::optional<Math::DenseVector<double, 1>>{{truth + noise}};
        const auto correction = Control::CorrectKalman(noisy, estimated, measurement, {0});
        Check(correction.Status == (missing ? Control::ControlStatus::MissingMeasurement : Control::ControlStatus::Success), "noisy correct");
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
    const auto expected = Math::lie::SO3Exp(Math::Vector<double, 3>{0, 0, std::numbers::pi / 2});
    const Control::OrientationControllerConfig<double> config{2, 0, 100};
    const auto result = Control::EvaluateOrientationPD(config, Math::DQuat::Identity(), *expected, {}, {});
    const auto opposite = Control::EvaluateOrientationPD(config, Math::DQuat::Identity(), *expected * -1.0, {}, {});
    Check(result.Status == Control::ControlStatus::Success && Near(result.AppliedTorqueWorld.z, std::numbers::pi) && Near(opposite.AppliedTorqueWorld.z, result.AppliedTorqueWorld.z), "orientation signs");
    const auto saturated = Control::EvaluateOrientationPD(Control::OrientationControllerConfig<double>{0, 2, 1}, Math::DQuat::Identity(), Math::DQuat::Identity(), {1, 2, 0}, {});
    Check(saturated.IsSaturated && Near(saturated.AppliedTorqueWorld.Length(), 1), "orientation saturation");
    const auto frame = *Math::lie::SO3Exp(Math::Vector<double, 3>{.3, .2, -.1});
    const auto rotated = Control::EvaluateOrientationPD(config, frame, frame * *expected, {}, {});
    Check(rotated.Status == Control::ControlStatus::Success && (rotated.AppliedTorqueWorld - frame.Rotate(result.AppliedTorqueWorld)).Length() < 1e-8, "world equivariance");
    Check(Control::EvaluateOrientationPD(config, Math::DQuat{0, 0, 0, 0}, Math::DQuat::Identity(), {}, {}).Status != Control::ControlStatus::Success, "invalid quaternion");
    for (double angle : {std::numbers::pi - 1e-6, std::numbers::pi, std::numbers::pi + 1e-6})
    {
        const auto target = Math::lie::SO3Exp(Math::Vector<double, 3>{0, angle, 0});
        const auto half = Control::EvaluateOrientationPD(config, Math::DQuat::Identity(), *target, {}, {});
        const auto reconstructed = Math::lie::SO3Exp(half.ErrorWorld);
        Check(half.Status == Control::ControlStatus::Success && half.ErrorWorld.Length() <= std::numbers::pi + 1e-8 &&
            reconstructed.has_value() && Near(std::abs(Math::DQuat::Dot(*reconstructed, *target)), 1), "half turn");
    }
}

struct Pendulum
{
    double Target = 0;
    using X = Math::DenseVector<double, 2>;
    using U = Math::DenseVector<double, 1>;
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
    bool Derivatives(const X& x, const U& u, Control::TrajectoryDerivatives<double, 2, 1>& d) const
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
    bool TerminalDerivatives(const X& x, X& g, Math::DenseMatrix<double, 2>& h) const
    {
        g = {50 * (x[0] - Target), 5 * x[1]};
        h = {{{50, 0}, {0, 5}}};
        return true;
    }
};

struct LinearTrajectory
{
    Control::DiscreteStateSpace<double, 2, 1, 1> Model = MakeDoubleIntegrator();
    using X = Math::DenseVector<double, 2>;
    using U = Math::DenseVector<double, 1>;
    bool Step(const X& x, const U& u, X& out) const
    {
        out = *Control::EvaluateState(Model, x, u);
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
    bool Derivatives(const X& x, const U& u, Control::TrajectoryDerivatives<double, 2, 1>& derivatives) const
    {
        derivatives.Fx = Model.A;
        derivatives.Fu = Model.B;
        derivatives.Lx = {4 * x[0], x[1]};
        derivatives.Lu = {.5 * u[0]};
        derivatives.Lxx = {{{4, 0}, {0, 1}}};
        derivatives.Luu = {{{.5}}};
        return true;
    }
    bool TerminalDerivatives(const X& x, X& g, Math::DenseMatrix<double, 2>& h) const
    {
        g = {10 * x[0], 2 * x[1]};
        h = {{{10, 0}, {0, 2}}};
        return true;
    }
};

template <bool DDP>
void TestTrajectory()
{
    const Math::DenseVector<double, 3> point{.7, -.2, .3};
    const auto accelerationStep = [](const auto& x) { return x[1] + .05 * (-9.81 * Math::Sin(x[0]) - .1 * x[1] + x[2]); };
    const auto jacobian = Math::AutoJacobian([&](const auto& x) { return std::array{x[0] + .05 * x[1], accelerationStep(x)}; }, point);
    const auto hessian = Math::AutoHessian(accelerationStep, point);
    Check(Near(jacobian[1][0], -.05 * 9.81 * std::cos(.7)) && Near(hessian[0][0], .05 * 9.81 * std::sin(.7)), "AD pendulum derivatives");
    const double epsilon = 1e-5;
    const auto f = [](double x) { return -.05 * 9.81 * std::sin(x); };
    const double difference = (f(.7 + epsilon) - f(.7 - epsilon)) / (2 * epsilon);
    Check(Near(jacobian[1][0], difference, 1e-6), "pendulum finite difference");
    const LinearTrajectory linear{};
    const auto lqr = Control::FiniteHorizonLQR(linear.Model.A, linear.Model.B, Math::DenseMatrix<double, 2>{{{4, 0}, {0, 1}}},
        Math::DenseMatrix<double, 1>{{{.5}}}, Math::DenseMatrix<double, 2>{{{10, 0}, {0, 2}}}, 10);
    Control::TrajectoryOptimizationWorkspace<double, 2, 1> linearWorkspace{};
    linearWorkspace.Controls.resize(10);
    constexpr auto method = DDP ? Control::TrajectoryMethod::DDP : Control::TrajectoryMethod::ILQR;
    const auto linearResult = Control::OptimizeTrajectory<method>(linear, Math::DenseVector<double, 2>{1, 0}, linearWorkspace);
    Check(linearResult.Status == Control::ControlStatus::Success && lqr.Status == Control::ControlStatus::Success, "linear trajectory");
    if (lqr.Status == Control::ControlStatus::Success && linearResult.Status == Control::ControlStatus::Success)
    {
        auto state = Math::DenseVector<double, 2>{1, 0};
        for (std::size_t k = 0; k < 10; ++k)
        {
            const auto input = Control::EvaluateLQRFeedback(lqr.Gains[k], state);
            Check(Near(input[0], linearWorkspace.Controls[k][0], 1e-7), "LQR trajectory match");
            state = *Control::EvaluateState(linear.Model, state, input);
        }
    }
    Control::TrajectoryOptimizationWorkspace<double, 2, 1> workspace{};
    workspace.Controls.resize(80);
    const Pendulum model{};
    const auto result = Control::OptimizeTrajectory<method>(model, Math::DenseVector<double, 2>{.5, 0}, workspace);
    Check(result.Status == Control::ControlStatus::Success && result.Cost < 20 && result.GradientNorm <= 1e-6, "pendulum convergence");
    Check(std::abs(workspace.States.back()[0]) < .05 && std::abs(workspace.States.back()[1]) < .1, "pendulum terminal");
    const auto acceptedControls = workspace.Controls;
    Check(Control::OptimizeTrajectory<method>(model, Math::DenseVector<double, 2>{.5, 0}, workspace, 0).Status == Control::ControlStatus::InvalidInput && workspace.Controls == acceptedControls, "trajectory invalid iteration limit preserves controls");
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
    const auto swing = Control::OptimizeTrajectory<method>(Pendulum{pi}, Math::DenseVector<double, 2>{0, 0}, workspace);
    std::cout << (DDP ? "DDP" : "iLQR") << " swing cost=" << swing.Cost << " iterations=" << swing.Iterations << " gradient=" << swing.GradientNorm
        << " rollouts=" << swing.RolloutEvaluations << " derivatives=" << swing.DerivativeEvaluations << '\n';
    Check(swing.Status == Control::ControlStatus::Success && swing.Cost < 2456 && std::abs(workspace.States.back()[0] - pi) < .15 && std::abs(workspace.States.back()[1]) < .3, "swing-up");
}

void TestMPC()
{
    Control::LinearMPCProblem<double, 1, 1> scalar{};
    scalar.A = scalar.B = scalar.Q = scalar.R = scalar.TerminalQ = {{{1}}};
    scalar.Lower = {-.5};
    scalar.Upper = {.5};
    Control::LinearMPCWorkspace<double, 1, 1> simple{};
    const auto single = Control::SolveLinearMPC(scalar, Math::DenseVector<double, 1>{2}, simple);
    Check(single.Status == Control::ControlStatus::Success && Near(single.FirstControl[0], -.5), "bounded scalar MPC");
    scalar.Horizon = 3;
    scalar.TerminalQ[0][0] = 2;
    const auto active = Control::SolveLinearMPC(scalar, Math::DenseVector<double, 1>{2}, simple);
    // 下限3個が活性、勾配=(3,1.5,.5) の凸二次問題なのでこの解は大域最小です。
    Check(active.Status == Control::ControlStatus::Success && Near(active.Cost, 4.25) &&
        simple.Controls[0][0] == -.5 && simple.Controls[1][0] == -.5 && simple.Controls[2][0] == -.5, "active-set scalar reference");
    // EI604: 3変数の箱制約を全27 active-setで独立に検証する。
    // 固定変数の行を単位行に置き換え、自由変数の勾配=0とKKT符号を検査する。
    const Math::DenseMatrix<double, 3> hessian{{{5, 3, 2}, {3, 4, 2}, {2, 2, 3}}};
    const Math::DenseVector<double, 3> linear{8, 6, 4};
    double referenceCost = std::numeric_limits<double>::infinity();
    std::size_t feasibleCandidates = 0;
    for (int code = 0; code < 27; ++code)
    {
        std::array<int, 3> state{};
        int encoded = code;
        auto system = hessian;
        Math::DenseVector<double, 3> rhs{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            state[i] = encoded % 3;
            encoded /= 3;
            rhs[i] = -linear[i];
            if (state[i] != 1)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    system[i][j] = i == j ? 1.0 : 0.0;
                }
                rhs[i] = state[i] == 0 ? -.5 : .5;
            }
        }
        const auto candidate = Math::GaussianElimination(system, rhs);
        if (candidate.has_value() == false)
        {
            continue;
        }
        bool isKkt = true;
        for (std::size_t i = 0; i < 3; ++i)
        {
            double gradient = linear[i];
            for (std::size_t j = 0; j < 3; ++j)
            {
                gradient += hessian[i][j] * (*candidate)[j];
            }
            isKkt = isKkt && (*candidate)[i] >= -.5 - 1e-10 && (*candidate)[i] <= .5 + 1e-10;
            if (state[i] == 0)
            {
                isKkt = isKkt && gradient >= -1e-10;
            }
            else if (state[i] == 2)
            {
                isKkt = isKkt && gradient <= 1e-10;
            }
            else
            {
                isKkt = isKkt && std::abs(gradient) <= 1e-10;
            }
        }
        if (isKkt)
        {
            ++feasibleCandidates;
            double position = 2;
            double cost = 0;
            for (double control : *candidate)
            {
                cost += .5 * (position * position + control * control);
                position += control;
            }
            cost += position * position;
            referenceCost = std::min(referenceCost, cost);
        }
    }
    Check(feasibleCandidates > 0 && std::abs(active.Cost - referenceCost) <= 1e-6,
        "EI604 independent 27 active-set MPC reference");
    const auto model = MakeDoubleIntegrator();
    Control::LinearMPCProblem<double, 2, 1> problem{};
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
    Control::LinearMPCWorkspace<double, 2, 1> freeWorkspace{};
    const auto freeResult = Control::SolveLinearMPC(freeProblem, Math::DenseVector<double, 2>{1, 0}, freeWorkspace);
    const auto finite = Control::FiniteHorizonLQR(model.A, model.B, problem.Q, problem.R, problem.TerminalQ, 10);
    Check(freeResult.Status == Control::ControlStatus::Success && finite.Status == Control::ControlStatus::Success &&
        Near(freeResult.FirstControl[0], Control::EvaluateLQRFeedback(finite.Gains.front(), Math::DenseVector<double, 2>{1, 0})[0], 1e-5), "MPC unconstrained LQR match");
    Control::LinearMPCWorkspace<double, 2, 1> workspace{};
    Math::DenseVector<double, 2> x{2, 0};
    std::size_t maxIterations = 0;
    for (int i = 0; i < 200; ++i)
    {
        const auto result = Control::SolveLinearMPC(problem, x, workspace);
        Check(result.Status == Control::ControlStatus::Success && result.IsFeasible && std::abs(result.FirstControl[0]) <= 1 && result.ProjectedGradientNorm <= 1e-6, "MPC solve");
        maxIterations = std::max(maxIterations, result.Iterations);
        x = *Control::EvaluateState(model, x, result.FirstControl);
    }
    std::cout << "MPC terminal=" << x[0] << "," << x[1] << " max iterations=" << maxIterations << '\n';
    Check(std::abs(x[0]) < .05 && std::abs(x[1]) < .05, "MPC terminal");
    problem.Lower = {-.2};
    problem.Upper = {.2};
    problem.Horizon = 10;
    const auto changed = Control::SolveLinearMPC(problem, Math::DenseVector<double, 2>{2, 0}, workspace, 1);
    Check(changed.IsFeasible && std::abs(changed.FirstControl[0]) <= .2 && workspace.Controls.size() == 10, "MPC constraint change and iteration limit");
    const auto previous = workspace.Controls;
    problem.Lower = {1};
    Check(Control::SolveLinearMPC(problem, Math::DenseVector<double, 2>{2, 0}, workspace).Status == Control::ControlStatus::InvalidInput && workspace.Controls == previous, "MPC invalid bounds preserve warm state");
}

void TestFloatControl()
{
    Control::ContinuousStateSpace<float, 1, 1, 1> continuous{{{{-2.0f}}}, {{{1.0f}}}, {{{1.0f}}}, {}};
    const auto discrete = Control::DiscretizeZOH(continuous, .1f);
    Check(discrete.has_value() && Near(discrete->A[0][0], std::exp(-.2), 2e-5), "float ZOH");
    const Math::DenseMatrix<float, 1> one{{{1}}};
    const auto lqr = Control::InfiniteHorizonLQR(one, one, one, one);
    Check(lqr.Status == Control::ControlStatus::Success && Near(lqr.Gain[0][0], .618034, 2e-5), "float LQR");
    Control::KalmanModel<float, 1, 1, 1> model{};
    model.Model.A = one;
    model.Model.C = one;
    model.Q[0][0] = .25f;
    model.R[0][0] = .5f;
    Control::KalmanState<float, 1> state{{0}, one};
    Check(Control::PredictKalman(model, state, {0}) == Control::ControlStatus::Success, "float Kalman predict");
    const auto corrected = Control::CorrectKalman(model, state, std::optional<Math::DenseVector<float, 1>>{{1}}, {0});
    Check(corrected.Status == Control::ControlStatus::Success && Near(state.Estimate[0], 5.0 / 7, 2e-5), "float Kalman correct");
    Control::LinearMPCProblem<float, 1, 1> problem{};
    problem.A = problem.B = problem.Q = problem.R = problem.TerminalQ = one;
    problem.Lower = {-.5f};
    problem.Upper = {.5f};
    Control::LinearMPCWorkspace<float, 1, 1> workspace{};
    const auto result = Control::SolveLinearMPC(problem, Math::DenseVector<float, 1>{2}, workspace);
    Check(result.Status == Control::ControlStatus::Success && result.FirstControl[0] == -.5f, "float MPC");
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
    TestFloatControl();
    std::cout << "Advanced control failures=" << g_Failures << '\n';
    return g_Failures == 0 ? 0 : 1;
}
