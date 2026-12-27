#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathMatrix.h"

namespace Raven::ph
{
struct FluidParticle;
class FluidSurfaceResources;

enum class FluidSurfaceState
{
    // まだ一度も準備していません。
    Pending = 0,
    Ready,
    // 必要な形式・Shader・描画先のどれかを用意できませんでした。
    Unavailable
};

// ============================================================================
// FluidSurfaceRenderer
// ============================================================================
// 粒子を1枚のつながった水面として、描画済みのSceneへ重ねます。Meshは作りません。
//
// 1. 奥行き : 粒子を球として描き、視点から水面までの距離を記録する
// 2. 厚み   : 球を通り抜ける長さを加算する
// 3. 平滑化 : 曲率流で球のつなぎ目をならす
//             (van der Laan, Green, Sainz, "Screen Space Fluid Rendering with Curvature Flow", 2009)
// 4. 合成   : 奥行きから水面の向きを求めて色を付け、深度テストを通して重ねる
//
// 1から3は物体を描く前に別の描画先へ記録し、4だけを物体の後に記録します。
// 粒子は読み取るだけで、計算結果を変更しません。
class FluidSurfaceRenderer
{
public:
    // particleRadiusは描画用の球の半径です。隣の球と重なるよう、粒子の間隔の半分より大きくします。
    explicit FluidSurfaceRenderer(float particleRadius);
    ~FluidSurfaceRenderer();
    FluidSurfaceRenderer(const FluidSurfaceRenderer&) = delete;
    FluidSurfaceRenderer& operator=(const FluidSurfaceRenderer&) = delete;

    // Renderer::BeginScene(camera)からEndSceneまでの間に呼び出します。粒子の位置を複写し、
    // 現在のSceneの描画領域と同じ縦横比で重ねます。GPU ResourceはFrameの準備時に生成します。
    // Unavailableの間は何も登録しません。
    void Submit(std::span<const FluidParticle> particles, const math::Mat4& view, const math::Mat4& projection);

    FluidSurfaceState GetState() const;
    // Unavailableになった理由です。それ以外の状態では空です。
    const std::string& GetFailureReason() const;
    // Unavailableを取り消し、次のSubmitで生成をやり直します。
    void Retry();

    // 4段階の合計のGPU時間です。GPUの完了は待ちません。まだ取得できていない場合は負の値を返します。
    double GetGpuMilliseconds() const;

private:
    // 準備済みのFrameも参照するため共有します。GPU Resourceは最後の参照と共に解放します。
    Ref<FluidSurfaceResources> m_Resources;
};
}
