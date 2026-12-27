#pragma once

#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/Math/MathMatrix.h"

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace Raven
{

// Scene MeshのAPI非依存な描画Snapshotです。ModelはGLSLと同じcolumn-major順です。
struct RHISceneMesh
{
    Ref<RHIBuffer> VertexBuffer;
    Ref<RHIBuffer> IndexBuffer;
    uint32_t IndexCount = 0;
    // 0はScene Entityに属さない補助描画です。Picking Attachmentでは背景扱いにします。
    uint32_t EntityID = 0u;
    RHIMaterialProperties Material;
    // Local AABBです。Boundsを取得できないMeshでは両方を原点とし、Entity原点を代表点にします。
    std::array<float, 3> LocalMinimum = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> LocalMaximum = {0.0f, 0.0f, 0.0f};
    std::array<float, 16> Model = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
};

class RHISceneDrawItemBuilder final
{
public:
    // VulkanはRavenのNDC深度[-1,1]を[0,1]へ変換し、ViewportのY方向も補正します。
    // 他Backendでは呼び出し元が適切なClip Correctionを選択します。
    static math::Mat4 VulkanClipCorrection();

    static math::Mat4 FromColumnMajor(const std::array<float, 16>& values);

    static std::array<float, 16> ToColumnMajor(const math::Mat4& matrix);

    // Model行列の左上3x3から、World Normal用の逆転置行列をrow順で求めます。
    // Shader側で正規化するため、全体のScaleは保証しません。
    static std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>
        BuildNormalTransform(const math::Mat4& model);

    // Local AABBの8頂点のうち、最も奥にある点までのView空間の深さです。大きいほど遠方です。
    // Projectionを使わないため、Backend間のClip空間の差に影響されません。
    // 非有限値を含む場合は最大値を返し、有限な描画より先(最も遠い扱い)にします。
    static float ComputeSortDepth(const math::Mat4& modelView,
        const std::array<float, 3>& localMinimum, const std::array<float, 3>& localMaximum);

    // GPU操作前に描画データを値で構築し、Frame中のScene変更を参照しません。
    static std::vector<RHISceneDrawItem> Build(
        const math::Mat4& view,
        const math::Mat4& projection,
        const std::vector<RHISceneMesh>& meshes,
        const math::Mat4& clipCorrection);

    // 呼び出し側のcapacityを再利用します。各Frameで全件再構築し、Sceneの参照や
    // 前FrameのMaterial値は保持しません。空入力でも古いResource参照を解放します。
    static void BuildInto(
        const math::Mat4& view,
        const math::Mat4& projection,
        const std::vector<RHISceneMesh>& meshes,
        const math::Mat4& clipCorrection,
        std::vector<RHISceneDrawItem>& items);
};

} // namespace Raven
