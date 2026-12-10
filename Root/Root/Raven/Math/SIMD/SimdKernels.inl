// このファイルには #pragma once を付けません。SimdMath.inl が命令セットごとの名前空間（sse2 / sse41 / avx2）の中で
// 複数回 include し、同じアルゴリズムを異なる SIMD 型と target 属性で生成します。
// include する側で次を定義してから include してください。
//   - 型 Float / Int / Mask と定数 Width（1つの SIMD 値の要素数）
//   - マクロ RAVEN_SIMD_KERNEL_ATTRIBUTE（その命令セットの target 属性。SSE2 では空）
//   - 関数 Float RoundKernel(Float)（最近接偶数への丸め。命令セットごとに最適な命令を使う）
// テンプレートの実体化は定義位置の target 属性を引き継ぐため、命令セットごとに定義そのものを複製する必要があります
// （1つのテンプレートを AVX2 の型で実体化しても、gcc / clang では AVX2 命令を使う許可が付かずコンパイルできません）。
//
// アルゴリズムと係数は Raven::math::fast（FastMath.h）の float 版と同じです。融合しない MulAdd を使う段階（sse2 / sse41）では、
// 引数が FastTrigonometryMaxInput 以下の範囲で fast::FastSin 等と同じ演算を同じ順序で行います。

using Vector3 = SimdVector3<Float>;

