#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"

#include "Raven/Math/MathNumeric.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;
using Verdict = ConservationVerdict;

std::size_t Index(ConservedQuantity quantity)
{
    return static_cast<std::size_t>(quantity);
}

bool IsFinite(ConservationVector3 value)
{
    return std::isfinite(value.m_X) && std::isfinite(value.m_Y) && std::isfinite(value.m_Z);
}

double Magnitude(ConservationVector3 value)
{
    return std::hypot(value.m_X, value.m_Y, value.m_Z);
}

ConservationVector3 Add(ConservationVector3 a, ConservationVector3 b)
{
    return {a.m_X + b.m_X, a.m_Y + b.m_Y, a.m_Z + b.m_Z};
}

ConservationVector3 Negate(ConservationVector3 value)
{
    return {-value.m_X, -value.m_Y, -value.m_Z};
}

bool IsScalar(ConservedQuantity quantity)
{
    return GetConservedQuantityInfo(quantity)->m_Kind == ConservationValueKind::Scalar;
}

bool HasMatchingType(ConservedQuantity quantity, const ObservationValue& value)
{
    return std::holds_alternative<double>(value) == IsScalar(quantity);
}

// 集計はスカラーをX成分に置き、両方の種類で同じ手順を使う。
ConservationVector3 ToComponents(const ObservationValue& value)
{
    if (const auto* pScalar = std::get_if<double>(&value))
    {
        return {*pScalar, 0.0, 0.0};
    }
    return std::get<ConservationVector3>(value);
}

ObservationValue FromComponents(ConservedQuantity quantity, ConservationVector3 value)
{
    if (IsScalar(quantity))
    {
        return value.m_X;
    }
    return value;
}

auto Order(const ExchangeRecord& record)
{
    const auto& key = record.m_Key;
    return std::tie(record.m_Quantity, key.m_ProducerId, key.m_ProducerGeneration, key.m_Substep, key.m_Sequence);
}

bool HasSameContent(const ExchangeEndpoint& a, const ExchangeEndpoint& b)
{
    return a.m_Kind == b.m_Kind && a.m_Id == b.m_Id && a.m_Generation == b.m_Generation
        && a.m_Status == b.m_Status && a.m_Actual.m_Validity == b.m_Actual.m_Validity
        && (a.m_Actual.m_Validity != Validity::Valid || a.m_Actual.m_Value == b.m_Actual.m_Value)
        && a.m_Intended == b.m_Intended;
}

bool IsInternal(const ExchangeRecord& record)
{
    return record.m_A.m_Kind == EndpointKind::Owner && record.m_B.m_Kind == EndpointKind::Owner;
}

bool IsKnown(const ExchangeEndpoint& endpoint)
{
    return endpoint.m_Status != EndpointStatus::Missing;
}

struct ExternalView
{
    const ExchangeEndpoint& m_Owner;
    EndpointKind m_Kind;
};

ExternalView GetExternalView(const ExchangeRecord& record)
{
    if (record.m_A.m_Kind == EndpointKind::Owner)
    {
        return {record.m_A, record.m_B.m_Kind};
    }
    return {record.m_B, record.m_A.m_Kind};
}

// 実受理量の検査。Rejectedは適用されなかったことが確定した状態なので、既知ゼロだけを許す。
Validity ValidateActual(ConservedQuantity quantity, const ExchangeEndpoint& endpoint)
{
    if (endpoint.m_Kind != EndpointKind::Owner)
    {
        return Validity::Valid;
    }
    if (endpoint.m_Status == EndpointStatus::Missing)
    {
        return endpoint.m_Actual.m_Validity == Validity::Missing ? Validity::Valid : Validity::InvalidInput;
    }
    if (endpoint.m_Actual.m_Validity != Validity::Valid)
    {
        return endpoint.m_Actual.m_Validity == Validity::Missing
            ? Validity::InvalidInput : endpoint.m_Actual.m_Validity;
    }
    if (HasMatchingType(quantity, endpoint.m_Actual.m_Value) == false)
    {
        return Validity::InvalidInput;
    }
    const auto value = ToComponents(endpoint.m_Actual.m_Value);
    if (IsFinite(value) == false)
    {
        return Validity::NonFinite;
    }
    if (endpoint.m_Status == EndpointStatus::Rejected && value != ConservationVector3{})
    {
        return Validity::InvalidInput;
    }
    return Validity::Valid;
}

