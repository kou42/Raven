#include "Raven/Physics/Debug/DebugTextOverlay.h"

#include "Raven/Renderer/Buffer/IndexBuffer.h"
#include "Raven/Renderer/Buffer/VertexArray.h"
#include "Raven/Renderer/Buffer/VertexBuffer.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/Shader/Shader.h"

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
    const RHIViewport viewport = Renderer::IsExplicitSceneMode() == true
        ? Renderer::GetFrameViewport() : RenderCommand::GetViewport();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Build(lines, viewport.Width, viewport.Height, vertices, indices);
    if (indices.empty() == true)
    {
        return;
    }

    // 頂点はNDCなので、View、Projection、Modelは単位行列にします。
    const math::Mat4 identity = math::Mat4::Identity();
    if (Renderer::IsExplicitSceneMode() == true)
    {
        std::vector<Renderer::DebugLineVertex> lineVertices;
        lineVertices.reserve(vertices.size());
        for (const Vertex& vertex : vertices)
        {
            lineVertices.push_back({ vertex.Position, vertex.Color, vertex.Texcoord });
        }
        Renderer::SubmitDebugLines(lineVertices, indices, identity, identity);
        return;
    }

    if (m_Material == nullptr)
    {
        PipelineSpecification specification{};
        specification.DebugName = "Debug Text Overlay";
        specification.Shader = Shader::Create("Raven/Assets/Shaders/Vertex/test.vert",
            "Raven/Assets/Shaders/Fragment/test.frag");
        if (specification.Shader == nullptr)
        {
            return;
        }
        specification.Topology = PrimitiveTopology::Lines;
        specification.Cull = CullMode::None;
        specification.DepthTest = false;
        specification.DepthWrite = false;
        specification.Blend = true;
        m_Material = CreateRef<Material>(Pipeline::Create(specification));
        m_Material->SetUniform("u_Model", identity);
        m_Material->SetUniform("u_View", identity);
        m_Material->SetUniform("u_Projection", identity);
        m_Material->SetUniform("u_Tint", math::Vec3{ 1.0f, 1.0f, 1.0f });
        m_Material->SetUniform("u_Alpha", 1.0f);
    }

    Ref<VertexArray> vertexArray = VertexArray::Create();
    Ref<VertexBuffer> vertexBuffer = VertexBuffer::Create(reinterpret_cast<float*>(vertices.data()),
        static_cast<uint32_t>(vertices.size() * sizeof(Vertex)));
    vertexBuffer->SetLayout({
        { ShaderDataType::Float3, "a_Position" },
        { ShaderDataType::Float3, "a_Color" },
        { ShaderDataType::Float2, "a_Texcoord" }
    });
    vertexArray->AddVertexBuffer(vertexBuffer);
    vertexArray->SetIndexBuffer(IndexBuffer::Create(indices.data(), static_cast<uint32_t>(indices.size())));
    m_Material->Bind();
    RenderCommand::DrawIndexed(vertexArray, static_cast<uint32_t>(indices.size()));
}
}
