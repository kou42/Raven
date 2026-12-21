RWByteAddressBuffer outputValues : register(u0);
RWByteAddressBuffer parameters : register(u1);
uint CounterWord(uint counter, uint stream)
{
    uint value = counter ^ (0x01352D0Eu ^ stream);
    value ^= value >> 16u;
    value *= 0x7feb352du;
    value ^= value >> 15u;
    value *= 0x846ca68bu;
    value ^= value >> 16u;
    return value;
}
float Uniform(uint word)
{
    return (float(word >> 9u) + 0.5) * (1.0 / 8388608.0);
}
[numthreads(128, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x >= parameters.Load(4))
    {
        return;
    }
    uint path = parameters.Load(0) + thread.x;
    uint stream = parameters.Load(8);
    uint mode = parameters.Load(12);
    if (mode == 1u)
    {
        outputValues.Store(path * 4, CounterWord(path, stream));
        return;
    }
    float value = asfloat(parameters.Load(28));
    for (uint step = 0u; step < 64u; ++step)
    {
        uint counter = path * 128u + 2u * step;
        float u = Uniform(CounterWord(counter, stream));
        float v = Uniform(CounterWord(counter + 1u, stream));
        float z = mode == 2u ? 0.25 : sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v);
        value = asfloat(parameters.Load(16)) * value + asfloat(parameters.Load(20)) + asfloat(parameters.Load(24)) * z;
    }
    outputValues.Store(path * 4, asuint(value));
}