bool IsEndpointValid(const ExchangeEndpoint& endpoint)
{
    if (endpoint.m_Id == 0
        || static_cast<unsigned>(endpoint.m_Kind) > static_cast<unsigned>(EndpointKind::Sink)
        || static_cast<unsigned>(endpoint.m_Status) > static_cast<unsigned>(EndpointStatus::Rejected))
    {
        return false;
    }
    // 外部側に値が渡されても無視せず拒否し、測定済みと誤解されるのを防ぐ。
    return endpoint.m_Kind == EndpointKind::Owner
        || (endpoint.m_Status == EndpointStatus::Missing && endpoint.m_Actual.m_Validity == Validity::Missing);
}

bool IsIntervalValid(const LedgerInterval& interval)
{
    const auto& before = interval.m_Before;
    const auto& after = interval.m_After;
    return interval.m_IntervalId != 0 && before.Validate() == Validity::Valid && after.Validate() == Validity::Valid
        && before.m_Phase == ObservationPhase::Before && after.m_Phase == ObservationPhase::After
        && before.m_RunId == after.m_RunId && before.m_Epoch == after.m_Epoch
        && before.m_StateGeneration <= after.m_StateGeneration
        && ValidateConservationComparison(ConservedQuantity::AngularMomentum, before.m_Context, after.m_Context)
            == Validity::Valid;
}

bool AreOwnersValid(std::span<const LedgerOwner> owners)
{
    for (std::size_t i = 0; i < owners.size(); ++i)
    {
        if (owners[i].m_OwnerId == 0 || owners[i].m_Generation == 0)
        {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            if (owners[i].m_OwnerId == owners[j].m_OwnerId)
            {
                return false;
            }
        }
    }
    return true;
}

bool AreProducersValid(std::span<const ExpectedProducer> producers)
{
    for (std::size_t i = 0; i < producers.size(); ++i)
    {
        const auto& a = producers[i];
        if (a.m_ProducerId == 0 || a.m_Generation == 0 || a.m_Substeps == 0 || a.m_DefinitionId == 0
            || GetConservedQuantityInfo(a.m_Quantity).has_value() == false)
        {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            const auto& b = producers[j];
            const bool isSameProducer = a.m_ProducerId == b.m_ProducerId;
            const bool isSameQuantity = a.m_Quantity == b.m_Quantity;
            // 同じproducerの完了報告は一つなので、量ごとに異なる世代やsubstep数は許さない。
            if ((isSameProducer && (isSameQuantity || a.m_Generation != b.m_Generation || a.m_Substeps != b.m_Substeps))
                || (isSameQuantity && a.m_DefinitionId != b.m_DefinitionId))
            {
                return false;
            }
        }
    }
    return true;
}
}

ConservationLedger::ConservationLedger(LedgerCapacity capacity)
    : m_Capacity(capacity)
{
    m_Owners.reserve(capacity.m_Owners);
    m_Producers.reserve(capacity.m_Producers);
    m_Records.reserve(capacity.m_Records);
    m_Order.reserve(capacity.m_Records);
    // 内部交換は1件につき二つの所有者へ値を渡す。
    m_OwnerEntries.reserve(capacity.m_Records * 2);
    m_OwnerTotals.reserve(capacity.m_Records * 2);
    m_X.reserve(capacity.m_Records * 2);
    m_Y.reserve(capacity.m_Records * 2);
    m_Z.reserve(capacity.m_Records * 2);
}

LedgerError ConservationLedger::BeginInterval(const LedgerInterval& interval,
    std::span<const LedgerOwner> owners, std::span<const ExpectedProducer> producers)
{
    if (m_State == State::Open)
    {
        return LedgerError::InvalidState;
    }
    if (owners.size() > m_Capacity.m_Owners || producers.size() > m_Capacity.m_Producers)
    {
        return LedgerError::CapacityExceeded;
    }
    if (IsIntervalValid(interval) == false || AreOwnersValid(owners) == false || AreProducersValid(producers) == false)
    {
        return LedgerError::InvalidInterval;
    }
    // Reset後も直前の識別子と比較する。IDの巻き戻りは、epochを進めない限り受け付けない。
    const auto& previous = m_Interval.m_Before;
    if (interval.m_Before.m_RunId == previous.m_RunId
        && (interval.m_Before.m_Epoch < previous.m_Epoch
            || (interval.m_Before.m_Epoch == previous.m_Epoch && interval.m_IntervalId <= m_Interval.m_IntervalId)))
    {
        return LedgerError::IdentifierReused;
    }

    Reset();
    m_Interval = interval;
    m_Owners.assign(owners.begin(), owners.end());
    m_Producers.assign(producers.begin(), producers.end());
    for (const auto& producer : m_Producers)
    {
        m_Quantities[Index(producer.m_Quantity)].m_DefinitionId = producer.m_DefinitionId;
    }
    m_State = State::Open;
    return LedgerError::None;
}

