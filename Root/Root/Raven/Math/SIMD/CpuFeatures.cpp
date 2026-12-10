#include "Raven/Math/SIMD/CpuFeatures.h"
#include "Raven/Math/SIMD/SimdConfig.h"
#include <cstdint>
#if RAVEN_SIMD_X86
#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif
namespace Raven::math::simd
{
namespace
{
#if RAVEN_SIMD_X86
struct CpuidRegisters
{
    std::uint32_t m_Eax = 0;
    std::uint32_t m_Ebx = 0;
    std::uint32_t m_Ecx = 0;
    std::uint32_t m_Edx = 0;
};

CpuidRegisters Cpuid(std::uint32_t leaf, std::uint32_t subleaf)
{
    CpuidRegisters result;
#if defined(_MSC_VER)
    int registers[4] = {};
    __cpuidex(registers, static_cast<int>(leaf), static_cast<int>(subleaf));
    result.m_Eax = static_cast<std::uint32_t>(registers[0]);
    result.m_Ebx = static_cast<std::uint32_t>(registers[1]);
    result.m_Ecx = static_cast<std::uint32_t>(registers[2]);
    result.m_Edx = static_cast<std::uint32_t>(registers[3]);
#else
    unsigned int eax = 0;
    unsigned int ebx = 0;
    unsigned int ecx = 0;
    unsigned int edx = 0;
    __cpuid_count(leaf, subleaf, eax, ebx, ecx, edx);
    result.m_Eax = eax;
    result.m_Ebx = ebx;
    result.m_Ecx = ecx;
    result.m_Edx = edx;
#endif
    return result;
}

// XCR0（OS が保存・復元するレジスタ状態のビット列）を読みます。OSXSAVE が立っている場合にだけ呼び出せます。
std::uint64_t ReadXcr0()
{
#if defined(_MSC_VER)
    return _xgetbv(0);
#else
    std::uint32_t eax = 0;
    std::uint32_t edx = 0;
    // _xgetbv は -mxsave なしでは使えないため、命令を直接書きます。
    __asm__ volatile("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<std::uint64_t>(edx) << 32) | eax;
#endif
}

bool HasBit(std::uint32_t value, int bit)
{
    return ((value >> bit) & 1u) != 0;
}
#endif

CpuFeatures DetectCpuFeatures()
{
    CpuFeatures features;
#if RAVEN_SIMD_X86
    // ビット位置は Intel 64 and IA-32 Architectures Software Developer's Manual の CPUID の説明に従います。
    const CpuidRegisters leaf0 = Cpuid(0, 0);
    const std::uint32_t maxLeaf = leaf0.m_Eax;
    if (maxLeaf < 1)
    {
        return features;
    }
    const CpuidRegisters leaf1 = Cpuid(1, 0);
    features.m_HasSse2 = HasBit(leaf1.m_Edx, 26);
    features.m_HasSse41 = HasBit(leaf1.m_Ecx, 19);
    const bool hasOsXsave = HasBit(leaf1.m_Ecx, 27);
    const bool cpuHasAvx = HasBit(leaf1.m_Ecx, 28);
    const bool cpuHasFma = HasBit(leaf1.m_Ecx, 12);
    // AVX のレジスタ（YMM）は OS がコンテキストスイッチで保存しないと壊れるため、XCR0 の SSE 状態（ビット1）と AVX 状態（ビット2）を確認します。
    bool isYmmEnabled = false;
    if (hasOsXsave == true)
    {
        isYmmEnabled = (ReadXcr0() & 0x6u) == 0x6u;
    }
    features.m_HasAvx = cpuHasAvx && isYmmEnabled;
    features.m_HasFma = cpuHasFma && features.m_HasAvx;
    if (maxLeaf >= 7)
    {
        const CpuidRegisters leaf7 = Cpuid(7, 0);
        features.m_HasAvx2 = HasBit(leaf7.m_Ebx, 5) && features.m_HasAvx;
    }
#endif
    return features;
}
}

const CpuFeatures& GetCpuFeatures()
{
    static const CpuFeatures s_Features = DetectCpuFeatures();
    return s_Features;
}

SimdLevel GetSupportedSimdLevel()
{
#if RAVEN_SIMD_X86
    const CpuFeatures& features = GetCpuFeatures();
    if (features.m_HasAvx2 == true && features.m_HasFma == true)
    {
        return SimdLevel::Avx2;
    }
    if (features.m_HasSse41 == true)
    {
        return SimdLevel::Sse41;
    }
    return SimdLevel::Sse2;
#else
    // 移植版の Float4 は CPU に依存しないため、SSE2 段階（4要素単位の処理）は常に使えます。
    return SimdLevel::Sse2;
#endif
}

SimdLevel ResolveSimdLevel(SimdLevel requested)
{
    const SimdLevel supported = GetSupportedSimdLevel();
    return static_cast<int>(requested) <= static_cast<int>(supported) ? requested : supported;
}

std::string_view GetSimdLevelName(SimdLevel level)
{
    switch (level)
    {
    case SimdLevel::Scalar:
        return "Scalar";
    case SimdLevel::Sse2:
#if RAVEN_SIMD_X86
        return "SSE2";
#else
        return "Float4 (portable)";
#endif
    case SimdLevel::Sse41:
        return "SSE4.1";
    case SimdLevel::Avx2:
        return "AVX2+FMA";
    }
    return "Unknown";
}
}
