#pragma once

#include "Raven/Scene/Scene.h"
#include "Raven/Renderer/Shader/Shader.h"
#include <array>
#include <optional>

namespace Raven
{
class Application;

class DestructionWallScene final : public Scene
{
public:
    explicit DestructionWallScene(Application& application);
    void OnCreate() override;
    void OnRender() override;

    void OnEvent(Event& event) override;

private:
    struct Block
    {
        Entity m_Entity;
        math::Vec3 m_InitialCenter;
    };

    struct WallHit
    {
        Entity m_Block;
        math::Vec3 m_Point;
        math::Vec3 m_Direction;
        math::Vec3 m_Normal;
    };

    void Shoot(float x, float y);
    void DrawHit(const WallHit& hit);

    static constexpr float s_Radius = 0.8f;
    static constexpr float s_Range = 100.0f;
    static constexpr int s_Columns = 10;
    static constexpr int s_Rows = 6;
    // Scene が Entity を所有し、壁は初期配置と参照だけを保持します。
    std::array<Block, s_Columns * s_Rows> m_Wall{};
    Application& m_Application;
    ShaderLibrary m_Shaders;
    Entity m_Camera;
    Ref<Mesh> m_Cube;
    Ref<Material> m_MarkerMaterial;
    // このデモでは壁が1枚なので、所属を確認したブロックの Entity で命中先を識別します。
    std::optional<WallHit> m_Hit;
    bool m_IsOblique = false;
};
}
