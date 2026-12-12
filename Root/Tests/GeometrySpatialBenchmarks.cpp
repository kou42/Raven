#include "Raven/Geometry/Spatial/Spatial3D.h"
#include "Raven/Physics/Particle/ParticleSpatialHashGrid.h"
#include "Raven/Physics/Collision/StaticMeshTriangleBVH.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include <algorithm>
#include <chrono>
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
constexpr std::size_t queryCount = 256;

void Measure(const char* pName, auto run)
{
    std::vector<double> times;
    std::size_t count = 0;
    for (int i = 0; i <= 11; ++i)
    {
        auto begin = std::chrono::steady_clock::now();
        count = run();
        auto end = std::chrono::steady_clock::now();
        if (i > 0)
        {
            times.push_back(std::chrono::duration<double, std::micro>(end - begin).count());
        }
    }
    std::sort(times.begin(), times.end());
    std::printf("%s %zu %.1f %.1f %.1f\n", pName, count, times[1], times[5], times[9]);
}

void Benchmark(std::size_t n)
{
    std::printf("N=%zu count/bytes p10/50/90 us\n", n);
    std::mt19937 rng(31);
    std::uniform_real_distribution<float> sample(-10, 10);
    std::vector<V> points;
    std::vector<F> particles;
    std::vector<Box> boxes;
    std::vector<Box> moved;
    const V half{0.1, 0.1, 0.1};
    const V extent{0.5, 0.5, 0.5};
    for (std::size_t i = 0; i < n; ++i)
    {
        const F f{sample(rng), sample(rng), sample(rng)};
        particles.push_back(f);
        const V p{f[0], f[1], f[2]};
        points.push_back(p);
        boxes.push_back({p - half, p + half});
        moved.push_back({p, p + half * 2.0});
    }
    for (auto method : {PointTreeMethod::KDTree, PointTreeMethod::SparseOctree})
    {
        auto tree = PointTree3D::Build(points, method);
        if (tree.HasValue() == false)
        {
            std::exit(1);
        }
        Measure(method == PointTreeMethod::KDTree ? "KD.build" : "Oct.build", [&]() {
            tree = PointTree3D::Build(points, method);
            return tree->StorageBytes();
        });
        Measure("kNN8", [&]() {
            std::size_t count = 0;
            for (std::size_t i = 0; i < queryCount; ++i)
            {
                count += tree->Nearest(points[i], 8)->size();
            }
            return count;
        });
        Measure("radius", [&]() {
            std::size_t count = 0;
            for (std::size_t i = 0; i < queryCount; ++i)
            {
                count += tree->Radius(points[i], 0.5)->size();
            }
            return count;
        });
    }
    for (auto method : {BvhMethod::SAH, BvhMethod::LBVH})
    {
        auto tree = BoxBvh3D::Build(boxes, method);
        if (tree.HasValue() == false)
        {
            std::exit(1);
        }
        Measure(method == BvhMethod::SAH ? "SAH.build" : "LBVH.build", [&]() {
            tree = BoxBvh3D::Build(boxes, method);
            return tree->StorageBytes();
        });
        Measure("AABB", [&]() {
            std::size_t count = 0;
            for (std::size_t i = 0; i < queryCount; ++i)
            {
                count += tree->Query({points[i] - extent, points[i] + extent})->size();
            }
            return count;
        });
        Measure("ray", [&]() {
            std::size_t count = 0;
            for (std::size_t i = 0; i < queryCount; ++i)
            {
                count += tree->Ray(points[i], V{1, 0, 0}, 20)->size();
            }
            return count;
        });
        Measure("refit", [&]() {
            if (tree->Refit(moved).HasValue() == false)
            {
                std::exit(1);
            }
            boxes.swap(moved);
            return n;
        });
    }
    // 同じ箱を外接境界に持つ三角形を作り、物理用 BVH の構築・候補列挙と比較する。
    std::vector<Raven::MeshVertex> vertices;
    std::vector<Id> indices;
    const F delta{0.1f, 0.1f, 0.1f};
    for (const auto& p : particles)
    {
        for (const auto& v : {p - delta, p + delta, p + F{0.1f, -0.1f, 0.1f}})
        {
            indices.push_back(static_cast<Id>(vertices.size()));
            vertices.push_back({v});
        }
    }
    const Raven::MeshGeometry mesh(std::move(vertices), std::move(indices));
    Raven::ph::StaticMeshTriangleBVH meshTree;
    Measure("Mesh.build", [&]() {
        if (meshTree.Build(mesh) == false)
        {
            std::exit(1);
        }
        return meshTree.GetTriangleCount();
    });
    Measure("Mesh.AABB", [&]() {
        std::size_t count = 0;
        std::vector<Id> hits;
        const F range{0.5f, 0.5f, 0.5f};
        for (std::size_t i = 0; i < queryCount; ++i)
        {
            hits.clear();
            meshTree.QueryAABB(particles[i] - range, particles[i] + range, hits);
            count += hits.size();
        }
        return count;
    });
    auto grid = UniformGrid3D::BuildPoints(particles, 0.5);
    Measure("Grid.build", [&]() {
        grid = UniformGrid3D::BuildPoints(particles, 0.5);
        if (grid.HasValue() == false)
        {
            std::exit(1);
        }
        return n;
    });
    std::printf("Grid.payload %zu bytes\n", grid->PayloadBytes());
    Measure("Grid.radius", [&]() {
        std::size_t count = 0;
        for (std::size_t i = 0; i < queryCount; ++i)
        {
            count += grid->Radius(points[i], 0.5)->size();
        }
        return count;
    });
    // 既存 Physics の再利用可能なバケットを維持し、準備コストと距離判定込みの検索を別々に測る。
    Raven::ph::ParticleSpatialHashGrid physics(0.5f);
    Measure("Physics.build", [&]() {
        physics.BeginBuild(n);
        for (Id i = 0; i < n; ++i)
        {
            physics.AddParticle(i, particles[i]);
        }
        return physics.GetParticleCount();
    });
    Measure("Physics.prepare", [&]() {
        physics.PrepareNeighborBuckets(0.5f);
        return physics.GetOccupiedCellCount();
    });
    Measure("Physics.radius", [&]() {
        std::size_t count = 0;
        for (std::size_t i = 0; i < queryCount; ++i)
        {
            physics.ForEachPreparedNeighborParticle(particles[i], 0.5f, [&](Id j) {
                const auto d = points[i] - points[j];
                if (std::hypot(d[0], d[1], d[2]) <= 0.5)
                {
                    ++count;
                }
            });
        }
        return count;
    });
}
}

int main()
{
    Benchmark(1000);
    Benchmark(10000);
    Benchmark(100000);
}
