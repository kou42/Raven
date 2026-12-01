RWByteAddressBuffer inputPairs : register(u0);
RWByteAddressBuffer outputPairs : register(u1);
RWByteAddressBuffer histogram : register(u2);
RWByteAddressBuffer prefix : register(u3);
RWByteAddressBuffer parameters : register(u4);

groupshared uint counts[16];
groupshared uint digits[64];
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
            digits[lane] = digit;
            GroupMemoryBarrierWithGroupSync();
            if (digit < bins)
            {
                // Digit 優先の Scan で Block の先頭を決め、同じ Digit の先行レーン数で入力順を保つ。
                uint rank = 0u;
                for (uint previous = 0u; previous < lane; ++previous)
                {
                    rank += digits[previous] == digit ? 1u : 0u;
                }
                const uint target = prefix.Load((digit * blocks + block) * 4u) + rank;
                outputPairs.Store2(target * 8u, inputPairs.Load2(index * 8u));
            }
        }
        // 次の Block で共有配列を上書きする前に、全レーンの利用が終わるまで待つ。
        GroupMemoryBarrierWithGroupSync();
    }
}
