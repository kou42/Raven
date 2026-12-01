RWByteAddressBuffer a : register(u0);
RWByteAddressBuffer b : register(u1);
RWByteAddressBuffer c : register(u2);
RWByteAddressBuffer d : register(u3);
RWByteAddressBuffer e : register(u4);
RWByteAddressBuffer parameters : register(u5);
#define A(i) a.Load((i) * 4u)
#define B(i) b.Load((i) * 4u)
#define C(i) c.Load((i) * 4u)
#define P(i) parameters.Load((i) * 4u)
#define WRITE_B(i, value) b.Store((i) * 4u, value)
#define WRITE_C(i, value) c.Store((i) * 4u, value)
#define WRITE_D(i, value) d.Store((i) * 4u, value)
#define WRITE_E(i, value) e.Store((i) * 4u, value)
#define INCREMENT(cell) b.InterlockedAdd((cell) * 4u, 1u)
#define ALLOCATE(cell, cursor) b.InterlockedAdd((cell) * 4u, 1u, cursor)

static const uint invalidCell = 0xffffffffu;

uint FindCell(uint index)
{
    float3 position = asfloat(a.Load3(index * 16u));
    float3 origin = asfloat(uint3(P(8), P(9), P(10)));
    float3 cell = floor((position - origin) / asfloat(P(7)));
    float3 dimensions = float3(P(4), P(5), P(6));
    if (all(cell >= 0.0f) && all(cell < dimensions))
    {
        uint3 coordinate = uint3(cell);
        return (coordinate.z * P(5) + coordinate.y) * P(4) + coordinate.x;
    }
    return invalidCell;
}

// ソート済み Key の上限を求める。無効点の番兵は有効な Cell thread.x と衝突しない。
uint FindEnd(uint key, uint count, bool inclusive)
{
    uint begin = 0u;
    uint end = count;
    while (begin < end)
    {
        uint middle = begin + (end - begin) / 2u;
        uint candidate = A(middle * 2u);
        if (candidate < key || (inclusive && candidate == key))
        {
            begin = middle + 1u;
        }
        else
        {
            end = middle;
        }
    }
    return begin;
}

void WriteRange(uint slot, uint cell, uint begin, uint end)
{
    WRITE_D(slot * 3u, cell);
    WRITE_D(slot * 3u + 1u, begin);
    WRITE_D(slot * 3u + 2u, end);
}

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    const uint pointCount = P(0);
    const uint cellCount = P(1);
    const uint stride = P(2);
    const uint mode = P(3);
    if (thread.x == 0u)
    {
        if (mode == 0u)
        {
            WRITE_C(0u, cellCount);
        }
        else if (mode == 5u)
        {
            WRITE_C(0u, FindEnd(invalidCell, pointCount, false));
        }
    }
    uint count = pointCount;
    if (mode == 0u || mode == 2u)
    {
        count = cellCount;
    }
    else if (mode == 6u)
    {
        count = C(0u);
    }
    for (uint index = thread.x; index < count;)
    {
        if (mode == 0u)
        {
            WRITE_B(index, 0u);
        }
        else if (mode == 1u)
        {
            const uint cell = FindCell(index);
            WRITE_C(index, cell);
            if (cell != invalidCell)
            {
                INCREMENT(cell);
            }
        }
        else if (mode == 2u)
        {
            uint end = C(0u);
            if (index + 1u < cellCount)
            {
                end = A(index + 1u);
            }
            WriteRange(index, index, A(index), end);
            // Count Buffer を Scatter のセル内 Cursor として再利用する。
            WRITE_B(index, 0u);
        }
        else if (mode == 3u)
        {
            const uint cell = A(index);
            if (cell != invalidCell)
            {
                uint cursor;
                ALLOCATE(cell, cursor);
                WRITE_E(C(cell) + cursor, index);
            }
        }
        else if (mode == 4u)
        {
            WRITE_B(index * 2u, FindCell(index));
            WRITE_B(index * 2u + 1u, index);
        }
        else if (mode == 5u)
        {
            const uint key = A(index * 2u);
            const bool valid = key != invalidCell;
            bool starts = valid;
            if (valid && index != 0u)
            {
                starts = A((index - 1u) * 2u) != key;
            }
            WRITE_B(index, starts ? 1u : 0u);
            if (valid)
            {
                WRITE_E(index, A(index * 2u + 1u));
            }
        }
        else
        {
            const uint begin = B(index);
            const uint key = A(begin * 2u);
            WriteRange(index, key, begin, FindEnd(key, pointCount, true));
        }
        if (count - index <= stride)
        {
            break;
        }
        index += stride;
    }
}
