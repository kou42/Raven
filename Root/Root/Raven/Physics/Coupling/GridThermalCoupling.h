#pragma once

#include "Raven/Physics/Thermal/GridTemperatureField.h"

#include <memory>

namespace Raven::ph
{
class GPUGridFluid;
class GridThermalExchangeLog;
struct GridHeatSample;
struct ElectromagneticPotentialResult;

enum class GridThermalStepStatus { InvalidInput, WaitingForVelocity, UnstableStep, Advanced };

struct GridThermalWorldStamp
{
    std::uint64_t m_Tick;
    double m_EndTimeSeconds;
};

enum class GridThermalVelocitySource { None, CPUField, GPUGrid };

struct GridThermalExchange
{
    std::optional<GridThermalWorldStamp> m_World;
    double m_ThermalTimeSeconds = 0.0;
    std::uint64_t m_TemperatureGeneration = 0;
    std::uint64_t m_JouleGeneration = 0;
    std::uint64_t m_VelocityGeneration = 0;
    GridThermalVelocitySource m_VelocitySource = GridThermalVelocitySource::None;
};

class GridThermalCoupling
{
public:
    // 温度、燃料、時刻と、所有する側が設定した熱源・速度場の写しです。
    struct RuntimeState
    {
        std::size_t GetAllocatedBytes() const;

        std::vector<double> m_Temperature;
        std::shared_ptr<const ElectromagneticPotentialResult> m_Joule;
        std::vector<double> m_JouleHeat;
        std::uint64_t m_JouleGeneration = 0;
        std::uint64_t m_CPUVelocityGeneration = 0;
        std::shared_ptr<const VectorField> m_CPUVelocity;
        std::vector<GridHeatParticle> m_Particles;
        std::optional<GridCombustionModel> m_Combustion;
        std::vector<double> m_Fuel;
        GridThermalStepStatus m_LastStatus = GridThermalStepStatus::InvalidInput;
        GridThermalExchange m_LastExchange;
        std::optional<GridThermalWorldStamp> m_LastScheduledCommit;
    };

    explicit GridThermalCoupling(GridTemperatureField field);
    void CaptureRuntimeState(RuntimeState& state) const;
    // stateは、同じGridThermalCouplingから保存したものだけを渡してください。
    void RestoreRuntimeState(RuntimeState& state) noexcept;
    // GPUの流速は過去へ戻せないため、巻き戻しの可否の判定に使います。
    bool IsUsingGPUFluid() const { return m_UseGPU; }
    bool SetJouleHeating(std::shared_ptr<const ElectromagneticPotentialResult> result);
    void SetFluidVelocity(std::shared_ptr<const VectorField> field);
    void SetGPUFluid(const std::shared_ptr<GPUGridFluid>& fluid);
    void SetParticles(std::span<const GridHeatParticle> particles);
    bool SetCombustion(GridCombustionModel model, std::span<const double> fuelDensity);
    void Step(float fixedDeltaTime);
    // 一つの World tick の入力を保持してサブステップを進める。成功済み tick は再適用しない。
    void StepScheduled(float fixedDeltaTime, std::uint32_t substeps, GridThermalWorldStamp stamp);
    void ResetScheduledClock();
    // 温度を確定した計算の熱収支をsubstepごとに記録する。適用済みtickの再要求では記録も進まない。
    // 非所有なので、Logの破棄前にnullptrを設定する。
    void SetExchangeLog(GridThermalExchangeLog* pLog);

    // 温度 [K] を使った Boussinesq 加速度 [m/s²]。熱膨張率は [1/K]。
    std::optional<math::Vec3> SampleBuoyancyAcceleration(const math::Vec3& position, const math::Vec3& gravity,
        double referenceTemperature, double expansionCoefficient) const;

    TemperatureField& GetEnvironmentField();
    const GridTemperatureField& GetField() const;
    std::span<const double> GetFuelDensity() const;
    GridThermalStepStatus GetLastStatus() const;
    std::uint64_t GetUsedVelocityGeneration() const;
    const GridThermalExchange& GetLastExchange() const;

private:
    void Advance(float fixedDeltaTime, std::uint32_t substeps, std::optional<GridThermalWorldStamp> stamp);
    // 温度の更新前に、このsubstepで供給される熱量を求める。
    GridHeatSample MeasureSupply(double dt, double energyBefore, std::span<const double> combustionHeat) const;

    GridTemperatureField m_Field;
    std::shared_ptr<const ElectromagneticPotentialResult> m_Joule;
    std::vector<double> m_JouleHeat;
    std::uint64_t m_JouleGeneration = 0;
    std::uint64_t m_CPUVelocityGeneration = 0;
    std::shared_ptr<const VectorField> m_CPUVelocity;
    // Fluidの所有者がContextの寿命を管理する。WorldからGPU資源の寿命を延長しない。
    std::weak_ptr<GPUGridFluid> m_GPUFluid;
    bool m_UseGPU = false;
    std::vector<GridHeatParticle> m_Particles;
    std::optional<GridCombustionModel> m_Combustion;
    std::vector<double> m_Fuel;
    GridThermalStepStatus m_LastStatus = GridThermalStepStatus::InvalidInput;
    GridThermalExchange m_LastExchange;
    std::optional<GridThermalWorldStamp> m_LastScheduledCommit;
    GridThermalExchangeLog* m_pExchangeLog = nullptr;
};

} // namespace Raven::ph
