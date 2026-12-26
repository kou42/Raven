#pragma once

#include "Raven/Scene/Scene.h"
#include "Raven/Renderer/Shader/Shader.h"
#include <array>
#include <optional>
#include <chrono>
#include <vector>

namespace Raven
{
class Application;
namespace ph::tests
{
struct DestructionWallTests;
}

class DestructionWallScene final : public Scene
{
public:
    explicit DestructionWallScene(Application& application);
    void OnCreate() override;
    void OnRender() override;

    void OnEvent(Event& event) override;

protected:
    void OnUpdateGame(float dt) override;
    void OnBeforePhysicsStep() override;
    void OnAfterPhysicsStep() override;

private:
    friend struct ph::tests::DestructionWallTests;
    DestructionWallScene() = default;

    static constexpr int s_FragmentCount = 4;
    struct FragmentShape
    {
        Ref<MeshGeometry> m_Geometry;
        Ref<Mesh> m_Mesh;
        math::Vec3 m_Center;
        math::Vec3 m_HalfExtents;
        float m_MassFraction = 0.0f;
    };

    struct Block
    {
        Entity m_Entity;
        math::Vec3 m_InitialCenter;
        std::array<int, 4> m_Neighbors{};
        int m_NeighborCount = 0;
        std::array<Entity, s_FragmentCount> m_Fragments{};
        bool m_IsReleased = false;
    };

    struct WallHit
    {
        Entity m_Block;
        math::Vec3 m_Point;
        math::Vec3 m_Direction;
        math::Vec3 m_Normal;
    };

    void CreateWall(const Ref<Material>& light, const Ref<Material>& dark, const Ref<Material>& floorMaterial);
    bool BuildFragmentShapes();
    void ReleaseBlock(Block& block, const math::Vec3& impulse, const math::Vec3& point);
    void ResetWall();
    void Shoot(float x, float y);
    void QueueHit(const WallHit& hit);
    void ApplyHit(const WallHit& hit);
    void ReleaseUnsupportedBlocks();
    void DrawHit(const WallHit& hit);
    void EmitEffects(const WallHit& hit, int releasedCount);
    void DrawEffects();

    struct Particle
    {
        math::Vec3 m_Position;
        math::Vec3 m_Velocity;
        float m_Age = 0.0f;
        float m_Size = 0.0f;
    };

    static constexpr float s_DustLifetime = 0.4f;
    static constexpr float s_ChipLifetime = 0.6f;
    static constexpr int s_DustLimit = 96;
    static constexpr int s_ChipLimit = 48;
    static constexpr int s_FadeSteps = 8;
    // 描画だけに使う固定長の領域です。物理ワールドに登録しないため射線を遮りません。
    std::array<Particle, s_DustLimit> m_Dust{};
    std::array<Particle, s_ChipLimit> m_Chips{};
    int m_DustCount = 0;
    int m_ChipCount = 0;
    unsigned int m_EffectSequence = 0;
    bool m_EffectsEnabled = true;
    Ref<Mesh> m_DustMesh;
    Ref<Material> m_ChipMaterial;
    std::array<Ref<Material>, s_FadeSteps> m_DustMaterials{};

    float m_Radius = 0.8f;
    float m_Impulse = 3.0f;
    float m_Mass = 1.0f;
    static constexpr float s_Range = 100.0f;
    static constexpr int s_Columns = 10;
    static constexpr int s_Rows = 6;
    // Scene が Entity を所有し、壁は初期配置と参照だけを保持します。
    std::array<Block, s_Columns * s_Rows> m_Wall{};
    // 壁の生成から次のリセットまでの累計です。
    int m_DirectCount = 0;
    int m_CollapseCount = 0;
    Application* m_pApplication = nullptr;
    ShaderLibrary m_Shaders;
    Entity m_Camera;
    Entity m_Floor;
    std::array<FragmentShape, s_FragmentCount> m_Shapes{};
    bool m_UseFragments = false;
    Ref<Mesh> m_Cube;
    Ref<Material> m_MarkerMaterial;
    // このデモでは壁が1枚なので、所属を確認したブロックの Entity で命中先を識別します。
    std::optional<WallHit> m_Hit;
    std::vector<WallHit> m_PendingHits;

    // 計測時だけ時計を読み、物理ステップと描画フレームを別々に集計します。
    struct Measurement
    {
        std::chrono::steady_clock::time_point m_StepStart;
        std::chrono::steady_clock::time_point m_FrameStart;
        double m_StepMilliseconds = 0.0;
        double m_RenderMilliseconds = 0.0;
        unsigned int m_Steps = 0;
        unsigned int m_Frames = 0;
        unsigned int m_PeakContacts = 0;
        int m_PeakDust = 0;
        int m_PeakChips = 0;
    };
    std::optional<Measurement> m_Measurement;
    bool m_IsOblique = false;
};
}
