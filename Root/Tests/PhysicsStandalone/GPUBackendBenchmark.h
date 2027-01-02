#pragma once

// PGB07: どのBackendでも同じ条件で、CPUとの時間と、送信、読み戻しの時間を計測する。
// 結果はCSVとして標準出力へ書く。速さの合否は判定しない。計測できなければ終了する。
#include "GPUBackendComparison.h"

#include <functional>

// submitは、記録した命令をGPUへ送る処理。
void RunGPUBackendBenchmark(const GPUBackend& backend, const std::function<void()>& submit);
// 引数が--benchmarkだけならtrue。引数がなければfalse。ほかの引数なら終了する。
bool IsBenchmarkRequested(int argumentCount, char** pArguments);
