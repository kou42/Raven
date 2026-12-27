#include "Raven/Physics/Debug/DebugTextOverlay.h"

#include "Raven/Renderer/Renderer.h"

namespace Raven::ph
{
namespace
{
constexpr float Margin = 16.0f;
constexpr float PixelScale = 2.0f;
constexpr float LineHeight = 18.0f;
const math::Vec3 TextColor{ 0.92f, 0.92f, 0.92f };
}

void DebugTextOverlay::Build(const std::vector<std::string>& lines, uint32_t viewportWidth, uint32_t viewportHeight,
    std::vector<Vertex>& vertices, std::vector<uint32_t>& indices)
{
    float y = Margin;
    for (const std::string& line : lines)
    {
        PhysicsDebugRenderer::AddOverlayText(vertices, indices, line, Margin, y, PixelScale,
            static_cast<int>(viewportWidth), static_cast<int>(viewportHeight), TextColor);
        y += LineHeight;
    }
}

void DebugTextOverlay::Draw(const std::vector<std::string>& lines)
{
    // 毎Frame取得し、ウィンドウサイズの変更に追従します。
    const RHIViewport viewport = Renderer::GetSceneViewport();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Build(lines, viewport.Width, viewport.Height, vertices, indices);
    if (indices.empty() == true)
    {
        return;
    }

    // 頂点はNDCなので、View、Projection、Modelは単位行列にします。
    const math::Mat4 identity = math::Mat4::Identity();
    std::vector<Renderer::DebugLineVertex> lineVertices;
    lineVertices.reserve(vertices.size());
    for (const Vertex& vertex : vertices)
    {
        lineVertices.push_back({ vertex.Position, vertex.Color, vertex.Texcoord });
    }
    Renderer::SubmitDebugLines(lineVertices, indices, identity, identity);
}
}