template<std::size_t N>
RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float EvaluatePolynomial(const double (&coefficients)[N], Float x) noexcept
{
    Float result = Float::Splat(static_cast<float>(coefficients[N - 1]));
    for (std::size_t i = N - 1; i > 0; --i)
    {
        result = MulAdd(result, x, Float::Splat(static_cast<float>(coefficients[i - 1])));
    }
    return result;
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline SimdSinCosResult<Float> SinCos(Float x) noexcept
{
    using Traits = fast::detail::FastMathTraits<float>;
    // 丸め結果に +0 を足して -0 を +0 にします。k = -0 のままだと x - k·C が -0 - (-0) = +0 になり、sin(-0) = -0 が失われるためです
    // （fast::FastSinCos の丸め（2^23 を足して引く）は常に +0 を返すので、それと結果を一致させる目的もあります）。
    const Float k = RoundKernel(x * Float::Splat(2.0f * InvPiV<float>)) + Float::Zero();
    const Float r = ((x - k * Float::Splat(Traits::PiOver2High)) - k * Float::Splat(Traits::PiOver2Middle)) - k * Float::Splat(Traits::PiOver2Low);
    const Float u = r * r;
    const Float s = r * EvaluatePolynomial(fast::detail::FastSinCoefficients, u);
    const Float c = EvaluatePolynomial(fast::detail::FastCosCoefficients, u);
    // 象限 q = k mod 4（2 の補数の下位2ビットなので負の k でも 0..3）で sin / cos の入れ替えと符号を決めます。
    const Int quadrant = ConvertToIntTruncate(k) & Int::Splat(3);
    const Mask isSwapped = (quadrant & Int::Splat(1)) == Int::Splat(1);
    const Mask isSinNegative = (quadrant & Int::Splat(2)) == Int::Splat(2);
    const Mask isCosNegative = ((quadrant + Int::Splat(1)) & Int::Splat(2)) == Int::Splat(2);
    const Float sinValue = Select(isSwapped, c, s);
    const Float cosValue = Select(isSwapped, s, c);
    SimdSinCosResult<Float> result{Select(isSinNegative, -sinValue, sinValue), Select(isCosNegative, -cosValue, cosValue)};
    // 最適化で引数還元中の +0 加算が省略されても、sin(±0) は入力の符号を保ちます。
    result.m_Sin = Select(x == Float::Zero(), x, result.m_Sin);
    // 範囲外・NaN・±∞ の要素がある場合だけ、その要素を標準関数で計算し直します（fast::FastSinCos と同じ契約）。
    const Mask isOutOfRange = Not(Abs(x) <= Float::Splat(fast::FastTrigonometryMaxInput<float>));
    if (Any(isOutOfRange) == true)
    {
        float input[Width];
        float sinLanes[Width];
        float cosLanes[Width];
        x.Store(input);
        result.m_Sin.Store(sinLanes);
        result.m_Cos.Store(cosLanes);
        const int bits = ToBits(isOutOfRange);
        for (std::size_t i = 0; i < Width; ++i)
        {
            if (((bits >> i) & 1) != 0)
            {
                sinLanes[i] = std::sin(input[i]);
                cosLanes[i] = std::cos(input[i]);
            }
        }
        result.m_Sin = Float::Load(sinLanes);
        result.m_Cos = Float::Load(cosLanes);
    }
    return result;
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Sin(Float x) noexcept
{
    return SinCos(x).m_Sin;
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Cos(Float x) noexcept
{
    return SinCos(x).m_Cos;
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Exp(Float x) noexcept
{
    using Traits = fast::detail::FastMathTraits<float>;
    const Float k = RoundKernel(x * Float::Splat(std::numbers::log2e_v<float>));
    const Float r = (x - k * Float::Splat(Traits::Ln2High)) - k * Float::Splat(Traits::Ln2Low);
    const Float p = EvaluatePolynomial(fast::detail::FastExpCoefficients, r);
    // 2^k を 2^(floor(k/2))·2^(k - floor(k/2)) に分け、どちらも正規化数の指数で組み立てます（結果が非正規化数になる場合のため）。
    const Int exponent = ConvertToIntTruncate(k);
    const Int half = ShiftRightArithmetic<1>(exponent);
    const Int rest = exponent - half;
    const Float scaleHalf = BitCastToFloat(ShiftLeft<23>(half + Int::Splat(Traits::ExponentBias)));
    const Float scaleRest = BitCastToFloat(ShiftLeft<23>(rest + Int::Splat(Traits::ExponentBias)));
    Float result = p * scaleHalf * scaleRest;
    // 範囲外の要素は k が大きすぎて指数の組み立てが壊れるため、ここで規定の値に置き換えます。
    result = Select(x > Float::Splat(Traits::ExpMaxInput), Float::Splat(std::numeric_limits<float>::infinity()), result);
    result = Select(x < Float::Splat(Traits::ExpMinInput), Float::Zero(), result);
    return Select(x != x, x, result);
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Log(Float x) noexcept
{
    using Traits = fast::detail::FastMathTraits<float>;
    const Mask isSubnormal = (x < Float::Splat(std::numeric_limits<float>::min())) & (x > Float::Zero());
    const Float scaled = Select(isSubnormal, x * Float::Splat(Traits::SubnormalScale), x);
    const Int adjust = Select(isSubnormal, Int::Splat(Traits::SubnormalScaleExponent), Int::Splat(0));
    const Int bits = BitCastToInt(scaled);
    Int exponent = ShiftRightLogical<23>(bits) - Int::Splat(Traits::ExponentBias) - adjust;
    Float m = BitCastToFloat((bits & Int::Splat(0x007FFFFF)) | Int::Splat(0x3F800000));
    const Mask isLarge = m > Float::Splat(Sqrt2V<float>);
    m = Select(isLarge, m * Float::Splat(0.5f), m);
    exponent = Select(isLarge, exponent + Int::Splat(1), exponent);
    const Float f = m - Float::Splat(1.0f);
    const Float e = ConvertToFloat(exponent);
    Float result = e * Float::Splat(Traits::Ln2High) + (f * EvaluatePolynomial(fast::detail::FastLogCoefficients, f) + e * Float::Splat(Traits::Ln2Low));
    // 特殊値: 0 → -∞、負 → NaN、+∞ → +∞、NaN → NaN（fast::FastLog と同じ）。
    result = Select(x == Float::Zero(), Float::Splat(-std::numeric_limits<float>::infinity()), result);
    result = Select(x < Float::Zero(), Float::Splat(std::numeric_limits<float>::quiet_NaN()), result);
    result = Select(x == Float::Splat(std::numeric_limits<float>::infinity()), x, result);
    return Select(x != x, x, result);
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Dot(const Vector3& a, const Vector3& b) noexcept
{
    return MulAdd(a.m_Z, b.m_Z, MulAdd(a.m_Y, b.m_Y, a.m_X * b.m_X));
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Vector3 Cross(const Vector3& a, const Vector3& b) noexcept
{
    return Vector3{a.m_Y * b.m_Z - a.m_Z * b.m_Y, a.m_Z * b.m_X - a.m_X * b.m_Z, a.m_X * b.m_Y - a.m_Y * b.m_X};
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float Length(const Vector3& a) noexcept
{
    return Sqrt(Dot(a, a));
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline Vector3 Normalize(const Vector3& a) noexcept
{
    // 長さが 0（または NaN）の要素は 0 ベクトルを返します。0 除算による NaN が後段へ広がるのを防ぐためです。
    const Float length = Length(a);
    const Mask isValid = length > Float::Zero();
    const Float inverse = Float::Splat(1.0f) / Select(isValid, length, Float::Splat(1.0f));
    return Vector3{Select(isValid, a.m_X * inverse, Float::Zero()), Select(isValid, a.m_Y * inverse, Float::Zero()), Select(isValid, a.m_Z * inverse, Float::Zero())};
}

// 行優先の行 pRow と (x, y, z, w) の内積です。w は点で 1、方向で 0 として呼び出します。
RAVEN_SIMD_KERNEL_ATTRIBUTE inline Float TransformRow(const float* pRow, const Vector3& v, float w) noexcept
{
    return MulAdd(Float::Splat(pRow[2]), v.m_Z, MulAdd(Float::Splat(pRow[1]), v.m_Y, MulAdd(Float::Splat(pRow[0]), v.m_X, Float::Splat(pRow[3] * w))));
}

// 行優先（row-major）の 4×4 行列 pMatrix（16 要素）で点を変換します。列ベクトル規約（p' = M·p、Raven::math::Mat4 と同じ）で w = 1 とし、
// 平行移動は 4 列目（pMatrix[3], pMatrix[7], pMatrix[11]）です。4 行目と射影の w 除算は使いません（アフィン変換用）。
RAVEN_SIMD_KERNEL_ATTRIBUTE inline Vector3 TransformPoint(const float* pMatrix, const Vector3& p) noexcept
{
    return Vector3{TransformRow(pMatrix, p, 1.0f), TransformRow(pMatrix + 4, p, 1.0f), TransformRow(pMatrix + 8, p, 1.0f)};
}

// TransformPoint と同じ規約で方向ベクトルを変換します（平行移動を加えません）。
RAVEN_SIMD_KERNEL_ATTRIBUTE inline Vector3 TransformDirection(const float* pMatrix, const Vector3& d) noexcept
{
    return Vector3{TransformRow(pMatrix, d, 0.0f), TransformRow(pMatrix + 4, d, 0.0f), TransformRow(pMatrix + 8, d, 0.0f)};
}

// ===== 配列処理（端数処理つき）=====
// Width 要素ずつ処理し、最後の Width 未満の端数は Width 要素の一時バッファへ詰めて同じ関数で計算してから必要な分だけ書き戻します。
// 端数のために配列の範囲外を読み書きしないためです。バッファの余りは fillValue で埋めます（Log では 1 にして無駄な NaN 計算を避けます）。
struct SinOperation
{
    RAVEN_SIMD_KERNEL_ATTRIBUTE static Float Apply(Float x) noexcept
    {
        return Sin(x);
    }
};

struct CosOperation
{
    RAVEN_SIMD_KERNEL_ATTRIBUTE static Float Apply(Float x) noexcept
    {
        return Cos(x);
    }
};

struct ExpOperation
{
    RAVEN_SIMD_KERNEL_ATTRIBUTE static Float Apply(Float x) noexcept
    {
        return Exp(x);
    }
};

struct LogOperation
{
    RAVEN_SIMD_KERNEL_ATTRIBUTE static Float Apply(Float x) noexcept
    {
        return Log(x);
    }
};

template<class TOperation>
RAVEN_SIMD_KERNEL_ATTRIBUTE inline void ApplyToArray(const float* pInput, float* pOutput, std::size_t count, float fillValue) noexcept
{
    std::size_t i = 0;
    for (; i + Width <= count; i += Width)
    {
        TOperation::Apply(Float::Load(pInput + i)).Store(pOutput + i);
    }
    if (i < count)
    {
        float buffer[Width];
        for (std::size_t j = 0; j < Width; ++j)
        {
            buffer[j] = (i + j < count) ? pInput[i + j] : fillValue;
        }
        TOperation::Apply(Float::Load(buffer)).Store(buffer);
        for (std::size_t j = 0; i + j < count; ++j)
        {
            pOutput[i + j] = buffer[j];
        }
    }
}

// SoA の3成分配列から Width 個のベクトルを読み込みます。端数は 0 で埋めます。
RAVEN_SIMD_KERNEL_ATTRIBUTE inline Vector3 LoadVector3(const float* pX, const float* pY, const float* pZ, std::size_t offset, std::size_t count) noexcept
{
    if (offset + Width <= count)
    {
        return Vector3{Float::Load(pX + offset), Float::Load(pY + offset), Float::Load(pZ + offset)};
    }
    float x[Width] = {};
    float y[Width] = {};
    float z[Width] = {};
    for (std::size_t j = 0; offset + j < count; ++j)
    {
        x[j] = pX[offset + j];
        y[j] = pY[offset + j];
        z[j] = pZ[offset + j];
    }
    return Vector3{Float::Load(x), Float::Load(y), Float::Load(z)};
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline void StoreFloat(Float value, float* pDestination, std::size_t offset, std::size_t count) noexcept
{
    if (offset + Width <= count)
    {
        value.Store(pDestination + offset);
        return;
    }
    float buffer[Width];
    value.Store(buffer);
    for (std::size_t j = 0; offset + j < count; ++j)
    {
        pDestination[offset + j] = buffer[j];
    }
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline void DotArray(const float* pAx, const float* pAy, const float* pAz, const float* pBx, const float* pBy, const float* pBz, float* pOutput, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; i += Width)
    {
        const Vector3 a = LoadVector3(pAx, pAy, pAz, i, count);
        const Vector3 b = LoadVector3(pBx, pBy, pBz, i, count);
        StoreFloat(Dot(a, b), pOutput, i, count);
    }
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline void NormalizeArray(const float* pX, const float* pY, const float* pZ, float* pOutX, float* pOutY, float* pOutZ, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; i += Width)
    {
        const Vector3 n = Normalize(LoadVector3(pX, pY, pZ, i, count));
        StoreFloat(n.m_X, pOutX, i, count);
        StoreFloat(n.m_Y, pOutY, i, count);
        StoreFloat(n.m_Z, pOutZ, i, count);
    }
}

RAVEN_SIMD_KERNEL_ATTRIBUTE inline void TransformPointArray(const float* pMatrix, const float* pX, const float* pY, const float* pZ, float* pOutX, float* pOutY, float* pOutZ, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; i += Width)
    {
        const Vector3 p = TransformPoint(pMatrix, LoadVector3(pX, pY, pZ, i, count));
        StoreFloat(p.m_X, pOutX, i, count);
        StoreFloat(p.m_Y, pOutY, i, count);
        StoreFloat(p.m_Z, pOutZ, i, count);
    }
}
