#pragma once

namespace Raven::experiment
{
enum class ExperimentStatus
{
    Success,
    InvalidInput,
    Unsupported,
    LimitReached,
    Cancelled,
    StaleResult,
    NumericalFailure,
    IOFailure,
    // 読み取り時に欠測位置が明示された観測だけに使う。学習・記録には使用できない。
    Partial
};
}
