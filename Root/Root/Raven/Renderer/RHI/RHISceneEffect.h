#pragma once

#include "Raven/Core/Base.h"

#include <string>

namespace Raven
{

class RHIDevice;
class RHISceneCommandList;

// 1つのViewへ重ねる画面単位の処理を、GPU Resourceの準備後に記録するための値です。
// 記録はRendererが次の順序で1回ずつ呼びます。生成済みのFrameが破棄された場合は呼びません。
class RHISceneEffectFrame
{
public:
    virtual ~RHISceneEffectFrame() = default;

    // 重ねる前に必要なoff-screen Passです。BeginOffscreenSequence()の内側で呼びます。
    // 各Passは自分でBegin/Endします。このViewの描画結果はまだ読めません。
    virtual bool RecordPasses(RHISceneCommandList& commands) = 0;
    // 不透明・半透明の物体を描いた後、Debug Lineより前に、Viewの描画先へ重ねます。
    // 描画先のDepthは物体の描画結果を保持しています。
    virtual bool RecordComposite(RHISceneCommandList& commands) = 0;
};

// Sceneの更新中にRenderer::SubmitSceneEffect()へ渡す、CPU側のSnapshotです。
class RHISceneEffect
{
public:
    virtual ~RHISceneEffect() = default;

    // Frameの記録を始める前に、Pipeline・描画先・Bufferを生成します。
    // 描くものがない場合と生成に失敗した場合はnullptrを返し、Frameの残りの描画は続けます。
    // 失敗の理由は実装が保持し、呼び出し元のSceneが代わりの表示を選びます。
    virtual Ref<RHISceneEffectFrame> Prepare(RHIDevice& device) = 0;
    // 描画先やDeviceが共通のScene命令を受け付けないため、Prepareを呼べないことを伝えます。
    virtual void Reject(const std::string& reason) = 0;
};

} // namespace Raven
