#pragma once

#include "Raven/Experiment/Contracts/ExperimentStatus.h"

namespace Raven::lab
{

// Labの操作と計算の状態です。未収束や部分的な結果を成功と区別するため、boolへまとめません。
enum class LabStatus
{
    Ready,
    Running,
    Succeeded,
    Partial,
    InvalidInput,
    NotConverged,
    Unsupported,
    Cancelled,
    Failed
};

const char* ToString(LabStatus status);

// 共通の実験契約（RC01）の状態をLabの状態へ対応させます。
// 対応する状態がない失敗はFailedとし、成功には変換しません。
LabStatus ToLabStatus(experiment::ExperimentStatus status);

}
