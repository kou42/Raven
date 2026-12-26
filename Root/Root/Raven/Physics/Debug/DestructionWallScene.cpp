#include "Raven/Physics/Debug/DestructionWallScene.h"

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Core/MouseCodes.h"
#include "Raven/Physics/PhysicsWorld.h"
#include <cmath>
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/SceneCameraSystem.h"

namespace Raven
{
DestructionWallScene::DestructionWallScene(Application& application)
    : m_Application(application)
{
}

void DestructionWallScene::OnCreate()
{
    Scene::OnCreate();
    PipelineSpecification pipeline{};
    pipeline.DebugName = "Destruction Wall";
    pipeline.Shader = m_Shaders.Load("Wall", "Raven/Assets/Shaders/Vertex/test.vert",
        "Raven/Assets/Shaders/Fragment/test.frag");
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const auto createMaterial = [&](const math::Vec3& tint)
    {
        auto material = CreateRef<Material>(Pipeline::Create(pipeline));
        material->SetUniform("u_Tint", tint);
        material->SetUniform("u_Alpha", 1.0f);
        return material;
    };
    // 隙間を設けずに隣接ブロックの境界を確認できるよう、色だけを交互に変えます。
    const auto light = createMaterial({ 1.0f, 1.0f, 1.0f });
    const auto dark = createMaterial({ 0.75f, 0.75f, 0.75f });
    const auto floorMaterial = createMaterial({ 0.4f, 0.5f, 0.7f });
    const auto creation = Renderer::IsExplicitSceneMode() == true
        ? LegacyMeshResourceCreation::Deferred
        : LegacyMeshResourceCreation::Immediate;
    m_Cube = PrimitiveMeshFactory::CreateCube(creation);
    m_MarkerMaterial = createMaterial({ 0.1f, 1.0f, 3.0f });

    // Unit Cube の全幅は1。Collider は Scale に追従しないため半幅を明示します。
    const auto createBox = [&](const char* name, const math::Vec3& center, const math::Vec3& size,
        const Ref<Material>& material)
    {
        Entity entity = CreateEntity(name);
        auto& transform = entity.GetComponent<TransformComponent>();
        transform.Position = center;
        transform.Scale = size;
        entity.AddComponent<MeshRendererComponent>(MeshRendererComponent{ m_Cube, material });

        RigidBodyComponent body{};
        // 静的状態で SetMass を呼ぶと質量もゼロになるため、先に設定します。
        body.SetMass(1.0f);
        body.SetBodyType(BodyType::Static);
        entity.AddComponent<RigidBodyComponent>(body);

        ColliderComponent collider{};
        collider.Type = ColliderType::Box;
        collider.HalfExtents = size * 0.5f;
        entity.AddComponent<ColliderComponent>(collider);
        return entity;
    };

    // Y が上方向。床の上面を Y = 0 に合わせ、最下段を半幅だけ上げます。
    const math::Vec3 floorSize{ 12.0f, 0.25f, 12.0f };
    createBox("Floor", { 0.0f, -floorSize.y * 0.5f, 0.0f }, floorSize, floorMaterial);
    const math::Vec3 size{ 0.5f, 0.5f, 0.25f };
    for (int row = 0; row < s_Rows; ++row)
    {
        for (int column = 0; column < s_Columns; ++column)
        {
            Block& block = m_Wall[row * s_Columns + column];
            block.m_InitialCenter = {
                (column + 0.5f - s_Columns * 0.5f) * size.x,
                (row + 0.5f) * size.y,
                0.0f
            };
            block.m_Entity = createBox("Wall Block", block.m_InitialCenter, size,
                (row + column) % 2 == 0 ? light : dark);
        }
    }

    m_Camera = CreateEntity("Wall Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    m_Camera.GetComponent<TransformComponent>().Position = { 0.0f, 1.5f, 7.0f };
}

void DestructionWallScene::OnEvent(Event& event)
{
    Scene::OnEvent(event);
    if (event.Handled == true)
    {
        return;
    }
    if (event.GetEventType() == EventType::MouseButtonPressed)
    {
        const auto& mouse = static_cast<MouseButtonPressedEvent&>(event);
        if (mouse.GetMouseButton() == Mouse::Left)
        {
            Shoot(mouse.GetX(), mouse.GetY());
        }
        return;
    }
    if (event.GetEventType() != EventType::KeyPressed)
    {
        return;
    }

    // フレーム間に押して離したキーも拾い、長押しによる連続切り替えを防ぎます。
    const auto& key = static_cast<KeyPressedEvent&>(event);
    if (key.IsRepeat() == true)
    {
        return;
    }
    if (key.GetKeyCode() == Key::R)
    {
        m_Hit.reset();
        for (Block& block : m_Wall)
        {
            block.m_Entity.GetComponent<RigidBodyComponent>().SetBodyType(BodyType::Static);
            auto& transform = block.m_Entity.GetComponent<TransformComponent>();
            transform.Position = block.m_InitialCenter;
            transform.Rotation = {};
        }
    }
    if (key.GetKeyCode() == Key::Tab)
    {
        m_IsOblique = m_IsOblique == false;
        auto& transform = m_Camera.GetComponent<TransformComponent>();
        // Local -Z を壁の中心へ向け、斜めから厚みと床との接点を確認します。
        transform.Position = m_IsOblique ? math::Vec3{ 5.0f, 1.5f, 5.0f } : math::Vec3{ 0.0f, 1.5f, 7.0f };
        transform.Rotation = { 0.0f, m_IsOblique ? 0.7854f : 0.0f, 0.0f };
    }
}

void DestructionWallScene::Shoot(float x, float y)
{
    m_Hit.reset();
    const auto& window = m_Application.GetWindow();
    const float width = static_cast<float>(window.GetWidth());
    const float height = static_cast<float>(window.GetHeight());
    if (width <= 0.0f || height <= 0.0f || x < 0.0f || y < 0.0f || x >= width || y >= height)
    {
        return;
    }

    // Tab とクリックが同じフレームに届いても、最新のカメラ姿勢で判定します。
    const auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this, width, height);
    if (pCamera == nullptr)
    {
        return;
    }
    // SceneGame の Mouse Ray と同じ左上原点の画面座標を使い、Y を上向きに変換します。
    const auto& view = pCamera->GetViewMatrix();
    const math::Vec3 right{ view[0][0], view[0][1], view[0][2] };
    const math::Vec3 up{ view[1][0], view[1][1], view[1][2] };
    const math::Vec3 forward{ -view[2][0], -view[2][1], -view[2][2] };
    const float halfHeight = std::tan(pCamera->GetPerspectiveVerticalFov() * 0.5f);
    const float horizontal = (2.0f * x - width) / height;
    const float vertical = 1.0f - 2.0f * y / height;
    math::Vec3 direction = forward + right * (horizontal * halfHeight) + up * (vertical * halfHeight);
    direction.Normalize();

    // 床や手前の破片も含めて最短の交点を求め、壁の所属と静的状態はその後で確認します。
    const auto& origin = m_Camera.GetComponent<TransformComponent>().Position;
    ph::PhysicsRayCastHit hit{};
    if (GetPhysicsWorld().RayCast(*this, origin, direction, s_Range, ph::PhysicsRayCastFilter::All(), hit) == false)
    {
        return;
    }
    for (const Block& block : m_Wall)
    {
        if (block.m_Entity == hit.HitEntity)
        {
            if (block.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Static)
            {
                m_Hit = WallHit{ block.m_Entity, hit.Point, direction, hit.Normal };
            }
            return;
        }
    }
}

void DestructionWallScene::DrawHit(const WallHit& hit)
{
    // 軸に平行な箱の面に沿って円を描き、深度の競合を避けるため法線方向へ少し浮かせます。
    const auto& normal = hit.m_Normal;
    const math::Vec3 tangent = std::abs(normal.x) > 0.5f
        ? math::Vec3{ 0.0f, 0.0f, 1.0f }
        : math::Vec3{ 1.0f, 0.0f, 0.0f };
    const math::Vec3 bitangent = std::abs(normal.y) > 0.5f
        ? math::Vec3{ 0.0f, 0.0f, 1.0f }
        : math::Vec3{ 0.0f, 1.0f, 0.0f };
    const auto center = hit.m_Point + normal * 0.025f;
    TransformComponent marker{};
    marker.Position = center;
    marker.Scale = { 0.09f, 0.09f, 0.09f };
    Renderer::Draw(m_Cube, m_MarkerMaterial, marker.GetTransform());

    // 描画だけに使うため、次のレイがマーカーに当たることはありません。
    constexpr int sampleCount = 64;
    marker.Scale = { 0.035f, 0.035f, 0.035f };
    for (int index = 0; index < sampleCount; ++index)
    {
        const float angle = 6.2831853f * index / sampleCount;
        marker.Position = center + tangent * (s_Radius * std::cos(angle))
            + bitangent * (s_Radius * std::sin(angle));
        Renderer::Draw(m_Cube, m_MarkerMaterial, marker.GetTransform());
    }
}

void DestructionWallScene::OnRender()
{
    const auto& window = m_Application.GetWindow();
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this,
        static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
    if (pCamera == nullptr)
    {
        return;
    }
    if (Renderer::IsExplicitSceneMode() == false)
    {
        RenderCommand::SetClearColor(0.1f, 0.1f, 0.3f, 1.0f);
        RenderCommand::Clear();
    }
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    if (m_Hit.has_value())
    {
        DrawHit(*m_Hit);
    }
    EndRenderScene(this);
}
}
