#pragma once
#include "Raven/Math/Numerical/ODE/ExplicitODE.h"
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
namespace Raven::math
{
// 埋め込み型 Runge-Kutta 法による適応刻み積分です。y' = f(t, y) の f の形は ExplicitODE と同じです。
// 1ステップで次数の異なる2つの解を同じ段（stage）から作り、その差を局所誤差の推定値として刻み幅を制御します。
// 推定誤差は局所打ち切り誤差の漸近的な見積もりであり、大域誤差の厳密な上界ではありません。

// 埋め込み型 1 ステップの結果です。m_ErrorEstimate は2つの解の差（成分ごとの局所誤差推定）です。
template<std::floating_point T, std::size_t N>
struct EmbeddedStepResult
{
    DenseVector<T, N> m_Value{};
    DenseVector<T, N> m_ErrorEstimate{};
};

// Runge-Kutta-Fehlberg 4(5) 法の1ステップです（f の評価6回）。
// m_Value は4次解です（Fehlberg の原法どおり、誤差を推定した低次側の解で進めます）。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] EmbeddedStepResult<T, N> RK45Step(F&& f, T t, const DenseVector<T, N>& y, T h);

// Dormand-Prince 5(4) 法の1ステップです（f の評価7回、うち最後の評価は次ステップの初段と一致: FSAL）。
// m_Value は5次解です（局所補外: 誤差推定は4次解との差ですが、より高精度な5次解で進めます）。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] EmbeddedStepResult<T, N> DormandPrinceStep(F&& f, T t, const DenseVector<T, N>& y, T h);

// 適応刻み積分の設定です。
template<std::floating_point T>
struct AdaptiveODESettings
{
    // 成分 i の許容誤差は m_AbsoluteTolerance + m_RelativeTolerance·max(|y_i|, |y_i⁺|) です。
    T m_AbsoluteTolerance = T(1e-6);
    T m_RelativeTolerance = T(1e-6);
    // 初期刻みの大きさです。0以下なら |y₀| と |f(t₀,y₀)| から自動推定します（Hairer の簡易推定）。
    T m_InitialStep = 0;
    // 刻みの大きさの下限です。これを下回ると StepSizeUnderflow で停止します。0 なら t の丸め誤差（16ε|t|）だけで判定します。
    T m_MinStep = 0;
    // 刻みの大きさの上限です。
    T m_MaxStep = std::numeric_limits<T>::infinity();
    // 受理・棄却を合わせた試行ステップ数の上限です。
    std::size_t m_MaxSteps = 100000;
};

// 適応刻み積分の結果です。m_Status が Converged 以外の場合、m_Time / m_Value は最後に受理した時刻と状態です。
template<std::floating_point T, std::size_t N>
struct AdaptiveODEResult
{
    DenseVector<T, N> m_Value{};
    T m_Time = 0;
    // 最後に受理したステップの刻み幅（符号付き）です。
    T m_LastStep = 0;
    std::size_t m_AcceptedSteps = 0;
    std::size_t m_RejectedSteps = 0;
    std::size_t m_Evaluations = 0;
    // t1 に到達したら Converged です。
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// RK45（Fehlberg）で [t0, t1] を適応刻みで積分します。t1 < t0 なら時間を逆向きに積分します。
// 誤差ノルムは成分ごとの許容誤差で割った RMS で、1 以下なら受理します。
// 次の刻みは h·clamp(0.9·err^(-1/5), 0.2, 5) です（棄却直後は拡大しません）。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] AdaptiveODEResult<T, N> IntegrateRK45(F&& f, T t0, const DenseVector<T, N>& y0, T t1, const AdaptiveODESettings<T>& settings = {});

// Dormand-Prince 5(4) で [t0, t1] を適応刻みで積分します。FSAL により受理ステップあたりの f の評価は6回です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] AdaptiveODEResult<T, N> IntegrateDormandPrince(F&& f, T t0, const DenseVector<T, N>& y0, T t1, const AdaptiveODESettings<T>& settings = {});
}
#include "Raven/Math/Numerical/ODE/AdaptiveODE.inl"
