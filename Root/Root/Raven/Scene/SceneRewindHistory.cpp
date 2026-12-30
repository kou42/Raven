#include "Raven/Scene/SceneRewindHistory.h"

#include <algorithm>
#include <utility>

namespace Raven
{

SceneRewindHistory::SceneRewindHistory(const SceneRewindSettings& settings)
    : m_Settings(settings)
{
    // 保存と復元の途中で配列を拡張しないように、所有ポインターの領域だけを先に確保します。
    // byte数だけで制限するために大きなフレーム数を指定された場合は、必要になった時点で拡張します。
    constexpr std::size_t MaxReservedFrameCount = 1024u;
    const std::size_t reservedCount = std::min(settings.MaxFrameCount, MaxReservedFrameCount);
    m_Frames.reserve(reservedCount);
    m_SpareFrames.reserve(reservedCount);
}

void SceneRewindHistory::Capture(const Scene& scene)
{
    Frame frame;
    try
    {
        frame = AcquireFrame();
        m_LastCaptureStatus = frame.Snapshot->Capture(scene);
    }
    catch (...)
    {
        // このフレームだけが抜けた履歴を残すと、「Nフレーム前」の意味が変わってしまいます。
        Clear();
        throw;
    }
    if (m_LastCaptureStatus.IsSucceeded() == false)
    {
        // 保存できない間も毎フレーム呼ばれるため、空の領域を1つだけ残して確保を繰り返さないようにします。
        Clear();
        frame.Snapshot->Clear();
        frame.ByteCount = frame.Snapshot->GetAllocatedBytes();
        m_ByteCount = frame.ByteCount;
        m_SpareFrames.push_back(std::move(frame));
        return;
    }

    frame.ByteCount = frame.Snapshot->GetAllocatedBytes();
    m_LastFrameByteCount = frame.ByteCount;
    m_ByteCount += frame.ByteCount;
    m_Frames.push_back(std::move(frame));
    DiscardOverCapacity();
}

SceneRewindHistory::Frame SceneRewindHistory::AcquireFrame()
{
    const auto takeOldest = [this]()
    {
        Frame frame = std::move(m_Frames.front());
        m_Frames.erase(m_Frames.begin());
        m_ByteCount -= frame.ByteCount;
        return frame;
    };
    if (m_Frames.size() >= m_Settings.MaxFrameCount)
    {
        return takeOldest();
    }
    if (m_SpareFrames.empty() == false)
    {
        Frame frame = std::move(m_SpareFrames.back());
        m_SpareFrames.pop_back();
        m_ByteCount -= frame.ByteCount;
        return frame;
    }
    // 直前のフレームと同じ大きさなら上限を超える場合は、確保してから捨てる代わりに領域を再利用します。
    if (m_Frames.empty() == false && m_ByteCount + m_LastFrameByteCount > m_Settings.MaxByteCount)
    {
        ++m_CapacityDiscardCount;
        return takeOldest();
    }
    Frame frame;
    frame.Snapshot = std::make_unique<SceneSnapshot>();
    return frame;
}

void SceneRewindHistory::DiscardOverCapacity()
{
    while (m_ByteCount > m_Settings.MaxByteCount)
    {
        // 戻る先として使えない領域から先に解放します。
        if (m_SpareFrames.empty() == false)
        {
            m_ByteCount -= m_SpareFrames.back().ByteCount;
            m_SpareFrames.pop_back();
        }
        else if (m_WorkspaceByteCount > 0u)
        {
            m_ByteCount -= m_WorkspaceByteCount;
            m_WorkspaceByteCount = 0u;
            m_Workspace = SceneSnapshot{};
        }
        else if (m_Frames.empty() == false)
        {
            m_ByteCount -= m_Frames.front().ByteCount;
            m_Frames.erase(m_Frames.begin());
            ++m_CapacityDiscardCount;
        }
        else
        {
            return;
        }
    }
}

bool SceneRewindHistory::Request(std::size_t framesAgo)
{
    if (framesAgo >= m_Frames.size())
    {
        return false;
    }
    m_Request = PendingRequest{ RequestType::Rewind, framesAgo };
    return true;
}

bool SceneRewindHistory::RequestPreview(std::size_t framesAgo)
{
    if (framesAgo >= m_Frames.size())
    {
        return false;
    }
    m_Request = PendingRequest{ RequestType::Preview, framesAgo };
    return true;
}

bool SceneRewindHistory::RequestResume()
{
    // フレームを選んだ直後に再開した場合も、まだ表示していない選択を優先します。
    if (m_Request.has_value() == true && m_Request->Type != RequestType::Rewind)
    {
        m_Request->Type = RequestType::Resume;
        return true;
    }
    if (m_PreviewedFramesAgo.has_value() == false)
    {
        return false;
    }
    m_Request = PendingRequest{ RequestType::Resume, *m_PreviewedFramesAgo };
    return true;
}

bool SceneRewindHistory::RequestCancel()
{
    if (m_PreviewedFramesAgo.has_value() == false
        && (m_Request.has_value() == false || m_Request->Type == RequestType::Rewind))
    {
        return false;
    }
    m_Request = PendingRequest{ RequestType::Cancel, 0u };
    return true;
}

bool SceneRewindHistory::ApplyRequest(Scene& scene)
{
    if (m_Request.has_value() == false)
    {
        return false;
    }
    const PendingRequest request = *m_Request;
    // 例外が発生した場合も、同じ要求を次のフレームで繰り返しません。
    m_Request.reset();
    if (request.FramesAgo >= m_Frames.size())
    {
        return false;
    }

    // 確認モードに入る前のSceneは、最後に保存したフレームの状態です。
    // 表示中のフレームは復元せず、確認中に編集した値を残します。
    const bool isRestoreRequired = request.Type == RequestType::Rewind
        || request.FramesAgo != m_PreviewedFramesAgo.value_or(0u);
    if (isRestoreRequired == true && RestoreFrame(scene, request.FramesAgo) == false)
    {
        return false;
    }

    if (request.Type == RequestType::Preview)
    {
        m_PreviewedFramesAgo = request.FramesAgo;
        return isRestoreRequired;
    }
    // 戻した後の更新は別の結果になり得るため、捨てた未来へは戻れないようにします。取り消しは最新のフレームへ戻ります。
    DiscardNewerFrames(request.FramesAgo);
    m_PreviewedFramesAgo.reset();
    return isRestoreRequired;
}

bool SceneRewindHistory::RestoreFrame(Scene& scene, std::size_t framesAgo)
{
    const std::size_t frameIndex = m_Frames.size() - 1u - framesAgo;
    m_LastRestoreStatus = m_Frames[frameIndex].Snapshot->Restore(scene, m_Workspace);
    m_ByteCount -= m_WorkspaceByteCount;
    m_WorkspaceByteCount = m_Workspace.GetAllocatedBytes();
    m_ByteCount += m_WorkspaceByteCount;
    // 上限を超えた場合は、フレームより先に作業領域を解放します。確認モードで戻る先は減りません。
    DiscardOverCapacity();
    return m_LastRestoreStatus.IsSucceeded();
}

void SceneRewindHistory::DiscardNewerFrames(std::size_t framesAgo)
{
    // 領域の解放は1フレームの時間を超え得るため、ここでは解放せずに次の保存で再利用します。
    for (std::size_t index = 0u; index < framesAgo; ++index)
    {
        m_SpareFrames.push_back(std::move(m_Frames.back()));
        m_Frames.pop_back();
    }
}

void SceneRewindHistory::Clear()
{
    m_Frames.clear();
    m_SpareFrames.clear();
    m_Workspace = SceneSnapshot{};
    m_WorkspaceByteCount = 0u;
    m_ByteCount = 0u;
    m_LastFrameByteCount = 0u;
    m_Request.reset();
    m_PreviewedFramesAgo.reset();
}

bool SceneRewindHistory::HasRequest() const
{
    return m_Request.has_value();
}

std::optional<std::size_t> SceneRewindHistory::GetPreviewedFramesAgo() const
{
    return m_PreviewedFramesAgo;
}

const SceneRewindSettings& SceneRewindHistory::GetSettings() const
{
    return m_Settings;
}

SceneRewindStatistics SceneRewindHistory::GetStatistics() const
{
    return { m_Frames.size(), m_ByteCount, m_CapacityDiscardCount };
}

const SceneSnapshotStatus& SceneRewindHistory::GetLastCaptureStatus() const
{
    return m_LastCaptureStatus;
}

const SceneSnapshotStatus& SceneRewindHistory::GetLastRestoreStatus() const
{
    return m_LastRestoreStatus;
}

}
