#pragma once

// PHS08 / PGB04: どのBackendでも同じ入力と許容差で、GPUの結果をCPUの計算と比べる。
#include "Raven/Physics/Fluid/SPHExecution.h"
#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <functional>

struct GPUBackend
{
    Raven::Ref<Raven::RHIComputeCommandEncoder> m_Encoder;
    // 同じContextの別のEncoder。他のEncoderのResourceを拒否することの確認に使う。
    Raven::Ref<Raven::RHIComputeCommandEncoder> m_OtherEncoder;
    Raven::RHIComputeCapabilities m_Capabilities;
    std::function<Raven::RHIComputePipelineSpecification(Raven::ph::GPUPhysicsShader)> m_LoadShader;
    Raven::ph::SPHExecution::GpuDevice m_SphDevice;
};

// falseなら、pLabelを出力して終了する。
void Check(bool isValid, const char* pLabel);
void RunGPUBackendComparison(const GPUBackend& backend);
