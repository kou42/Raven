#include "Raven/Animation/AnimationSignalBake.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Scene/SceneAnimationSystem.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "AdvancedSignalTestSupport.h"
#include <chrono>
bool RunAnimationSignalBakeIntegrationTests()
{
    namespace T = SignalTests;
    namespace S = Raven::math::signal;
    T::Test test;
    Raven::AnimationClip source(2);
    auto& keys = source.GetTransformTrack().PositionKeys.GetKeys();
    for (std::size_t i = 0; i <= 240; ++i)
    {
        const double t = static_cast<double>(i) / 120;
        keys.push_back({static_cast<float>(t),
                        Raven::math::Vec3(static_cast<float>(std::sin(2 * std::numbers::pi * 2 * t) +
                                                             .25 * std::sin(2 * std::numbers::pi * 22 * t)),
                                          static_cast<float>(.5 * std::sin(2 * std::numbers::pi * 3 * t)), 2.f)});
    }
    source.GetTransformTrack().ScaleKeys.GetKeys().push_back({0, Raven::math::Vec3(2.f, 3.f, 4.f)});
    const auto start = std::chrono::steady_clock::now();
    const auto baked = Raven::BakeAnimationPosition(source, {});
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    test.Check(baked.m_Status == S::SignalStatus::Success, "bake");
    if (baked.m_Status != S::SignalStatus::Success)
    {
        return false;
    }
    test.Check(keys.size() == 241 && baked.m_Value.GetTransformTrack().PositionKeys.GetKeyCount() == 61, "key count");
    std::vector<double> x(61), y(61);
    for (std::size_t i = 0; i < 61; ++i)
    {
        const auto pose = baked.m_Value.Sample(static_cast<float>(static_cast<double>(i) / 30));
        x[i] = pose.Position.x;
        y[i] = pose.Position.y;
        test.Check(T::Near(pose.Position.z, 2, 1e-5, 0) && pose.Scale.x == 2, "constant and scale");
    }
    // 各周波数の複数成分を同時に独立最小二乗で評価して端の周波数leakageを避けます。
    const auto& outKeys = baked.m_Value.GetTransformTrack().PositionKeys.GetKeys();
    test.Check(outKeys.front().Time == 0 && outKeys.back().Time == 2, "endpoint");
    double error = 0;
    double max = 0;
    for (std::size_t i = 9; i < 52; ++i)
    {
        const double t = static_cast<double>(i) / 30;
        const double dx = x[i] - std::sin(2 * std::numbers::pi * 2 * t);
        const double dy = y[i] - .5 * std::sin(2 * std::numbers::pi * 3 * t);
        error += dx * dx + dy * dy;
        max = std::max({max, std::abs(dx), std::abs(dy)});
    }
    const double rms = std::sqrt(error / 86);
    std::cout << "Animation bake source=241 output=61 RMS=" << rms << " max=" << max << " bake_us=" << us << '\n';
    test.Check(rms <= .005 && max <= .02, "animation filtered track");
    Raven::math::DenseMatrix<double, 4> normal{};
    Raven::math::DenseVector<double, 4> rhs{};
    for (std::size_t i = 9; i < 52; ++i)
    {
        const double t = static_cast<double>(i) / 30;
        const Raven::math::DenseVector<double, 4> basis{
            std::sin(2 * std::numbers::pi * 2 * t), std::cos(2 * std::numbers::pi * 2 * t),
            std::sin(2 * std::numbers::pi * 8 * t), std::cos(2 * std::numbers::pi * 8 * t)};
        for (std::size_t j = 0; j < 4; ++j)
        {
            rhs[j] += basis[j] * x[i];
            for (std::size_t k = 0; k < 4; ++k)
            {
                normal[j][k] += basis[j] * basis[k];
            }
        }
    }
    const auto fit = Raven::math::GaussianElimination(normal, rhs);
    test.Check(fit.has_value(), "animation tone fit");
    if (fit)
    {
        const double gain = std::hypot((*fit)[0], (*fit)[1]);
        const double alias = std::hypot((*fit)[2], (*fit)[3]) / .25;
        const double phase = std::atan2((*fit)[1], (*fit)[0]);
        std::cout << "Animation gain=" << gain << " alias=" << alias << " phase=" << phase << '\n';
        test.Check(T::Near(gain, 1, .02, 0) && alias <= .005 && std::abs(phase) <= .01, "animation spectral response");
    }
    // EI805: Animator の通常再生入口へ baked clip を渡す。
    // Stop は参照を保持するので、明示的な clip 解除で所有権が解放されることも確認する。
    {
        auto clip = std::make_shared<Raven::AnimationClip>(baked.m_Value);
        std::weak_ptr<Raven::AnimationClip> lifetime = clip;
        Raven::Animator animator;
        animator.SetLoop(false);
        animator.Play(clip);
        clip.reset();
        test.Check(lifetime.expired() == false, "EI805 animator owns baked clip");
        animator.Update(.5f);
        const auto expected = baked.m_Value.Sample(.5f);
        test.Check(T::Near(animator.GetCurrentTime(), .5, 1e-6, 0) &&
            T::Near(animator.GetCurrentPose().Position.x, expected.Position.x, 1e-6, 0),
            "EI805 animation runtime sample");
        animator.Update(2.f);
        test.Check(animator.IsFinished() && T::Near(animator.GetCurrentTime(), 2, 1e-6, 0),
            "EI805 non-loop endpoint");
        animator.Stop();
        animator.SetLoop(true);
        animator.Play(lifetime.lock());
        animator.Update(2.5f);
        test.Check(T::Near(animator.GetCurrentTime(), .5, 1e-6, 0), "EI805 looping time");
        animator.Play(nullptr);
        test.Check(lifetime.expired(), "EI805 clip released");
    }
    // Scene側の通常SceneAnimationSystemも、baked clipのPoseをEntityのTransformへ反映する。
    {
        Raven::Scene scene;
        auto entity = scene.CreateEntity("EI805 baked position");
        auto clip = std::make_shared<Raven::AnimationClip>(baked.m_Value);
        std::weak_ptr<Raven::AnimationClip> lifetime = clip;
        auto& component = entity.AddComponent<Raven::AnimatorComponent>();
        component.Instance = std::make_shared<Raven::Animator>();
        component.Instance->SetLoop(true);
        component.Instance->Play(clip);
        clip.reset();
        Raven::SceneAnimationSystem::Update(scene, .125f);
        const auto& transform = entity.GetComponent<Raven::TransformComponent>();
        const auto expected = baked.m_Value.Sample(.125f);
        test.Check(T::Near(transform.Position.x, expected.Position.x, 1e-6, 0) &&
            T::Near(transform.Position.y, expected.Position.y, 1e-6, 0) &&
            T::Near(transform.Position.z, expected.Position.z, 1e-6, 0) && transform.Scale.x == 2,
            "EI805 Scene transform receives baked pose");
        scene.DestroyEntity(entity);
        test.Check(lifetime.expired(), "EI805 Scene deletion releases clip");
        Raven::SceneAnimationSystem::Update(scene, .125f);
    }
    source.GetTransformTrack().PositionKeys.SetInterpolation(Raven::AnimationInterpolation::Step);
    test.Check(Raven::BakeAnimationPosition(source, {}).m_Status == S::SignalStatus::InvalidInput, "step rejected");
    Raven::AnimationClip linear(2);
    linear.GetTransformTrack().PositionKeys.GetKeys() = {{0, Raven::math::Vec3(0.f, 2.f, 3.f)},
                                                         {2, Raven::math::Vec3(2.f, 2.f, 3.f)}};
    Raven::AnimationSignalBakeConfig config{60, 30, 16, {}};
    const auto line = Raven::BakeAnimationPosition(linear, config);
    test.Check(line.m_Status == S::SignalStatus::Success, "linear bake");
    if (line.m_Status == S::SignalStatus::Success)
    {
        for (std::size_t i = 9; i < 52; ++i)
        {
            const float t = static_cast<float>(static_cast<double>(i) / 30);
            const auto pose = line.m_Value.Sample(t);
            test.Check(T::Near(pose.Position.x, t, 1e-4, 0) && T::Near(pose.Position.y, 2, 1e-5, 0), "linear interior");
        }
    }
    Raven::AnimationClip zero(0);
    const auto empty = Raven::BakeAnimationPosition(zero, {});
    test.Check(empty.m_Status == S::SignalStatus::Success &&
                   empty.m_Value.GetTransformTrack().PositionKeys.GetKeyCount() == 1,
               "zero duration");
    Raven::AnimationClip nonGrid(.123f);
    test.Check(Raven::BakeAnimationPosition(nonGrid, {}).m_Status == S::SignalStatus::InvalidInput,
               "non-grid duration");
    return test.Finish("AnimationSignalBakeIntegrationTests") == 0;
}
