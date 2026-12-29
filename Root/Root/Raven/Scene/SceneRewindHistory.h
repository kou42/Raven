#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "Raven/Scene/SceneSnapshot.h"

namespace Raven
{

struct SceneRewindSettings
{
    // 60フレームは、60 fpsで約1秒分です。最新のフレームも1つと数えるため、最大で59フレーム前へ戻せます。
    std::size_t MaxFrameCount = 60u;
    // SceneSnapshot::GetAllocatedBytes()で計算した概算値の合計に対する上限です。
    std::size_t MaxByteCount = 128u * 1024u * 1024u;
};

struct SceneRewindStatistics
{
    std::size_t FrameCount = 0;
    // 再利用のために残している領域と、復元用の作業領域も含む概算値です。
    std::size_t ByteCount = 0;
    // 容量の上限に達したために、フレーム数の上限より早く捨てたフレームの累計です。
    uint64_t CapacityDiscardCount = 0;
};

// 1つのSceneの直近の状態を保存し、指定したフレーム数だけ前へ戻します。Sceneが所有します。
//
// 0フレーム前は、最後に保存した状態です。保存はSceneの更新1回につき1回で、停止中の更新は数えません。
// 保存した状態は共有参照を持つため、履歴が残っている間はMeshやMaterialなども解放されません。
class SceneRewindHistory final
{
public:
    explicit SceneRewindHistory(const SceneRewindSettings& settings);

    // 更新が完了した状態を履歴へ追加し、上限を超えた分を古い順に捨てます。
    // 保存できないSceneでは、途中が抜けた履歴を残さないために、それまでの履歴もすべて捨てます。
    void Capture(const Scene& scene);

    // 次のApplyRequest()で戻すフレームを予約します。履歴にない場合は予約せずfalseを返します。
    // 予約済みの場合は、新しい要求で置き換えます。
    bool Request(std::size_t framesAgo);

    // 予約があれば復元し、戻した時点より後の履歴を捨てます。Sceneを変更した場合だけtrueを返します。
    // 復元を拒否された場合、Sceneと履歴は変わらず、予約だけがなくなります。
    bool ApplyRequest(Scene& scene);

    // すべての履歴と予約を捨て、領域も解放します。
    void Clear();

    bool HasRequest() const;
    const SceneRewindSettings& GetSettings() const;
    SceneRewindStatistics GetStatistics() const;
    const SceneSnapshotStatus& GetLastCaptureStatus() const;
    const SceneSnapshotStatus& GetLastRestoreStatus() const;

private:
    struct Frame
    {
        std::unique_ptr<SceneSnapshot> Snapshot;
        std::size_t ByteCount = 0;
    };

    // 新しいフレームに使う領域を選びます。上限に達する場合は、最も古いフレームの領域を再利用します。
    Frame AcquireFrame();
    void DiscardOverCapacity();

    SceneRewindSettings m_Settings;
    // 古い順に並べます。要素は所有ポインターだけなので、先頭の削除で動く量は小さく抑えられます。
    std::vector<Frame> m_Frames;
    // 復元で捨てたフレームの領域です。次の保存で上書きするまで、内容も残ります。
    std::vector<Frame> m_SpareFrames;
    SceneSnapshot m_Workspace;
    std::size_t m_WorkspaceByteCount = 0;
    std::size_t m_ByteCount = 0;
    std::size_t m_LastFrameByteCount = 0;
    uint64_t m_CapacityDiscardCount = 0;
    std::optional<std::size_t> m_RequestedFramesAgo;
    SceneSnapshotStatus m_LastCaptureStatus;
    SceneSnapshotStatus m_LastRestoreStatus;
};

}
