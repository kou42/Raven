#pragma once

#include "Raven/AI/Numerics/BatchMatrix.h"

#include <cstdint>
#include <string>

namespace Raven::ai
{
// 学習で更新する1つの行列です。Momentumなど更新方法に固有の値は、Optimizerが別に所有します。
struct Parameter
{
    // モデル内で一意な番号です。Optimizerの状態との対応を確認するために使います。
    std::uint32_t m_Id = 0;
    std::string m_Name;
    BatchMatrix<double> m_Weights;
    // m_Weightsと同じ形状です。Backwardのたびに加算されます。
    BatchMatrix<double> m_Gradients;
};
}
