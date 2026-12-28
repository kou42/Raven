#pragma once

#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RHI/RHIGraphicsPipelineSpecification.h"

namespace Raven
{

class Shader;

// OpenGL固有のPipeline state適用をPlatform層へ閉じ込めます。
// RHIDeviceが生成するGraphics Pipelineの内部で、Shaderと固定機能Stateを適用します。
class OpenGLPipeline final
{
public:
    OpenGLPipeline(const PipelineSpecification& specification, Ref<Shader> shader);

    void BindWithAlpha(RHIAlphaBlendMode mode) const;

private:
    PipelineSpecification m_Specification;
    Ref<Shader> m_Shader;
};

}
