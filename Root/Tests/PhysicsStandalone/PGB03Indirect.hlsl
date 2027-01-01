// PGB05のテスト専用。PGB03Indirect.compと同じ2つの段階を持つ。
#ifdef WRITE_ARGUMENTS
RWByteAddressBuffer groups : register(u0);

[numthreads(1, 1, 1)]
void CSMain()
{
    groups.Store3(0u, uint3(3u, 2u, 1u));
}
#else
RWByteAddressBuffer counter : register(u0);

[numthreads(1, 1, 1)]
void CSMain()
{
    counter.InterlockedAdd(0u, 1u);
}
#endif
