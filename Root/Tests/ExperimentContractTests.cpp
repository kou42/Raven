// x64 Native Toolsからリポジトリ直下で実行する。Releaseでは /Od /MDd を /O2 /MD /DNDEBUG に置換する。
// cl /std:c++latest /EHsc /utf-8 /Od /MDd /I Root/Root Root/Tests/ExperimentContractTests.cpp ^
//   Root/Root/Raven/Core/JsonLexicalReader.cpp Root/Root/Raven/Data/DataDocument.cpp ^
//   Root/Root/Raven/Data/DataElement.cpp Root/Root/Raven/Data/DataReader.cpp Root/Root/Raven/Data/DataWriter.cpp ^
//   Root/Root/Raven/Data/DataUtf8.cpp Root/Root/Raven/Data/Formats/Json/JsonParser.cpp ^
//   Root/Root/Raven/Data/Formats/Json/JsonWriter.cpp Root/Root/Raven/Experiment/Contracts/ExperimentSchema.cpp ^
//   Root/Root/Raven/Experiment/Recording/EpisodeWriter.cpp Root/Root/Raven/Experiment/Recording/EpisodeReader.cpp ^
//   Root/Root/Raven/Experiment/Recording/RunStore.cpp /Fe:ExperimentContractTests.exe
#include "Raven/Experiment/Recording/RunStore.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>

