#include "Raven/Scene/Tests/SceneRewindHistorySelfTests.h"
#include "Raven/Physics/Astro/Gravity/DirectGravitySolver.h"
#include "Raven/Scene/SceneRewindHistory.h"

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace Raven::tests
{
namespace
{
struct RewindCounterComponent
{
    int Value = 0;
};

struct RewindSharedComponent
{
    std::shared_ptr<int> Value;
};

void Require(bool condition, const char* pMessage)
{
    if (condition == false)
    {
        throw std::runtime_error(std::string("Scene rewind history self-test failed: ") + pMessage);
    }
}

// 更新のたびにCounterを1進めるSceneです。派生クラスの値は巻き戻しの対象外のため、値はComponentに置きます。
class CountingScene final : public Scene
{
public:
    CountingScene()
        : m_Counter(CreateEntity("Counter"))
    {
        AddComponent<RewindCounterComponent>(m_Counter.GetIndex());
    }

    int GetCount()
    {
        return GetComponent<RewindCounterComponent>(m_Counter.GetIndex()).Value;
    }

    void Advance(int frameCount)
    {
        for (int frame = 0; frame < frameCount; ++frame)
        {
            OnUpdate(GetFixedPhysicsDeltaTime());
        }
    }

    Entity GetCounter() const { return m_Counter; }
    void SetPaused(bool isPaused) { m_IsPaused = isPaused; }

protected:
    void OnUpdateGame(float) override
    {
        if (m_IsPaused == false)
        {
            ++GetComponent<RewindCounterComponent>(m_Counter.GetIndex()).Value;
        }
    }
    bool ShouldUpdateSimulation() const override { return m_IsPaused == false; }

private:
    Entity m_Counter;
    bool m_IsPaused = false;
};

struct LayerRecord
{
    int NotificationCount = 0;
    int CountAtNotification = -1;
};

class RecordingLayer final : public Layer
{
public:
    explicit RecordingLayer(LayerRecord& record)
        : m_Record(record)
    {
    }
    void OnSceneRewound(Scene& scene) override
    {
        ++m_Record.NotificationCount;
        m_Record.CountAtNotification = static_cast<CountingScene&>(scene).GetCount();
    }

private:
    LayerRecord& m_Record;
};

std::size_t GetFrameCount(const Scene& scene)
{
    return scene.GetRewindHistory()->GetStatistics().FrameCount;
}

void TestDisabled()
{
    CountingScene scene;
    scene.Advance(3);
    Require(scene.GetRewindHistory() == nullptr, "the rewind is disabled by default");
    Require(scene.RequestRewind(0u) == false, "a request is rejected while disabled");
    SceneRewindSettings settings;
    settings.MaxFrameCount = 0u;
    Require(scene.EnableRewind(settings) == false, "a zero frame limit is rejected");
    settings.MaxFrameCount = 1u;
    settings.MaxByteCount = 0u;
    Require(scene.EnableRewind(settings) == false, "a zero byte limit is rejected");
    Require(scene.GetRewindHistory() == nullptr, "a rejected setting keeps the rewind disabled");
}

void TestFrameLimitAndRewind()
{
    CountingScene scene;
    LayerRecord record;
    scene.PushLayer(CreateScope<RecordingLayer>(record));
    SceneRewindSettings settings;
    settings.MaxFrameCount = 5u;
    Require(scene.EnableRewind(settings) == true, "the rewind is enabled");
    Require(scene.RequestRewind(0u) == false, "an empty history has nothing to restore");
    scene.Advance(8);
    Require(GetFrameCount(scene) == 5u, "the frame limit is kept");
    Require(scene.RequestRewind(5u) == false, "a discarded frame is rejected");

    // 要求した時点では戻さず、次の更新の先頭で戻します。
    Require(scene.RequestRewind(3u) == true, "a frame in the history is accepted");
    Require(scene.GetCount() == 8, "the request does not change the scene immediately");
    scene.Advance(1);
    Require(record.NotificationCount == 1, "the layer is notified once");
    Require(record.CountAtNotification == 5, "the layer is notified before the scene is updated");
    Require(scene.GetCount() == 6, "the update continues from the restored frame");
    Require(GetFrameCount(scene) == 3u, "the discarded future is removed and the new frame is added");
    Require(scene.RequestRewind(3u) == false, "the removed future is not available");
    scene.Advance(1);
    Require(scene.GetCount() == 7 && record.NotificationCount == 1, "a request is applied only once");

    // 後の要求が、先の要求を置き換えます。
    Require(scene.RequestRewind(0u) == true, "the first request is accepted");
    Require(scene.RequestRewind(2u) == true, "the second request is accepted");
    scene.Advance(1);
    Require(record.CountAtNotification == 5, "the last request is used");

    scene.DisableRewind();
    scene.Advance(1);
    Require(scene.GetRewindHistory() == nullptr, "the rewind is disabled");
}

void TestPause()
{
    CountingScene scene;
    Require(scene.EnableRewind(SceneRewindSettings{}) == true, "the rewind is enabled");
    scene.Advance(4);
    scene.SetPaused(true);
    scene.Advance(10);
    Require(GetFrameCount(scene) == 4u, "paused updates are not captured");
    Require(scene.RequestRewind(2u) == true, "a request is accepted while paused");
    scene.Advance(1);
    Require(scene.GetCount() == 2, "the scene is restored and stays paused");
    Require(scene.RequestRewind(0u) == true, "the restored frame becomes the latest frame");
    scene.Advance(1);
    Require(scene.GetCount() == 2, "the latest frame can be restored again");
    scene.SetPaused(false);
    scene.Advance(1);
    Require(scene.GetCount() == 3, "the scene resumes from the restored frame");
}

void TestByteLimit()
{
    CountingScene probe;
    Require(probe.EnableRewind(SceneRewindSettings{}) == true, "the probe is enabled");
    probe.Advance(3);
    const std::size_t bytesPerFrame = probe.GetRewindHistory()->GetStatistics().ByteCount / 3u;

    CountingScene scene;
    SceneRewindSettings settings;
    settings.MaxByteCount = bytesPerFrame * 6u;
    Require(scene.EnableRewind(settings) == true, "the rewind is enabled");
    for (int frame = 0; frame < 40; ++frame)
    {
        // Entityを増やし、1フレームの容量が変わる場合も上限を守ることを確認します。
        scene.CreateEntity("Added");
        scene.Advance(1);
        const SceneRewindStatistics statistics = scene.GetRewindHistory()->GetStatistics();
        Require(statistics.ByteCount <= settings.MaxByteCount, "the byte limit is kept after a capture");
        if (frame % 7 == 6 && statistics.FrameCount > 1u)
        {
            Require(scene.RequestRewind(1u) == true, "a frame is requested under the byte limit");
            scene.Advance(1);
            Require(scene.GetRewindHistory()->GetStatistics().ByteCount <= settings.MaxByteCount,
                "the byte limit is kept after a restore");
        }
    }
    Require(scene.GetRewindHistory()->GetStatistics().CapacityDiscardCount > 0u, "frames are discarded by the byte limit");

    // フレーム数を実質無制限にして、byte数だけで制限できます。
    settings.MaxFrameCount = static_cast<std::size_t>(-1);
    settings.MaxByteCount = SceneRewindSettings{}.MaxByteCount;
    Require(scene.EnableRewind(settings) == true, "an unlimited frame count is accepted");
    scene.Advance(2);
    Require(GetFrameCount(scene) == 2u, "frames are kept without a frame limit");

    settings.MaxByteCount = 1u;
    Require(scene.EnableRewind(settings) == true, "a tiny byte limit is accepted");
    scene.Advance(2);
    Require(GetFrameCount(scene) == 0u, "a frame larger than the limit is not kept");
    Require(scene.GetRewindHistory()->GetStatistics().ByteCount == 0u, "no memory is kept beyond the limit");
}

void TestRejection()
{
    // 独自の重力Solverは内部状態を写せないため、設定している間は保存も復元も拒否されます。
    ph::DirectGravitySolver customGravity;
    CountingScene scene;
    Require(scene.EnableRewind(SceneRewindSettings{}) == true, "the rewind is enabled");
    scene.Advance(3);
    // 復元だけが拒否される場合は、Sceneも履歴も変えません。
    Require(scene.RequestRewind(2u) == true, "a frame is requested");
    scene.SetPaused(true);
    scene.GetPhysicsSimulationWorld().GetAstroWorld().SetGravitySolver(&customGravity);
    scene.Advance(1);
    Require(scene.GetRewindHistory()->GetLastRestoreStatus().Result == SceneSnapshotResult::UnsupportedPhysics,
        "the rejected restore is reported");
    Require(scene.GetCount() == 3 && GetFrameCount(scene) == 3u, "a rejected restore keeps the scene and the history");
    Require(scene.GetRewindHistory()->HasRequest() == false, "a rejected request is not repeated");

    // 保存できないフレームが入ると、途中の抜けた履歴になるため全体を捨てます。
    scene.SetPaused(false);
    scene.Advance(2);
    Require(scene.GetRewindHistory()->GetLastCaptureStatus().Result == SceneSnapshotResult::UnsupportedPhysics,
        "the rejected capture is reported");
    Require(GetFrameCount(scene) == 0u, "the history is discarded after a rejected capture");
    scene.GetPhysicsSimulationWorld().GetAstroWorld().SetGravitySolver(nullptr);
    scene.Advance(2);
    Require(GetFrameCount(scene) == 2u, "the history restarts when the scene is supported again");
    Require(scene.RequestRewind(1u) == true, "the restarted history accepts a request");
    scene.Advance(1);
    Require(scene.GetCount() == 7, "the restarted history is restored");
}

void TestLifetime()
{
    auto resource = std::make_shared<int>(1);
    CountingScene scene;
    Require(scene.EnableRewind(SceneRewindSettings{}) == true, "the rewind is enabled");
    scene.AddComponent<RewindSharedComponent>(scene.GetCounter().GetIndex()).Value = resource;
    scene.Advance(3);
    Require(resource.use_count() == 5, "each frame shares the resource");
    scene.RemoveComponent<RewindSharedComponent>(scene.GetCounter().GetIndex());
    Require(resource.use_count() == 4, "the history keeps the resource alive");
    scene.OnDestroy();
    Require(resource.use_count() == 1, "the history is released when the scene is destroyed");
    Require(scene.GetRewindHistory() == nullptr, "the rewind is disabled when the scene is destroyed");
}
}

void RunSceneRewindHistorySelfTests()
{
    TestDisabled();
    TestFrameLimitAndRewind();
    TestPause();
    TestByteLimit();
    TestRejection();
    TestLifetime();
}
}
