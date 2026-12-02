RWByteAddressBuffer effective : register(u0);
RWByteAddressBuffer indices : register(u1);
RWByteAddressBuffer result : register(u2);

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    const uint index = thread.x;
    result.InterlockedAdd(0, 1u);
    if (index < effective.Load(0))
    {
        result.Store((index + 1u) * 4u, indices.Load(index * 4u) + 1u);
    }
}