LedgerError ConservationLedger::ValidateRecord(const ExchangeRecord& record) const
{
    if (GetConservedQuantityInfo(record.m_Quantity).has_value() == false
        || IsEndpointValid(record.m_A) == false
        || IsEndpointValid(record.m_B) == false)
    {
        return LedgerError::InvalidRecord;
    }
    const bool isOwnerA = record.m_A.m_Kind == EndpointKind::Owner;
    const bool isOwnerB = record.m_B.m_Kind == EndpointKind::Owner;
    if ((isOwnerA == false && isOwnerB == false) || (isOwnerA && isOwnerB && record.m_A.m_Id == record.m_B.m_Id))
    {
        return LedgerError::InvalidRecord;
    }
    if (m_Interval.m_Before.Matches(record.m_Before) == false || m_Interval.m_After.Matches(record.m_After) == false)
    {
        return LedgerError::IncompatibleRecord;
    }
    const auto& key = record.m_Key;
    const bool hasProducer = std::any_of(m_Producers.begin(), m_Producers.end(), [&](const ExpectedProducer& producer)
    {
        return producer.m_ProducerId == key.m_ProducerId && producer.m_Generation == key.m_ProducerGeneration
            && producer.m_Quantity == record.m_Quantity && producer.m_DefinitionId == record.m_DefinitionId
            && key.m_Substep < producer.m_Substeps;
    });
    if (hasProducer == false)
    {
        return LedgerError::IncompatibleRecord;
    }
    for (const auto* pEndpoint : {&record.m_A, &record.m_B})
    {
        // 選択外の所有者は内部として扱えない。系の外側ならReservoirとして記録する。
        if (pEndpoint->m_Kind == EndpointKind::Owner
            && std::none_of(m_Owners.begin(), m_Owners.end(), [&](const LedgerOwner& owner)
            {
                return owner.m_OwnerId == pEndpoint->m_Id && owner.m_Generation == pEndpoint->m_Generation;
            }))
        {
            return LedgerError::IncompatibleRecord;
        }
    }
    return LedgerError::None;
}

void ConservationLedger::Fail(ConservedQuantity quantity, LedgerError error, ConservationValidity validity)
{
    // 最初の原因を保持する。
    auto& result = m_Quantities[Index(quantity)];
    if (result.m_Error == LedgerError::None)
    {
        result.m_Error = error;
        m_Failures[Index(quantity)] = validity;
    }
}

LedgerError ConservationLedger::Reject(const ExchangeRecord& record, LedgerError error, ConservationValidity validity)
{
    ++m_Rejected;
    const auto& key = record.m_Key;
    if (key.m_RunId != m_Interval.m_Before.m_RunId || key.m_Epoch != m_Interval.m_Before.m_Epoch
        || key.m_IntervalId != m_Interval.m_IntervalId)
    {
        // 別区間の遅延報告は、この区間の交換が欠けた証拠にはならない。
        return error;
    }
    if (GetConservedQuantityInfo(record.m_Quantity).has_value())
    {
        Fail(record.m_Quantity, error, validity);
        return error;
    }
    // 量を特定できない報告では、どの収支が欠けたか判断できない。
    for (std::size_t i = 0; i < m_Quantities.size(); ++i)
    {
        Fail(static_cast<ConservedQuantity>(i), error, validity);
    }
    return error;
}

