// 従来の公開includeだけで既存APIを利用する。PHS03の分割前のソースでも同じ内容をコンパイルできる。
#include "Raven/Physics/Field/SparseSDF.h"
#include "Raven/Physics/Collision/StaticSDFCollider.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

namespace Physics = Raven::ph;
using MathVec3 = Raven::math::Vec3;

namespace
{
using Source = Physics::DenseSDFSource;
using Word = std::array<std::uint32_t, 4>;

void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

struct FakePipeline final : Raven::RHIComputePipeline
{
};

struct FakeResource final : Raven::RHIComputeResource
{
    std::vector<std::byte> m_Bytes;
    Raven::RHIComputeExtent m_ImageSize{};
};

struct FakeReadback final : Raven::RHIComputeReadback
{
    std::vector<std::byte> m_Bytes;
    Raven::RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) override
    {
        data = m_Bytes;
        return Raven::RHIComputeReadbackStatus::Ready;
    }
};

// GPUとShaderの代用ではない。CPU側が渡す入力のレイアウトと、Snapshotの公開手順だけを決定的に検証する。
// 距離は入力と同じSourceのCPU評価で埋める。実機の一致はGPU統合テストで別に確認する。
class FakeEncoder final : public Raven::RHIComputeCommandEncoder
{
public:
    explicit FakeEncoder(const Source& source) : m_Source(source) {}

    Raven::Ref<Raven::RHIComputePipeline> CreatePipeline(const Raven::RHIComputePipelineSpecification&) override
    {
        return Raven::CreateRef<FakePipeline>();
    }

    Raven::Ref<Raven::RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* pInitialData) override
    {
        auto resource = Raven::CreateRef<FakeResource>();
        resource->m_Bytes.resize(size);
        if (pInitialData != nullptr)
        {
            std::memcpy(resource->m_Bytes.data(), pInitialData, size);
        }
        return resource;
    }

    Raven::Ref<Raven::RHIComputeResource> CreateStorageImage3D(const Raven::RHIComputeExtent& size) override
    {
        auto resource = Raven::CreateRef<FakeResource>();
        resource->m_ImageSize = size;
        return resource;
    }

    bool Dispatch(const Raven::Ref<Raven::RHIComputePipeline>&, std::span<const Raven::RHIComputeBinding> bindings,
        const Raven::RHIComputeExtent& groups) override
    {
        const auto& input = static_cast<const FakeResource&>(*bindings[0].Resource);
        auto& output = static_cast<FakeResource&>(*bindings[1].Resource);
        std::vector<Word> words(input.m_Bytes.size() / sizeof(Word));
        std::memcpy(words.data(), input.m_Bytes.data(), input.m_Bytes.size());
        Physics::DenseSDFGrid grid;
        for (int axis = 0; axis < 3; ++axis)
        {
            grid.Origin[axis] = std::bit_cast<float>(words[0][axis]);
            grid.Spacing[axis] = std::bit_cast<float>(words[1][axis]);
            grid.Size[axis] = words[2][axis];
        }
        const std::size_t vertexCount = m_Source.GetTriangleVertices().size();
        Check(words[1][3] == vertexCount / 3, "triangle count in shader input");
        if (bindings.size() == 3)
        {
            const auto& image = static_cast<const FakeResource&>(*bindings[2].Resource);
            Check(image.m_ImageSize == grid.Size && groups[0] == (grid.Size[0] + 3) / 4, "dense image and group size");
            Check(words.size() == 4 + vertexCount, "dense input layout");
            WriteCells(grid, {}, grid.Size, output, 0);
            return true;
        }
        Check(groups[0] == words[2][3] && groups[1] == 1 && groups[2] == 1, "sparse group count");
        constexpr auto width = Physics::SparseSDFSnapshot::TileWidth;
        for (std::uint32_t tile = 0; tile < groups[0]; ++tile)
        {
            const auto& header = words[5 + vertexCount + 2u * tile];
            WriteCells(grid, {header[0], header[1], header[2]}, {width, width, width}, output,
                tile * Physics::SparseSDFSnapshot::SamplesPerTile);
        }
        return true;
    }

    bool Barrier(Raven::RHIComputeConsumer) override
    {
        return true;
    }

    Raven::Ref<Raven::RHIComputeReadback> RequestBufferReadback(
        const Raven::Ref<Raven::RHIComputeResource>& resource, std::size_t offset, std::size_t size) override
    {
        const auto& bytes = static_cast<const FakeResource&>(*resource).m_Bytes;
        auto readback = Raven::CreateRef<FakeReadback>();
        readback->m_Bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
            bytes.begin() + static_cast<std::ptrdiff_t>(offset + size));
        return readback;
    }

