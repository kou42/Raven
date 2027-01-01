#pragma once

#include "Raven/Physics/Field/PhysicsField.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// CPUだけで距離を評価する入力形状です。GPUでの生成はDenseSDF.hが担当し、ここから逆参照しません。
namespace Raven::ph
{

// 距離はメートル、閉じた形状は内側が負です。開いたMeshの距離は符号なしです。
class DenseSDFSource final : public ScalarField
{
public:
    enum class Mode { Sphere, UnsignedMesh, ClosedMesh };
    using Triangle = std::array<std::uint32_t, 3>;

    static std::optional<DenseSDFSource> CreateSphere(math::Vec3 center, float radius);
    // 頂点はworld-spaceへ変換済みとします。閉じたMeshは一貫した面の向きが必要です。
    static std::optional<DenseSDFSource> CreateMesh(std::span<const math::Vec3> vertices,
        std::span<const Triangle> triangles, Mode mode);
    float Evaluate(const math::Vec3& worldPosition) const override;

    Mode GetMode() const;
    math::Vec3 GetCenter() const;
    float GetRadius() const;
    std::span<const math::Vec3> GetTriangleVertices() const;
    std::span<const Triangle> GetTriangleIndices() const;

private:
    DenseSDFSource() = default;
    Mode m_Mode = Mode::Sphere;
    math::Vec3 m_Center{};
    float m_Radius = 0.0f;
    std::vector<math::Vec3> m_TriangleVertices;
    std::vector<Triangle> m_TriangleIndices;
};

} // namespace Raven::ph
