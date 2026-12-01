RWByteAddressBuffer inputValues : register(u0);
RWByteAddressBuffer outputValues : register(u1);
RWByteAddressBuffer prefix : register(u2);
RWByteAddressBuffer total : register(u3);
RWByteAddressBuffer written : register(u4);
RWByteAddressBuffer parameters : register(u5);

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    uint inputBytes;
    inputValues.GetDimensions(inputBytes);
    uint outputBytes;
    outputValues.GetDimensions(outputBytes);
    const uint count = parameters.Load(0);
    const uint limit = min(parameters.Load(4), outputBytes / 4u);
    const uint stride = parameters.Load(8);
    const uint mode = parameters.Load(12);
    if (mode != 0u && thread.x == 0u)
    {
        written.Store(0u, min(total.Load(0u), limit));
    }
    for (uint index = thread.x; index < count;)
    {
        uint flag = 0u;
        if (index < inputBytes / 4u)
        {
            flag = inputValues.Load(index * 4u);
        }
        if (mode == 0u)
        {
            outputValues.Store(index * 4u, flag != 0u ? 1u : 0u);
        }
        else if (flag != 0u)
        {
            // Exclusive Prefix は元の順序を保つ。容量不足時は先頭の有効要素を残す。
            const uint slot = prefix.Load(index * 4u);
            if (slot < limit)
            {
                outputValues.Store(slot * 4u, index);
            }
        }
        if (count - index <= stride)
        {
            break;
        }
        index += stride;
    }
}
