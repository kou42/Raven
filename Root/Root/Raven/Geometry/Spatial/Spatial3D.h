#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <array>
#include <compare>
#include <span>
#include <unordered_map>
#include <vector>

namespace Raven::geometry
{
// 全軸が閉区間。点や厚さ 0 の境界も有効。検索結果は構築時の入力添字。
struct SpatialBox3D
{
    math::DVec3 m_Min;
    math::DVec3 m_Max;
};

struct SpatialNeighbor
{
    double m_Distance;
    std::uint32_t m_Index;
    auto operator<=>(const SpatialNeighbor&) const = default;
};

enum class PointTreeMethod
{
    KDTree,
    SparseOctree
};

class PointTree3D
{
  public:
    // 点列を所有する静的索引。Octree の深度は 1～21。重複点は別の入力として保持する。
    [[nodiscard]] static GeometryResult<PointTree3D> Build(std::span<const math::DVec3> points,
                                                           PointTreeMethod method = PointTreeMethod::KDTree, unsigned depth = 21);
    [[nodiscard]] GeometryResult<std::vector<SpatialNeighbor>> Nearest(const math::DVec3& center, std::size_t k) const;
    [[nodiscard]] GeometryResult<std::vector<SpatialNeighbor>> Radius(const math::DVec3& center, double radius) const;
    [[nodiscard]] GeometryResult<std::vector<std::uint32_t>> Range(const SpatialBox3D& box) const;
    [[nodiscard]] std::size_t StorageBytes() const;

  private:
    struct Node
    {
        SpatialBox3D m_Box;
        std::uint32_t m_Begin;
        std::uint32_t m_End;
        std::array<std::uint32_t, 8> m_Children{};
        unsigned m_Count = 0;
    };
    std::vector<math::DVec3> m_Points;
    std::vector<std::uint32_t> m_Order;
    std::vector<Node> m_Nodes;
    std::uint32_t Partition(std::uint32_t begin, std::uint32_t end, std::span<const std::uint64_t> codes);
    void Search(std::uint32_t node, const math::DVec3& center, std::size_t k, double radius,
                std::vector<SpatialNeighbor>& hits) const;
};

enum class BvhMethod
{
    SAH,
    LBVH
};

class BoxBvh3D
{
  public:
    [[nodiscard]] static GeometryResult<BoxBvh3D> Build(std::span<const SpatialBox3D> boxes, BvhMethod method = BvhMethod::LBVH);
    // 入力順・個数を保って葉と祖先の境界を更新する。検証失敗時は変更しない。
    [[nodiscard]] GeometryResult<void> Refit(std::span<const SpatialBox3D> boxes);
    [[nodiscard]] GeometryResult<std::vector<std::uint32_t>> Query(const SpatialBox3D& box) const;
    // origin + t * direction、0 <= t <= maxT。方向の正規化は行わない。
    [[nodiscard]] GeometryResult<std::vector<std::uint32_t>> Ray(const math::DVec3& origin, const math::DVec3& direction,
                                                                 double maxT) const;
    [[nodiscard]] bool Validate() const;
    [[nodiscard]] std::size_t StorageBytes() const;

  private:
    struct Node
    {
        SpatialBox3D m_Box;
        std::uint32_t m_Left = 0;
        std::uint32_t m_Right = 0;
        std::uint32_t m_Index = 0;
    };
    std::vector<Node> m_Nodes;
    std::vector<std::uint32_t> Collect(const SpatialBox3D& box, const math::DVec3* pDirection, double maxT) const;
    std::uint32_t Partition(std::span<const SpatialBox3D> boxes, std::span<std::uint32_t> order,
                            std::span<const std::uint64_t> codes, unsigned depth);
};

// 粒子は点として、三角形などは外接 AABB として登録。Physics の粒子型や寿命に依存しない。
class UniformGrid3D
{
  public:
    [[nodiscard]] static GeometryResult<UniformGrid3D> BuildPoints(std::span<const math::Vec3> points, double cellSize);
    [[nodiscard]] static GeometryResult<UniformGrid3D> BuildBoxes(std::span<const SpatialBox3D> boxes, double cellSize);
    [[nodiscard]] GeometryResult<std::vector<std::uint32_t>> Query(const SpatialBox3D& box) const;
    [[nodiscard]] GeometryResult<std::vector<std::uint32_t>> Radius(const math::DVec3& center, double radius) const;
    [[nodiscard]] std::size_t PayloadBytes() const;

  private:
    using Cell = std::array<std::int32_t, 3>;
    struct CellHash
    {
        std::size_t operator()(const Cell& cell) const noexcept;
    };
    double m_CellSize = 1;
    std::vector<SpatialBox3D> m_Boxes;
    std::unordered_map<Cell, std::vector<std::uint32_t>, CellHash> m_Cells;
    std::vector<std::uint32_t> m_Large;
    std::vector<std::uint32_t> Collect(const SpatialBox3D& box) const;
    bool CellRange(const SpatialBox3D& box, Cell& first, Cell& last) const;
};
}
