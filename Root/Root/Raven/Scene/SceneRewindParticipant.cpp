#include "Raven/Scene/SceneRewindParticipant.h"

#include <utility>

namespace Raven
{

SceneRewindRegistration::SceneRewindRegistration(std::weak_ptr<SceneRewindParticipantList> list, uint64_t id) noexcept
    : m_List(std::move(list))
    , m_Id(id)
{
}

SceneRewindRegistration::~SceneRewindRegistration()
{
    Reset();
}

SceneRewindRegistration::SceneRewindRegistration(SceneRewindRegistration&& other) noexcept
    : m_List(std::move(other.m_List))
    , m_Id(std::exchange(other.m_Id, 0u))
{
}

SceneRewindRegistration& SceneRewindRegistration::operator=(SceneRewindRegistration&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        m_List = std::move(other.m_List);
        m_Id = std::exchange(other.m_Id, 0u);
    }
    return *this;
}

void SceneRewindRegistration::Reset() noexcept
{
    if (const std::shared_ptr<SceneRewindParticipantList> list = m_List.lock(); list != nullptr)
    {
        std::erase_if(list->Entries, [this](const SceneRewindParticipantList::Entry& entry)
        {
            return entry.Id == m_Id;
        });
    }
    m_List.reset();
    m_Id = 0;
}

bool SceneRewindRegistration::IsRegistered() const
{
    return m_Id != 0 && m_List.expired() == false;
}

}
