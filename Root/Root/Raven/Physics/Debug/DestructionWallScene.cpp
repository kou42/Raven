#include "Raven/Physics/Debug/DestructionWallScene.h"

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Core/MouseCodes.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Geometry/Voronoi/Voronoi3D.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include <random>
#include <algorithm>
#include <cmath>
#include <iostream>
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
    : m_pApplication(&application)
{
}

bool DestructionWallScene::BuildFragmentShapes()
{
    // 固定シードで各象限に1点ずつ配置し、壁全体で同じ分割結果を共有します。
    geometry::ConvexPolyhedron<double> region;
    for (int index = 0; index < 8; ++index)
    {
        region.m_Vertices.emplace_back((index & 1) ? 0.25 : -0.25,
            (index & 2) ? 0.25 : -0.25, (index & 4) ? 0.125 : -0.125);
    }
    constexpr std::array<std::array<uint32_t, 4>, 6> faces{{
        { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
        { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 }
    }};
    for (const auto& face : faces)
    {
        region.m_Faces.AddFace(face);
    }
    std::mt19937 random(42);
    std::uniform_real_distribution<double> jitter(-0.012, 0.012);
    std::array<math::DVec3, s_FragmentCount> sites{};
    for (int index = 0; index < s_FragmentCount; ++index)
    {
        sites[index].x = (index & 1 ? 0.125 : -0.125) + jitter(random);
        sites[index].y = (index & 2 ? 0.125 : -0.125) + jitter(random);
        sites[index].z = jitter(random);
    }
    const auto result = geometry::ComputeBoundedVoronoi3D(sites, region);
    if (result.HasValue() == false || result->m_Cells.size() != sites.size())
    {
        return false;
    }

    constexpr double boxVolume = 0.0625;
    double volume = 0.0;
    std::array<FragmentShape, s_FragmentCount> shapes{};
    for (int index = 0; index < s_FragmentCount; ++index)
    {
        const auto& cell = result->m_Cells[index];
        const auto& poly = cell.m_Shape;
        if (std::isfinite(cell.m_Volume) == false || cell.m_Volume < boxVolume * 0.01
            || cell.m_Sources.size() != poly.m_Faces.GetFaceCount())
        {
            return false;
        }
        auto& shape = shapes[index];
        volume += cell.m_Volume;
        shape.m_MassFraction = static_cast<float>(cell.m_Volume / boxVolume);
        shape.m_Center = { static_cast<float>(cell.m_Centroid.x), static_cast<float>(cell.m_Centroid.y),
            static_cast<float>(cell.m_Centroid.z) };
        math::Vec3 half{};
        std::vector<math::Vec3> positions;
        for (const auto& vertex : poly.m_Vertices)
        {
            const auto local = vertex - cell.m_Centroid;
            if (std::isfinite(local.Length()) == false)
            {
                return false;
            }
            positions.emplace_back(static_cast<float>(local.x), static_cast<float>(local.y), static_cast<float>(local.z));
            half.x = std::max(half.x, std::abs(positions.back().x));
            half.y = std::max(half.y, std::abs(positions.back().y));
            half.z = std::max(half.z, std::abs(positions.back().z));
        }
        float scale = 1.0f;
        std::vector<MeshVertex> vertices;
        std::vector<uint32_t> indices;
        for (uint32_t faceIndex = 0; faceIndex < poly.m_Faces.GetFaceCount(); ++faceIndex)
        {
            const auto face = poly.m_Faces.GetFace(faceIndex);
            const auto& source = cell.m_Sources[faceIndex];
            const bool isExterior = source.m_RegionFace < faces.size();
            if (face.size() < 3 || (isExterior == false && source.m_Neighbor >= sites.size()))
            {
                return false;
            }
            const auto& origin = positions[face[0]];
            auto normal = math::Vec3::Cross(positions[face[1]] - origin, positions[face[2]] - origin);
            if (normal.Length() < 1.0e-8f)
            {
                return false;
            }
            normal.Normalize();
            const bool reverse = math::Vec3::Dot(normal, origin) < 0.0f;
            if (reverse)
            {
                normal = normal * -1.0f;
            }
            // 箱の最遠点が各面の内側に収まる倍率を選び、隣接片の初期貫通を防ぎます。
            const float extent = std::abs(normal.x) * half.x + std::abs(normal.y) * half.y
                + std::abs(normal.z) * half.z;
            scale = std::min(scale, math::Vec3::Dot(normal, origin) / extent);
            const auto color = isExterior ? math::Vec3{ 0.85f, 0.55f, 0.30f } : math::Vec3{ 0.38f, 0.20f, 0.12f };
            const auto base = static_cast<uint32_t>(vertices.size());
            for (uint32_t vertex : face)
            {
                vertices.push_back({ positions[vertex], color, {}, normal });
            }
            for (uint32_t corner = 1; corner + 1 < face.size(); ++corner)
            {
                indices.push_back(base);
                indices.push_back(base + (reverse ? corner + 1 : corner));
                indices.push_back(base + (reverse ? corner : corner + 1));
            }
        }
        if (scale <= 0.0f || indices.empty())
        {
            return false;
        }
        shape.m_HalfExtents = half * scale;
        shape.m_Geometry = CreateRef<MeshGeometry>(std::move(vertices), std::move(indices));
    }
    if (std::abs(volume - boxVolume) > boxVolume * 1.0e-6)
    {
        return false;
    }
    m_Shapes = std::move(shapes);
    return true;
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
    m_UseFragments = BuildFragmentShapes();
    if (m_UseFragments)
    {
        for (auto& shape : m_Shapes)
        {
            shape.m_Mesh = CreateRef<Mesh>(shape.m_Geometry, creation);
        }
    }
    m_MarkerMaterial = createMaterial({ 0.1f, 1.0f, 3.0f });
    m_ChipMaterial = createMaterial({ 0.85f, 0.78f, 0.65f });
    // 粉塵はカメラに正対する円盤を共有します。透明キューの奥行きソートに任せ、
    // 描画待ちの Material を上書きしないよう、透明度ごとに別の Material を保持します。
    constexpr int sides = 16;
    std::vector<MeshVertex> vertices(1);
    std::vector<uint32_t> indices;
    for (int index = 0; index < sides; ++index)
    {
        const float angle = 6.2831853f * index / sides;
        vertices.push_back({ { std::cos(angle), std::sin(angle), 0.0f } });
        indices.push_back(0);
        indices.push_back(index + 1);
        indices.push_back((index + 1) % sides + 1);
    }
    m_DustMesh = CreateRef<Mesh>(CreateRef<MeshGeometry>(std::move(vertices), std::move(indices)), creation);
    pipeline.DepthWrite = false;
    for (int index = 0; index < s_FadeSteps; ++index)
    {
        auto& material = m_DustMaterials[index];
        material = createMaterial({ 0.82f, 0.68f, 0.52f });
        material->SetSurfaceType(MaterialSurfaceType::Transparent);
        material->SetUniform("u_Alpha", 0.18f * (s_FadeSteps - index) / s_FadeSteps);
    }

    CreateWall(light, dark, floorMaterial);
}

void DestructionWallScene::CreateWall(const Ref<Material>& light, const Ref<Material>& dark,
    const Ref<Material>& floorMaterial)
{
    // Unit Cube の全幅は1。Collider は Scale に追従しないため半幅を明示します。
    const auto createBox = [&](const char* name, const math::Vec3& center, const math::Vec3& size,
        const Ref<Material>& material)
    {
        Entity entity = CreateEntity(name);
        auto& transform = entity.GetComponent<TransformComponent>();
        transform.Position = center;
        transform.Scale = size;
        if (material != nullptr)
        {
            entity.AddComponent<MeshRendererComponent>(MeshRendererComponent{ m_Cube, material });
        }

        RigidBodyComponent body{};
        // 静的状態で SetMass を呼ぶと質量もゼロになるため、先に設定します。
        body.SetMass(m_Mass);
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
    m_Floor = createBox("Floor", { 0.0f, -floorSize.y * 0.5f, 0.0f }, floorSize, floorMaterial);
    const math::Vec3 size{ 0.5f, 0.5f, 0.25f };
    for (int row = 0; row < s_Rows; ++row)
    {
        for (int column = 0; column < s_Columns; ++column)
        {
            const int index = row * s_Columns + column;
            Block& block = m_Wall[index];
            // 左と下の生成済みブロックにだけ接続し、双方向の辺を一度ずつ登録します。
            const auto connect = [&](int neighborIndex)
            {
                Block& neighbor = m_Wall[neighborIndex];
                block.m_Neighbors[block.m_NeighborCount++] = neighborIndex;
                neighbor.m_Neighbors[neighbor.m_NeighborCount++] = index;
            };
            if (column > 0)
            {
                connect(index - 1);
            }
            if (row > 0)
            {
                connect(index - s_Columns);
            }
            block.m_InitialCenter = {
                (column + 0.5f - s_Columns * 0.5f) * size.x,
                (row + 0.5f) * size.y,
                0.0f
            };
            block.m_Entity = createBox("Wall Block", block.m_InitialCenter, size,
                (row + column) % 2 == 0 ? light : dark);
            // 隣接面が密着した状態から抜け出せるよう、壁の摩擦を床より小さくします。
            auto& collider = block.m_Entity.GetComponent<ColliderComponent>();
            collider.StaticFriction = 0.12f;
            collider.DynamicFriction = 0.10f;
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
    if (key.GetKeyCode() == Key::E)
    {
        m_EffectsEnabled = m_EffectsEnabled == false;
        m_DustCount = 0;
        m_ChipCount = 0;
    }
    if (key.GetKeyCode() == Key::B)
    {
        ResetWall();
        m_UseFragments = m_UseFragments == false && m_Shapes[0].m_Mesh != nullptr;
    }
    if (key.GetKeyCode() == Key::R)
    {
        ResetWall();
    }
    if (key.GetKeyCode() == Key::P)
    {
        m_Measurement.emplace();
        m_Measurement->m_FrameStart = std::chrono::steady_clock::now();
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
    const auto& window = m_pApplication->GetWindow();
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
            if (block.m_IsReleased == false)
            {
                QueueHit({ block.m_Entity, hit.Point, direction, hit.Normal });
            }
            return;
        }
    }
}

void DestructionWallScene::ResetWall()
{
    m_Hit.reset();
    m_PendingHits.clear();
    m_Measurement.reset();
    m_DustCount = 0;
    m_ChipCount = 0;
    m_EffectSequence = 0;
    m_DirectCount = 0;
    m_CollapseCount = 0;
    for (Block& block : m_Wall)
    {
        auto& body = block.m_Entity.GetComponent<RigidBodyComponent>();
        if (block.m_IsReleased && m_UseFragments)
        {
            for (Entity& fragment : block.m_Fragments)
            {
                DestroyEntity(fragment);
                fragment = {};
            }
            ColliderComponent collider{};
            collider.Type = ColliderType::Box;
            collider.HalfExtents = block.m_Entity.GetComponent<TransformComponent>().Scale * 0.5f;
            collider.StaticFriction = 0.12f;
            collider.DynamicFriction = 0.10f;
            block.m_Entity.AddComponent<ColliderComponent>(collider);
            if (block.m_Entity.HasComponent<MeshRendererComponent>())
            {
                block.m_Entity.GetComponent<MeshRendererComponent>().Mesh = m_Cube;
            }
        }
        block.m_IsReleased = false;
        body.SetBodyType(BodyType::Static);
        // 物理姿勢も戻し、次の解放時に前回の回転が再利用されるのを防ぎます。
        body.Orientation = math::Quat::Identity();
        body.OrientationInitialized = false;
        auto& transform = block.m_Entity.GetComponent<TransformComponent>();
        transform.Rotation = {};
        GetPhysicsWorld().Teleport(*this, block.m_Entity, block.m_InitialCenter);
    }
}

void DestructionWallScene::QueueHit(const WallHit& hit)
{
    m_Hit = hit;
    m_PendingHits.push_back(hit);
}

void DestructionWallScene::OnUpdateGame(float dt)
{
    // 固定ステップの実行回数に左右されず、表示時間は秒単位で進めます。
    const auto advance = [dt](auto& particles, int& count, float lifetime, const math::Vec3& acceleration)
    {
        int remaining = 0;
        for (int index = 0; index < count; ++index)
        {
            auto& particle = particles[index];
            particle.m_Age += dt;
            if (particle.m_Age >= lifetime)
            {
                continue;
            }
            particle.m_Position += particle.m_Velocity * dt + acceleration * (0.5f * dt * dt);
            particle.m_Velocity += acceleration * dt;
            particles[remaining++] = particle;
        }
        count = remaining;
    };
    advance(m_Dust, m_DustCount, s_DustLifetime, { 0.0f, 0.5f, 0.0f });
    advance(m_Chips, m_ChipCount, s_ChipLifetime, GetPhysicsWorld().GetGravity());
}

void DestructionWallScene::EmitEffects(const WallHit& hit, int releasedCount)
{
    // 演出専用の乱数列を使い、表示上限や切り替えが物理結果に影響しないようにします。
    std::mt19937 random(42u + m_EffectSequence++);
    std::uniform_real_distribution<float> spread(-1.0f, 1.0f);
    const auto direction = [&]()
    {
        return math::Vec3{ spread(random), spread(random), spread(random) };
    };
    const float intensity = std::min(1.0f, 0.5f + releasedCount * 0.08f);
    for (int index = 0; index < 12 && m_DustCount < s_DustLimit; ++index)
    {
        const auto offset = direction();
        const auto tangent = offset - hit.m_Normal * math::Vec3::Dot(offset, hit.m_Normal);
        const auto velocity = tangent * (1.2f * intensity) + hit.m_Normal * (0.7f + 0.3f * spread(random));
        m_Dust[m_DustCount++] = { hit.m_Point + hit.m_Normal * 0.04f + tangent * 0.08f,
            velocity, 0.0f, 0.14f + 0.05f * spread(random) };
    }
    for (int index = 0; index < 6 && m_ChipCount < s_ChipLimit; ++index)
    {
        const auto velocity = hit.m_Direction * 2.0f + direction() * 1.5f;
        m_Chips[m_ChipCount++] = { hit.m_Point, velocity, 0.0f, 0.035f + 0.015f * spread(random) };
    }
}

void DestructionWallScene::DrawEffects()
{
    TransformComponent transform{};
    for (int index = 0; index < m_ChipCount; ++index)
    {
        const auto& chip = m_Chips[index];
        transform.Position = chip.m_Position;
        transform.Rotation = { chip.m_Age * 8.0f, chip.m_Age * 5.0f, 0.0f };
        transform.Scale = { chip.m_Size, chip.m_Size * 0.7f, chip.m_Size * 0.5f };
        Renderer::Draw(m_Cube, m_ChipMaterial, transform.GetTransform());
    }
    transform.Rotation = m_Camera.GetComponent<TransformComponent>().Rotation;
    for (int index = 0; index < m_DustCount; ++index)
    {
        const auto& dust = m_Dust[index];
        const float age = dust.m_Age / s_DustLifetime;
        const float radius = dust.m_Size * (1.0f + age);
        transform.Position = dust.m_Position;
        transform.Scale = { radius, radius, 1.0f };
        const int fade = std::min(s_FadeSteps - 1, static_cast<int>(age * s_FadeSteps));
        Renderer::Draw(m_DustMesh, m_DustMaterials[fade], transform.GetTransform());
    }
}

void DestructionWallScene::OnBeforePhysicsStep()
{
    // 0 ステップのフレームでは保留し、catch-up 中も最初のステップで一度だけ消費します。
    const int previousDirectCount = m_DirectCount;
    for (const WallHit& hit : m_PendingHits)
    {
        const int before = m_DirectCount;
        ApplyHit(hit);
        if (m_EffectsEnabled && m_DirectCount > before)
        {
            EmitEffects(hit, m_DirectCount - before);
        }
    }
    m_PendingHits.clear();
    // 同じ固定ステップの全弾に直接衝撃を適用してから、支持の喪失を判定します。
    if (m_DirectCount != previousDirectCount)
    {
        ReleaseUnsupportedBlocks();
    }
    if (m_Measurement.has_value())
    {
        m_Measurement->m_StepStart = std::chrono::steady_clock::now();
    }
}

void DestructionWallScene::OnAfterPhysicsStep()
{
    if (m_Measurement.has_value())
    {
        auto& measurement = *m_Measurement;
        const auto elapsed = std::chrono::steady_clock::now() - measurement.m_StepStart;
        measurement.m_StepMilliseconds += std::chrono::duration<double, std::milli>(elapsed).count();
        ++measurement.m_Steps;
        const auto contacts = GetPhysicsWorld().GetSolverDebugStatistics().ContactPointCount;
        measurement.m_PeakContacts = std::max(measurement.m_PeakContacts, contacts);
    }
}

void DestructionWallScene::ApplyHit(const WallHit& hit)
{
    // 先行する射撃が同じブロックを解放済みなら、周囲への追加衝撃も発生させません。
    const auto target = std::find_if(m_Wall.begin(), m_Wall.end(),
        [&](const Block& block) { return block.m_Entity == hit.m_Block; });
    if (target == m_Wall.end() || IsEntityAlive(hit.m_Block) == false
        || target->m_IsReleased)
    {
        return;
    }

    for (Block& block : m_Wall)
    {
        const auto offset = block.m_InitialCenter - hit.m_Point;
        const float distance = offset.Length();
        if (block.m_IsReleased || (block.m_Entity != hit.m_Block && distance > m_Radius))
        {
            continue;
        }

        // 壁は解放前には軸平行です。外側からの命中点を箱の各軸の範囲へ丸めます。
        const auto& half = block.m_Entity.GetComponent<ColliderComponent>().HalfExtents;
        const auto point = block.m_InitialCenter + math::Vec3{
            std::clamp(-offset.x, -half.x, half.x),
            std::clamp(-offset.y, -half.y, half.y),
            std::clamp(-offset.z, -half.z, half.z)
        };
        math::Vec3 direction = hit.m_Direction;
        if (distance > 0.0f)
        {
            direction += offset * (0.15f / distance);
            direction.Normalize();
        }
        const float ratio = m_Radius > 0.0f ? std::min(distance / m_Radius, 1.0f) : 0.0f;
        const float strength = m_Impulse * (1.0f - 0.75f * ratio);
        ReleaseBlock(block, direction * strength, point);
        ++m_DirectCount;
    }
}

void DestructionWallScene::ReleaseBlock(Block& block, const math::Vec3& impulse, const math::Vec3& point)
{
    block.m_IsReleased = true;
    if (m_UseFragments == false)
    {
        block.m_Entity.GetComponent<RigidBodyComponent>().SetBodyType(BodyType::Dynamic);
        GetPhysicsWorld().AddImpulseAtPoint(*this, block.m_Entity, impulse, point);
        return;
    }

    // 親は支持グラフの識別子として保持し、描画と衝突だけを子へ移します。
    const auto collider = block.m_Entity.GetComponent<ColliderComponent>();
    block.m_Entity.RemoveComponent<ColliderComponent>();
    Ref<Material> material;
    if (block.m_Entity.HasComponent<MeshRendererComponent>())
    {
        auto& renderer = block.m_Entity.GetComponent<MeshRendererComponent>();
        material = renderer.Material;
        renderer.Mesh.reset();
    }
    for (int index = 0; index < s_FragmentCount; ++index)
    {
        const auto& shape = m_Shapes[index];
        Entity fragment = CreateEntity("Wall Fragment");
        block.m_Fragments[index] = fragment;
        auto& transform = fragment.GetComponent<TransformComponent>();
        transform.Position = block.m_InitialCenter + shape.m_Center;
        // 頂点に寸法を含めているため、親の Scale は適用しません。
        if (material != nullptr)
        {
            fragment.AddComponent<MeshRendererComponent>(MeshRendererComponent{ shape.m_Mesh, material });
        }
        RigidBodyComponent body{};
        body.SetBodyType(BodyType::Dynamic);
        body.SetMass(m_Mass * shape.m_MassFraction);
        fragment.AddComponent<RigidBodyComponent>(body);
        auto fragmentCollider = collider;
        fragmentCollider.HalfExtents = shape.m_HalfExtents;
        fragment.AddComponent<ColliderComponent>(fragmentCollider);
        if (impulse.Length() > 0.0f)
        {
            GetPhysicsWorld().AddImpulseAtPoint(*this, fragment, impulse * shape.m_MassFraction, point);
        }
    }
}

void DestructionWallScene::ReleaseUnsupportedBlocks()
{
    // 動的な破片は床や壁に再接触しても支持を伝えません。登録時に訪問済みにして
    // 各ブロックを一度だけ追加するため、キューは壁の個数を超えません。
    std::array<bool, s_Columns * s_Rows> supported{};
    std::array<int, s_Columns * s_Rows> queue{};
    int count = 0;
    const auto visit = [&](int index)
    {
        if (supported[index] == false && m_Wall[index].m_IsReleased == false)
        {
            supported[index] = true;
            queue[count++] = index;
        }
    };
    for (int column = 0; column < s_Columns; ++column)
    {
        visit(column);
    }
    for (int head = 0; head < count; ++head)
    {
        const Block& block = m_Wall[queue[head]];
        for (int edge = 0; edge < block.m_NeighborCount; ++edge)
        {
            visit(block.m_Neighbors[edge]);
        }
    }

    // 探索中は状態を変更せず、崩落分には射撃の衝撃を加えずに重力と接触に任せます。
    for (int index = 0; index < s_Columns * s_Rows; ++index)
    {
        if (supported[index] == false && m_Wall[index].m_IsReleased == false)
        {
            ReleaseBlock(m_Wall[index], {}, {});
            ++m_CollapseCount;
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
        marker.Position = center + tangent * (m_Radius * std::cos(angle))
            + bitangent * (m_Radius * std::sin(angle));
        Renderer::Draw(m_Cube, m_MarkerMaterial, marker.GetTransform());
    }
}

void DestructionWallScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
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
    // CPU側の描画処理だけを計測し、GPU完了待ちを追加しないようにします。
    std::chrono::steady_clock::time_point renderStart;
    if (m_Measurement.has_value())
    {
        renderStart = std::chrono::steady_clock::now();
    }
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    if (m_Hit.has_value())
    {
        DrawHit(*m_Hit);
    }
    DrawEffects();
    EndRenderScene(this);
    if (m_Measurement.has_value())
    {
        const auto elapsed = std::chrono::steady_clock::now() - renderStart;
        m_Measurement->m_RenderMilliseconds += std::chrono::duration<double, std::milli>(elapsed).count();
        m_Measurement->m_PeakDust = std::max(m_Measurement->m_PeakDust, m_DustCount);
        m_Measurement->m_PeakChips = std::max(m_Measurement->m_PeakChips, m_ChipCount);
    }
    if (m_Measurement.has_value() && ++m_Measurement->m_Frames == 120)
    {
        const auto& measurement = *m_Measurement;
        const auto elapsed = std::chrono::steady_clock::now() - measurement.m_FrameStart;
        const double frameMs = std::chrono::duration<double, std::milli>(elapsed).count() / measurement.m_Frames;
        const int released = m_DirectCount + m_CollapseCount;
        const int dynamicCount = released * (m_UseFragments ? s_FragmentCount : 1);
        std::cout << "Wall dynamic=" << dynamicCount << " direct=" << m_DirectCount
            << " collapsed=" << m_CollapseCount << " supported=" << m_Wall.size() - released
            << " peakContacts=" << measurement.m_PeakContacts
            << " steps=" << measurement.m_Steps << " stepMs="
            << measurement.m_StepMilliseconds / std::max(1u, measurement.m_Steps)
            << " effects=" << m_EffectsEnabled << " dust=" << measurement.m_PeakDust
            << " chips=" << measurement.m_PeakChips
            << " renderMs=" << measurement.m_RenderMilliseconds / measurement.m_Frames
            << " frameMs=" << frameMs << std::endl;
        m_Measurement.reset();
    }
}
}
