#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "Raven/Math/MathVector.h"

namespace Raven
{

// ============================================================================
// MeshVertex
// ============================================================================
// Rendererへ渡す1頂点分の論理データです。
//
// Position / Color / TexCoord は既存Primitiveや既存描画コードとの互換性を維持するため
// 並び順を変更しません。Normalは末尾へ追加することで、既存の3要素aggregate初期化を
// そのまま利用できるようにしています。
//
// TexCoordはRavenの論理UVとして扱い、左上(0, 0)・右下(1, 1)、Vは下方向へ増加する規約です。
// glTFのTEXCOORD_0はこの規約と一致するためImporterで値を反転せず、そのまま保持します。
// OpenGL等のnative Texture座標系との差はTexture samplingを行うRenderer backend側で吸収します。
//
// Human / glTF ImporterではNORMAL attributeをNormalへ格納します。
// 将来Normal Mapへ進む段階では、この型へTangentを追加する想定です。
struct MeshVertex
{
    // GPU転送Layoutです。Math型のC++上のsizeofやpaddingとは独立しています。
    static constexpr uint32_t PositionOffset = 0;
    static constexpr uint32_t ColorOffset = 3 * sizeof(float);
    static constexpr uint32_t TexCoordOffset = 6 * sizeof(float);
    static constexpr uint32_t NormalOffset = 8 * sizeof(float);
    static constexpr uint32_t UploadFloatCount = 11;
    static constexpr uint32_t UploadStride = UploadFloatCount * sizeof(float);
    math::Vec3 Position{};
    math::Vec3 Color{ 1.0f, 1.0f, 1.0f };
    math::Vec2 TexCoord{};

    // 外部AssetにNORMALが存在しないケースも区別できるよう、既定値はゼロベクトルです。
    // glTF Importer実装時はNORMAL accessorから読み取った値を設定します。
    math::Vec3 Normal{};
};

// 頂点データがGPU Upload後も更新されるかを表します。
enum class GeometryUsage
{
    Static,
    Dynamic
};

// 頂点/Indexの接続関係そのものが変化するかを表します。
// SoftBodyやSkeletalは通常Fixed、破壊・切断MeshなどはDynamicを想定します。
enum class TopologyUsage
{
    Fixed,
    Dynamic
};

// ============================================================================
// MeshGeometry
// ============================================================================
// Meshの「形状データ」をGPUリソース(VertexArray)から分離して保持します。
//
// MeshGeometry : CPU側の論理的な頂点・Indexデータ
// Mesh         : MeshGeometryを描画可能なGPUリソースへ変換・所有するオブジェクト
//
// Dynamic Geometryでは、Skeletal / SoftBody / MorphなどのDeformerがSetVertices()を使って
// CPU側頂点を更新し、Mesh::SyncGeometry()でGPUへ反映する流れを想定しています。
class MeshGeometry
{
public:
    MeshGeometry() = default;

    MeshGeometry(
        std::vector<MeshVertex> vertices,
        std::vector<uint32_t> indices,
        GeometryUsage geometryUsage = GeometryUsage::Static,
        TopologyUsage topologyUsage = TopologyUsage::Fixed)
        : m_Vertices(std::move(vertices)),
          m_Indices(std::move(indices)),
          m_GeometryUsage(geometryUsage),
          m_TopologyUsage(topologyUsage)
    {
        // BoundsはGeometry更新時に一度だけ計算します。Dynamic Geometryも描画Viewごとに
        // 全頂点を再走査せず、Set/SwapVerticesで更新されたcacheを共有します。
        ComputeLocalBounds(m_LocalMinimum, m_LocalMaximum);
    }

    const std::vector<MeshVertex>& GetVertices() const { return m_Vertices; }
    const std::vector<uint32_t>& GetIndices() const { return m_Indices; }

    GeometryUsage GetGeometryUsage() const { return m_GeometryUsage; }
    TopologyUsage GetTopologyUsage() const { return m_TopologyUsage; }

    uint64_t GetRevision() const { return m_Revision; }
    uint64_t GetTopologyRevision() const { return m_TopologyRevision; }

    bool CanUpload() const
    {
        return m_Vertices.empty() == false && m_Indices.empty() == false &&
            m_Vertices.size() <= (std::numeric_limits<uint32_t>::max)() / MeshVertex::UploadStride &&
            m_Indices.size() <= (std::numeric_limits<uint32_t>::max)() / sizeof(uint32_t) &&
            IndicesInRange(m_Indices, m_Vertices.size());
    }

    // CPU形状のローカル境界です。Physics型への依存やQuery時のmutable cacheを持ちません。
    // DynamicでもSetVertices/SwapVerticesが同時に更新するcacheを返します。
    bool GetLocalBounds(math::Vec3& minimum, math::Vec3& maximum) const
    {
        if (m_Vertices.empty() == true)
        {
            return false;
        }
        minimum = m_LocalMinimum;
        maximum = m_LocalMaximum;
        return true;
    }

