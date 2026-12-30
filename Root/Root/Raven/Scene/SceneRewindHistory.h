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
//
// 確認モードでは、履歴を捨てずに過去のフレームを表示します。Sceneは更新を止め、保存も行いません。
// 表示中のフレームを再び選んでも復元しないため、確認中に編集した値は残ります。別のフレームを選ぶと失われます。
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

    // 次のApplyRequest()で確認モードに入り、指定したフレームを表示する予約をします。履歴にない場合はfalseを返します。
    bool RequestPreview(std::size_t framesAgo);
    // 確認中のフレームから再開する予約をします。それより後の履歴を捨てます。確認モードでない場合はfalseを返します。
    bool RequestResume();
    // 最後に保存した状態へ戻して確認モードを終える予約をします。履歴は捨てません。確認モードでない場合はfalseを返します。
    bool RequestCancel();

    // 予約があれば処理します。Sceneを変更した場合だけtrueを返します。確認モード以外では、戻した時点より後の履歴を捨てます。
    // 復元を拒否された場合、Scene、履歴、確認モードは変わらず、予約だけがなくなります。
    bool ApplyRequest(Scene& scene);

    // すべての履歴と予約を捨て、領域も解放します。
    void Clear();

    bool HasRequest() const;
    // 確認モードで表示しているフレームです。確認モードでない場合は値を持ちません。
    std::optional<std::size_t> GetPreviewedFramesAgo() const;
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

    enum class RequestType
    {
        Rewind,
        Preview,
        Resume,
        Cancel
    };

    struct PendingRequest
    {
        RequestType Type = RequestType::Rewind;
        std::size_t FramesAgo = 0;
    };

    // 新しいフレームに使う領域を選びます。上限に達する場合は、最も古いフレームの領域を再利用します。
    Frame AcquireFrame();
    void DiscardOverCapacity();
    bool RestoreFrame(Scene& scene, std::size_t framesAgo);
    void DiscardNewerFrames(std::size_t framesAgo);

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
    std::optional<PendingRequest> m_Request;
    std::optional<std::size_t> m_PreviewedFramesAgo;
    SceneSnapshotStatus m_LastCaptureStatus;
    SceneSnapshotStatus m_LastRestoreStatus;
};

}
