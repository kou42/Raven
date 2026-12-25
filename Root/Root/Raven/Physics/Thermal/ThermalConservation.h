#pragma once

#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/Thermal/GridTemperatureField.h"
#include "Raven/Physics/Thermal/ThermalBody.h"

#include <cstdint>
#include <span>

namespace Raven::ph
{
// 物体の識別子はGridとBodyで共通に発行する。同じ物体を両方から渡すと、集計全体を拒否する。
struct ThermalSourceIdentity
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_BodyId = 0;
    // 観測で必要な温度の世代と、実際に渡す温度の世代。異なる時点の値を同じ集計に混ぜない。
    std::uint64_t m_ExpectedGeneration = 0;
    std::uint64_t m_ObservedGeneration = 0;
};

struct ThermalGridSource
{
    ThermalSourceIdentity m_Identity;
    const GridTemperatureField& m_Field;
    double m_VolumetricHeatCapacity = 0.0; // Fieldの作成時と同じ値 [J/(m³ K)]。
    // Bodyが代表するセル。Grid側の集計から除き、同じ体積の熱を一度だけ数える。
    std::span<const std::size_t> m_CoveredCells;
};

struct ThermalBodySource
{
    ThermalSourceIdentity m_Identity;
    const ThermalBody& m_Body;
};

struct ThermalSelection
{
    std::uint64_t m_MembershipGeneration = 0;
    double m_ReferenceKelvin = 0.0; // この温度の状態を0 Jとする。
    std::span<const ThermalGridSource> m_Grids;
    std::span<const ThermalBodySource> m_Bodies;
};

enum class ThermalObservationError { None, InvalidSelection, InvalidGrid, InvalidBody, InvalidObservation };

struct ThermalObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    ThermalObservationError m_Error = ThermalObservationError::None;
};

// 顕熱とBodyの融解潜熱を、基準温度からの差としてThermal項へ集計する。
// 運動・化学エネルギーと、境界や熱源から入る熱は観測しないため、全エネルギーはPartialになる。
// Collectorの作業領域にはGridとBodyの合計数が必要。
ThermalObservation ObserveThermalEnergy(const ThermalSelection& selection,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector);
}
