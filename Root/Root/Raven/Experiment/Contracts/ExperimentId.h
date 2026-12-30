#pragma once

#include <string>

namespace Raven::experiment
{
// 文字列のまま保持する。ファイル名にも使うため、大小文字の別名や予約名を避ける。
struct ExperimentId
{
    std::string m_Value;
    bool IsValid() const;
    bool operator==(const ExperimentId&) const = default;
};
}
