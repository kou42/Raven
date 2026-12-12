#include "Raven/Geometry/Spatial/Spatial3D.h"
#include "Raven/Math/MathBit.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>

namespace Raven::geometry
{
namespace
{
using Id = std::uint32_t;
using Indices = std::vector<Id>;
using Vec = math::DVec3;
using Box = SpatialBox3D;
using Hits = std::vector<SpatialNeighbor>;

// 座標差の二乗と SAH の面積×要素数を double の有限範囲に保つ。
constexpr double coordinateLimit = 1e140;
constexpr std::size_t entryLimit = std::numeric_limits<Id>::max() / 2;
bool Valid(const Vec& v)
{
    return std::abs(v[0]) <= coordinateLimit && std::abs(v[1]) <= coordinateLimit && std::abs(v[2]) <= coordinateLimit;
}

bool Valid(const Box& box)
{
    if (Valid(box.m_Min) == false || Valid(box.m_Max) == false)
    {
        return false;
    }
    for (int i = 0; i < 3; ++i)
    {
        if (box.m_Min[i] > box.m_Max[i])
        {
            return false;
        }
    }
    return true;
}

GeometryResult<void> CheckBoxes(std::span<const Box> boxes)
{
    if (boxes.size() > entryLimit)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    for (std::size_t i = 0; i < boxes.size(); ++i)
    {
        if (Valid(boxes[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
    }
    return {};
}

Box Merge(Box a, const Box& b)
{
    for (int i = 0; i < 3; ++i)
    {
        a.m_Min[i] = std::min(a.m_Min[i], b.m_Min[i]);
        a.m_Max[i] = std::max(a.m_Max[i], b.m_Max[i]);
    }
    return a;
}

bool Overlap(const Box& a, const Box& b)
{
    for (int i = 0; i < 3; ++i)
    {
        if (a.m_Max[i] < b.m_Min[i] || b.m_Max[i] < a.m_Min[i])
        {
            return false;
        }
    }
    return true;
}

double Distance(const Box& box, const Vec& p)
{
    Vec d{};
    for (int i = 0; i < 3; ++i)
    {
        d[i] = p[i] - std::clamp(p[i], box.m_Min[i], box.m_Max[i]);
    }
    return std::hypot(d[0], d[1], d[2]);
}

// 最大端は最終セルに含め、幅 0 の軸は常に 0。等しい符号は入力番号で決定的に並べる。
std::vector<std::uint64_t> MortonOrder(std::span<const Vec> points, Indices& order, unsigned depth)
{
    Box bounds{points.front(), points.front()};
    for (const auto& p : points)
    {
        bounds = Merge(bounds, {p, p});
    }
    std::vector<std::uint64_t> codes;
    codes.reserve(points.size());
    const Id cells = 1u << depth;
    for (const auto& p : points)
    {
        std::array<Id, 3> coord{};
        for (int i = 0; i < 3; ++i)
        {
            const double extent = bounds.m_Max[i] - bounds.m_Min[i];
            if (extent > 0)
            {
                const double scaled = (p[i] - bounds.m_Min[i]) / extent * cells;
                coord[i] = std::min(cells - 1, static_cast<Id>(scaled));
            }
        }
        codes.push_back(*math::MortonEncode3D(coord[0], coord[1], coord[2]));
    }
    std::sort(order.begin(), order.end(), [&](Id a, Id b) { return codes[a] == codes[b] ? a < b : codes[a] < codes[b]; });
    return codes;
}
}

GeometryResult<PointTree3D> PointTree3D::Build(std::span<const Vec> points, PointTreeMethod method, unsigned depth)
{
    if (points.size() > entryLimit)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    if (method == PointTreeMethod::SparseOctree && (depth == 0 || depth > 21))
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        if (Valid(points[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
    }
    PointTree3D tree;
    if (points.empty() == false)
    {
        tree.m_Points.assign(points.begin(), points.end());
        tree.m_Order.resize(points.size());
        std::iota(tree.m_Order.begin(), tree.m_Order.end(), 0u);
        std::vector<std::uint64_t> codes;
        if (method == PointTreeMethod::SparseOctree)
        {
            codes = MortonOrder(points, tree.m_Order, depth);
        }
        tree.Partition(0, static_cast<Id>(points.size()), codes);
    }
    return tree;
}

Id PointTree3D::Partition(Id begin, Id end, std::span<const std::uint64_t> codes)
{
    const Id node = static_cast<Id>(m_Nodes.size());
    const Vec p = m_Points[m_Order[begin]];
    Box box{p, p};
    for (Id i = begin + 1; i < end; ++i)
    {
        const auto& point = m_Points[m_Order[i]];
        box = Merge(box, {point, point});
    }
    m_Nodes.push_back({box, begin, end});
    constexpr Id leafSize = 8;
    if (end - begin <= leafSize)
    {
        return node;
    }
    // 再帰による vector 再配置のため、子の追加前後で親への参照を持ち越さない。
    auto addChild = [&](Id first, Id last) {
        const Id child = Partition(first, last, codes);
        auto& parent = m_Nodes[node];
        parent.m_Children[parent.m_Count++] = child;
    };
    if (codes.empty())
    {
        const auto extent = box.m_Max - box.m_Min;
        int axis = extent[1] > extent[0] ? 1 : 0;
        if (extent[2] > extent[axis])
        {
            axis = 2;
        }
        const Id mid = begin + (end - begin) / 2;
        std::nth_element(m_Order.begin() + begin, m_Order.begin() + mid, m_Order.begin() + end, [&](Id a, Id b) {
            const double x = m_Points[a][axis];
            const double y = m_Points[b][axis];
            return x == y ? a < b : x < y;
        });
        addChild(begin, mid);
        addChild(mid, end);
    }
    else
    {
        // 共通の上位桁を飛ばし、空の子と単一の子しか持たない節を確保しない。
        const auto different = codes[m_Order[begin]] ^ codes[m_Order[end - 1]];
        if (different != 0)
        {
            const auto shift = 3u * ((static_cast<unsigned>(std::bit_width(different)) - 1) / 3);
            for (Id first = begin; first < end;)
            {
                Id last = first + 1;
                while (last < end && (codes[m_Order[first]] >> shift) == (codes[m_Order[last]] >> shift))
                {
                    ++last;
                }
                addChild(first, last);
                first = last;
            }
        }
    }
    return node;
}

void PointTree3D::Search(Id node, const Vec& center, std::size_t k, double radius, Hits& hits) const
{
    const auto& n = m_Nodes[node];
    // 同距離でより小さな入力番号が残るため、下限が等しい枝も探索する。
    if (hits.size() == k)
    {
        radius = std::min(radius, hits.front().m_Distance);
    }
    if (Distance(n.m_Box, center) > radius)
    {
        return;
    }
    if (n.m_Count != 0)
    {
        std::array<std::pair<double, Id>, 8> children{};
        for (unsigned j = 0; j < n.m_Count; ++j)
        {
            const Id child = n.m_Children[j];
            children[j] = {Distance(m_Nodes[child].m_Box, center), child};
        }
        std::sort(children.begin(), children.begin() + n.m_Count);
        for (unsigned j = 0; j < n.m_Count; ++j)
        {
            Search(children[j].second, center, k, radius, hits);
        }
        return;
    }
    for (Id i = n.m_Begin; i < n.m_End; ++i)
    {
        const auto index = m_Order[i];
        const auto d = center - m_Points[index];
        const SpatialNeighbor hit{std::hypot(d[0], d[1], d[2]), index};
        if (hit.m_Distance > radius)
        {
            continue;
        }
        if (hits.size() == k)
        {
            if (hit >= hits.front())
            {
                continue;
            }
            std::pop_heap(hits.begin(), hits.end());
            hits.pop_back();
        }
        hits.push_back(hit);
        std::push_heap(hits.begin(), hits.end());
    }
}

GeometryResult<Hits> PointTree3D::Nearest(const Vec& center, std::size_t k) const
{
    if (Valid(center) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    Hits hits;
    if (m_Nodes.empty() == false && k > 0)
    {
        Search(0, center, k, std::numeric_limits<double>::infinity(), hits);
        std::sort_heap(hits.begin(), hits.end());
    }
    return hits;
}

GeometryResult<Hits> PointTree3D::Radius(const Vec& center, double radius) const
{
    if (Valid(center) == false || std::isfinite(radius) == false || radius < 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    Hits hits;
    if (m_Nodes.empty() == false)
    {
        Search(0, center, m_Points.size(), radius, hits);
        std::sort_heap(hits.begin(), hits.end());
    }
    return hits;
}

GeometryResult<Indices> PointTree3D::Range(const Box& box) const
{
    if (Valid(box) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    Indices hits;
    Indices stack;
    if (m_Nodes.empty() == false)
    {
        stack.push_back(0);
    }
    while (stack.empty() == false)
    {
        const auto& node = m_Nodes[stack.back()];
        stack.pop_back();
        if (Overlap(node.m_Box, box) == false)
        {
            continue;
        }
        stack.insert(stack.end(), node.m_Children.begin(), node.m_Children.begin() + node.m_Count);
        if (node.m_Count == 0)
        {
            for (Id i = node.m_Begin; i < node.m_End; ++i)
            {
                const auto& p = m_Points[m_Order[i]];
                if (Overlap(box, {p, p}))
                {
                    hits.push_back(m_Order[i]);
                }
            }
        }
    }
    std::sort(hits.begin(), hits.end());
    return hits;
}

std::size_t PointTree3D::StorageBytes() const
{
    return m_Points.capacity() * sizeof(Vec) + m_Order.capacity() * sizeof(Id) + m_Nodes.capacity() * sizeof(Node);
}

namespace
{
double Area(const Box& b)
{
    const auto d = b.m_Max - b.m_Min;
    return 2 * (d[0] * d[1] + d[0] * d[2] + d[1] * d[2]);
}

std::size_t SplitSah(std::span<const Box> boxes, std::span<Id> order)
{
    // 三軸の重心順で、左右の表面積×葉数の和を最小化する。親面積と走査コストは全候補で共通。
    const auto count = order.size();
    auto split = count / 2;
    double best = std::numeric_limits<double>::infinity();
    std::vector<double> prefix(count);
    Indices sorted(order.begin(), order.end());
    for (int axis = 0; axis < 3; ++axis)
    {
        std::sort(sorted.begin(), sorted.end(), [&](Id a, Id b) {
            const double x = boxes[a].m_Min[axis] + boxes[a].m_Max[axis];
            const double y = boxes[b].m_Min[axis] + boxes[b].m_Max[axis];
            return x == y ? a < b : x < y;
        });
        Box left = boxes[sorted.front()];
        for (std::size_t i = 1; i < count; ++i)
        {
            left = Merge(left, boxes[sorted[i - 1]]);
            prefix[i] = Area(left) * static_cast<double>(i);
        }
        Box right = boxes[sorted.back()];
        bool improved = false;
        for (auto i = count - 1; i > 0; --i)
        {
            right = Merge(right, boxes[sorted[i]]);
            const double cost = prefix[i] + Area(right) * static_cast<double>(count - i);
            if (cost < best || (cost == best && std::min(i, count - i) > std::min(split, count - split)))
            {
                split = i;
                best = cost;
                improved = true;
            }
        }
        if (improved)
        {
            std::copy(sorted.begin(), sorted.end(), order.begin());
        }
    }
    return split;
}

bool Intersects(const Box& b, const Vec& origin, const Vec& direction, double maxT)
{
    double t = 0;
    for (int i = 0; i < 3; ++i)
    {
        // 平行な軸では逆数と 0 の積による NaN を避ける。面上の始点も含める。
        if (direction[i] == 0)
        {
            if (origin[i] < b.m_Min[i] || origin[i] > b.m_Max[i])
            {
                return false;
            }
            continue;
        }
        const double a = (b.m_Min[i] - origin[i]) / direction[i];
        const double c = (b.m_Max[i] - origin[i]) / direction[i];
        t = std::max(t, std::min(a, c));
        maxT = std::min(maxT, std::max(a, c));
        if (t > maxT)
        {
            return false;
        }
    }
    return true;
}
}

GeometryResult<BoxBvh3D> BoxBvh3D::Build(std::span<const Box> boxes, BvhMethod method)
{
    const auto valid = CheckBoxes(boxes);
    if (valid.HasValue() == false)
    {
        return MakeGeometryError(valid.GetError());
    }
    BoxBvh3D tree;
    if (boxes.empty())
    {
        return tree;
    }
    Indices order(boxes.size());
    std::iota(order.begin(), order.end(), 0u);
    std::vector<std::uint64_t> codes;
    if (method == BvhMethod::LBVH)
    {
        std::vector<Vec> centers;
        centers.reserve(boxes.size());
        for (const auto& b : boxes)
        {
            centers.push_back((b.m_Min + b.m_Max) * 0.5);
        }
        codes = MortonOrder(centers, order, 21);
    }
    tree.m_Nodes.reserve(2 * boxes.size() - 1);
    tree.Partition(boxes, order, codes, 0);
    return tree;
}

Id BoxBvh3D::Partition(std::span<const Box> boxes, std::span<Id> order, std::span<const std::uint64_t> codes, unsigned depth)
{
    const auto node = static_cast<Id>(m_Nodes.size());
    m_Nodes.push_back({boxes[order.front()]});
    if (order.size() == 1)
    {
        m_Nodes[node].m_Index = order.front();
        return node;
    }
    // 極端に偏った SAH と同一 Morton 符号は中央で二分し、再帰深度を制限する。
    constexpr unsigned sahDepthLimit = 64;
    auto split = order.size() / 2;
    if (codes.empty())
    {
        if (depth < sahDepthLimit)
        {
            split = SplitSah(boxes, order);
        }
    }
    else
    {
        const auto mask = std::bit_floor(codes[order.front()] ^ codes[order.back()]);
        if (mask != 0)
        {
            auto mid = std::partition_point(order.begin(), order.end(), [&](Id index) { return (codes[index] & mask) == 0; });
            split = static_cast<std::size_t>(mid - order.begin());
        }
    }
    const Id left = Partition(boxes, order.first(split), codes, depth + 1);
    const Id right = Partition(boxes, order.subspan(split), codes, depth + 1);
    m_Nodes[node] = {Merge(m_Nodes[left].m_Box, m_Nodes[right].m_Box), left, right};
    return node;
}

GeometryResult<void> BoxBvh3D::Refit(std::span<const Box> boxes)
{
    if (boxes.size() != (m_Nodes.size() + 1) / 2)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    const auto valid = CheckBoxes(boxes);
    if (valid.HasValue() == false)
    {
        return MakeGeometryError(valid.GetError());
    }
    // 親を子より先に格納しているので、逆順で必ず更新済みの子を参照する。
    for (auto it = m_Nodes.rbegin(); it != m_Nodes.rend(); ++it)
    {
        it->m_Box = it->m_Left == 0 ? boxes[it->m_Index] : Merge(m_Nodes[it->m_Left].m_Box, m_Nodes[it->m_Right].m_Box);
    }
    return {};
}

bool BoxBvh3D::Validate() const
{
    for (std::size_t i = 0; i < m_Nodes.size(); ++i)
    {
        const auto& n = m_Nodes[i];
        if (Valid(n.m_Box) == false)
        {
            return false;
        }
        if (n.m_Left != 0)
        {
            if (n.m_Left <= i || n.m_Right <= n.m_Left || n.m_Right >= m_Nodes.size())
            {
                return false;
            }
            const auto merged = Merge(m_Nodes[n.m_Left].m_Box, m_Nodes[n.m_Right].m_Box);
            if (merged.m_Min != n.m_Box.m_Min || merged.m_Max != n.m_Box.m_Max)
            {
                return false;
            }
        }
    }
    return true;
}

Indices BoxBvh3D::Collect(const Box& box, const Vec* pDirection, double maxT) const
{
    Indices hits;
    Indices stack;
    if (m_Nodes.empty() == false)
    {
        stack.push_back(0);
    }
    while (stack.empty() == false)
    {
        const auto& n = m_Nodes[stack.back()];
        stack.pop_back();
        const bool hit = pDirection == nullptr ? Overlap(box, n.m_Box) : Intersects(n.m_Box, box.m_Min, *pDirection, maxT);
        if (hit == false)
        {
            continue;
        }
        if (n.m_Left == 0)
        {
            hits.push_back(n.m_Index);
        }
        else
        {
            stack.push_back(n.m_Left);
            stack.push_back(n.m_Right);
        }
    }
    std::sort(hits.begin(), hits.end());
    return hits;
}

GeometryResult<Indices> BoxBvh3D::Query(const Box& box) const
{
    if (Valid(box) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return Collect(box, nullptr, 0);
}

GeometryResult<Indices> BoxBvh3D::Ray(const Vec& origin, const Vec& direction, double maxT) const
{
    if (Valid(origin) == false || Valid(direction) == false || direction == Vec{0, 0, 0} || std::isfinite(maxT) == false ||
        maxT < 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return Collect({origin, origin}, &direction, maxT);
}

std::size_t BoxBvh3D::StorageBytes() const
{
    return m_Nodes.capacity() * sizeof(Node);
}

std::size_t UniformGrid3D::CellHash::operator()(const Cell& cell) const noexcept
{
    return static_cast<Id>(cell[0]) * 73856093u ^ static_cast<Id>(cell[1]) * 19349663u ^ static_cast<Id>(cell[2]) * 83492791u;
}

bool UniformGrid3D::CellRange(const Box& box, Cell& first, Cell& last) const
{
    // 負側も floor で半開セルに割り当てる。上端が境界なら接触先のセルも調べる。
    // 広大な入力やセル添字範囲外は、切り捨てずに全探索へ戻す。
    constexpr std::size_t maxCells = 4096;
    std::size_t remaining = maxCells;
    for (int i = 0; i < 3; ++i)
    {
        const double a = std::floor(box.m_Min[i] / m_CellSize);
        const double b = std::floor(box.m_Max[i] / m_CellSize);
        if (a < INT32_MIN || b >= INT32_MAX || b - a + 1 > static_cast<double>(remaining))
        {
            return false;
        }
        first[i] = static_cast<std::int32_t>(a);
        last[i] = static_cast<std::int32_t>(b);
        remaining /= static_cast<std::size_t>(b - a + 1);
    }
    return true;
}

GeometryResult<UniformGrid3D> UniformGrid3D::BuildPoints(std::span<const math::Vec3> points, double cellSize)
{
    if (points.size() > entryLimit)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    std::vector<Box> boxes;
    boxes.reserve(points.size());
    for (const auto& p : points)
    {
        const Vec v{p[0], p[1], p[2]};
        boxes.push_back({v, v});
    }
    return BuildBoxes(boxes, cellSize);
}

GeometryResult<UniformGrid3D> UniformGrid3D::BuildBoxes(std::span<const Box> boxes, double cellSize)
{
    if (std::isfinite(cellSize) == false || cellSize <= 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    const auto valid = CheckBoxes(boxes);
    if (valid.HasValue() == false)
    {
        return MakeGeometryError(valid.GetError());
    }
    UniformGrid3D grid;
    grid.m_CellSize = cellSize;
    grid.m_Boxes.assign(boxes.begin(), boxes.end());
    for (Id i = 0; i < boxes.size(); ++i)
    {
        Cell first{};
        Cell last{};
        if (grid.CellRange(boxes[i], first, last) == false)
        {
            grid.m_Large.push_back(i);
            continue;
        }
        for (auto x = first[0]; x <= last[0]; ++x)
        {
            for (auto y = first[1]; y <= last[1]; ++y)
            {
                for (auto z = first[2]; z <= last[2]; ++z)
                {
                    grid.m_Cells[{x, y, z}].push_back(i);
                }
            }
        }
    }
    return grid;
}

GeometryResult<Indices> UniformGrid3D::Query(const Box& box) const
{
    if (Valid(box) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return Collect(box);
}

Indices UniformGrid3D::Collect(const Box& box) const
{
    Indices hits;
    auto include = [&](Id i) {
        if (Overlap(m_Boxes[i], box))
        {
            hits.push_back(i);
        }
    };
    Cell first{};
    Cell last{};
    if (CellRange(box, first, last) == false)
    {
        for (Id i = 0; i < m_Boxes.size(); ++i)
        {
            include(i);
        }
        return hits;
    }
    for (Id i : m_Large)
    {
        include(i);
    }
    for (auto x = first[0]; x <= last[0]; ++x)
    {
        for (auto y = first[1]; y <= last[1]; ++y)
        {
            for (auto z = first[2]; z <= last[2]; ++z)
            {
                auto it = m_Cells.find({x, y, z});
                if (it != m_Cells.end())
                {
                    for (auto i : it->second)
                    {
                        include(i);
                    }
                }
            }
        }
    }
    std::sort(hits.begin(), hits.end());
    hits.erase(std::unique(hits.begin(), hits.end()), hits.end());
    return hits;
}

GeometryResult<Indices> UniformGrid3D::Radius(const Vec& center, double radius) const
{
    if (Valid(center) == false || std::isfinite(radius) == false || radius < 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    const Vec d{radius, radius, radius};
    auto hits = Collect({center - d, center + d});
    std::erase_if(hits, [&](Id i) { return Distance(m_Boxes[i], center) > radius; });
    return hits;
}

std::size_t UniformGrid3D::PayloadBytes() const
{
    std::size_t bytes = m_Boxes.capacity() * sizeof(Box) + m_Large.capacity() * sizeof(Id);
    for (const auto& entry : m_Cells)
    {
        bytes += sizeof(entry) + entry.second.capacity() * sizeof(Id);
    }
    return bytes;
}
}
