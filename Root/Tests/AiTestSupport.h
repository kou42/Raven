#pragma once

#include "Raven/AI/Core/AiStatus.h"

#include <cmath>
#include <cstdio>

// RavenAIのテストで共有する検査です。全項目を実行し、失敗の件数を終了コードで報告します。
namespace AiTest
{
inline int g_CheckCount = 0;
inline int g_FailureCount = 0;

inline void Check(bool condition, const char* pName)
{
    ++g_CheckCount;
    if (condition == false)
    {
        std::fprintf(stderr, "failed: %s\n", pName);
        ++g_FailureCount;
    }
}

inline void CheckStatus(Raven::ai::AiStatus actual, Raven::ai::AiStatus expected, const char* pName)
{
    if (actual != expected)
    {
        std::fprintf(stderr, "actual %s, expected %s\n", Raven::ai::ToString(actual), Raven::ai::ToString(expected));
    }
    Check(actual == expected, pName);
}

inline bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

inline int Report(const char* pName)
{
    std::printf("%s: %d checks, %d failures\n", pName, g_CheckCount, g_FailureCount);
    return g_FailureCount == 0 ? 0 : 1;
}
}
