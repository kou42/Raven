#pragma once

#include "Raven/Scene/Scene.h"
#include "Raven/Renderer/Shader/Shader.h"
#include <array>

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

    static constexpr int s_Columns = 10;
    static constexpr int s_Rows = 6;
    // Scene が Entity を所有し、壁は初期配置と参照だけを保持します。
    std::array<Block, s_Columns * s_Rows> m_Wall{};
    Application& m_Application;
    ShaderLibrary m_Shaders;
    Entity m_Camera;
    bool m_IsOblique = false;
};
}
