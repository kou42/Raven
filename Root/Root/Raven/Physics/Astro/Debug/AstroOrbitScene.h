#pragma once

#include <array>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
namespace ph::tests
{
struct AstroOrbitSceneTests;
}

enum class AstroOrbitPreset
{
    StarPlanetMoon,
    FigureEight
};

// ============================================================================
// AstroOrbitScene
// ============================================================================
// AstroWorldの重力だけで動く3体の軌道を表示する検証用Sceneです。
//
// Tab : 恒星・惑星・衛星と、等質量3体の8の字軌道を切り替える
// R   : 現在の軌道を初期状態へ戻す
//
// 長さ、質量、重力定数はScene用の無次元単位です。TransformとRigidBodyがfloatで状態を保持するため、
// SI単位の天体の値は使いません。軌道はY = 0の平面に置きます。
class AstroOrbitScene final : public Scene
{
public:
    explicit AstroOrbitScene(Application& application);
    ~AstroOrbitScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;

private:
    friend struct ph::tests::AstroOrbitSceneTests;
    // 描画Resourceを作らずに物理と操作を確認するSelf Test用です。
    AstroOrbitScene();

    static constexpr std::size_t s_BodyCount = 3u;

    void CreateBodies(const Ref<Mesh>& mesh, const std::array<Ref<Material>, s_BodyCount>& materials);
    // 天体、重力定数、視点を指定した軌道の初期状態へ揃えます。リセットと切り替えの共通経路です。
    void ApplyPreset(AstroOrbitPreset preset);

    Application* m_pApplication = nullptr;
    ShaderLibrary m_Shaders;
    // Entityの所有者はSceneです。軌道を切り替えても作り直さず、状態だけを書き換えます。
    std::array<Entity, s_BodyCount> m_Bodies{};
    Entity m_Camera;
    AstroOrbitPreset m_Preset = AstroOrbitPreset::StarPlanetMoon;
};
}
