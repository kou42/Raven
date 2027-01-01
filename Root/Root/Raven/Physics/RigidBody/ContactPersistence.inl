#pragma once

namespace Raven::ph
{

template <class ContactType, class GetView>
ContactPersistenceStatistics RestoreContactImpulses(
    std::vector<ContactType>& current,
    const std::vector<ContactType>& previous,
    GetView&& getView)
{
    ContactPersistenceStatistics statistics{};
    for (ContactType& contact : current)
    {
        if (contact.IsTrigger || contact.PointCount == 0)
        {
            continue;
        }

        // 前フレームの接触点と現在の接触点を対応付け、同じ接触として再利用できるかを確認します。
        for (const ContactType& candidate : previous)
        {
            // 接触ペアの順序が入れ替わっていても、同じ接触として扱います。
            const bool isSameOrder = contact.A == candidate.A && contact.B == candidate.B;
            const bool isReversed = contact.A == candidate.B && contact.B == candidate.A;
            if (candidate.IsTrigger || candidate.PointCount == 0 || (isSameOrder == false && isReversed == false))
            {
                continue;
            }

            // 法線が大きく変化した接触は同じContactとして再利用しません。
            if (HasSimilarContactNormal(contact, candidate, isSameOrder) == false)
            {
                continue;
            }

            ++statistics.ManifoldCount;
            statistics.PointCount += TransferContactImpulses(
                contact, candidate, isSameOrder, getView(contact.A), getView(contact.B));
            break;
        }
    }
    return statistics;
}

} // namespace Raven::ph
