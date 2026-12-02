RWByteAddressBuffer inputPairs : register(u0);
RWByteAddressBuffer outputPairs : register(u1);
RWByteAddressBuffer histogram : register(u2);
RWByteAddressBuffer prefix : register(u3);
RWByteAddressBuffer parameters : register(u4);

groupshared uint counts[16];
#ifdef RAVEN_RADIX_MASK
groupshared uint laneMasks[32];
#else
groupshared uint digits[64];
#endif
#define HISTOGRAM_GROUP_SYNC() GroupMemoryBarrierWithGroupSync()
#define HISTOGRAM_GROUP_ADD(target, value) InterlockedAdd(target, value)
#include "HistogramGroup.inc"

[numthreads(64, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint count = parameters.Load(0);
    const uint blocks = parameters.Load(4);
    const uint bins = parameters.Load(8);
    const uint shift = parameters.Load(12);
    const uint groups = parameters.Load(16);
    const uint mode = parameters.Load(20);
    for (uint block = group.x; block < blocks; block += groups)
    {
        const uint index = block * 64u + lane;
        uint digit = bins;
        if (index < count)
        {
            digit = (inputPairs.Load(index * 8u) >> shift) & (bins - 1u);
        }
        if (mode == 0u)
        {
            ClearGroupHistogram(lane, bins);
            AddGroupHistogram(digit, bins);
            GroupMemoryBarrierWithGroupSync();
            if (lane < bins)
            {
                histogram.Store((lane * blocks + block) * 4u, counts[lane]);
            }
        }
        else
        {
#ifdef RAVEN_RADIX_MASK
            if (lane < bins * 2u)
            {
                laneMasks[lane] = 0u;
            }
            GroupMemoryBarrierWithGroupSync();
            const uint halfIndex = lane / 32u;
            const uint laneBit = 1u << (lane % 32u);
            if (digit < bins)
            {
                InterlockedOr(laneMasks[digit * 2u + halfIndex], laneBit);
            }
            GroupMemoryBarrierWithGroupSync();
#else
            digits[lane] = digit;
            GroupMemoryBarrierWithGroupSync();
#endif
            if (digit < bins)
            {
                // Digit 優先の Scan で Block の先頭を決め、同じ Digit の先行レーン数で入力順を保つ。
#ifdef RAVEN_RADIX_MASK
                // 同じ Digit の先行レーンだけを数える。32 bit シフトの境界を避ける。
                uint rank = uint(countbits(laneMasks[digit * 2u + halfIndex] & (laneBit - 1u)));
                if (halfIndex != 0u)
                {
                    rank += uint(countbits(laneMasks[digit * 2u]));
                }
#else
                uint rank = 0u;
                for (uint previous = 0u; previous < lane; ++previous)
                {
                    rank += digits[previous] == digit ? 1u : 0u;
                }
#endif
                const uint target = prefix.Load((digit * blocks + block) * 4u) + rank;
                outputPairs.Store2(target * 8u, inputPairs.Load2(index * 8u));
            }
        }
        // 次の Block で共有配列を上書きする前に、全レーンの利用が終わるまで待つ。
        GroupMemoryBarrierWithGroupSync();
    }
}
