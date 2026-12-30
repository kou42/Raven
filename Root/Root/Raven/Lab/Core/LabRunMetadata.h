#pragma once

#include "Raven/Experiment/Contracts/ExperimentId.h"

#include <cstdint>

namespace Raven::lab
{

// 1回の計算を識別する情報です。実行IDは共通の実験契約（RC01）と同じ型を使います。
struct LabRunMetadata
{
    experiment::ExperimentId m_RunId;
    // 計算に使った入力のRevisionです。LabSessionの現在値と比べて、古い結果を見分けます。
    std::uint64_t m_InputRevision = 0u;
    std::uint64_t m_Seed = 0u;
    double m_ElapsedMilliseconds = 0.0;
};

}
