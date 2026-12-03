RWByteAddressBuffer rows : register(u0);
RWByteAddressBuffer inputValues : register(u1);
RWByteAddressBuffer outputValues : register(u2);
RWByteAddressBuffer parameters : register(u3);

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    uint cell = id.x;
    if (cell >= parameters.Load(0))
        return;

    // 15 words: neighbor[6], weight[6], shift, diagonal, rhs.
    uint row = cell * 60u;
    float center = asfloat(inputValues.Load(cell * 4u));
    float applied = asfloat(rows.Load(row + 48u)) * center;
    for (uint side = 0u; side < 6u; ++side)
    {
        uint neighbor = rows.Load(row + side * 4u);
        applied += asfloat(rows.Load(row + 24u + side * 4u)) * (center - asfloat(inputValues.Load(neighbor * 4u)));
    }

    float residual = asfloat(rows.Load(row + 56u)) - applied;
    float value = parameters.Load(4) == 0u ? center + (2.0 / 3.0) * residual / asfloat(rows.Load(row + 52u))
        : abs(residual);
    outputValues.Store(cell * 4u, asuint(value));
}
