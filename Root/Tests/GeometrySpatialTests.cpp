#include "Raven/Geometry/Spatial/Spatial3D.h"
#include "Raven/Physics/Particle/ParticleSpatialHashGrid.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace
{
using namespace Raven::geometry;
using V = Raven::math::DVec3;
using F = Raven::math::Vec3;
using Box = SpatialBox3D;
using Id = std::uint32_t;
using Indices = std::vector<Id>;

void Check(bool ok, const char* pName)
{
    if (ok == false)
    {
        std::fprintf(stderr, "FAIL %s\n", pName);
        std::exit(1);
    }
}

V RandomPoint(std::mt19937& engine)
{
    std::uniform_real_distribution<double> sample(-4, 4);
    return V{sample(engine), sample(engine), sample(engine)};
}

bool Overlaps(const Box& a, const Box& b)
{
    for (int j = 0; j < 3; ++j)
    {
        if (std::max(a.m_Min[j], b.m_Min[j]) > std::min(a.m_Max[j], b.m_Max[j]))
        {
            return false;
        }
    }
    return true;
}

void TestTrees()
{
    std::mt19937 engine(28);
    std::vector<V> points{V{1, 0, 0}, V{-1, 0, 0}, V{0, 1, 0}, V{0, -1, 0}};
    points.resize(27, V{1, 0, 0});
    for (int i = 0; i < 400; ++i)
    {
        points.push_back(i < 200 ? V{10.0 + i * i, 0, 0} : RandomPoint(engine) + V{6, 6, 6});
    }
    const V origin{0, 0, 0};
    for (auto method : {PointTreeMethod::KDTree, PointTreeMethod::SparseOctree})
    {
        for (auto depth : {1u, 21u})
        {
            const auto tree = PointTree3D::Build(points, method, depth);
            Check(tree.HasValue(), "tree build");
            Check(tree->Nearest(origin, 0)->empty() && tree->Nearest(origin, 3)->back().m_Index == 2, "ties");
            Check(tree->Radius(points[0], 0)->size() == 24, "duplicates");
            Check(tree->Nearest(origin, 1000)->size() == points.size(), "large k");
            Check(tree->Radius(origin, -1).HasValue() == false, "invalid radius");
            for (Id q = 0; q < 80; ++q)
            {
                const V center = q == 0 ? origin : RandomPoint(engine) + V{4, 4, 4};
                const double r = 1 + q % 5;
                const V size{r, r, r};
                const Box box{center - size, center + size};
                Indices range;
                std::vector<SpatialNeighbor> expected;
                for (Id i = 0; i < points.size(); ++i)
                {
                    const auto d = center - points[i];
                    expected.push_back({std::hypot(d[0], d[1], d[2]), i});
                    if (Overlaps(box, {points[i], points[i]}))
                    {
                        range.push_back(i);
                    }
                }
                std::sort(expected.begin(), expected.end());
                const auto nearest = tree->Nearest(center, 11);
                Check(nearest.HasValue() && nearest->size() == 11 && std::equal(nearest->begin(), nearest->end(), expected.begin()),
                      "kNN reference");
                std::erase_if(expected, [&](const auto& hit) { return hit.m_Distance > r; });
                Check(*tree->Radius(center, r) == expected && *tree->Range(box) == range, "radius and range reference");
            }
        }
    }
    Check(PointTree3D::Build(points, PointTreeMethod::SparseOctree, 22).HasValue() == false, "depth");
    Check(PointTree3D::Build(points, PointTreeMethod::SparseOctree, 0).HasValue() == false, "zero depth");
    const std::vector<V> coincident(64, origin);
    const auto singleCell = PointTree3D::Build(coincident, PointTreeMethod::SparseOctree);
    Check(singleCell.HasValue() && singleCell->Radius(origin, 0)->size() == coincident.size(), "one Morton cell");
    points[0][1] = 1e141;
    Check(PointTree3D::Build(points, PointTreeMethod::SparseOctree).HasValue() == false, "coordinate limit");
    Check(PointTree3D::Build({})->Nearest(origin, 1)->empty(), "empty tree");
    points[0][1] = std::numeric_limits<double>::infinity();
    Check(PointTree3D::Build(points).HasValue() == false, "invalid point");
}

// 参照実装は各面との交点を列挙し、BVH の slab 法と独立に調べる。
bool RayReference(const Box& box, const V& origin, const V& direction, double limit)
{
    if (Overlaps(box, {origin, origin}))
    {
        return true;
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        if (direction[axis] == 0)
        {
            continue;
        }
        for (double plane : {box.m_Min[axis], box.m_Max[axis]})
        {
            const double t = (plane - origin[axis]) / direction[axis];
            auto x = origin + direction * t;
            x[axis] = plane;
            if (t >= 0 && t <= limit && Overlaps(box, {x, x}))
            {
                return true;
            }
        }
    }
    return false;
}

void TestBoxes()
{
    std::mt19937 rng(29);
    const V zero{0, 0, 0};
    const V unit{1, 1, 1};
    std::vector<Box> boxes(12, Box{zero, unit});
    boxes.push_back({unit, unit});
    boxes.push_back({V{-100, -100, -100}, V{100, 100, 100}});
    boxes.push_back({V{1e12, 0, 0}, V{1e12, 1, 1}});
    for (int i = 0; i < 240; ++i)
    {
        const auto p = RandomPoint(rng);
        boxes.push_back({p, p + unit * 0.5});
    }
    auto sah = BoxBvh3D::Build(boxes, BvhMethod::SAH);
    auto linear = BoxBvh3D::Build(boxes);
    Check(sah.HasValue() && linear.HasValue(), "BVH build");
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1)
        {
            for (auto& box : boxes)
            {
                const auto move = RandomPoint(rng);
                box = {box.m_Min + move, box.m_Max + move};
            }
            Check(sah->Refit(boxes).HasValue() && linear->Refit(boxes).HasValue(), "refit");
        }
        Check(sah->Validate() && linear->Validate(), "parent containment");
        auto grid = UniformGrid3D::BuildBoxes(boxes, 0.5);
        Check(grid.HasValue(), "grid build");
        for (int i = 0; i < 120; ++i)
        {
            const auto x = i == 0 ? unit : RandomPoint(rng);
            const Box query{x, x + unit * (i == 1 ? 200.0 : 0.75)};
            const V origin = i == 0 ? V{-2, 1, 0} : x;
            const V direction = i == 0 ? V{1, 0, 0} : RandomPoint(rng);
            Indices expected;
            Indices rays;
            for (Id j = 0; j < boxes.size(); ++j)
            {
                if (Overlaps(query, boxes[j]))
                {
                    expected.push_back(j);
                }
                if (RayReference(boxes[j], origin, direction, 2))
                {
                    rays.push_back(j);
                }
            }
            Check(*grid->Query(query) == expected, "multi-cell dedup");
            for (const auto* pTree : {&*sah, &*linear})
            {
                Check(*pTree->Query(query) == expected, "BVH AABB reference");
                Check(*pTree->Ray(origin, direction, 2) == rays, "BVH ray reference");
            }
        }
    }
    const auto previous = *sah->Query({zero, unit});
    boxes.back() = {unit, zero};
    Check(sah->Refit(boxes).HasValue() == false && *sah->Query({zero, unit}) == previous && sah->Validate(), "atomic refit");
    Check(linear->Ray(zero, zero, 1).HasValue() == false && linear->Refit({}).HasValue() == false, "invalid ray/count");
    Check(BoxBvh3D::Build({})->Query({zero, unit})->empty(), "empty BVH");
}

