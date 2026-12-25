#pragma once

#include "Raven/Physics/Conservation/Core/ConservationContext.h"

#include <array>
#include <cstddef>
#include <span>
#include <variant>

namespace Raven::ph::conservation
{
enum class ObservationPhase { Before, After, NamedStage };

struct ConservationObservationStamp
{
    ConservationContext m_Context;
    std::uint64_t m_RunId = 0;
    std::uint64_t m_Epoch = 0;
    std::uint64_t m_StateGeneration = 0;
    ObservationPhase m_Phase = ObservationPhase::Before;
    std::uint64_t m_StageId = 0;

    ConservationValidity Validate() const;
    bool Matches(const ConservationObservationStamp& other) const;
};

enum class EnergyTerm { Total, Kinetic, Potential, Field, Thermal };
enum class Coverage { Missing, Complete, Partial, Unsupported, Failed };
enum class CollectionError { None, InvalidSelection, CapacityExceeded, UnexpectedContribution, Duplicate, Incompatible, InvalidValue };

using ObservationValue = std::variant<double, ConservationVector3>;

// 物理自由度のIDはadapter間で共通。世代は同じ所有者の期待値とだけ照合する。
struct ConservationKey
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_DegreeId = 0;
    ConservedQuantity m_Quantity = ConservedQuantity::Mass;
    EnergyTerm m_Term = EnergyTerm::Total;

    bool operator==(const ConservationKey&) const = default;
};

struct ExpectedContribution
{
    ConservationKey m_Key;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_ProducerGeneration = 0;
    std::uint64_t m_DefinitionId = 0;
};

struct ConservationContribution
{
    ExpectedContribution m_Source;
    ConservationObservationStamp m_Stamp;
    ObservationValue m_Value;
    ConservationValidity m_Validity = ConservationValidity::Missing;
};

struct EmptyQuantity
{
    ConservedQuantity m_Quantity;
    std::uint64_t m_DefinitionId;
};

struct ConservationSelection
{
    ConservationObservationStamp m_Stamp;
    std::uint64_t m_MembershipGeneration = 0;
    std::span<const ExpectedContribution> m_Expected;
    // 空集合は列挙が完了した量だけを明示する。未取得の空配列をゼロと誤認しない。
    std::span<const EmptyQuantity> m_VerifiedEmpty;
    std::span<const ConservedQuantity> m_Unsupported;
};

struct ConservationQuantityCoverage
{
    std::uint64_t m_DefinitionId = 0;
    std::size_t m_Expected = 0;
    std::size_t m_Measured = 0;
    Coverage m_Coverage = Coverage::Missing;
    ConservationValidity m_Validity = ConservationValidity::Missing;
    CollectionError m_Error = CollectionError::None;
    ObservationValue m_Value;
};

class ConservationSnapshot
{
public:
    const ConservationObservationStamp& GetStamp() const;
    std::uint64_t GetMembershipGeneration() const;
    CollectionError GetError() const;
    const ConservationQuantityCoverage* Find(ConservedQuantity quantity) const;
    const ConservationQuantityCoverage* FindEnergyTerm(EnergyTerm term) const;

private:
    friend class ConservationCollector;
    ConservationObservationStamp m_Stamp;
    std::uint64_t m_MembershipGeneration = 0;
    CollectionError m_Error = CollectionError::None;
    std::array<ConservationQuantityCoverage, 5> m_Quantities;
    std::array<ConservationQuantityCoverage, 4> m_EnergyTerms;
};
}
