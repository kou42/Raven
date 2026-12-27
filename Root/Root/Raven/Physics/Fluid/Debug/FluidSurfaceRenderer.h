#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"

namespace Raven
{
class Shader;

namespace ph
{
struct FluidParticle;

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
// OpenGLだけに対応します。粒子は読み取るだけで、計算結果を変更しません。
class FluidSurfaceRenderer
{
public:
    // particleRadiusは描画用の球の半径です。隣の球と重なるよう、粒子の間隔の半分より大きくします。
    explicit FluidSurfaceRenderer(float particleRadius);
    ~FluidSurfaceRenderer();
    FluidSurfaceRenderer(const FluidSurfaceRenderer&) = delete;
    FluidSurfaceRenderer& operator=(const FluidSurfaceRenderer&) = delete;

    // ShaderとGPU Resourceを用意します。OpenGL Contextが有効な状態で呼び出します。
    // 失敗した場合はfalseを返し、以後のDrawは何もしません。
    bool Initialize();

    // 不透明な物体を描いた後に呼び出します。現在の描画先とViewportへ重ね、変更したGL状態は元へ戻します。
    void Draw(std::span<const FluidParticle> particles, const math::Mat4& view, const math::Mat4& projection);

    // 最後に取得できたGPU時間です。まだ取得できていない場合は負の値を返します。
    double GetGpuMilliseconds() const { return m_GpuMilliseconds; }

private:
    // 平滑化の幅は画素単位で決まります。作業用の画像の高さに上限を設け、画面を大きくしても
    // 粒のつなぎ目が同じようにならされ、計算量も増え続けないようにします。
    static constexpr std::uint32_t s_MaximumTargetHeight = 540u;
    static constexpr int s_SmoothingIterations = 50;
    // GPUの完了を待たずに読めるよう、数フレーム分の計測を順番に使います。
    static constexpr std::size_t s_QueryCount = 4u;

    bool ResizeTargets(std::uint32_t width, std::uint32_t height);
    void ReleaseTargets();
    void UploadParticles(std::span<const FluidParticle> particles);
    void DrawParticlePasses(const math::Mat4& view, const math::Mat4& projection);
    // 結果を保持しているTextureの番号を返します。
    std::uint32_t SmoothDepth(const math::Mat4& projection);
    void BeginGpuTimer();
    void EndGpuTimer();

    float m_ParticleRadius = 0.0f;
    float m_DepthLimit = 0.0f;
    bool m_IsReady = false;

    Ref<Shader> m_DepthShader;
    Ref<Shader> m_ThicknessShader;
    Ref<Shader> m_SmoothShader;
    Ref<Shader> m_CompositeShader;

    std::uint32_t m_ParticleArray = 0u;
    std::uint32_t m_ParticleBuffer = 0u;
    std::uint32_t m_ScreenArray = 0u;
    std::vector<math::Vec3> m_Positions;

    std::uint32_t m_Width = 0u;
    std::uint32_t m_Height = 0u;
    // 平滑化で読み書きを交互に入れ替えるため、奥行きは2枚持ちます。
    std::array<std::uint32_t, 2u> m_DepthTextures{};
    std::array<std::uint32_t, 2u> m_DepthTargets{};
    std::uint32_t m_ThicknessTexture = 0u;
    std::uint32_t m_ThicknessTarget = 0u;
    std::uint32_t m_DepthStencil = 0u;

    std::array<std::uint32_t, s_QueryCount> m_Queries{};
    std::uint64_t m_QueryBegin = 0u;
    std::uint64_t m_QueryEnd = 0u;
    bool m_IsTiming = false;
    double m_GpuMilliseconds = -1.0;
};
}
}
