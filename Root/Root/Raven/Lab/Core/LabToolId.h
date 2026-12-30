#pragma once

#include <cstdint>

namespace Raven::lab
{

// Toolを識別する安定した値です。保存データにも使うため、既存の値の変更と再利用は行いません。
enum class LabToolId : std::uint64_t
{
    Geometry = 1u
};

}
