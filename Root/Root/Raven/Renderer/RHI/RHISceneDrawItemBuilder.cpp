#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven
{
math::Mat4 RHISceneDrawItemBuilder::VulkanClipCorrection()
{
    return math::Mat4(
        1.0f,  0.0f, 0.0f, 0.0f,
        0.0f, -1.0f, 0.0f, 0.0f,
        0.0f,  0.0f, 0.5f, 0.5f,
        0.0f,  0.0f, 0.0f, 1.0f);
}

math::Mat4 RHISceneDrawItemBuilder::FromColumnMajor(const std::array<float, 16>& values)
{
    math::Mat4 result{};
    for (std::size_t column = 0; column < 4; ++column)
    {
        for (std::size_t row = 0; row < 4; ++row)
        {
            result.m[row][column] = values[column * 4 + row];
        }
    }
    return result;
}

std::array<float, 16> RHISceneDrawItemBuilder::ToColumnMajor(const math::Mat4& matrix)
{
    std::array<float, 16> result{};
    for (std::size_t column = 0; column < 4; ++column)
    {
        for (std::size_t row = 0; row < 4; ++row)
        {
            result[column * 4 + row] = matrix.m[row][column];
        }
    }
    return result;
}

std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>
RHISceneDrawItemBuilder::BuildNormalTransform(const math::Mat4& model)
{
    // 逆転置行列は余因子行列 / 行列式です。大きさはShaderの正規化で消えるため、
    // 行列式は符号だけを使います。潰れたScaleでも0除算を起こしません。
    const auto& m = model.m;
    std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount> result{
        m[1][1] * m[2][2] - m[1][2] * m[2][1],
        m[1][2] * m[2][0] - m[1][0] * m[2][2],
        m[1][0] * m[2][1] - m[1][1] * m[2][0],
        0.0f,
        m[0][2] * m[2][1] - m[0][1] * m[2][2],
        m[0][0] * m[2][2] - m[0][2] * m[2][0],
        m[0][1] * m[2][0] - m[0][0] * m[2][1],
        0.0f,
        m[0][1] * m[1][2] - m[0][2] * m[1][1],
        m[0][2] * m[1][0] - m[0][0] * m[1][2],
        m[0][0] * m[1][1] - m[0][1] * m[1][0],
        0.0f
    };
    const float determinant =
        m[0][0] * result[0] + m[0][1] * result[1] + m[0][2] * result[2];

    float largest = 0.0f;
    for (const float value : result)
    {
        largest = std::max(largest, std::abs(value));
    }
    if (largest > 0.0f && std::isfinite(largest) == true)
    {
        // 極端なScaleでShader内の長さ計算が0や無限大にならないよう、最大要素を1に揃えます。
        const float scale = (determinant < 0.0f ? -1.0f : 1.0f) / largest;
        for (float& value : result)
        {
            value *= scale;
        }
    }
    return result;
}

float RHISceneDrawItemBuilder::ComputeSortDepth(const math::Mat4& modelView,
    const std::array<float, 3>& localMinimum, const std::array<float, 3>& localMaximum)
{
    // Camera前方は-Zです。深さは各軸について独立な1次式なので、軸ごとに大きい側を選ぶだけで
    // 8頂点の最大値と一致します。回転・非一様Scale・鏡映も行列の係数に含まれます。
    float depth = -modelView.m[2][3];
    bool valid = std::isfinite(depth);
    for (std::size_t axis = 0; axis < localMinimum.size(); ++axis)
    {
        const float atMinimum = -modelView.m[2][axis] * localMinimum[axis];
        const float atMaximum = -modelView.m[2][axis] * localMaximum[axis];
        // std::maxはNaNを引数の順序によって無視するため、比較前に検出します。
        valid = valid && std::isfinite(atMinimum) && std::isfinite(atMaximum);
        depth += std::max(atMinimum, atMaximum);
    }
    return valid == true && std::isfinite(depth) == true ? depth : (std::numeric_limits<float>::max)();
}

std::vector<RHISceneDrawItem> RHISceneDrawItemBuilder::Build(
    const math::Mat4& view,
    const math::Mat4& projection,
    const std::vector<RHISceneMesh>& meshes,
    const math::Mat4& clipCorrection)
{
    std::vector<RHISceneDrawItem> items;
    BuildInto(view, projection, meshes, clipCorrection, items);
    return items;
}

void RHISceneDrawItemBuilder::BuildInto(
    const math::Mat4& view,
    const math::Mat4& projection,
    const std::vector<RHISceneMesh>& meshes,
    const math::Mat4& clipCorrection,
    std::vector<RHISceneDrawItem>& items)
{
    const math::Mat4 viewProjection =
        clipCorrection * projection * view;
    // 確保失敗時は既存Snapshotを残します。容量確保後の構築は値と共有参照の
    // コピーだけなので、古いResource参照を解放して同じ領域へ再構築できます。
    items.reserve(meshes.size());
    items.clear();
    for (const RHISceneMesh& mesh : meshes)
    {
        RHISceneDrawItem item;
        item.VertexBuffer = mesh.VertexBuffer;
        item.IndexBuffer = mesh.IndexBuffer;
        item.IndexCount = mesh.IndexCount;
        item.EntityID = mesh.EntityID;
        item.Material = mesh.Material;
        const math::Mat4 model = FromColumnMajor(mesh.Model);
        item.ClipTransform = ToColumnMajor(viewProjection * model);
        if (item.Material.RequiresMaterialConstants() == true)
        {
            item.NormalTransform = BuildNormalTransform(model);
        }
        item.SortDepth = ComputeSortDepth(view * model, mesh.LocalMinimum, mesh.LocalMaximum);
        items.push_back(std::move(item));
    }
}

} // namespace Raven
