RWByteAddressBuffer inputValues : register(u0);
RWByteAddressBuffer outputValues : register(u1);
RWByteAddressBuffer parameters : register(u2);

groupshared uint partial[64];

uint Identity(uint valueType, uint operation)
{
    if (valueType == 0u)
    {
        return operation == 1u ? 0xffffffffu : 0u;
    }
    if (operation == 0u)
    {
        return 0u;
    }
    return operation == 1u ? 0x7f800000u : 0xff800000u;
}

bool IsNaNBits(uint bits)
{
    return (bits & 0x7fffffffu) > 0x7f800000u;
}

uint Combine(uint a, uint b, uint valueType, uint operation)
{
    if (valueType == 0u)
    {
        return operation == 0u ? a + b : (operation == 1u ? min(a, b) : max(a, b));
    }
    if (IsNaNBits(a) || IsNaNBits(b))
    {
        return 0x7fc00000u;
    }
    float left = asfloat(a);
    float right = asfloat(b);
    if (operation == 0u)
    {
        precise float sum = left + right;
        uint bits = asuint(sum);
        return IsNaNBits(bits) ? 0x7fc00000u : bits;
    }
    if ((a & 0x7fffffffu) == 0u && (b & 0x7fffffffu) == 0u)
    {
        return operation == 1u ? a | b : a & b;
    }
    return operation == 1u ? (left <= right ? a : b) : (left >= right ? a : b);
}

[numthreads(64, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex, uint3 thread : SV_DispatchThreadID)
{
    uint inputBytes;
    inputValues.GetDimensions(inputBytes);
    const uint count = min(parameters.Load(0), inputBytes / 4u);
    const uint valueType = parameters.Load(4);
    const uint operation = parameters.Load(8);
    const uint stride = parameters.Load(12) * 64u;
    uint value = Identity(valueType, operation);
    for (uint index = thread.x; index < count;)
    {
        value = Combine(value, inputValues.Load(index * 4u), valueType, operation);
        if (count - index <= stride)
        {
            break;
        }
        index += stride;
    }
    partial[lane] = value;
    GroupMemoryBarrierWithGroupSync();
    for (uint offset = 32u; offset > 0u; offset >>= 1u)
    {
        if (lane < offset)
        {
            partial[lane] = Combine(partial[lane], partial[lane + offset], valueType, operation);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0u)
    {
        outputValues.Store(group.x * 4u, partial[0]);
    }
}
