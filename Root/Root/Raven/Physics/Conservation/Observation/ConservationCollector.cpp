#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <tuple>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;

constexpr std::size_t QuantityCount = static_cast<std::size_t>(ConservedQuantity::ElectricCharge) + 1;
constexpr std::size_t TermCount = static_cast<std::size_t>(EnergyTerm::Thermal) + 1;

// 同じ物理自由度を別adapterが別のownerで報告しても二重計上しない。
auto Order(const ConservationKey& key)
{
    return std::tie(key.m_Quantity, key.m_Term, key.m_DegreeId);
}

bool IsKeyValid(const ConservationKey& key)
{
    return key.m_OwnerId != 0 && key.m_DegreeId != 0
        && GetConservedQuantityInfo(key.m_Quantity).has_value()
        && static_cast<std::size_t>(key.m_Term) <= static_cast<std::size_t>(EnergyTerm::Thermal)
        && (key.m_Quantity == ConservedQuantity::Energy || key.m_Term == EnergyTerm::Total);
}

struct Sum
{
    double m_Total = 0.0;
    double m_Correction = 0.0;

    bool Add(double value)
    {
        // Neumaier補償和。入力順は固定し、相殺前の中間overflowも失敗にする。
        const double next = m_Total + value;
        if (std::isfinite(next) == false)
        {
            return false;
        }
        const double error = std::abs(m_Total) >= std::abs(value)
            ? (m_Total - next) + value : (value - next) + m_Total;
        m_Correction += error;
        m_Total = next;
        return std::isfinite(m_Correction) && std::isfinite(m_Total + m_Correction);
    }

    double Value() const
    {
        return m_Total + m_Correction;
    }
};

struct Accumulator
{
    Sum m_X;
    Sum m_Y;
    Sum m_Z;

    Validity Add(ConservedQuantity quantity, const ObservationValue& value)
    {
        const auto info = GetConservedQuantityInfo(quantity);
        if (info->m_Kind == ConservationValueKind::Scalar)
        {
            const double* pScalar = std::get_if<double>(&value);
            if (pScalar == nullptr)
            {
                return Validity::InvalidInput;
            }
            if (std::isfinite(*pScalar) == false)
            {
                return Validity::NonFinite;
            }
            if (quantity == ConservedQuantity::Mass && *pScalar < 0.0)
            {
                return Validity::InvalidInput;
            }
            return m_X.Add(*pScalar) ? Validity::Valid : Validity::ArithmeticOverflow;
        }

        const auto* pVector = std::get_if<ConservationVector3>(&value);
        if (pVector == nullptr)
        {
            return Validity::InvalidInput;
        }
        if (std::isfinite(pVector->m_X) == false || std::isfinite(pVector->m_Y) == false
            || std::isfinite(pVector->m_Z) == false)
        {
            return Validity::NonFinite;
        }
        return m_X.Add(pVector->m_X) && m_Y.Add(pVector->m_Y) && m_Z.Add(pVector->m_Z)
            ? Validity::Valid : Validity::ArithmeticOverflow;
    }

    void Publish(ConservationQuantityCoverage& result) const
    {
        if (result.m_Coverage == Coverage::Failed || result.m_Measured == 0)
        {
            return;
        }
        if (std::holds_alternative<ConservationVector3>(result.m_Value))
        {
            result.m_Value = ConservationVector3{m_X.Value(), m_Y.Value(), m_Z.Value()};
        }
        else
        {
            result.m_Value = m_X.Value();
        }
        result.m_Validity = Validity::Valid;
        result.m_Coverage = result.m_Measured == result.m_Expected ? Coverage::Complete : Coverage::Partial;
    }
};

void Fail(ConservationQuantityCoverage& result, CollectionError error, Validity validity)
{
    result.m_Coverage = Coverage::Failed;
    result.m_Error = error;
    result.m_Validity = validity;
}