LedgerError ConservationLedger::RecordActual(const ExchangeRecord& record)
{
    if (m_State != State::Open)
    {
        return LedgerError::InvalidState;
    }
    const auto& key = record.m_Key;
    if (key.m_RunId != m_Interval.m_Before.m_RunId || key.m_Epoch != m_Interval.m_Before.m_Epoch
        || key.m_IntervalId != m_Interval.m_IntervalId)
    {
        return Reject(record, LedgerError::IncompatibleRecord, Validity::IncompatibleContext);
    }
    const auto error = ValidateRecord(record);
    if (error != LedgerError::None)
    {
        return Reject(record, error, error == LedgerError::IncompatibleRecord
            ? Validity::IncompatibleContext : Validity::InvalidInput);
    }
    for (const auto* pEndpoint : {&record.m_A, &record.m_B})
    {
        const auto validity = ValidateActual(record.m_Quantity, *pEndpoint);
        if (validity != Validity::Valid)
        {
            return Reject(record, LedgerError::InvalidValue, validity);
        }
    }

    const auto position = std::lower_bound(m_Order.begin(), m_Order.end(), record,
        [&](std::size_t index, const ExchangeRecord& value)
        {
            return Order(m_Records[index]) < Order(value);
        });
    if (position != m_Order.end() && Order(m_Records[*position]) == Order(record))
    {
        const auto& existing = m_Records[*position];
        if (HasSameContent(existing.m_A, record.m_A) && HasSameContent(existing.m_B, record.m_B))
        {
            // 同じ内容の再送は記録済みなので、合計も評価可否も変えない。
            ++m_Rejected;
            return LedgerError::Duplicate;
        }
        // どちらが実際の適用結果か判断できない。先の記録を残し、対象量を評価不可にする。
        return Reject(record, LedgerError::Conflict, Validity::InvalidInput);
    }
    if (m_Records.size() >= m_Capacity.m_Records)
    {
        return Reject(record, LedgerError::CapacityExceeded, Validity::Missing);
    }
    m_Order.insert(position, m_Records.size());
    m_Records.push_back(record);
    return LedgerError::None;
}

LedgerError ConservationLedger::SealInterval(std::span<const ProducerCompletion> completions)
{
    if (m_State != State::Open)
    {
        return LedgerError::InvalidState;
    }
    for (std::size_t i = 0; i < completions.size(); ++i)
    {
        const auto& completion = completions[i];
        const auto producer = std::find_if(m_Producers.begin(), m_Producers.end(), [&](const ExpectedProducer& value)
        {
            return value.m_ProducerId == completion.m_ProducerId;
        });
        if (producer == m_Producers.end() || producer->m_Generation != completion.m_Generation
            || completion.m_CompletedSubsteps > producer->m_Substeps)
        {
            return LedgerError::InvalidCompletion;
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            if (completions[j].m_ProducerId == completion.m_ProducerId)
            {
                return LedgerError::InvalidCompletion;
            }
        }
    }

    for (std::size_t i = 0; i < m_Quantities.size(); ++i)
    {
        const auto quantity = static_cast<ConservedQuantity>(i);
        bool isComplete = m_Quantities[i].m_DefinitionId != 0;
        for (const auto& producer : m_Producers)
        {
            if (producer.m_Quantity == quantity
                && std::none_of(completions.begin(), completions.end(), [&](const ProducerCompletion& completion)
                {
                    return completion.m_ProducerId == producer.m_ProducerId
                        && completion.m_CompletedSubsteps == producer.m_Substeps;
                }))
            {
                isComplete = false;
            }
        }
        m_HasCompleteProducers[i] = isComplete;
        AggregateQuantity(quantity);
    }
    AggregateOwners();
    m_State = State::Sealed;
    return LedgerError::None;
}

void ConservationLedger::ClearWorkspace()
{
    m_X.clear();
    m_Y.clear();
    m_Z.clear();
}

void ConservationLedger::AddToWorkspace(ConservationVector3 value)
{
    m_X.push_back(value.m_X);
    m_Y.push_back(value.m_Y);
    m_Z.push_back(value.m_Z);
}

ConservationMeasurement<ObservationValue> ConservationLedger::SumWorkspace(ConservedQuantity quantity)
{
    const ConservationVector3 total{math::NeumaierSum<double>(m_X), math::NeumaierSum<double>(m_Y),
        math::NeumaierSum<double>(m_Z)};
    // 途中のoverflowは後の相殺で有限に戻らず、結果の非有限値として残る。
    return {FromComponents(quantity, total), IsFinite(total) ? Validity::Valid : Validity::ArithmeticOverflow};
}

