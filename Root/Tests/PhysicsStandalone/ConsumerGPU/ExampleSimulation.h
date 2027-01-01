#pragma once

// 各Backendの例で共通の、SPHを進める部分。GPUの準備だけがBackendごとに違う。
#include "Raven/Physics/Fluid/SPHExecution.h"

// 8個の粒子を10回進める。pDeviceがnullptrならCPUで計算する。
// GPUを使えない場合は理由を出力し、CPUで続ける。expectedと違う側で計算した場合はfalse。
bool RunExampleSimulation(const Raven::ph::SPHExecution::GpuDevice* pDevice, Raven::ph::SPHExecution::Backend expected);
