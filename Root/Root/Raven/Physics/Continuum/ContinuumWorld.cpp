#include "Raven/Physics/Continuum/ContinuumWorld.h"

#include <algorithm>

namespace Raven::ph::continuum
{
ContinuumWorld::~ContinuumWorld()
{
    Clear();
}

bool ContinuumWorld::RegisterParticipant(ContinuumDynamicsParticipant& participant)
{
    if (participant.m_pWorld != nullptr)
    {
        return false;
    }
    m_Participants.push_back(&participant);
    participant.m_pWorld = this;
    return true;
}

bool ContinuumWorld::UnregisterParticipant(ContinuumDynamicsParticipant& participant)
{
    const auto iterator = std::find(m_Participants.begin(), m_Participants.end(), &participant);
    if (iterator == m_Participants.end())
    {
        return false;
    }
    m_Participants.erase(iterator);
    participant.m_pWorld = nullptr;
    return true;
}

void ContinuumWorld::Clear()
{
    for (ContinuumDynamicsParticipant* pParticipant : m_Participants)
    {
        pParticipant->m_pWorld = nullptr;
    }
    m_Participants.clear();
}

std::size_t ContinuumWorld::GetParticipantCount() const
{
    return m_Participants.size();
}

void ContinuumWorld::StepSimulation(const ContinuumStepInput& input)
{
    for (ContinuumDynamicsParticipant* pParticipant : m_Participants)
    {
        pParticipant->StepSimulation(input);
    }
}

void ContinuumWorld::SynchronizeOutputs()
{
    for (ContinuumDynamicsParticipant* pParticipant : m_Participants)
    {
        pParticipant->SynchronizeOutputs();
    }
}
}
