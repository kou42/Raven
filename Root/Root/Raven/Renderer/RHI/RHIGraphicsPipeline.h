#pragma once

#include "Raven/Renderer/RHI/RHIGraphicsPipelineSpecification.h"
#include "Raven/Renderer/RHI/RHIResource.h"

namespace Raven
{

// Scene用のGPU Graphics Pipelineを表すBackend非依存のResource。
// PipelineはMaterialが選ぶ描画Stateの値だけを持ち、GPU Resourceを持たない。
// Explicit APIではCommandListがnative pipelineをBindするため、
// このResource自身にはBind/Unbindを設けない。
class RHIGraphicsPipeline : public RHIResource
{
public:
    ~RHIGraphicsPipeline() override = default;

    virtual const RHIGraphicsPipelineSpecification& GetSpecification() const = 0;
};

// Render Threadで使用する弱参照Cacheです。実行中のGPU Resource所有は既存Frame Slotが担当します。
// RenderPassを所有するBackendは互換世代が変わるたびに明示的にClearします。
class RHIGraphicsPipelineCache
{
public:
    std::shared_ptr<RHIGraphicsPipeline> Find(
        const RHIContextIdentity& identity, const RHIGraphicsPipelineSpecification& specification);
    void Remember(const RHIContextIdentity& identity,
        const std::shared_ptr<RHIGraphicsPipeline>& pipeline);
    void Clear();

private:
    struct Entry
    {
        RHIContextIdentity Identity;
        std::weak_ptr<RHIGraphicsPipeline> Pipeline;
    };

    std::vector<Entry> m_Entries;
};

} // namespace Raven
