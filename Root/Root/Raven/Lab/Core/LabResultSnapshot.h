#pragma once

#include "Raven/Lab/Core/LabRunMetadata.h"
#include "Raven/Lab/Core/LabStatus.h"

#include <string>

namespace Raven::lab
{

// UIが参照する計算結果の共通部分です。値だけを持ち、Solverの内部状態は参照しません。
// Tool固有の結果は、RL02A以降でこの情報と組み合わせて保持します。
struct LabResultSnapshot
{
    LabStatus m_Status = LabStatus::Ready;
    LabRunMetadata m_Run;
    std::string m_Message;
};

}
