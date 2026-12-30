#include "Raven/Lab/Core/LabSession.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace Raven::lab
{
namespace
{
// 操作を試すための例示用の点です。負の座標と原点の両側を含めます。
constexpr std::array<std::array<double, 2>, 6> ExamplePositions
{{
    { -40.0, -20.0 },
    { -25.0, 25.0 },
    { 0.0, 0.0 },
    { 15.0, -30.0 },
    { 30.0, 20.0 },
    { 45.0, -5.0 }
}};
}

LabSession::LabSession()
{
    m_Input = CreateExampleInput();
}

bool LabSession::IsValidPosition(const math::DVec2& position)
{
    return std::isfinite(position.x) == true && std::isfinite(position.y) == true
        && std::abs(position.x) <= s_MaxCoordinate && std::abs(position.y) <= s_MaxCoordinate;
}

bool LabSession::IsValidRegion(const LabRegion& region)
{
    return IsValidPosition(region.m_Minimum) == true && IsValidPosition(region.m_Maximum) == true
        && region.m_Maximum.x - region.m_Minimum.x >= s_MinRegionSize
        && region.m_Maximum.y - region.m_Minimum.y >= s_MinRegionSize;
}

bool LabSession::IsValidInput(const LabInput& input)
{
    const bool isKnownMethod = std::find(LabGeometryMethods.begin(), LabGeometryMethods.end(), input.m_Method)
        != LabGeometryMethods.end();
    if (input.m_Points.size() > s_MaxPointCount || IsValidRegion(input.m_Region) == false
        || input.m_Seed > s_MaxSeed || isKnownMethod == false)
    {
        return false;
    }
    std::unordered_set<std::uint64_t> ids;
    for (const LabPoint& point : input.m_Points)
    {
        if (point.m_Id.IsValid() == false || point.m_Id.m_Value > s_MaxPointId
            || IsValidPosition(point.m_Position) == false || input.m_Region.Contains(point.m_Position) == false
            || std::find(LabTeams.begin(), LabTeams.end(), point.m_Team) == LabTeams.end()
            || ids.insert(point.m_Id.m_Value).second == false)
        {
            return false;
        }
    }
    return true;
}

bool LabSession::SelectPoint(LabPointId id)
{
    if (id.IsValid() == true && m_Input.Find(id) == nullptr)
    {
        return false;
    }
    if (m_SelectedPointId == id)
    {
        return true;
    }
    // 移動中の点と選択が食い違わないように、未確定の移動は先に取り消します。
    CancelMove();
    m_SelectedPointId = id;
    MarkChanged();
    return true;
}

bool LabSession::AddPoint(const math::DVec2& position)
{
    if (CheckEditablePosition(position) == false)
    {
        return false;
    }
    if (m_Input.m_Points.size() >= s_MaxPointCount || m_NextPointId > s_MaxPointId)
    {
        return Reject("Point limit reached");
    }
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    const LabPointId id{ m_NextPointId };
    LabInput next = m_Input;
    next.m_Points.push_back(LabPoint{ id, position, LabTeam::None });
    // Undoで点が消えてもこのIDは再利用しません。
    ++m_NextPointId;
    return Commit(LabCommandType::AddPoint, std::move(next), id);
}

bool LabSession::MovePoint(LabPointId id, const math::DVec2& position)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (CheckEditablePosition(position) == false)
    {
        return false;
    }
    LabInput next = m_Input;
    const auto point = std::find_if(next.m_Points.begin(), next.m_Points.end(),
        [id](const LabPoint& candidate) { return candidate.m_Id == id; });
    if (point == next.m_Points.end())
    {
        return Reject("Point does not exist");
    }
    point->m_Position = position;
    return Commit(LabCommandType::MovePoint, std::move(next), m_SelectedPointId);
}

bool LabSession::RemovePoint(LabPointId id)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (m_Input.Find(id) == nullptr)
    {
        return Reject("Point does not exist");
    }
    LabInput next = m_Input;
    std::erase_if(next.m_Points, [id](const LabPoint& point) { return point.m_Id == id; });
    return Commit(LabCommandType::RemovePoint, std::move(next), m_SelectedPointId);
}

bool LabSession::SetPointTeam(LabPointId id, LabTeam team)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    LabInput next = m_Input;
    const auto point = std::find_if(next.m_Points.begin(), next.m_Points.end(),
        [id](const LabPoint& candidate) { return candidate.m_Id == id; });
    if (point == next.m_Points.end())
    {
        return Reject("Point does not exist");
    }
    point->m_Team = team;
    if (IsValidInput(next) == false)
    {
        return Reject("Team is unknown");
    }
    return Commit(LabCommandType::SetTeam, std::move(next), m_SelectedPointId);
}

bool LabSession::SetRegion(const LabRegion& region)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (IsValidRegion(region) == false)
    {
        return Reject("Region must have a positive width and height");
    }
    for (const LabPoint& point : m_Input.m_Points)
    {
        if (region.Contains(point.m_Position) == false)
        {
            return Reject("Point " + std::to_string(point.m_Id.m_Value) + " would be outside the region");
        }
    }
    LabInput next = m_Input;
    next.m_Region = region;
    return Commit(LabCommandType::SetRegion, std::move(next), m_SelectedPointId);
}

bool LabSession::SetMethod(LabGeometryMethod method)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    LabInput next = m_Input;
    next.m_Method = method;
    if (IsValidInput(next) == false)
    {
        return Reject("Method is unknown");
    }
    return Commit(LabCommandType::SetMethod, std::move(next), m_SelectedPointId);
}