template <typename TSelector>
ConservationMeasurement<ObservationValue> ConservationLedger::Sum(ConservedQuantity quantity, TSelector selector)
{
    ClearWorkspace();
    for (const auto index : m_Order)
    {
        const auto& record = m_Records[index];
        if (record.m_Quantity == quantity)
        {
            const std::optional<ConservationVector3> value = selector(record);
            if (value.has_value())
            {
                AddToWorkspace(*value);
            }
        }
    }
    return SumWorkspace(quantity);
}

void ConservationLedger::AggregateQuantity(ConservedQuantity quantity)
{
    using Components = std::optional<ConservationVector3>;
    auto& result = m_Quantities[Index(quantity)];
    bool isInternalKnown = m_HasCompleteProducers[Index(quantity)];
    bool isExternalKnown = isInternalKnown;
    for (const auto index : m_Order)
    {
        const auto& record = m_Records[index];
        if (record.m_Quantity != quantity)
        {
            continue;
        }
        ++result.m_Records;
        if (IsInternal(record))
        {
            const bool isPairKnown = IsKnown(record.m_A) && IsKnown(record.m_B);
            isInternalKnown = isInternalKnown && isPairKnown;
            if (isPairKnown)
            {
                const auto a = ToComponents(record.m_A.m_Actual.m_Value);
                const auto b = ToComponents(record.m_B.m_Actual.m_Value);
                result.m_InternalMismatch += Magnitude(Add(a, b));
                result.m_InternalGross += Magnitude(a) + Magnitude(b);
            }
        }
        else
        {
            const auto view = GetExternalView(record);
            isExternalKnown = isExternalKnown && IsKnown(view.m_Owner);
            if (IsKnown(view.m_Owner))
            {
                result.m_ExternalGross += Magnitude(ToComponents(view.m_Owner.m_Actual.m_Value));
            }
        }
    }

    result.m_InternalImbalance = Sum(quantity, [](const ExchangeRecord& record) -> Components
    {
        if (IsInternal(record) == false || IsKnown(record.m_A) == false || IsKnown(record.m_B) == false)
        {
            return std::nullopt;
        }
        return Add(ToComponents(record.m_A.m_Actual.m_Value), ToComponents(record.m_B.m_Actual.m_Value));
    });

    const bool isScalar = IsScalar(quantity);
    const auto sumExternal = [&](auto selector)
    {
        return Sum(quantity, [&](const ExchangeRecord& record) -> Components
        {
            if (IsInternal(record))
            {
                return std::nullopt;
            }
            const auto view = GetExternalView(record);
            if (IsKnown(view.m_Owner) == false)
            {
                return std::nullopt;
            }
            return selector(view.m_Kind, ToComponents(view.m_Owner.m_Actual.m_Value));
        });
    };
    result.m_ExternalNet = sumExternal([](EndpointKind, ConservationVector3 value) -> Components
    {
        return value;
    });
    // スカラーは符号で流入と流出に分ける。ベクトルは方向を値に含むため、InまたはSourceへそのまま渡す。
    result.m_In = sumExternal([&](EndpointKind kind, ConservationVector3 value) -> Components
    {
        return kind == EndpointKind::Reservoir && (isScalar == false || value.m_X > 0.0)
            ? Components{value} : std::nullopt;
    });
    result.m_Out = sumExternal([&](EndpointKind kind, ConservationVector3 value) -> Components
    {
        return kind == EndpointKind::Reservoir && isScalar && value.m_X < 0.0
            ? Components{Negate(value)} : std::nullopt;
    });
    result.m_Source = sumExternal([&](EndpointKind kind, ConservationVector3 value) -> Components
    {
        return kind == EndpointKind::Source || (kind == EndpointKind::Sink && isScalar == false)
            ? Components{value} : std::nullopt;
    });
    result.m_Sink = sumExternal([&](EndpointKind kind, ConservationVector3 value) -> Components
    {
        return kind == EndpointKind::Sink && isScalar ? Components{Negate(value)} : std::nullopt;
    });

    bool isFinite = std::isfinite(result.m_InternalMismatch) && std::isfinite(result.m_InternalGross)
        && std::isfinite(result.m_ExternalGross);
    for (const auto* pSum : {&result.m_InternalImbalance, &result.m_ExternalNet, &result.m_In,
        &result.m_Out, &result.m_Source, &result.m_Sink})
    {
        isFinite = isFinite && pSum->m_Validity == Validity::Valid;
    }
    if (isFinite == false)
    {
        Fail(quantity, LedgerError::InvalidValue, Validity::ArithmeticOverflow);
    }

    // 内部と外部の欠落を分ける。内部だけが欠けた場合も、外部収支の残差は独立に確認できる。
    const bool hasFailed = result.m_Error != LedgerError::None;
    const auto failure = m_Failures[Index(quantity)];
    const auto internalValidity = hasFailed ? failure : isInternalKnown ? Validity::Valid : Validity::Missing;
    const auto externalValidity = hasFailed ? failure : isExternalKnown ? Validity::Valid : Validity::Missing;
    result.m_InternalImbalance.m_Validity = internalValidity;
    for (auto* pTerm : {&result.m_ExternalNet, &result.m_In, &result.m_Out, &result.m_Source, &result.m_Sink})
    {
        pTerm->m_Validity = externalValidity;
    }
    if (hasFailed)
    {
        result.m_Coverage = Coverage::Failed;
    }
    else if (isInternalKnown && isExternalKnown)
    {
        result.m_Coverage = Coverage::Complete;
    }
    else
    {
        result.m_Coverage = result.m_Records == 0 ? Coverage::Missing : Coverage::Partial;
    }
}

