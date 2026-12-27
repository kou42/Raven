#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHITypes.h"

namespace Raven
{

class ISceneRuntime;

// Scene Runtimeの生成をBackend選択から分離する、全Backend共通の入口です。
// ApplicationやScene側は具体Runtime型を知らず、ISceneRuntimeだけを所有します。
// 未対応Backendではnullptrを返します。
class RHISceneRuntimeFactory
{
public:
    static Scope<ISceneRuntime> Create(RHIBackend backend);
};

} // namespace Raven
