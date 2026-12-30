#include "Raven/AI/Policy/RulePolicy.h"

#include <cmath>

namespace Raven::ai
{
PolicySchema CreateTrackingPolicySchema()
{
    experiment::FeatureSpec goal;
    goal.m_Name = "goal_relative_position";
    goal.m_Unit = "m";
    goal.m_Frame = "world_xz";
    goal.m_Dimension = 2;
    goal.m_Minimum = -100.0;
    goal.m_Maximum = 100.0;

    experiment::FeatureSpec velocity = goal;
    velocity.m_Name = "velocity";
    velocity.m_Unit = "m/s";
    velocity.m_Minimum = -20.0;
    velocity.m_Maximum = 20.0;

    experiment::ActionSpec move;
    move.m_Name = "move";
    move.m_Unit = "1";
    move.m_Frame = "world_xz";
    move.m_Dimension = 2;
    move.m_Minimum = -1.0;
    move.m_Maximum = 1.0;

    experiment::ActionSpec run;
    run.m_Name = "run";
    run.m_Unit = "1";
    run.m_Frame = "none";
    run.m_Dimension = 1;
    run.m_Minimum = 0.0;
    run.m_Maximum = 1.0;

    PolicySchema schema;
    schema.m_Schema.m_Features = { goal, velocity };
    schema.m_Schema.m_Actions = { move, run };
    schema.m_ActionKinds = { ActionKind::UnitVector, ActionKind::Binary };
    return schema;
}

bool TrackingRuleConfig::IsValid() const
{
    return std::isfinite(m_ArrivalRadius) && m_ArrivalRadius >= 0.0 && std::isfinite(m_RunDistance) && m_RunDistance >= 0.0
        && std::isfinite(m_PositionGain) && m_PositionGain > 0.0 && std::isfinite(m_VelocityDamping) && m_VelocityDamping >= 0.0;
}

RulePolicy::RulePolicy(const TrackingRuleConfig& config)
    : m_Config(config)
    , m_Schema(CreateTrackingPolicySchema())
{
}

PolicyResult RulePolicy::Evaluate(const experiment::Observation& observation) const
{
    PolicyResult result;
    if (m_Config.IsValid() == false)
    {
        return result;
    }
    result.m_Status = observation.Validate(m_Schema.m_Schema);
    if (result.m_Status != experiment::ExperimentStatus::Success)
    {
        return result;
    }
    const double goalX = observation.m_Values[0];
    const double goalZ = observation.m_Values[1];
    const double distance = std::hypot(goalX, goalZ);
    if (distance <= m_Config.m_ArrivalRadius)
    {
        result.m_Action.m_Values = { 0.0, 0.0, 0.0 };
        return result;
    }
    double moveX = m_Config.m_PositionGain * goalX - m_Config.m_VelocityDamping * observation.m_Values[2];
    double moveZ = m_Config.m_PositionGain * goalZ - m_Config.m_VelocityDamping * observation.m_Values[3];
    const double length = std::hypot(moveX, moveZ);
    if (length > 1.0)
    {
        moveX /= length;
        moveZ /= length;
    }
    result.m_Action.m_Values = { moveX, moveZ, distance > m_Config.m_RunDistance ? 1.0 : 0.0 };
    return result;
}
}
