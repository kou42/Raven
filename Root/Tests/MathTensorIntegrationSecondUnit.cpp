// Geometry / Tensor ロードマップ V01: 複数翻訳単位の確認用の 2 つ目の翻訳単位です。
// MathTensorIntegrationTests.cpp と一緒にコンパイル・リンクし、全ヘッダーを複数の翻訳単位から include しても
// 重複定義（ODR 違反によるリンクエラー）が起きないこと、同じ入力に同じ結果を返すことを確認します。
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Tensor/Tensor.h"
#include "Raven/Math/Tensor/TensorOperations.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
#include "Raven/Math/Tensor/TensorTransform.h"
#include "Raven/Math/Tensor/FourthOrderTensor.h"
#include "Raven/Math/Tensor/TensorNotation.h"
#include "Raven/Math/Tensor/TangentOperator.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"

namespace Raven::math::integration
{
// 主要な API を一通り呼び、結果を 1 つの値にまとめます。同じ関数を 1 つ目の翻訳単位でも実装して比較します。
double SecondUnitProbe(const DMat3& deformation)
{
    using namespace Raven::math::tensor;
    using namespace Raven::math::geometry;
    const auto energy = [](const auto& f)
    {
        return FrobeniusInner(f, f) + ThirdInvariant(f);
    };
    const auto gradient = EnergyGradient(energy, deformation);
    const auto principal = PrincipalValues(Symmetric(deformation));
    const auto voigt = ToVoigtStress(Symmetric(deformation));
    const double volume = SignedTetrahedronVolume(DVec3{0, 0, 0}, deformation.Column(0), deformation.Column(1), deformation.Column(2));
    const auto orientation = Orient3DExact(DVec3{0, 0, 0}, deformation.Column(0), deformation.Column(1), deformation.Column(2));
    const double symmetricIdentity = SymmetricIdentityFourth<double, 3>()(0, 1, 1, 0);
    return gradient.m_Value + gradient.m_Gradient[1][2] + principal->m_Values[2] + (*voigt)[3] + volume + static_cast<double>(static_cast<int>(*orientation)) + symmetricIdentity;
}
}