// 入力の添字をOrderの順に並べる。
// 観測は質点ごとに各量を渡すため、量と項で分けるだけで順序が揃うことが多い。揃わない場合だけ比較で並べ替える。
template <typename TGetKey>
void SortByKey(std::vector<std::size_t>& order, std::size_t count, TGetKey getKey)
{
    constexpr std::size_t GroupCount = QuantityCount * TermCount + 1;
    const auto getGroup = [&](std::size_t index)
    {
        const ConservationKey& key = getKey(index);
        const auto quantity = static_cast<std::size_t>(key.m_Quantity);
        const auto term = static_cast<std::size_t>(key.m_Term);
        // 範囲外のkeyは呼び出し側が拒否する。ここでは配列の外へ書かないことだけを保証する。
        return quantity < QuantityCount && term < TermCount ? quantity * TermCount + term : GroupCount - 1;
    };
    std::array<std::size_t, GroupCount> offsets{};
    for (std::size_t i = 0; i < count; ++i)
    {
        ++offsets[getGroup(i)];
    }
    std::exclusive_scan(offsets.begin(), offsets.end(), offsets.begin(), std::size_t{0});
    order.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        order[offsets[getGroup(i)]++] = i;
    }
    const auto isLess = [&](std::size_t a, std::size_t b)
    {
        return Order(getKey(a)) < Order(getKey(b));
    };
    if (std::is_sorted(order.begin(), order.end(), isLess) == false)
    {
        std::sort(order.begin(), order.end(), isLess);
    }
}
}

ConservationCollector::ConservationCollector(std::size_t capacity)
    : m_Capacity(capacity)
{
    m_ExpectedOrder.reserve(capacity);
    m_InputOrder.reserve(capacity);
}