void ConservationLedger::AggregateOwners()
{
    for (std::size_t i = 0; i < m_Order.size(); ++i)
    {
        const auto& record = m_Records[m_Order[i]];
        for (const auto* pEndpoint : {&record.m_A, &record.m_B})
        {
            if (pEndpoint->m_Kind == EndpointKind::Owner)
            {
                m_OwnerEntries.push_back({pEndpoint->m_Id, record.m_Quantity, i, pEndpoint});
            }
        }
    }
    std::sort(m_OwnerEntries.begin(), m_OwnerEntries.end(), [](const OwnerEntry& a, const OwnerEntry& b)
    {
        return std::tie(a.m_OwnerId, a.m_Quantity, a.m_Order) < std::tie(b.m_OwnerId, b.m_Quantity, b.m_Order);
    });
    for (std::size_t first = 0; first < m_OwnerEntries.size();)
    {
        const auto owner = m_OwnerEntries[first].m_OwnerId;
        const auto quantity = m_OwnerEntries[first].m_Quantity;
        const auto& coverage = m_Quantities[Index(quantity)];
        // 他の所有者の欠落は影響しないが、producerの未完了と拒否は対象の所有者を特定できない。
        bool isKnown = m_HasCompleteProducers[Index(quantity)];
        ClearWorkspace();
        std::size_t last = first;
        for (; last < m_OwnerEntries.size() && m_OwnerEntries[last].m_OwnerId == owner
            && m_OwnerEntries[last].m_Quantity == quantity; ++last)
        {
            const auto& endpoint = *m_OwnerEntries[last].m_pEndpoint;
            if (IsKnown(endpoint))
            {
                AddToWorkspace(ToComponents(endpoint.m_Actual.m_Value));
            }
            else
            {
                isKnown = false;
            }
        }
        LedgerOwnerTotal total{owner, quantity, SumWorkspace(quantity)};
        if (coverage.m_Error != LedgerError::None)
        {
            total.m_Actual.m_Validity = m_Failures[Index(quantity)];
        }
        else if (total.m_Actual.m_Validity == Validity::Valid && isKnown == false)
        {
            total.m_Actual.m_Validity = Validity::Missing;
        }
        m_OwnerTotals.push_back(total);
        first = last;
    }
    // 記録への一時ポインタを残さず、Ledgerのコピー後も結果を安全に読めるようにする。
    m_OwnerEntries.clear();
}

void ConservationLedger::Reset()
{
    m_State = State::Idle;
    m_Owners.clear();
    m_Producers.clear();
    m_Records.clear();
    m_Order.clear();
    m_OwnerEntries.clear();
    m_OwnerTotals.clear();
    ClearWorkspace();
    m_Quantities = {};
    m_Failures = {};
    m_HasCompleteProducers = {};
    m_Rejected = 0;
}

bool ConservationLedger::IsSealed() const
{
    return m_State == State::Sealed;
}

std::size_t ConservationLedger::GetRecordCount() const
{
    return m_Records.size();
}

std::size_t ConservationLedger::GetRejectedCount() const
{
    return m_Rejected;
}

