RWByteAddressBuffer written : register(u0);
RWByteAddressBuffer dispatchArgs : register(u1);
RWByteAddressBuffer drawArgs : register(u2);
RWByteAddressBuffer effective : register(u3);
RWByteAddressBuffer parameters : register(u4);

[numthreads(1, 1, 1)]
void CSMain()
{
    const uint count = min(written.Load(0), parameters.Load(0));
    const uint localSize = parameters.Load(4);
    effective.Store(0, count);
    // 0件は Group 数0。加算型の切り上げを避けて uint32 の上限も安全に扱う。
    dispatchArgs.Store3(0, uint3(count == 0u ? 0u : 1u + (count - 1u) / localSize, 1u, 1u));
    drawArgs.Store4(0, uint4(parameters.Load(8), count, 0u, 0u));
}