void TestParticles()
{
    std::mt19937 rng(31);
    std::vector<F> particles{F{-0.5f, 0, 0}, F{0, 0, 0}, F{0.5f, 0, 0}, F{0, 0, 0}};
    for (int i = 0; i < 512; ++i)
    {
        const auto p = RandomPoint(rng);
        particles.emplace_back(static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]));
    }
    Raven::ph::ParticleSpatialHashGrid physics(0.5f);
    physics.BeginBuild(particles.size());
    for (Id i = 0; i < particles.size(); ++i)
    {
        physics.AddParticle(i, particles[i]);
    }
    physics.PrepareNeighborBuckets(0.5f);
    const auto grid = UniformGrid3D::BuildPoints(particles, 0.5);
    Check(grid.HasValue(), "particle adapter");
    for (const auto& p : particles)
    {
        Indices expected;
        for (Id i = 0; i < particles.size(); ++i)
        {
            const auto& a = particles[i];
            if (std::hypot(double(a[0]) - p[0], double(a[1]) - p[1], double(a[2]) - p[2]) <= 0.5)
            {
                expected.push_back(i);
            }
        }
        Check(*grid->Radius(V{p[0], p[1], p[2]}, 0.5) == expected, "particle radius");
        Indices candidates;
        physics.ForEachPreparedNeighborParticle(p, 0.5f, [&](Id i) { candidates.push_back(i); });
        std::sort(candidates.begin(), candidates.end());
        Check(std::includes(candidates.begin(), candidates.end(), expected.begin(), expected.end()) &&
                  std::adjacent_find(candidates.begin(), candidates.end()) == candidates.end(),
              "Physics candidates");
    }
    Check(UniformGrid3D::BuildPoints(particles, 0).HasValue() == false, "cell size");
    const V far{1e12, 0, 0};
    const V origin{0, 0, 0};
    const std::array<Box, 2> large{Box{far, far}, Box{origin, far}};
    const auto fallback = UniformGrid3D::BuildBoxes(large, 0.5);
    Check(fallback.HasValue() && *fallback->Radius(far, 0) == Indices{0, 1} &&
          *fallback->Radius(origin, 0) == Indices{1}, "out-of-grid fallback");
}
}

int main()
{
    TestTrees();
    TestBoxes();
    TestParticles();
    std::puts("GeometrySpatialTests passed");
}
