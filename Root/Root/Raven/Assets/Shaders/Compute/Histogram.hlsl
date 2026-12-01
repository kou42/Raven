RWByteAddressBuffer inputValues : register(u0);
RWByteAddressBuffer result : register(u1);
RWByteAddressBuffer parameters : register(u2);

groupshared uint counts[256];
#define HISTOGRAM_GROUP_SYNC() GroupMemoryBarrierWithGroupSync()
#define HISTOGRAM_GROUP_ADD(target, value) InterlockedAdd(target, value)
#include "HistogramGroup.inc"

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID, uint lane : SV_GroupIndex)
{
    uint inputBytes;
    inputValues.GetDimensions(inputBytes);
    const uint inputCount = min(parameters.Load(0), inputBytes / 4u);
    const uint bins = parameters.Load(4);
    const uint stride = parameters.Load(8);
    const uint mode = parameters.Load(12);
    if (mode == 0u)
    {
        for (uint bin = lane; bin <= bins; bin += 64u)
        {
            result.Store(bin * 4u, 0u);
        }
        return;
    }
    if (mode == 3u)
    {
        uint sum = 0u;
        for (uint bin = lane; bin < bins; bin += 64u)
        {
            sum += result.Load(bin * 4u);
        }
        counts[lane] = sum;
        HISTOGRAM_GROUP_SYNC();
        for (uint offset = 32u; offset > 0u; offset >>= 1u)
        {
            if (lane < offset)
            {
                counts[lane] += counts[lane + offset];
            }
            HISTOGRAM_GROUP_SYNC();
        }
        if (lane == 0u)
        {
            result.Store(bins * 4u, counts[0]);
        }
        return;
    }

    if (mode == 2u)
    {
        ClearGroupHistogram(lane, bins);
    }
    for (uint index = thread.x; index < inputCount;)
    {
        const uint bin = inputValues.Load(index * 4u);
        if (mode == 2u)
        {
            AddGroupHistogram(bin, bins);
        }
        else if (bin < bins)
        {
            result.InterlockedAdd(bin * 4u, 1u);
        }
        if (inputCount - index <= stride)
        {
            break;
        }
        index += stride;
    }
    if (mode == 2u)
    {
        // 共有 Bin の集計を確定してから、非ゼロ Bin だけを全体へ反映する。
        HISTOGRAM_GROUP_SYNC();
        for (uint bin = lane; bin < bins; bin += 64u)
        {
            if (counts[bin] != 0u)
            {
                result.InterlockedAdd(bin * 4u, counts[bin]);
            }
        }
    }
}