ConservationSnapshot ConservationCollector::Collect(const ConservationSelection& selection,
    std::span<const ConservationContribution> contributions)
{
    ConservationSnapshot snapshot;
    snapshot.m_Stamp = selection.m_Stamp;
    snapshot.m_MembershipGeneration = selection.m_MembershipGeneration;
    auto& quantities = snapshot.m_Quantities;
    auto& terms = snapshot.m_EnergyTerms;
    std::array<Accumulator, 5> sums;
    std::array<Accumulator, 4> termSums;
    const auto reject = [&](CollectionError error, Validity validity)
    {
        snapshot.m_Error = error;
        for (auto& result : quantities)
        {
            Fail(result, error, validity);
        }
        for (auto& result : terms)
        {
            Fail(result, error, validity);
        }
        return snapshot;
    };
    const auto invalid = [&]()
    {
        return reject(CollectionError::InvalidSelection, Validity::InvalidInput);
    };
    const auto stampValidity = selection.m_Stamp.Validate();
    if (stampValidity != Validity::Valid)
    {
        return reject(CollectionError::InvalidSelection, stampValidity);
    }
    if (selection.m_Expected.size() > m_Capacity || contributions.size() > m_Capacity)
    {
        return reject(CollectionError::CapacityExceeded, Validity::InvalidInput);
    }

    for (std::size_t i = 0; i < quantities.size(); ++i)
    {
        if (GetConservedQuantityInfo(static_cast<ConservedQuantity>(i))->m_Kind == ConservationValueKind::Vector)
        {
            quantities[i].m_Value = ConservationVector3{};
        }
    }
    for (const auto& empty : selection.m_VerifiedEmpty)
    {
        const auto index = static_cast<std::size_t>(empty.m_Quantity);
        if (index >= quantities.size() || empty.m_DefinitionId == 0 || quantities[index].m_Coverage != Coverage::Missing)
        {
            return invalid();
        }
        auto& result = quantities[index];
        result.m_DefinitionId = empty.m_DefinitionId;
        result.m_Validity = Validity::Valid;
        result.m_Coverage = Coverage::Complete;
    }
    for (const auto quantity : selection.m_Unsupported)
    {
        const auto index = static_cast<std::size_t>(quantity);
        if (index >= quantities.size() || quantities[index].m_Coverage != Coverage::Missing)
        {
            return invalid();
        }
        quantities[index].m_Coverage = Coverage::Unsupported;
    }

    const auto expected = selection.m_Expected;
    SortByKey(m_ExpectedOrder, expected.size(), [&](std::size_t index) -> const ConservationKey&
    {
        return expected[index].m_Key;
    });
    bool hasEnergyTerms = false;
    bool hasTotalEnergy = false;
    const ConservationKey* pPrevious = nullptr;
    for (const auto index : m_ExpectedOrder)
    {
        const auto& item = expected[index];
        const auto& key = item.m_Key;
        if (IsKeyValid(key) == false || item.m_DefinitionId == 0
            || (pPrevious != nullptr && Order(*pPrevious) == Order(key)))
        {
            return invalid();
        }
        pPrevious = &key;
        auto& result = quantities[static_cast<std::size_t>(key.m_Quantity)];
        if (result.m_Coverage != Coverage::Missing
            || (result.m_DefinitionId != 0 && result.m_DefinitionId != item.m_DefinitionId))
        {
            return invalid();
        }
        result.m_DefinitionId = item.m_DefinitionId;
        ++result.m_Expected;
        if (key.m_Quantity == ConservedQuantity::Energy)
        {
            if (key.m_Term == EnergyTerm::Total)
            {
                hasTotalEnergy = true;
            }
            else
            {
                hasEnergyTerms = true;
                auto& term = terms[static_cast<std::size_t>(key.m_Term) - 1];
                term.m_DefinitionId = item.m_DefinitionId;
                ++term.m_Expected;
            }
        }
    }
    // 総量と内訳を同じ選択に混ぜると、同じ仕事や場の寄与を二度加算してしまう。
    if (hasTotalEnergy && hasEnergyTerms)
    {
        return invalid();
    }

    SortByKey(m_InputOrder, contributions.size(), [&](std::size_t index) -> const ConservationKey&
    {
        return contributions[index].m_Source.m_Key;
    });
    auto next = m_ExpectedOrder.begin();
    for (std::size_t position = 0; position < m_InputOrder.size(); ++position)
    {
        const auto index = m_InputOrder[position];
        const auto& input = contributions[index];
        const auto& source = input.m_Source;
        const auto& key = source.m_Key;
        if (IsKeyValid(key) == false)
        {
            return reject(CollectionError::UnexpectedContribution, Validity::InvalidInput);
        }
        const auto quantity = static_cast<std::size_t>(key.m_Quantity);
        auto& result = quantities[quantity];
        const auto term = static_cast<std::size_t>(key.m_Term);
        const auto fail = [&](CollectionError error, Validity validity)
        {
            if (snapshot.m_Error == CollectionError::None)
            {
                snapshot.m_Error = error;
            }
            if (result.m_Coverage != Coverage::Failed)
            {
                Fail(result, error, validity);
            }
            if (term != 0)
            {
                Fail(terms[term - 1], error, validity);
            }
        };
        // 重複群は全件を拒否する。先頭の入力だけを採用すると順序で測定件数が変わる。
        if ((position > 0 && Order(contributions[m_InputOrder[position - 1]].m_Source.m_Key) == Order(key))
            || (position + 1 < m_InputOrder.size()
                && Order(contributions[m_InputOrder[position + 1]].m_Source.m_Key) == Order(key)))
        {
            fail(CollectionError::Duplicate, Validity::InvalidInput);
            continue;
        }
        while (next != m_ExpectedOrder.end() && Order(expected[*next].m_Key) < Order(key))
        {
            ++next;
        }
        if (next == m_ExpectedOrder.end() || expected[*next].m_Key != key)
        {
            fail(CollectionError::UnexpectedContribution, Validity::InvalidInput);
            continue;
        }
        const auto& target = expected[*next];
        if (source.m_DefinitionId != target.m_DefinitionId
            || source.m_OwnerGeneration != target.m_OwnerGeneration
            || source.m_ProducerGeneration != target.m_ProducerGeneration
            || selection.m_Stamp.Matches(input.m_Stamp) == false)
        {
            fail(CollectionError::Incompatible, Validity::IncompatibleContext);
            continue;
        }
        if (input.m_Validity == Validity::Missing)
        {
            continue;
        }
        if (input.m_Validity != Validity::Valid)
        {
            fail(CollectionError::InvalidValue, input.m_Validity);
            continue;
        }
        auto& accumulator = term == 0 ? sums[quantity] : termSums[term - 1];
        const auto validity = accumulator.Add(key.m_Quantity, input.m_Value);
        if (validity != Validity::Valid)
        {
            fail(CollectionError::InvalidValue, validity);
            continue;
        }
        ++result.m_Measured;
        if (term != 0)
        {
            ++terms[term - 1].m_Measured;
        }
    }

    for (std::size_t i = 0; i < terms.size(); ++i)
    {
        termSums[i].Publish(terms[i]);
    }
    for (std::size_t i = 0; i < quantities.size(); ++i)
    {
        auto& result = quantities[i];
        if (i == static_cast<std::size_t>(ConservedQuantity::Energy) && hasEnergyTerms)
        {
            // 内訳だけではモデルの全項が揃ったと証明できない。総量は比較不可のままにする。
            if (result.m_Coverage != Coverage::Failed && result.m_Measured != 0)
            {
                result.m_Coverage = Coverage::Partial;
            }
            continue;
        }
        sums[i].Publish(result);
    }
    return snapshot;
}
}
