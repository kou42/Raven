#pragma once

#include <memory>

#include "Raven/Core/Base.h"

namespace Raven
{
enum class PrimitiveTopology
{
    None = 0,
    Triangles,
    Lines,
    Points
};

enum class CullMode
{
    None = 0,
    Front,
    Back
};

enum class FrontFace
{
    Clockwise = 0,
    CounterClockwise
};

enum class DepthCompareOperator
{
    Never = 0,
    Less,
    LessEqual,
    Equal,
    Greater,
    GreaterEqual,
    Always
};

// Materialが選ぶ描画Stateです。Shaderは標準Materialの種別から、描画側が選びます。
struct PipelineSpecification
{
    PrimitiveTopology Topology = PrimitiveTopology::Triangles;

    CullMode Cull = CullMode::Back;

    FrontFace FrontFaceMode = FrontFace::CounterClockwise;

    DepthCompareOperator DepthCompare = DepthCompareOperator::Less;

    bool DepthTest = true;
    bool DepthWrite = true;

    bool Blend = false;

    // 将来のデバッグやキャッシュ用
    const char* DebugName = "Unnamed Pipeline";
};

// Materialへ描画Stateを渡すための値です。native PipelineはRHIDeviceが生成し、描画側が所有します。
class Pipeline
{
public:
    virtual ~Pipeline() = default;

    virtual const PipelineSpecification& GetSpecification() const = 0;

    static Ref<Pipeline> Create(const PipelineSpecification& specification);
};

class SpecificationPipeline final : public Pipeline
{
public:
    explicit SpecificationPipeline(const PipelineSpecification& specification)
        : m_Specification(specification)
    {
    }

    const PipelineSpecification& GetSpecification() const override { return m_Specification; }

private:
    PipelineSpecification m_Specification;
};

}
