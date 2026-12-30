#pragma once

#include "Raven/Core/Base.h"

#include <cstddef>
#include <functional>
#include <string>

namespace Raven
{

class Scene;
class UIContext;
class UIElement;
class UIFontAtlas;
class UILabel;
class UISlider;
struct SceneSnapshotStatus;

// 巻き戻し（Muninn）の確認モードを操作するPanelです。
// 停止、フレームの選択、再開、取り消しをSceneへ要求し、履歴の量と拒否された理由を表示します。
// Sceneの参照は保持しません。要求は次のScene更新で処理されるため、表示は1フレーム遅れて変わります。
class RewindRavenPanel final
{
public:
    using SceneProvider = std::function<Scene*()>;

    bool Attach(UIContext& context, const Ref<UIFontAtlas>& font, SceneProvider sceneProvider);
    void Detach();
    void Update();
    void SetVisible(bool visible);

    bool IsAttached() const { return m_pRoot != nullptr; }
    UIElement* GetRootElement() const { return m_pRoot; }

    // ButtonとSliderから呼ぶ操作です。対象のSceneがない場合と、今は行えない操作の場合はfalseを返します。
    bool ToggleHistory();
    bool Stop();
    // 正の値で過去へ、負の値で新しい方へ移ります。端を超える場合は端のフレームを選びます。
    bool MoveFrame(int olderFrameCount);
    bool Resume();
    bool Cancel();

    UISlider* GetSlider() const { return m_pSlider; }
    const std::string& GetStateText() const { return m_StateText; }
    const std::string& GetMessageText() const { return m_MessageText; }

private:
    Scene* GetScene() const;
    void OnSliderChanged(float value);
    void SynchronizeSlider(std::size_t frameCount, std::size_t framesAgo);

    SceneProvider m_SceneProvider;
    UIElement* m_pRoot = nullptr;
    UILabel* m_pHistoryCaption = nullptr;
    UILabel* m_pStateLabel = nullptr;
    UILabel* m_pMemoryLabel = nullptr;
    UILabel* m_pMessageLabel = nullptr;
    UISlider* m_pSlider = nullptr;
    std::string m_StateText;
    std::string m_MessageText;
    bool m_IsSynchronizingSlider = false;
};

// 保存または復元が拒否された理由を、原因の名前と一緒に返します。成功している場合は空です。
std::string FormatRewindFailure(const SceneSnapshotStatus& status);

}
