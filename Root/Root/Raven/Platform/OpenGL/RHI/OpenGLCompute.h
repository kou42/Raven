#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIResource.h"

namespace Raven
{

// Legacy GraphicsとComputeが同じContext上で3D Textureを共有するためのBackend境界です。
std::uint32_t GetOpenGLComputeTextureID(const Ref<RHIComputeResource>& resource);
std::uint32_t GetOpenGLComputeBufferID(const Ref<RHIComputeResource>& resource);

// 現在のContextでGPU時刻の区間計測を始めます。GL_TIME_ELAPSEDと違い、Frame全体の計測中でも使えます。
// 対応しない環境ではnullptrを返します。Endを呼んだ後にだけ結果をPollできます。
Ref<RHIComputeTimestamp> BeginOpenGLTimestamp(const RHIContextIdentity& identity);
void EndOpenGLTimestamp(const Ref<RHIComputeTimestamp>& timestamp);

} // namespace Raven
