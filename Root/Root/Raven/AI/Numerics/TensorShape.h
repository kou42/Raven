#pragma once

#include "Raven/AI/Core/AiStatus.h"

#include <cstddef>

namespace Raven::ai
{
// 2次元の行列の形状です。学習データでは行がbatch内のsample、列が特徴を表します。
// 応力などの幾何学的なTensorはRaven/Math/Tensorの責務で、この型とは関係しません。
struct TensorShape
{
    // 1つの行列の上限です。設定ミスによる過大な確保を防ぎます。
    static constexpr std::size_t s_MaxBytes = 64 * 1024 * 1024;

    std::size_t m_Rows = 0;
    std::size_t m_Columns = 0;

    // 要素数を求めます。空の形状、乗算の桁あふれ、s_MaxBytesの超過ではelementCountを変更しません。
    [[nodiscard]] AiStatus ComputeElementCount(std::size_t elementBytes, std::size_t& elementCount) const;

    bool operator==(const TensorShape&) const = default;
};
}
