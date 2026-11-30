#ifndef SCAN_WORKGROUP_SIZE
#define SCAN_WORKGROUP_SIZE 64
#endif

RWByteAddressBuffer inputValues : register(u0);
RWByteAddressBuffer prefix : register(u1);
RWByteAddressBuffer sums : register(u2);
RWByteAddressBuffer parameters : register(u3);

groupshared uint values[SCAN_WORKGROUP_SIZE];

[numthreads(SCAN_WORKGROUP_SIZE, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint count = parameters.Load(0);
    const uint blockCount = parameters.Load(4);
    const uint groupCount = parameters.Load(8);
    const uint mode = parameters.Load(12);
    uint inputBytes;
    inputValues.GetDimensions(inputBytes);

    for (uint block = group.x; block < blockCount; block += groupCount)
    {
        const uint index = block * SCAN_WORKGROUP_SIZE + lane;
        if (mode != 0u)
        {
            if (index < count)
            {
                prefix.Store(index * 4u, prefix.Load(index * 4u) + inputValues.Load(block * 4u));
            }
            continue;
        }

        // 端数のレーンも Barrier に参加し、加算の単位元で補う。
        uint value = 0u;
        if (index < count && index < inputBytes / 4u)
        {
            value = inputValues.Load(index * 4u);
        }
        values[lane] = value;
        GroupMemoryBarrierWithGroupSync();
        for (uint stride = 1u; stride < SCAN_WORKGROUP_SIZE; stride <<= 1u)
        {
            const uint right = (lane + 1u) * (stride << 1u) - 1u;
            if (right < SCAN_WORKGROUP_SIZE)
            {
                values[right] += values[right - stride];
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if (lane == 0u)
        {
            sums.Store(block * 4u, values[SCAN_WORKGROUP_SIZE - 1]);
            values[SCAN_WORKGROUP_SIZE - 1] = 0u;
        }
        GroupMemoryBarrierWithGroupSync();
        for (uint stride = uint(SCAN_WORKGROUP_SIZE) >> 1u; stride > 0u; stride >>= 1u)
        {
            const uint right = (lane + 1u) * (stride << 1u) - 1u;
            if (right < SCAN_WORKGROUP_SIZE)
            {
                const uint left = values[right - stride];
                values[right - stride] = values[right];
                values[right] += left;
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if (index < count)
        {
            prefix.Store(index * 4u, values[lane]);
        }
        // Group 上限で同じ共有配列を次の Block に使う前に、全レーンの読み取りを終える。
        GroupMemoryBarrierWithGroupSync();
    }
}