    // ========================================================================
    // Dynamic vertex update
    // ========================================================================
    // Static Geometryは生成後に不変という契約なので更新を拒否します。
    // またFixed TopologyではIndex接続を維持したまま頂点属性だけを変えるため、
    // 頂点数の変更も禁止します。これにより既存Indexが範囲外を参照する事故を防ぎます。
    //
    // Dynamic Topologyの同時編集はSetTopologyを使用します。頂点数のみ変える場合も、
    // 既存Indexが有効な範囲に収まることを確認してから構造Revisionを進めます。
    bool SetVertices(std::vector<MeshVertex> vertices)
    {
        if (CanReplaceVertices(vertices.size()) == false)
        {
            return false;
        }
        if (vertices.size() != m_Vertices.size())
        {
            ++m_TopologyRevision;
        }

        m_Vertices = std::move(vertices);
        ComputeLocalBounds(m_LocalMinimum, m_LocalMaximum);
        ++m_Revision;
        return true;
    }

    // Dynamic Fixed Topologyを毎フレーム変形する処理向けのゼロallocation更新です。
    // 呼び出し側の作業BufferとGeometryのBufferを交換するため、成功後のverticesには更新前の
    // Geometry頂点が入ります。次frameで同じBufferを再利用でき、SetVertices(move)で毎回失われる
    // vector capacityを往復利用できます。
    bool SwapVertices(std::vector<MeshVertex>& vertices)
    {
        if (CanReplaceVertices(vertices.size()) == false)
        {
            return false;
        }
        if (vertices.size() != m_Vertices.size())
        {
            ++m_TopologyRevision;
        }

        m_Vertices.swap(vertices);
        ComputeLocalBounds(m_LocalMinimum, m_LocalMaximum);
        ++m_Revision;
        return true;
    }

    // Index接続を変更できるのは明示的にDynamic Topologyを選んだGeometryだけです。
    bool SetTopology(std::vector<MeshVertex> vertices, std::vector<uint32_t> indices)
    {
        if (m_GeometryUsage != GeometryUsage::Dynamic || m_TopologyUsage != TopologyUsage::Dynamic ||
            vertices.empty() || indices.empty() || IndicesInRange(indices, vertices.size()) == false ||
            vertices.size() > (std::numeric_limits<uint32_t>::max)() / MeshVertex::UploadStride ||
            indices.size() > (std::numeric_limits<uint32_t>::max)() / sizeof(uint32_t))
        {
            return false;
        }
        m_Vertices = std::move(vertices);
        m_Indices = std::move(indices);
        ComputeLocalBounds(m_LocalMinimum, m_LocalMaximum);
        ++m_TopologyRevision;
        ++m_Revision;
        return true;
    }

private:
    static bool IndicesInRange(const std::vector<uint32_t>& indices, std::size_t vertexCount)
    {
        return std::all_of(indices.begin(), indices.end(), [vertexCount](uint32_t index)
        {
            return index < vertexCount;
        });
    }

    bool CanReplaceVertices(std::size_t count) const
    {
        if (m_GeometryUsage != GeometryUsage::Dynamic)
        {
            return false;
        }
        if (count == m_Vertices.size())
        {
            return true;
        }
        return m_TopologyUsage == TopologyUsage::Dynamic && count > 0 &&
            count <= (std::numeric_limits<uint32_t>::max)() / MeshVertex::UploadStride &&
            IndicesInRange(m_Indices, count);
    }

    void ComputeLocalBounds(math::Vec3& minimum, math::Vec3& maximum) const
    {
        if (m_Vertices.empty() == true)
        {
            return;
        }
        minimum = m_Vertices.front().Position;
        maximum = minimum;
        for (const MeshVertex& vertex : m_Vertices)
        {
            minimum.x = std::min(minimum.x, vertex.Position.x);
            minimum.y = std::min(minimum.y, vertex.Position.y);
            minimum.z = std::min(minimum.z, vertex.Position.z);
            maximum.x = std::max(maximum.x, vertex.Position.x);
            maximum.y = std::max(maximum.y, vertex.Position.y);
            maximum.z = std::max(maximum.z, vertex.Position.z);
        }
    }

    math::Vec3 m_LocalMinimum{};
    math::Vec3 m_LocalMaximum{};
    std::vector<MeshVertex> m_Vertices;
    std::vector<uint32_t> m_Indices;

    GeometryUsage m_GeometryUsage = GeometryUsage::Static;
    TopologyUsage m_TopologyUsage = TopologyUsage::Fixed;

    // CPU Geometryが何回変更されたかを表す単調増加カウンタです。
    // Mesh側は最後にGPUへUploadしたRevisionと比較し、不要な再Uploadを避けます。
    uint64_t m_Revision = 0;
    uint64_t m_TopologyRevision = 0;
};

} // namespace Raven