bool LabSession::ResetToExample()
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (m_NextPointId > s_MaxPointId - ExamplePositions.size())
    {
        return Reject("Point limit reached");
    }
    LabInput next = CreateExampleInput();
    next.m_Method = m_Input.m_Method;
    return Commit(LabCommandType::Reset, std::move(next), LabPointId{});
}

bool LabSession::LoadExample(LabInput input)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (input.m_Points.size() > s_MaxPointCount || m_NextPointId > s_MaxPointId - input.m_Points.size())
    {
        return Reject("Point limit reached");
    }
    std::uint64_t nextPointId = m_NextPointId;
    for (LabPoint& point : input.m_Points)
    {
        point.m_Id = LabPointId{ nextPointId };
        ++nextPointId;
    }
    input.m_Method = m_Input.m_Method;
    if (IsValidInput(input) == false)
    {
        return Reject("Example is invalid");
    }
    m_NextPointId = nextPointId;
    return Commit(LabCommandType::LoadExample, std::move(input), LabPointId{});
}

bool LabSession::ReplaceInput(const LabInput& input)
{
    if (IsMoving() == true)
    {
        return Reject("A point is being moved");
    }
    if (IsValidInput(input) == false)
    {
        return Reject("Input is invalid");
    }
    for (const LabPoint& point : input.m_Points)
    {
        m_NextPointId = std::max(m_NextPointId, point.m_Id.m_Value + 1u);
    }
    return Commit(LabCommandType::ReplaceInput, input, LabPointId{});
}

bool LabSession::BeginMove(LabPointId id)
{
    const LabPoint* pPoint = m_Input.Find(id);
    if (IsMoving() == true || pPoint == nullptr)
    {
        return false;
    }
    m_MovingPoint = *pPoint;
    m_SelectedPointId = id;
    MarkChanged();
    return true;
}

bool LabSession::UpdateMove(const math::DVec2& position)
{
    if (IsMoving() == false || IsValidPosition(position) == false)
    {
        return false;
    }
    m_MovingPoint->m_Position = position;
    MarkChanged();
    return true;
}

bool LabSession::EndMove()
{
    if (IsMoving() == false)
    {
        return false;
    }
    const LabPoint point = *m_MovingPoint;
    m_MovingPoint.reset();
    MarkChanged();
    return MovePoint(point.m_Id, point.m_Position);
}

void LabSession::CancelMove()
{
    if (IsMoving() == true)
    {
        m_MovingPoint.reset();
        MarkChanged();
    }
}

math::DVec2 LabSession::GetDisplayPosition(const LabPoint& point) const
{
    if (IsMoving() == true && m_MovingPoint->m_Id == point.m_Id)
    {
        return m_MovingPoint->m_Position;
    }
    return point.m_Position;
}

bool LabSession::Undo()
{
    if (CanUndo() == false)
    {
        return false;
    }
    LabCommand command = std::move(m_UndoCommands.back());
    m_UndoCommands.pop_back();
    ApplyInput(command.m_Before, std::string("Undo: ") + ToString(command.m_Type));
    m_RedoCommands.push_back(std::move(command));
    return true;
}

bool LabSession::Redo()
{
    if (CanRedo() == false)
    {
        return false;
    }
    LabCommand command = std::move(m_RedoCommands.back());
    m_RedoCommands.pop_back();
    ApplyInput(command.m_After, std::string("Redo: ") + ToString(command.m_Type));
    m_UndoCommands.push_back(std::move(command));
    return true;
}

bool LabSession::PublishResult(LabResultSnapshot result)
{
    if (result.m_Run.m_InputRevision != m_Revision)
    {
        return false;
    }
    m_Result = std::move(result);
    MarkChanged();
    return true;
}

bool LabSession::IsResultCurrent() const
{
    return m_Result.has_value() == true && m_Result->m_Run.m_InputRevision == m_Revision;
}

bool LabSession::Commit(LabCommandType type, LabInput next, LabPointId selectedPointId)
{
    if (next == m_Input)
    {
        // 値が変わらない操作で履歴やRevisionを増やすと、計算結果が不要に古くなります。
        return true;
    }
    LabCommand command{ type, m_Input, std::move(next) };
    m_SelectedPointId = selectedPointId;
    ApplyInput(command.m_After, ToString(type));
    m_UndoCommands.push_back(std::move(command));
    if (m_UndoCommands.size() > s_MaxHistoryCount)
    {
        m_UndoCommands.pop_front();
    }
    m_RedoCommands.clear();
    return true;
}

bool LabSession::Reject(std::string message)
{
    m_LastStatus = LabStatus::InvalidInput;
    m_LastMessage = std::move(message);
    MarkChanged();
    return false;
}

bool LabSession::CheckEditablePosition(const math::DVec2& position)
{
    if (IsValidPosition(position) == false)
    {
        return Reject("Position is outside the supported range");
    }
    if (m_Input.m_Region.Contains(position) == false)
    {
        return Reject("Position is outside the region");
    }
    return true;
}

void LabSession::ApplyInput(const LabInput& input, std::string message)
{
    m_Input = input;
    if (m_Input.Find(m_SelectedPointId) == nullptr)
    {
        m_SelectedPointId = {};
    }
    ++m_Revision;
    m_LastStatus = LabStatus::Ready;
    m_LastMessage = std::move(message);
    MarkChanged();
}

LabInput LabSession::CreateExampleInput()
{
    LabInput input;
    for (const std::array<double, 2>& position : ExamplePositions)
    {
        input.m_Points.push_back(LabPoint{ LabPointId{ m_NextPointId }, math::DVec2(position[0], position[1]), LabTeam::None });
        ++m_NextPointId;
    }
    return input;
}

void LabSession::MarkChanged()
{
    ++m_ChangeSerial;
}

}
