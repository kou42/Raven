#pragma once

#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Thermal/ThermalBody.h"

namespace Raven::ph
{
enum class ThermalHeatKind { Conduction, Environment, Radiation };

// 1つの境界が1 substepに渡した熱量。Solverが上限を適用した後の値。
struct ThermalHeatSample
{
    ThermalHeatKind m_Kind = ThermalHeatKind::Conduction;
    std::size_t m_Substep = 0;
    // 所有者の判別だけに使い、参照しない。
    const ThermalBody* m_pBodyA = nullptr;
    const ThermalBody* m_pBodyB = nullptr; // 環境と放射ではnullptr。
    float m_HeatToA = 0.0f; // [J]
};

// 熱量を反映する直前と直後の状態。実際に受け取った熱は、この差から求める。
struct ThermalStateSample
{
    std::size_t m_Substep = 0;
    const ThermalBody* m_pBody = nullptr;
    ThermalBody m_Before;
    ThermalBody m_After;
};

struct ThermalBodyExchangeLog
{
    ThermalBodyExchangeLog(std::size_t heatCapacity, std::size_t stateCapacity);

    void BeginStep();
    void CompleteStep(std::size_t substeps);

    ExchangeStepLog<ThermalHeatSample> m_Heats;
    ExchangeStepLog<ThermalStateSample> m_States;
    // 熱を交換しなかったstepも、確認済みの1回として数える。
    std::size_t m_Substeps = 1;
};

// 格子の1 substepの熱収支 [J]。供給量には格子の外へ出た分も含む。
struct GridHeatSample
{
    double m_EnergyBefore = 0.0;
    double m_EnergyAfter = 0.0;
    double m_JouleSupplied = 0.0;
    double m_JouleAccepted = 0.0;
    double m_Combustion = 0.0;
    double m_ParticleSupplied = 0.0;
    double m_ParticleAccepted = 0.0;
};

// 1件が1 substepに対応する。温度を確定できなかったstepは未完了のまま残り、記録も持たない。
class GridThermalExchangeLog : public ExchangeStepLog<GridHeatSample>
{
public:
    using ExchangeStepLog::ExchangeStepLog;
};

// 登録の作り直しでアドレスが変わるため、記録したstepの中で台帳へ移す。
struct ThermalBodyExchangeOwner
{
    const ThermalBody* m_pBody = nullptr;
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
};

inline constexpr std::uint64_t ThermalExchangeDefinition = 1;

// 熱エネルギーをEnergyとして記録する。区間は実行したsubstep数で開始しておく。
// 1つの物体が複数の境界を持つ場合、熱量の合計が実際の変化と一致したときだけ境界ごとの値を採用し、
// 一致しなければ未計測とする。環境、放射、熱源は系の外側として扱う。
ExchangeReport RecordThermalBodyExchange(const ThermalBodyExchangeLog& log,
    std::span<const ThermalBodyExchangeOwner> bodies, const ExchangeTarget& target);
ExchangeReport RecordGridThermalExchange(const GridThermalExchangeLog& log,
    const conservation::LedgerOwner& owner, const ExchangeTarget& target);
}