namespace
{
namespace Experiment = Raven::experiment;
namespace Fs = std::filesystem;
using ExperimentStatus = Experiment::ExperimentStatus;

int g_Checks = 0;

void Check(bool passed, int line)
{
    ++g_Checks;
    if (passed == false)
    {
        throw std::runtime_error("ExperimentContractTests.cpp:" + std::to_string(line));
    }
}

#define CHECK(condition) Check((condition), __LINE__)

struct Fixture
{
    Fs::path m_Directory = Fs::temp_directory_path() / ("raven-rc01-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    Fixture()
    {
        CHECK(Fs::create_directory(m_Directory));
    }

    ~Fixture()
    {
        std::error_code error;
        Fs::remove_all(m_Directory, error);
    }
};

Experiment::RunManifest Manifest()
{
    Experiment::RunManifest manifest;
    manifest.m_RunId = {"000123"};
    manifest.m_Environment = "振動";
    manifest.m_RandomEngine = "xoshiro256**";
    manifest.m_Seed = std::numeric_limits<std::uint64_t>::max();
    manifest.m_FixedDeltaSeconds = 0.01;
    manifest.m_Schema.m_Features.push_back({"位置,\"x\"\n軸", "m", "world", 2,
        Experiment::DType::Float64, -10, 10});
    manifest.m_Schema.m_Actions.push_back({{"=force", "N", "local", 1,
        Experiment::DType::Float64, -1, 1}});
    return manifest;
}

Experiment::EpisodeRecord Record(std::uint64_t index = 0)
{
    Experiment::EpisodeRecord record;
    record.m_RunId = {"000123"};
    record.m_EpisodeId = {"e0"};
    record.m_BranchId = {"base"};
    record.m_Index = index;
    record.m_Action.m_Values = {0.25};
    record.m_Result.m_Observation.m_Values = {-0.0, 1.0 / 3.0};
    record.m_Result.m_DecisionTick = index + 1;
    record.m_Result.m_PhysicsTick = 4 * index;
    record.m_Result.m_Reward = -1.25;
    return record;
}

std::string Load(const Fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    CHECK(input.is_open());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void Save(const Fs::path& path, const std::string& bytes)
{
    std::ofstream output(path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    CHECK(output.good());
}

std::string Replace(std::string text, const std::string& from, const std::string& to)
{
    const auto offset = text.find(from);
    CHECK(offset != std::string::npos);
    text.replace(offset, from.size(), to);
    return text;
}

void TestContracts()
{
    auto manifest = Manifest();
    const auto schema = manifest.m_Schema;
    CHECK(manifest.Validate() == ExperimentStatus::Success);
    manifest.m_Schema.m_Version = 2;
    CHECK(manifest.Validate() == ExperimentStatus::Unsupported);
    manifest = Manifest();
    manifest.m_Schema.m_Features.clear();
    CHECK(manifest.Validate() == ExperimentStatus::InvalidInput);
    manifest = Manifest();
    manifest.m_Schema.m_Features.push_back(schema.m_Features.front());
    CHECK(manifest.Validate() == ExperimentStatus::InvalidInput);
    manifest = Manifest();
    manifest.m_Schema.m_Features.front().m_Dimension = std::numeric_limits<std::uint32_t>::max();
    CHECK(manifest.Validate() == ExperimentStatus::LimitReached);
    manifest = Manifest();
    manifest.m_Schema.m_Actions.front().m_Minimum = 2;
    CHECK(manifest.Validate() == ExperimentStatus::InvalidInput);
    manifest = Manifest();
    manifest.m_Schema.m_Actions.front().m_DType = static_cast<Experiment::DType>(42);
    CHECK(manifest.Validate() == ExperimentStatus::Unsupported);
    manifest = Manifest();
    manifest.m_MaxSteps = 0;
    CHECK(manifest.Validate() == ExperimentStatus::InvalidInput);
    manifest = Manifest();
    manifest.m_MaxEpisodeBytes = Experiment::RunManifest::s_MaxEpisodeBytes + 1;
    CHECK(manifest.Validate() == ExperimentStatus::LimitReached);

    auto record = Record();
    auto& observation = record.m_Result.m_Observation;
    observation.m_Values[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(observation.Validate(schema) == ExperimentStatus::NumericalFailure);
    observation.m_Missing = {true, false};
    CHECK(observation.Validate(schema) == ExperimentStatus::Partial);
    observation.m_Missing = {true};
    CHECK(observation.Validate(schema) == ExperimentStatus::InvalidInput);
    observation.m_Values = {};
    CHECK(observation.Validate(schema) == ExperimentStatus::InvalidInput);
    record.m_Action.m_Values = {2};
    CHECK(record.m_Action.Validate(schema) == ExperimentStatus::InvalidInput);
    record.m_Action.m_Values = {std::numeric_limits<double>::infinity()};
    CHECK(record.m_Action.Validate(schema) == ExperimentStatus::NumericalFailure);
    record.m_Result.m_Reward = std::numeric_limits<double>::infinity();
    CHECK(record.m_Result.Validate(schema) == ExperimentStatus::NumericalFailure);
}

void TestStore(const Fs::path& directory)
{
    auto manifest = Manifest();
    std::unique_ptr<Experiment::RunStore> store;
    std::unique_ptr<Experiment::RunStore> reader;
    std::unique_ptr<Experiment::EpisodeWriter> writer;
    std::unique_ptr<Experiment::EpisodeWriter> other;
    CHECK(Experiment::RunStore::Create(directory, manifest, store) == ExperimentStatus::Success);
    CHECK(Experiment::RunStore::Create(directory, manifest, reader) == ExperimentStatus::IOFailure);
    CHECK(Experiment::RunStore::Open(directory, reader) == ExperimentStatus::Success);
    CHECK(reader->GetManifest() == manifest);
    manifest.m_Environment.clear();
    CHECK(store->GetManifest() == Manifest());
    CHECK(store->BeginEpisode({"../escape"}, writer) == ExperimentStatus::InvalidInput);
    CHECK(store->BeginEpisode({"e0"}, writer) == ExperimentStatus::Success);
    CHECK(reader->BeginEpisode({"e1"}, other) == ExperimentStatus::IOFailure);
    CHECK(reader->RecoverEpisode({"e0"}) == ExperimentStatus::IOFailure);
    CHECK(writer->Finalize() == ExperimentStatus::InvalidInput);

    auto first = Record();
    auto changed = first;
    changed.m_RunId = {"wrong"};
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    changed = first;
    changed.m_Action.m_Values.push_back(1);
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    changed = first;
    changed.m_Result.m_Observation.m_Values.pop_back();
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    changed = first;
    changed.m_Result.m_Observation.m_Missing = {true, false};
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    CHECK(writer->Append(first) == ExperimentStatus::Success);
    CHECK(writer->Finalize() == ExperimentStatus::InvalidInput);
    CHECK(writer->Append(first) == ExperimentStatus::InvalidInput);
    CHECK(writer->Append(Record(2)) == ExperimentStatus::InvalidInput);
    auto last = Record(1);
    last.m_Result.m_Observation.m_Missing = {false, false};
    last.m_Result.m_Terminal = true;
    changed = last;
    changed.m_BranchId = {"other"};
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    changed = last;
    changed.m_Result.m_Truncated = true;
    CHECK(writer->Append(changed) == ExperimentStatus::InvalidInput);
    CHECK(writer->Append(last) == ExperimentStatus::Success);
    CHECK(writer->Append(Record(2)) == ExperimentStatus::InvalidInput);
    Experiment::Episode episode;
    CHECK(reader->ReadEpisode({"e0"}, episode) == ExperimentStatus::IOFailure);
    store.reset();
    CHECK(writer->Finalize() == ExperimentStatus::Success);
    CHECK(writer->Finalize() == ExperimentStatus::StaleResult);
    CHECK(reader->BeginEpisode({"e0"}, other) == ExperimentStatus::IOFailure);
    CHECK(reader->ReadEpisode({"e0"}, episode) == ExperimentStatus::Success);
    CHECK(episode == Experiment::Episode({first, last}));
    CHECK(std::signbit(episode.front().m_Result.m_Observation.m_Values[0]));
    std::string csv;
    CHECK(reader->ExportCsv({"e0"}, csv) == ExperimentStatus::Success);
    CHECK(csv.find("\"'000123\"") != std::string::npos);
    CHECK(csv.find("位置,\"\"x\"\"\n軸[0] (m, world)") != std::string::npos);
    CHECK(csv.find("action.=force[0] (N, local)") != std::string::npos);
    CHECK(csv.find(",0.25,-0,0.33333333333333331\r\n") != std::string::npos);

    CHECK(reader->BeginEpisode({"e1"}, other) == ExperimentStatus::Success);
    auto branch = first;
    branch.m_EpisodeId = {"e1"};
    branch.m_BranchId = {"fork"};
    branch.m_Parent = Experiment::BranchParent{{"e0"}, {"base"}, 2};
    branch.m_Result.m_Truncated = true;
    CHECK(other->Append(branch) == ExperimentStatus::InvalidInput);
    branch.m_Parent->m_Index = 0;
    branch.m_Parent->m_BranchId = {"wrong"};
    CHECK(other->Append(branch) == ExperimentStatus::InvalidInput);
    branch.m_Parent->m_BranchId = {"base"};
    CHECK(other->Append(branch) == ExperimentStatus::Success);
    other.reset();
    CHECK(reader->ReadEpisode({"e1"}, episode) == ExperimentStatus::IOFailure);
    CHECK(reader->RecoverEpisode({"e1"}) == ExperimentStatus::Success);
    CHECK(reader->ReadEpisode({"e1"}, episode) == ExperimentStatus::Success);
    CHECK(episode == Experiment::Episode({branch}));
    CHECK(reader->BeginEpisode({"e2"}, other) == ExperimentStatus::Success);
    other->Cancel();
    CHECK(other->Append(branch) == ExperimentStatus::StaleResult);
    CHECK(Fs::exists(directory / "episode-e2.part") == false);
}

void TestCorruption(const Fs::path& directory)
{
    std::unique_ptr<Experiment::RunStore> store;
    CHECK(Experiment::RunStore::Open(directory, store) == ExperimentStatus::Success);
    const auto file = directory / "episode-e0.jsonl";
    const auto original = Load(file);
    const auto manifestPath = directory / "manifest.json";
    const auto manifest = Load(manifestPath);
    Experiment::Episode output{Record(7)};
    const auto unchanged = output;
    const auto reject = [&](const std::string& bytes, ExperimentStatus ExperimentStatus = ExperimentStatus::InvalidInput)
    {
        Save(file, bytes);
        CHECK(store->ReadEpisode({"e0"}, output) == ExperimentStatus);
        CHECK(output == unchanged);
    };
    reject("");
    reject(original.substr(0, original.size() - 1));
    reject(original + "\n");
    reject(original + original);
    reject(Replace(original, "\"version\":1", "\"version\":2"), ExperimentStatus::Unsupported);
    reject(Replace(original, "\"run\":\"000123\"", "\"run\":\"wrong\""));
    reject(Replace(original, "\"index\":0", "\"index\":18446744073709551616"));
    reject(Replace(original, "\"index\":0", "\"index\":0.0"));
    reject(Replace(original, "\"index\":1", "\"index\":2"));
    reject(Replace(original, "\"branch\":\"base\"", "\"branch\":\"\xff\""));
    reject(Replace(original, "\"terminal\":false", "\"terminal\":true"));
    reject(Replace(original, "\"reward\":-1.25", "\"reward\":NaN"));
    reject(Replace(original, "\"reward\":-1.25", "\"reward\":-1.25,\"reward\":2"));
    reject(Replace(original, "\"action\":[0.25]", "\"action\":[]"));
    reject(Replace(original, "\"missing\":[]", "\"missing\":[true,false]"));
    reject(std::string(1024 * 1024, ' ') + "\n", ExperimentStatus::LimitReached);
    Fs::resize_file(file, Experiment::RunManifest::s_MaxEpisodeBytes + 1);
    CHECK(store->ReadEpisode({"e0"}, output) == ExperimentStatus::LimitReached);
    Save(file, original);

    const auto pending = directory / "episode-e2.part";
    Save(pending, original.substr(0, original.size() - 4));
    CHECK(store->RecoverEpisode({"e2"}) == ExperimentStatus::InvalidInput);
    CHECK(Fs::exists(pending));
    CHECK(Fs::exists(directory / "episode-e2.jsonl") == false);
    Save(manifestPath, Replace(manifest, "\"version\":1", "\"version\":99"));
    CHECK(Experiment::RunStore::Open(directory, store) == ExperimentStatus::Unsupported);
    CHECK(store->GetManifest() == Manifest());
    Save(manifestPath, Replace(manifest, "\"dimension\":2", "\"dimension\":4294967296"));
    CHECK(Experiment::RunStore::Open(directory, store) == ExperimentStatus::LimitReached);
    Save(manifestPath, manifest);
}

void TestUnbounded(const Fs::path& directory)
{
    const double infinity = std::numeric_limits<double>::infinity();
    auto manifest = Manifest();
    Experiment::FeatureSpec velocity{"velocity", "m/s", "world", 1};
    velocity.m_IsBounded = false;
    manifest.m_Schema.m_Features.push_back(velocity);
    CHECK(manifest.Validate() == ExperimentStatus::Unsupported);
    manifest.m_Schema.m_Version = Experiment::ExperimentSchema::s_UnboundedVersion;
    CHECK(manifest.Validate() == ExperimentStatus::Success);
    auto invalid = manifest;
    invalid.m_Schema.m_Features.back().m_Maximum = 1;
    CHECK(invalid.Validate() == ExperimentStatus::InvalidInput);
    invalid.m_Schema.m_Features.back().m_Maximum = infinity;
    CHECK(invalid.Validate() == ExperimentStatus::NumericalFailure);
    invalid = manifest;
    invalid.m_Schema.m_Actions.front().m_Minimum = 0;
    invalid.m_Schema.m_Actions.front().m_Maximum = 0;
    invalid.m_Schema.m_Actions.front().m_IsBounded = false;
    CHECK(invalid.Validate() == ExperimentStatus::InvalidInput);

    auto record = Record();
    auto& values = record.m_Result.m_Observation.m_Values;
    values.push_back(-1e300);
    record.m_Result.m_Terminal = true;
    CHECK(record.m_Result.Validate(manifest.m_Schema) == ExperimentStatus::Success);
    values[2] = infinity;
    CHECK(record.m_Result.Validate(manifest.m_Schema) == ExperimentStatus::NumericalFailure);
    values[2] = -1e300;
    values[0] = 11;
    CHECK(record.m_Result.Validate(manifest.m_Schema) == ExperimentStatus::InvalidInput);
    values[0] = 1;

    std::unique_ptr<Experiment::RunStore> store;
    std::unique_ptr<Experiment::EpisodeWriter> writer;
    CHECK(Experiment::RunStore::Create(directory, manifest, store) == ExperimentStatus::Success);
    CHECK(store->BeginEpisode({"e0"}, writer) == ExperimentStatus::Success);
    CHECK(writer->Append(record) == ExperimentStatus::Success);
    CHECK(writer->Finalize() == ExperimentStatus::Success);
    writer.reset();
    store.reset();
    CHECK(Experiment::RunStore::Open(directory, store) == ExperimentStatus::Success);
    CHECK(store->GetManifest() == manifest);
    Experiment::Episode episode;
    CHECK(store->ReadEpisode({"e0"}, episode) == ExperimentStatus::Success);
    CHECK(episode == Experiment::Episode({record}));
    store.reset();

    const auto path = directory / "manifest.json";
    const auto original = Load(path);
    CHECK(original.find("\"version\":2") != std::string::npos);
    // episodeの行の形式は変わらないため、版1のままにする。
    CHECK(Load(directory / "episode-e0.jsonl").find("\"version\":1") != std::string::npos);
    const auto reject = [&](const std::string& bytes, ExperimentStatus expected)
    {
        Save(path, bytes);
        CHECK(Experiment::RunStore::Open(directory, store) == expected);
    };
    const std::string unbounded = "\"max\":null,\"min\":null";
    reject(Replace(original, "\"version\":2", "\"version\":1"), ExperimentStatus::InvalidInput);
    reject(Replace(original, "\"version\":2", "\"version\":0"), ExperimentStatus::Unsupported);
    reject(Replace(original, unbounded, "\"max\":1.0,\"min\":null"), ExperimentStatus::InvalidInput);
    reject(Replace(original, unbounded, "\"max\":1.0,\"min\":0.0"), ExperimentStatus::Unsupported);
    reject(Replace(original, "\"max\":1.0,\"min\":-1.0", unbounded), ExperimentStatus::InvalidInput);
    Save(path, original);

    // 範囲がある場合の出力は、版を追加する前と同じ内容でなければならない。
    const auto bounded = directory / "bounded";
    CHECK(Experiment::RunStore::Create(bounded, Manifest(), store) == ExperimentStatus::Success);
    const auto boundedBytes = Load(bounded / "manifest.json");
    CHECK(boundedBytes.find("\"version\":1") != std::string::npos);
    CHECK(boundedBytes.find("\"actions\":[{\"dimension\":1,\"dtype\":\"float64\",\"frame\":\"local\",\"max\":1.0,\"min\":-1.0,"
        "\"name\":\"=force\",\"unit\":\"N\"}]") != std::string::npos);
}

void TestLimits(const Fs::path& directory)
{
    std::unique_ptr<Experiment::RunStore> store;
    auto manifest = Manifest();
    manifest.m_Environment = "\xff";
    CHECK(Experiment::RunStore::Create(directory, manifest, store) == ExperimentStatus::InvalidInput);
    manifest = Manifest();
    CHECK(Experiment::RunStore::Create(directory / "missing" / "child", manifest, store) == ExperimentStatus::IOFailure);
    manifest.m_MaxEpisodeBytes = 1;
    manifest.m_Schema.m_Features.front().m_Name = std::string(128, '\n');
    CHECK(Experiment::RunStore::Create(directory, manifest, store) == ExperimentStatus::Success);
    CHECK(Experiment::RunStore::Open(directory, store) == ExperimentStatus::Success);
    CHECK(store->GetManifest() == manifest);
    std::unique_ptr<Experiment::EpisodeWriter> writer;
    CHECK(store->BeginEpisode({"e0"}, writer) == ExperimentStatus::Success);
    CHECK(writer->Append(Record()) == ExperimentStatus::LimitReached);
    writer->Cancel();
    CHECK(Fs::create_directory(directory / "episode-e1.part"));
    writer.reset();
    CHECK(store->BeginEpisode({"e1"}, writer) == ExperimentStatus::IOFailure);
    CHECK(writer == nullptr);
}
}

int main()
{
    try
    {
        Fixture fixture;
        TestContracts();
        TestStore(fixture.m_Directory / "run");
        TestCorruption(fixture.m_Directory / "run");
        TestUnbounded(fixture.m_Directory / "unbounded");
        TestLimits(fixture.m_Directory / "limits");
        std::cout << "ExperimentContractTests: " << g_Checks << " checks, 0 failures\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
