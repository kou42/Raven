RWByteAddressBuffer levels : register(u0);
RWByteAddressBuffer initialValues : register(u1);
RWByteAddressBuffer previousValues : register(u2);
RWByteAddressBuffer resultValues : register(u3);
RWByteAddressBuffer parameters : register(u4);

uint level(uint i) { return levels.Load(i * 4u); }
uint parameter(uint i) { return parameters.Load(i * 4u); }
float coefficient(uint i) { return asfloat(parameter(i)); }
float initial(uint i) { return asfloat(initialValues.Load(i * 4u)); }
float previous(uint i) { return asfloat(previousValues.Load(i * 4u)); }
float resultValue(uint i) { return asfloat(resultValues.Load(i * 4u)); }
// パス0は元の入力を使う。スロット2の未初期化バッファは読まない。
float fineInput(uint i, uint mode) { return mode == 0u ? initial(i) : previous(i); }
void storeValue(uint i, float value) { resultValues.Store(i * 4u, asuint(value)); }

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    uint cell = thread.x;
    uint first = level(4u);
    uint coarseCount = level(1u);
    uint fineCount = level(5u);
    uint fineOffset = level(6u);
    uint past = first + fineCount / 2u;
    uint mode = parameter(0u);
    float coarseWeight = coefficient(1u);
    float fineWeight = coefficient(2u);
    float fluxScale = coefficient(3u);
    float leftParent = initial(first - 1u);
    float rightParent = initial(past);
    if (mode < 2u)
    {
        if (cell >= fineCount)
            return;

        uint index = fineOffset + cell;
        float center = fineInput(index, mode);
        float left = cell == 0u ? (leftParent - center) * (fineWeight * (2.0 / 3.0)) :
            (fineInput(index - 1u, mode) - center) * fineWeight;
        float right = cell + 1u == fineCount ? (rightParent - center) * (fineWeight * (2.0 / 3.0)) :
            (fineInput(index + 1u, mode) - center) * fineWeight;
        storeValue(index, center + left + right);
        return;
    }
    if (cell >= coarseCount)
        return;

    // 2回の細サブステップで使った界面差を同じ親時刻の値から再構成する。
    if (cell >= first && cell < past)
    {
        uint child = fineOffset + 2u * (cell - first);
        storeValue(cell, 0.5 * (resultValue(child) + resultValue(child + 1u)));
        return;
    }
    float center = initial(cell);
    float left = 0.0;
    float right = 0.0;
    float interfaceWeight = coarseWeight * (2.0 / 3.0);
    if (cell == past)
    {
        uint end = fineOffset + fineCount - 1u;
        float difference = (initial(end) - rightParent) + (previous(end) - rightParent);
        left = interfaceWeight * difference;
        storeValue(fineOffset + fineCount + 1u, fluxScale * difference);
    }
    else if (cell > 0u)
    {
        left = coarseWeight * (initial(cell - 1u) - center);
    }
    if (cell + 1u == first)
    {
        float difference = (leftParent - initial(fineOffset)) + (leftParent - previous(fineOffset));
        right = -interfaceWeight * difference;
        storeValue(fineOffset + fineCount, fluxScale * difference);
    }
    else if (cell + 1u < coarseCount)
    {
        right = coarseWeight * (initial(cell + 1u) - center);
    }
    storeValue(cell, center + left + right);
}
