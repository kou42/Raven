#pragma once

#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/Electromagnetism/YeeFDTD.h"

#include <cstdint>
#include <optional>
#include <span>

namespace Raven::ph
{
// 電荷の識別子は点電荷と格子で共通に発行する。同じ電荷を両方から渡すと、集計全体を拒否する。
struct ElectromagneticSourceIdentity
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_SourceId = 0;
    std::uint64_t m_ExpectedGeneration = 0;
    std::uint64_t m_ObservedGeneration = 0;
};

struct PointChargeSource
{
    ElectromagneticSourceIdentity m_Identity;
    const ElectricChargeComponent& m_Charge; // 無効な電荷は除外せず、未計測として残す。
};

struct GridChargeSource
{
    ElectromagneticSourceIdentity m_Identity;
    std::span<const double> m_Density; // セルごとの電荷密度 [C/m³]。
    double m_CellVolume = 0.0; // [m³]
};

// 全軸周期・無損失のYee格子だけを対象とする。
struct YeeFieldSource
{
    ElectromagneticSourceIdentity m_Identity;
    const YeeFDTD& m_Field;
    double m_StartTimeSeconds = 0.0; // Fieldの時刻0に対応する、stampと同じ時計の時刻。
    double m_TimeStep = 0.0; // Stepへ渡した時間刻み。
};

struct ElectromagneticSelection
{
    std::uint64_t m_MembershipGeneration = 0;
    std::span<const PointChargeSource> m_PointCharges;
    std::span<const GridChargeSource> m_GridCharges;
    const YeeFieldSource* m_pField = nullptr;
};

enum class ElectromagneticObservationError
{
    None,
    InvalidSelection,
    InvalidCharge,
    UnsupportedField,
    FieldTimeMismatch,
    InvalidObservation
};

struct ElectromagneticObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    ElectromagneticObservationError m_Error = ElectromagneticObservationError::None;
    // Yee格子では電場と磁場の時刻が半ステップずれる。エネルギーは磁場の前後の積を使う。
    std::optional<double> m_ElectricTimeSeconds;
    std::optional<double> m_MagneticTimeSeconds;
};

// 総電荷と、Yee格子の場のエネルギーを集計する。場の運動量・角運動量は対象外。
// 点電荷対のCoulombエネルギーは場のエネルギーと重複し得るため加えない。
// Collectorの作業領域には電荷源の数に1を加えた件数が必要。
ElectromagneticObservation ObserveElectromagnetism(const ElectromagneticSelection& selection,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector);
}
