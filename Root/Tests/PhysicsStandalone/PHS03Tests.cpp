// CPU公開ヘッダーだけをincludeする。DenseSDF.h / SparseSDF.h（GPU側の互換入口）は使わない。
#include "Raven/Physics/Collision/StaticSDFCollider.h"
#include "Raven/Physics/Coupling/ConservativeGridTransfer.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Field/DenseSDFGrid.h"
#include "Raven/Physics/Field/DenseSDFSource.h"
#include "Raven/Physics/Field/SparseSDFSnapshot.h"
#include "Raven/Physics/Thermal/GridTemperatureField.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace Physics = Raven::ph;
namespace Numerical = Raven::ph::numerical;
using MathVec3 = Raven::math::Vec3;

namespace
{
using Source = Physics::DenseSDFSource;
using Grid = Physics::DenseSDFGrid;

// CPU格子の寸法は数値格子と同じ型とし、GPUへそのまま渡せる3要素の連続配置を保つ。
static_assert(std::is_same_v<decltype(Grid::Size), Numerical::GridIndex>);
static_assert(sizeof(Numerical::GridIndex) == 3 * sizeof(std::uint32_t));
static_assert(std::is_standard_layout_v<Grid>);

constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float Infinity = std::numeric_limits<float>::infinity();

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

constexpr std::array<Source::Triangle, 12> BoxTriangles{{{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
    {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}}};

std::vector<MathVec3> MakeBoxVertices()
{
    return {{-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, -1.0f},
        {-1.0f, -1.0f, 1.0f}, {1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {-1.0f, 1.0f, 1.0f}};
}

void TestSphere()
{
    const auto sphere = Source::CreateSphere({1.0f, 2.0f, 3.0f}, 2.0f);
    Check(sphere.has_value(), "sphere");
    Check(Near(sphere->Evaluate({1.0f, 2.0f, 3.0f}), -2.0, 1e-6), "sphere center is negative");
    Check(Near(sphere->Evaluate({3.0f, 2.0f, 3.0f}), 0.0, 1e-6), "sphere surface");
    Check(Near(sphere->Evaluate({4.0f, 6.0f, 3.0f}), 3.0, 1e-6), "sphere outside");
    Check(std::isnan(sphere->Evaluate({NaN, 0.0f, 0.0f})), "non-finite position");
    Check(Source::CreateSphere({}, 0.0f).has_value() == false, "zero radius");
    Check(Source::CreateSphere({}, -1.0f).has_value() == false, "negative radius");
    Check(Source::CreateSphere({}, Infinity).has_value() == false, "infinite radius");
    Check(Source::CreateSphere({NaN, 0.0f, 0.0f}, 1.0f).has_value() == false, "non-finite center");
}

void TestMesh()
{
    const auto vertices = MakeBoxVertices();
    const auto closed = Source::CreateMesh(vertices, BoxTriangles, Source::Mode::ClosedMesh);
    const auto open = Source::CreateMesh(vertices, BoxTriangles, Source::Mode::UnsignedMesh);
    Check(closed.has_value() && open.has_value(), "box mesh");
    Check(Near(closed->Evaluate({0.5f, 0.0f, 0.0f}), -0.5, 1e-6), "closed mesh inside");
    Check(Near(closed->Evaluate({3.0f, 0.0f, 0.0f}), 2.0, 1e-6), "closed mesh face distance");
    Check(Near(closed->Evaluate({4.0f, 5.0f, 0.0f}), 5.0, 1e-5), "closed mesh edge distance");
    Check(Near(open->Evaluate({0.5f, 0.0f, 0.0f}), 0.5, 1e-6), "unsigned mesh keeps a positive distance inside");

    // 面の向きを全体で反転しても内外の判定は変わらない。
    auto reversed = BoxTriangles;
    for (auto& triangle : reversed)
    {
        std::swap(triangle[1], triangle[2]);
    }
    const auto flipped = Source::CreateMesh(vertices, reversed, Source::Mode::ClosedMesh);
    Check(flipped.has_value() && Near(flipped->Evaluate({0.5f, 0.0f, 0.0f}), -0.5, 1e-6), "reversed winding");

    const std::span<const Source::Triangle> triangles(BoxTriangles);
    Check(Source::CreateMesh(vertices, triangles.first(11), Source::Mode::ClosedMesh).has_value() == false, "open mesh rejected as closed");
    Check(Source::CreateMesh(vertices, triangles.first(11), Source::Mode::UnsignedMesh).has_value(), "open mesh accepted as unsigned");
    Check(Source::CreateMesh(vertices, {}, Source::Mode::UnsignedMesh).has_value() == false, "empty mesh");
    Check(Source::CreateMesh(vertices, triangles, Source::Mode::Sphere).has_value() == false, "mesh with sphere mode");
    Check(Source::CreateMesh(std::span(vertices).first(7), triangles, Source::Mode::UnsignedMesh).has_value() == false, "index out of range");
    auto invalid = vertices;
    invalid[3].y = NaN;
    Check(Source::CreateMesh(invalid, triangles, Source::Mode::UnsignedMesh).has_value() == false, "non-finite vertex");
    auto inconsistent = BoxTriangles;
    std::swap(inconsistent[0][1], inconsistent[0][2]);
    Check(Source::CreateMesh(vertices, inconsistent, Source::Mode::ClosedMesh).has_value() == false, "inconsistent winding");
}

void TestGrid()
{
    const auto sphere = *Source::CreateSphere({}, 1.0f);
    const Grid grid{{-2.0f, -2.0f, -1.5f}, {0.25f, 0.2f, 0.3f}, {16, 20, 10}};
    Check(grid.GetVoxelCount() == 3200, "voxel count");
    std::vector<float> distances;
    distances.reserve(grid.GetVoxelCount());
    for (std::uint32_t z = 0; z < grid.Size[2]; ++z)
    {
        for (std::uint32_t y = 0; y < grid.Size[1]; ++y)
        {
            for (std::uint32_t x = 0; x < grid.Size[0]; ++x)
            {
                distances.push_back(sphere.Evaluate(grid.GetCellCenter(x, y, z)));
            }
        }
    }
    // Xが最も速く変化する並びを、作成側とは別に距離viewからも確認する。
    const Numerical::GridIndex cell{13, 11, 6};
    const auto view = grid.TryGetDistanceView(distances);
    Check(view.has_value(), "distance view");
    const float* pDistance = view->TryGet(cell);
    Check(pDistance != nullptr && pDistance == distances.data() + 13 + 16 * (11 + 20 * 6), "view borrows x-fastest storage");
    Check(grid.TryGetDistanceView(std::span(distances).first(3199)).has_value() == false, "short distance storage");

    MathVec3 normal{};
    Check(grid.TryGetNormal(distances, cell, normal), "normal");
    const auto expected = grid.GetCellCenter(13, 11, 6).Normalized();
    Check((normal - expected).Length() < 0.01f, "normal points outward");
    const MathVec3 untouched{7.0f, 8.0f, 9.0f};
    normal = untouched;
    Check(grid.TryGetNormal(distances, {0, 5, 5}, normal) == false && normal == untouched, "lower boundary normal");
    Check(grid.TryGetNormal(distances, {15, 5, 5}, normal) == false && normal == untouched, "upper boundary normal");
    Check(grid.TryGetNormal(std::span(distances).first(10), cell, normal) == false && normal == untouched, "short normal storage");

    const auto geometry = grid.TryGetNumericalGeometry();
    Check(geometry.has_value() && geometry->GetExtent() == grid.Size, "numerical geometry extent");

    Check(Grid{}.GetVoxelCount() == 0 && Grid{}.TryGetNumericalGeometry().has_value() == false, "empty grid");
    Check(Grid{{}, {1.0f, 0.0f, 1.0f}, {1, 1, 1}}.GetVoxelCount() == 0, "zero spacing");
    Check(Grid{{}, {1.0f, -1.0f, 1.0f}, {1, 1, 1}}.GetVoxelCount() == 0, "negative spacing");
    Check(Grid{{NaN, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, {1, 1, 1}}.GetVoxelCount() == 0, "non-finite origin");
    // GPUと共有する32-bitのbyte offset上限（float換算で2^30-1セル）を維持する。
    Check(Grid{{}, {1.0f, 1.0f, 1.0f}, {1u << 30, 1, 1}}.GetVoxelCount() == 0, "32-bit byte limit");
    Check(Grid{{}, {1.0f, 1.0f, 1.0f}, {(1u << 30) - 1, 1, 1}}.GetVoxelCount() == (1u << 30) - 1, "largest count");
    constexpr auto maximum = std::numeric_limits<std::uint32_t>::max();
    Check(Grid{{}, {1.0f, 1.0f, 1.0f}, {maximum, maximum, maximum}}.GetVoxelCount() == 0, "overflow");

    // 未公開のSnapshotは照会失敗を返し、出力を変更しない。
    const Physics::SparseSDFSnapshot snapshot;
    float distance = 123.0f;
    Check(snapshot.Sample({}, distance) == Physics::SparseSDFSampleStatus::OutsideGrid && distance == 123.0f, "empty snapshot sample");
    Check(snapshot.TryGetCell({0, 0, 0}, distance) == false && distance == 123.0f, "empty snapshot cell");
}

void TestBoundary()
{
    const auto sphere = Raven::CreateRef<Source>(*Source::CreateSphere({1.0f, 0.0f, 0.0f}, 1.0f));
    const auto boundary = Physics::StaticSDFBoundary::FromAnalytic(sphere, 0.01f);
    Check(boundary != nullptr, "analytic boundary");
    Physics::SDFSphereContact contact{};
    Check(Physics::GenerateSDFSphereContact(*boundary, {2.25f, 0.0f, 0.0f}, 0.5f, contact), "sphere contact");
    Check(Near(contact.Penetration, 0.25, 1e-6) && Near(contact.OutwardNormal.x, 1.0, 1e-6) &&
        Near(contact.SurfacePosition.x, 2.0, 1e-6), "sphere contact values");
    Check(Physics::GenerateSDFSphereContact(*boundary, {3.0f, 0.0f, 0.0f}, 0.5f, contact) == false, "separated sphere");
    Check(Physics::GenerateSDFSphereContact(*boundary, {1.0f, 0.0f, 0.0f}, 0.5f, contact) == false, "undefined normal at center");

    const auto vertices = MakeBoxVertices();
    const auto closed = Raven::CreateRef<Source>(*Source::CreateMesh(vertices, BoxTriangles, Source::Mode::ClosedMesh));
    const auto box = Physics::StaticSDFBoundary::FromAnalytic(closed, 0.01f);
    Check(box != nullptr && Physics::GenerateSDFSphereContact(*box, {0.1f, 1.2f, 0.2f}, 0.5f, contact), "box contact");
    Check(Near(contact.Penetration, 0.3, 1e-5) && Near(contact.OutwardNormal.y, 1.0, 1e-4), "box contact values");

    const auto open = Raven::CreateRef<Source>(*Source::CreateMesh(vertices, BoxTriangles, Source::Mode::UnsignedMesh));
    Check(Physics::StaticSDFBoundary::FromAnalytic(open, 0.01f) == nullptr, "unsigned boundary rejected");
    Check(Physics::StaticSDFBoundary::FromAnalytic(nullptr, 0.01f) == nullptr, "null boundary rejected");
    Check(Physics::StaticSDFBoundary::FromAnalytic(sphere, 0.0f) == nullptr, "zero normal step rejected");
    Check(Physics::StaticSDFBoundary::FromSnapshot(nullptr, 0.01f) == nullptr, "null snapshot rejected");
}

void TestTemperature()
{
    const Grid grid{{}, {0.5f, 0.5f, 0.5f}, {4, 3, 2}};
    std::vector<double> initial(24, 300.0);
    initial[5] = 420.0;
    initial[18] = 280.0;
    auto field = Physics::GridTemperatureField::Create(grid, 1000.0, 2.0, initial);
    Check(field.has_value(), "temperature field");
    const double energy = field->GetTotalEnergy();
    for (int step = 0; step < 100; ++step)
    {
        Check(field->Step(1.0, {}, {}, {}) == Physics::GridHeatStatus::Advanced, "heat step");
    }
    Check(Near(field->GetTotalEnergy(), energy, energy * 1e-12), "closed diffusion conserves energy");
    Check(field->GetTemperatures()[5] < 420.0 && field->GetTemperatures()[18] > 280.0, "diffusion smooths extremes");

    const std::array<Physics::GridHeatParticle, 1> particles{{{{0.25f, 0.25f, 0.25f}, 50.0}}};
    const double before = field->GetTotalEnergy();
    Check(field->Step(2.0, {}, {}, particles) == Physics::GridHeatStatus::Advanced, "heated step");
    Check(Near(field->GetTotalEnergy() - before, 100.0, 1e-6), "particle heat enters once");

    const std::vector<double> unchanged(field->GetTemperatures().begin(), field->GetTemperatures().end());
    Check(field->Step(NaN, {}, {}, {}) == Physics::GridHeatStatus::InvalidInput, "non-finite dt");
    Check(field->Step(1.0e9, {}, {}, {}) == Physics::GridHeatStatus::UnstableStep, "unstable dt");
    Check(std::equal(unchanged.begin(), unchanged.end(), field->GetTemperatures().begin()), "failed step keeps state");
    Check(field->FindCell({1.9f, 1.4f, 0.9f}) == 23 && field->FindCell({2.0f, 0.0f, 0.0f}).has_value() == false, "cell lookup");
    Check(Physics::GridTemperatureField::Create(grid, 1000.0, 2.0, std::span(initial).first(23)).has_value() == false, "short temperature");
}

void TestTransfer()
{
    // 0.5ずらした細かい格子が転送元全体を覆うので、積分値は保存される。
    const Grid source{{}, {1.0f, 1.0f, 2.0f}, {3, 2, 1}};
    const Grid target{{-0.5f, -0.5f, 0.0f}, {0.8f, 0.6f, 0.5f}, {5, 5, 4}};
    const std::array<double, 6> density{1.0, 2.0, 4.0, 8.0, 16.0, 32.0};
    const auto mapped = Physics::TransferGridDensity(source, density, target);
    Check(mapped.has_value() && mapped->size() == target.GetVoxelCount(), "transfer");
    const double volume = static_cast<double>(target.Spacing.x) * target.Spacing.y * target.Spacing.z;
    Check(Near(std::accumulate(mapped->begin(), mapped->end(), 0.0) * volume, 126.0, 1e-5), "transfer conserves the integral");
    const auto same = Physics::TransferGridDensity(source, density, source);
    Check(same.has_value() && std::equal(density.begin(), density.end(), same->begin()), "same grid is exact");
    Check(Physics::TransferGridDensity(source, std::span(density).first(5), target).has_value() == false, "short density");
    Check(Physics::TransferGridDensity(source, density, Grid{}).has_value() == false, "invalid target");
}

void TestElectromagnetism()
{
    // 導電率1と3の導体を直列に接続する。材料境界はSDFの符号で決める。
    const auto sphere = *Source::CreateSphere({-9.0f, 0.5f, 0.5f}, 13.0f);
    const Grid grid{{}, {1.0f, 1.0f, 1.0f}, {8, 1, 1}};
    const std::array materials{Physics::ElectromagneticMaterial{1.0, 1.0, 1.0}, Physics::ElectromagneticMaterial{3.0, 1.0, 1.0}};
    const std::array regions{Physics::ElectromagneticMaterialRegion{0, sphere}};
    const auto material = Physics::ElectromagneticMaterialGrid::Build(grid, materials, 1, regions);
    Check(material.has_value(), "material grid");
    Check(material->MaterialIDs == std::vector<std::uint32_t>{0, 0, 0, 0, 1, 1, 1, 1}, "SDF selects material");

    std::vector<std::optional<double>> electrodes(8);
    electrodes[0] = 5.0;
    electrodes[7] = 0.0;
    std::shared_ptr<const Physics::ElectromagneticPotentialResult> result;
    Check(Physics::SolveElectromagneticPotential(*material, Physics::ElectromagneticPotentialMode::SteadyCurrent,
        electrodes, {}, 1000, 1e-12, result) == Physics::ElectromagneticSolveStatus::Converged && result != nullptr, "steady current");
    // セル中心間の抵抗: 1 S/mの3.5セルと3 S/mの3.5セル。
    const double current = 5.0 / (3.5 + 3.5 / 3.0);
    for (std::size_t face = 0; face < 7; ++face)
    {
        Check(Near(result->PositiveFaceFlux[face][0], current, 1e-9), "series current");
    }
    Check(Near(result->NetOutwardFlux[0] + result->NetOutwardFlux[7], 0.0, 1e-9), "electrode balance");
    const Physics::GridElectricPotentialField potential(result);
    Check(Near(potential.Evaluate(grid.GetCellCenter(0, 0, 0)), 5.0, 1e-6), "potential field");
    Check(result->Grid.Size == grid.Size, "result keeps the grid");
}
}

int main()
{
    TestSphere();
    TestMesh();
    TestGrid();
    TestBoundary();
    TestTemperature();
    TestTransfer();
    TestElectromagnetism();
    std::puts("PHS03 CPU field/grid/SDF tests passed");
    return 0;
}