private:
    void WriteCells(const Physics::DenseSDFGrid& grid, Raven::RHIComputeExtent first, Raven::RHIComputeExtent size,
        FakeResource& output, std::size_t offset) const
    {
        for (std::uint32_t z = 0; z < size[2]; ++z)
        {
            for (std::uint32_t y = 0; y < size[1]; ++y)
            {
                for (std::uint32_t x = 0; x < size[0]; ++x)
                {
                    const float value = m_Source.Evaluate(grid.GetCellCenter(first[0] + x, first[1] + y, first[2] + z));
                    const std::size_t index = offset + x + size[0] * (y + static_cast<std::size_t>(size[1]) * z);
                    std::memcpy(output.m_Bytes.data() + index * sizeof(float), &value, sizeof(value));
                }
            }
        }
    }

    const Source& m_Source;
};

const Physics::DenseSDFGrid TestGrid{{-1.6f, -1.5f, -1.4f}, {0.1f, 0.1f, 0.1f}, {33, 30, 27}};
constexpr float Band = 0.13f;
std::uint64_t g_Checksum = 14695981039346656037ull;

// 分割前後の比較用。照会結果と距離のビット列を順番に集約する。
void AddChecksum(std::uint32_t value)
{
    g_Checksum = (g_Checksum ^ value) * 1099511628211ull;
}

std::vector<float> GenerateDense(const Source& source)
{
    FakeEncoder encoder(source);
    Physics::DenseSDFGenerator generator;
    Check(generator.Prepare(encoder, {}, source, TestGrid), "dense prepare");
    const auto readback = generator.Record(encoder);
    std::vector<std::byte> bytes;
    Check(readback != nullptr && readback->Poll(bytes) == Raven::RHIComputeReadbackStatus::Ready, "dense readback");
    Check(bytes.size() == TestGrid.GetVoxelCount() * sizeof(float) && generator.GetTexture() != nullptr, "dense size");
    Check(generator.GetGrid().Size == TestGrid.Size, "dense grid");
    std::vector<float> distances(TestGrid.GetVoxelCount());
    std::memcpy(distances.data(), bytes.data(), bytes.size());
    return distances;
}

void Finish(Physics::SparseSDFUpdater& updater, const Source& source, std::uint32_t tileBudget)
{
    FakeEncoder encoder(source);
    while (updater.GetRemainingTileCount() != 0)
    {
        const auto previous = updater.GetSnapshot();
        Check(updater.PrepareBatch(encoder, {}, tileBudget) && updater.RecordBatch(encoder), "sparse batch");
        Check(updater.GetSnapshot() == previous, "no early publish");
        const auto status = updater.Poll();
        const bool isLast = updater.GetRemainingTileCount() == 0;
        Check(status == (isLast ? Physics::SparseSDFUpdateStatus::Published
            : Physics::SparseSDFUpdateStatus::BatchComplete), "batch status");
    }
}

void Compare(const Physics::SparseSDFSnapshot& snapshot, std::span<const float> dense)
{
    std::size_t valid = 0;
    std::size_t outsideBand = 0;
    std::size_t missing = 0;
    std::size_t index = 0;
    for (std::uint32_t z = 0; z < TestGrid.Size[2]; ++z)
    {
        for (std::uint32_t y = 0; y < TestGrid.Size[1]; ++y)
        {
            for (std::uint32_t x = 0; x < TestGrid.Size[0]; ++x)
            {
                constexpr float untouched = 123.0f;
                float cell = untouched;
                const float expected = dense[index++];
                Check(snapshot.TryGetCell({x, y, z}, cell) == (std::abs(expected) <= Band), "band coverage");
                Check(cell == (std::abs(expected) <= Band ? expected : untouched), "exact cell distance");

                // セル中心の間を照会し、タイル境界をまたぐ補間と失敗理由を固定する。
                float sample = untouched;
                const auto point = TestGrid.GetCellCenter(x, y, z) + TestGrid.Spacing * 0.5f;
                const auto status = snapshot.Sample(point, sample);
                Check((status == Physics::SparseSDFSampleStatus::Valid) || sample == untouched, "failed sample keeps output");
                valid += status == Physics::SparseSDFSampleStatus::Valid ? 1 : 0;
                outsideBand += status == Physics::SparseSDFSampleStatus::OutsideBand ? 1 : 0;
                missing += status == Physics::SparseSDFSampleStatus::MissingSupport ? 1 : 0;
                AddChecksum(static_cast<std::uint32_t>(status));
                AddChecksum(std::bit_cast<std::uint32_t>(sample));
            }
        }
    }
    Check(valid > 0 && outsideBand > 0 && missing > 0, "all sample states appear");
    AddChecksum(static_cast<std::uint32_t>(snapshot.GetTileCount()));
    AddChecksum(static_cast<std::uint32_t>(snapshot.GetPayloadBytes()));
}