const LedgerQuantity* ConservationLedger::Find(ConservedQuantity quantity) const
{
    const auto index = Index(quantity);
    return m_State == State::Sealed && index < m_Quantities.size() ? &m_Quantities[index] : nullptr;
}

const LedgerOwnerTotal* ConservationLedger::FindOwner(std::uint64_t ownerId, ConservedQuantity quantity) const
{
    if (m_State != State::Sealed)
    {
        return nullptr;
    }
    const auto total = std::find_if(m_OwnerTotals.begin(), m_OwnerTotals.end(), [&](const LedgerOwnerTotal& value)
    {
        return value.m_OwnerId == ownerId && value.m_Quantity == quantity;
    });
    return total != m_OwnerTotals.end() ? &*total : nullptr;
}

std::optional<BudgetExchange> ConservationLedger::MakeBudgetExchange(ConservedQuantity quantity) const
{
    const auto* pQuantity = Find(quantity);
    if (pQuantity == nullptr)
    {
        return std::nullopt;
    }
    BudgetExchange exchange;
    exchange.m_Before = m_Interval.m_Before;
    exchange.m_After = m_Interval.m_After;
    exchange.m_Quantity = quantity;
    exchange.m_DefinitionId = pQuantity->m_DefinitionId;
    exchange.m_MembershipGeneration = m_Interval.m_MembershipGeneration;
    exchange.m_In = pQuantity->m_In;
    exchange.m_Source = pQuantity->m_Source;
    exchange.m_Out = pQuantity->m_Out;
    exchange.m_Sink = pQuantity->m_Sink;
    return exchange;
}

LedgerEvaluation EvaluateLedger(const ConservationLedger& ledger, ConservedQuantity quantity,
    const ConservationSnapshot& before, const ConservationSnapshot& after,
    double referenceScale, ConservationTolerance tolerance)
{
    LedgerEvaluation evaluation;
    const auto exchange = ledger.MakeBudgetExchange(quantity);
    if (exchange.has_value() == false)
    {
        evaluation.m_Budget.m_Error = BudgetError::IncompleteExchange;
        return evaluation;
    }
    const auto& result = *ledger.Find(quantity);

    evaluation.m_InternalValidity = result.m_InternalImbalance.m_Validity;
    if (evaluation.m_InternalValidity == Validity::Valid)
    {
        const auto threshold = EvaluateConservationThreshold(tolerance, result.m_InternalGross);
        evaluation.m_InternalValidity = threshold.m_Validity;
        evaluation.m_InternalThreshold = threshold.m_Value;
        if (threshold.m_Value.has_value())
        {
            evaluation.m_Internal = result.m_InternalMismatch <= *threshold.m_Value ? Verdict::Pass : Verdict::Fail;
        }
    }

    // 相殺したベクトル交換の規模を尺度に残す。不正な参照尺度は隠さずBudgetに拒否させる。
    const double scale = referenceScale >= 0.0 ? std::max(referenceScale, result.m_ExternalGross) : referenceScale;
    evaluation.m_Budget = EvaluateBudget({before, after, *exchange, scale}, tolerance);

    // 全域の残差がゼロでも、内部交換の欠落や不一致を合格にしない。
    if (evaluation.m_Internal != Verdict::NotEvaluated && evaluation.m_Budget.m_Verdict != Verdict::NotEvaluated)
    {
        evaluation.m_Overall = evaluation.m_Internal == Verdict::Pass && evaluation.m_Budget.m_Verdict == Verdict::Pass
            ? Verdict::Pass : Verdict::Fail;
    }
    return evaluation;
}

ConservationVector3 ComputeAngularImpulse(ConservationVector3 point, ConservationVector3 origin,
    ConservationVector3 impulse, ConservationVector3 pureAngularImpulse)
{
    const ConservationVector3 arm{point.m_X - origin.m_X, point.m_Y - origin.m_Y, point.m_Z - origin.m_Z};
    return {arm.m_Y * impulse.m_Z - arm.m_Z * impulse.m_Y + pureAngularImpulse.m_X,
        arm.m_Z * impulse.m_X - arm.m_X * impulse.m_Z + pureAngularImpulse.m_Y,
        arm.m_X * impulse.m_Y - arm.m_Y * impulse.m_X + pureAngularImpulse.m_Z};
}
}
