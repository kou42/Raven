#pragma once

namespace Raven::ph
{

template <class ContactType, class GetIndex>
void ConnectContacts(
    RigidBodySleepIslands& islands,
    const std::vector<ContactType>& current,
    const std::vector<ContactType>& previous,
    GetIndex&& getIndex)
{
    const auto isSolid = [](const ContactType& contact)
    {
        return contact.IsTrigger == false && contact.PointCount > 0;
    };
    for (const ContactType& contact : current)
    {
        if (isSolid(contact) == true)
        {
            islands.Connect(getIndex(contact, true), getIndex(contact, false));
        }
    }
    if (islands.HasSleepingBody() == false)
    {
        return;
    }

    const auto disturb = [&](const ContactType& contact)
    {
        islands.Disturb(getIndex(contact, true));
        islands.Disturb(getIndex(contact, false));
    };
    const auto isSleeping = [&](const ContactType& contact)
    {
        return islands.IsSleeping(getIndex(contact, true)) || islands.IsSleeping(getIndex(contact, false));
    };

    std::vector<bool> isMatched(previous.size(), false);
    // 接触の順序は前のStepとほぼ同じため、前回見つけた位置の次から探します。
    std::size_t cursor = 0;
    for (const ContactType& contact : current)
    {
        if (isSolid(contact) == false || isSleeping(contact) == false)
        {
            continue;
        }
        bool isFound = false;
        for (std::size_t offset = 0; offset < previous.size() && isFound == false; ++offset)
        {
            const std::size_t index = (cursor + offset) % previous.size();
            const ContactType& candidate = previous[index];
            const bool isSameOrder = contact.A == candidate.A && contact.B == candidate.B;
            const bool isReversed = contact.A == candidate.B && contact.B == candidate.A;
            if ((isSameOrder == false && isReversed == false) || isSolid(candidate) == false)
            {
                continue;
            }
            isFound = true;
            isMatched[index] = true;
            cursor = index + 1u;
            if (HasSleepingContactChanged(contact, candidate, isSameOrder) == true)
            {
                disturb(contact);
            }
        }
        if (isFound == false)
        {
            disturb(contact);
        }
    }

    // 支えを失った剛体が、Sleepしたまま空中に残らないようにします。
    for (std::size_t index = 0; index < previous.size(); ++index)
    {
        if (isMatched[index] == false && isSolid(previous[index]) == true)
        {
            disturb(previous[index]);
        }
    }
}

template <class ContactType, class GetIndex>
void MarkSleepingContacts(const RigidBodySleepIslands& islands, std::vector<ContactType>& contacts, GetIndex&& getIndex)
{
    for (ContactType& contact : contacts)
    {
        const std::uint32_t a = getIndex(contact, true);
        const std::uint32_t b = getIndex(contact, false);
        contact.IsSleeping = (islands.IsSleeping(a) || islands.IsSleeping(b))
            && islands.IsAwake(a) == false && islands.IsAwake(b) == false;
    }
}

} // namespace Raven::ph