Source MakeBox(Source::Mode mode, float offset)
{
    constexpr std::array<Source::Triangle, 12> triangles{{{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
        {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}}};
    std::vector<MathVec3> vertices;
    for (const float z : {-0.6f, 0.6f})
    {
        vertices.insert(vertices.end(), {{-0.7f, -0.5f, z}, {0.7f + offset, -0.5f, z}, {0.7f + offset, 0.5f, z}, {-0.7f, 0.5f, z}});
    }
    const auto source = Source::CreateMesh(vertices, triangles, mode);
    Check(source.has_value(), "box source");
    return *source;
}

void TestSource(const Source& source)
{
    const auto dense = GenerateDense(source);
    for (const float distance : dense)
    {
        AddChecksum(std::bit_cast<std::uint32_t>(distance));
    }
    Physics::SparseSDFUpdater updater;
    Check(updater.BeginUpdate(source, TestGrid, Band), "begin update");
    Finish(updater, source, 32);
    const auto snapshot = updater.GetSnapshot();
    Check(snapshot != nullptr && snapshot->GetGeneration() == 1, "first generation");
    Check(snapshot->IsSigned() == (source.GetMode() != Source::Mode::UnsignedMesh), "sign mode");
    Compare(*snapshot, dense);
    Check((Physics::StaticSDFBoundary::FromSnapshot(snapshot, 0.02f) != nullptr) == snapshot->IsSigned(), "signed boundary");

    // 同一入力は世代だけ進み、以前のSnapshotも参照中は維持される。
    Check(updater.BeginUpdate(source, TestGrid, Band) && updater.GetRemainingTileCount() == 0, "identical update");
    Check(updater.GetSnapshot()->GetGeneration() == 2 && snapshot->GetGeneration() == 1, "snapshot generations");
}

void TestLocalEdit(Source::Mode mode)
{
    const auto start = MakeBox(mode, 0.0f);
    const auto moved = MakeBox(mode, 0.24f);
    Physics::SparseSDFUpdater edited;
    Check(edited.BeginUpdate(start, TestGrid, Band), "begin start");
    Finish(edited, start, 64);
    Physics::SparseSDFUpdater fresh;
    Check(edited.BeginUpdate(moved, TestGrid, Band) && fresh.BeginUpdate(moved, TestGrid, Band), "begin moved");
    Check(edited.BeginUpdate(start, TestGrid, Band) == false, "overlapping update");
    Check(edited.GetRemainingTileCount() > 0 && edited.GetRemainingTileCount() <= fresh.GetRemainingTileCount(), "dirty tiles");
    AddChecksum(static_cast<std::uint32_t>(edited.GetRemainingTileCount()));
    Finish(edited, moved, 7);
    Finish(fresh, moved, 64);
    Check(edited.GetSnapshot()->GetTileCount() == fresh.GetSnapshot()->GetTileCount(), "tile removal");
    Compare(*edited.GetSnapshot(), GenerateDense(moved));
}

void TestCancelAndInvalid()
{
    const auto source = *Source::CreateSphere({}, 0.9f);
    Physics::SparseSDFUpdater updater;
    Check(updater.BeginUpdate(source, {}, Band) == false, "invalid grid");
    Check(updater.BeginUpdate(source, TestGrid, 0.0f) == false, "invalid band");
    Check(updater.BeginUpdate(source, TestGrid, Band) && updater.Poll() == Physics::SparseSDFUpdateStatus::Pending, "pending");
    updater.Cancel();
    Check(updater.GetSnapshot() == nullptr && updater.Poll() == Physics::SparseSDFUpdateStatus::Idle, "cancelled");
}
}

int main()
{
    TestSource(*Source::CreateSphere({0.03f, -0.02f, 0.05f}, 0.9f));
    TestSource(MakeBox(Source::Mode::ClosedMesh, 0.0f));
    TestSource(MakeBox(Source::Mode::UnsignedMesh, 0.0f));
    TestLocalEdit(Source::Mode::ClosedMesh);
    TestLocalEdit(Source::Mode::UnsignedMesh);
    TestCancelAndInvalid();
    std::printf("SDF compatibility tests passed, checksum=%016llx\n", static_cast<unsigned long long>(g_Checksum));
    return 0;
}
