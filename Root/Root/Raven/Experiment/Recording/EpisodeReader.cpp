#include "Raven/Experiment/Recording/EpisodeReader.h"

#include "Raven/Data/Formats/Json/JsonParser.h"

#include <cmath>
#include <fstream>
#include <set>
#include <utility>

namespace Raven::experiment::detail
{
namespace
{
bool HasFields(Data::DataElement object, std::uint32_t expected)
{
    std::uint32_t count = 0;
    return object.IsType(Data::DataType::Object) && object.TryGetCount(count) && count == expected;
}

// すべての必須キーを検索し、Objectの要素数も照合する。重複キーや余分なキーを許容しない。
bool ReadText(Data::DataElement object, std::string_view key, std::string& output)
{
    Data::DataElement element;
    return object.TryFind(key, element) && element.TryGetDecodedString(output);
}

bool ReadUInt(Data::DataElement object, std::string_view key, std::uint64_t& output)
{
    Data::DataElement element;
    // 浮動小数点への丸めを経由したtickやseedを受け付けない。
    return object.TryFind(key, element) && element.IsType(Data::DataType::UInt64) && element.TryGetUInt64(output);
}

bool ReadNumber(Data::DataElement object, std::string_view key, double& output)
{
    Data::DataElement element;
    return object.TryFind(key, element) && element.TryGetFloat64(output);
}

bool ReadBool(Data::DataElement object, std::string_view key, bool& output)
{
    Data::DataElement element;
    return object.TryFind(key, element) && element.TryGetBool(output);
}

// 両方がnullの場合だけ範囲なしとして読む。片方だけのnullは、値の欠落と区別できないため拒否する。
template<class TSpec>
bool ReadRange(Data::DataElement object, bool canBeUnbounded, TSpec& spec)
{
    Data::DataElement minimum;
    Data::DataElement maximum;
    if (canBeUnbounded && object.TryFind("min", minimum) && object.TryFind("max", maximum)
        && minimum.IsType(Data::DataType::Null) && maximum.IsType(Data::DataType::Null))
    {
        spec.m_IsBounded = false;
        return true;
    }
    return ReadNumber(object, "min", spec.m_Minimum) && ReadNumber(object, "max", spec.m_Maximum);
}

// 範囲のない観測を表す版はmanifestだけで使う。episodeの行の形式は変わらない。
ExperimentStatus ParseLine(std::string_view line, Data::DataDocument& document,
    std::uint64_t maximumVersion = ExperimentSchema::s_Version)
{
    Data::DataLimits limits;
    limits.MaxInputBytes = MaxLineBytes;
    // JSONの制御文字は1 byteが \uXXXX の6 byteになる。展開後の長さは契約側で再検査する。
    limits.MaxValueBytes = ExperimentSchema::s_MaxLabelBytes * 6;
    limits.MaxContainerElements = ExperimentSchema::s_MaxDimension;
    limits.MaxDepth = 4;
    limits.MaxTokens = 32768;
    Data::DataError error;
    if (Data::JsonParser::Parse(line, document, &error, limits) == false)
    {
        return error.Code == Data::DataErrorCode::LimitExceeded
            ? ExperimentStatus::LimitReached : ExperimentStatus::InvalidInput;
    }
    std::uint64_t version = 0;
    if (ReadUInt(document.GetRoot(), "version", version) == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    return version >= ExperimentSchema::s_Version && version <= maximumVersion
        ? ExperimentStatus::Success : ExperimentStatus::Unsupported;
}

template<class TSpec>
ExperimentStatus ReadSpecs(Data::DataElement root, std::string_view key, bool canBeUnbounded, std::vector<TSpec>& output)
{
    Data::DataElement array;
    if (root.TryFind(key, array) == false || array.IsType(Data::DataType::Array) == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    std::size_t dimension = 0;
    for (auto element = array.GetFirstChild(); element.IsValid(); element = element.GetNextSibling())
    {
        TSpec spec;
        std::uint64_t width = 0;
        std::string dtype;
        if (HasFields(element, 7) == false || ReadText(element, "name", spec.m_Name) == false
            || ReadText(element, "unit", spec.m_Unit) == false || ReadText(element, "frame", spec.m_Frame) == false
            || ReadText(element, "dtype", dtype) == false || ReadUInt(element, "dimension", width) == false
            || ReadRange(element, canBeUnbounded, spec) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        if (dtype != "float64")
        {
            return ExperimentStatus::Unsupported;
        }
        if (width > ExperimentSchema::s_MaxDimension - dimension)
        {
            return ExperimentStatus::LimitReached;
        }
        spec.m_Dimension = static_cast<std::uint32_t>(width);
        dimension += spec.m_Dimension;
        output.push_back(std::move(spec));
    }
    return ExperimentStatus::Success;
}

bool ReadValues(Data::DataElement root, std::string_view key, std::vector<double>& output)
{
    Data::DataElement array;
    if (root.TryFind(key, array) == false || array.IsType(Data::DataType::Array) == false)
    {
        return false;
    }
    for (auto element = array.GetFirstChild(); element.IsValid(); element = element.GetNextSibling())
    {
        double value = 0;
        if (element.TryGetFloat64(value) == false)
        {
            return false;
        }
        output.push_back(value);
    }
    return true;
}

ExperimentStatus DecodeRecord(std::string_view line, EpisodeRecord& record)
{
    Data::DataDocument document;
    const auto status = ParseLine(line, document);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }

    const auto root = document.GetRoot();
    auto& result = record.m_Result;
    Data::DataElement parent;
    Data::DataElement missing;
    Data::DataElement replay;
    const bool hasReplay = root.TryFind("replay", replay);
    if (HasFields(root, hasReplay ? 15 : 14) == false || ReadText(root, "run", record.m_RunId.m_Value) == false
        || ReadText(root, "episode", record.m_EpisodeId.m_Value) == false
        || ReadText(root, "branch", record.m_BranchId.m_Value) == false || root.TryFind("parent", parent) == false
        || ReadUInt(root, "index", record.m_Index) == false || ReadUInt(root, "decisionTick", result.m_DecisionTick) == false
        || ReadUInt(root, "physicsTick", result.m_PhysicsTick) == false || ReadNumber(root, "reward", result.m_Reward) == false
        || ReadBool(root, "terminal", result.m_Terminal) == false || ReadBool(root, "truncated", result.m_Truncated) == false
        || ReadValues(root, "action", record.m_Action.m_Values) == false
        || ReadValues(root, "observation", result.m_Observation.m_Values) == false
        || root.TryFind("missing", missing) == false || missing.IsType(Data::DataType::Array) == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    for (auto element = missing.GetFirstChild(); element.IsValid(); element = element.GetNextSibling())
    {
        bool isMissing = false;
        if (element.TryGetBool(isMissing) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        result.m_Observation.m_Missing.push_back(isMissing);
    }
    if (parent.IsType(Data::DataType::Null) == false)
    {
        auto& reference = record.m_Parent.emplace();
        if (HasFields(parent, 3) == false || ReadText(parent, "episode", reference.m_EpisodeId.m_Value) == false
            || ReadText(parent, "branch", reference.m_BranchId.m_Value) == false
            || ReadUInt(parent, "index", reference.m_Index) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
    }
    if (hasReplay)
    {
        auto& details = record.m_Replay.emplace();
        std::uint64_t version = 0;
        std::uint64_t stepStatus = 0;
        if (HasFields(replay, 6) == false || ReadUInt(replay, "version", version) == false
            || ReadUInt(replay, "status", stepStatus) == false || stepStatus != 0
            || ReadUInt(replay, "seed", details.m_Seed) == false
            || ReadUInt(replay, "stateSummary", details.m_StateSummary) == false
            || ReadValues(replay, "before", details.m_Before.m_Values) == false
            || ReadValues(replay, "requested", details.m_RequestedAction.m_Values) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        if (version != 1)
        {
            return ExperimentStatus::Unsupported;
        }
    }
    return ExperimentStatus::Success;
}

ExperimentStatus ReadFile(const std::filesystem::path& path, std::uint64_t limit, std::string& output)
{
    std::error_code error;
    if (std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error)) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    const auto bytes = std::filesystem::file_size(path, error);
    if (error)
    {
        return ExperimentStatus::IOFailure;
    }
    if (bytes > limit)
    {
        return ExperimentStatus::LimitReached;
    }
    std::ifstream input(path, std::ios::binary);
    output.resize(static_cast<std::size_t>(bytes));
    input.read(output.data(), static_cast<std::streamsize>(bytes));
    if (input.fail() || input.peek() != std::char_traits<char>::eof()
        || input.bad())
    {
        return ExperimentStatus::IOFailure;
    }
    // 改行まで書かれた行だけを確定済みとして扱う。途中で切れた末尾は復旧時も拒否する。
    return output.empty() == false && output.back() == '\n'
        ? ExperimentStatus::Success : ExperimentStatus::InvalidInput;
}

ExperimentStatus ReadRecords(const RunManifest& manifest, const ExperimentId& id, const std::filesystem::path& path,
    Episode& records)
{
    std::string bytes;
    auto status = ReadFile(path, manifest.m_MaxEpisodeBytes, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    std::size_t start = 0;
    while (start < bytes.size())
    {
        const auto end = bytes.find('\n', start);
        if (end - start >= MaxLineBytes)
        {
            return ExperimentStatus::LimitReached;
        }
        EpisodeRecord record;
        status = DecodeRecord(std::string_view(bytes).substr(start, end - start), record);
        if (status != ExperimentStatus::Success)
        {
            return status;
        }
        status = ValidateRecord(manifest, id, records.empty() ? nullptr : &records.back(), record);
        if (status != ExperimentStatus::Success)
        {
            return status;
        }
        records.push_back(std::move(record));
        start = end + 1;
    }
    const auto& last = records.back().m_Result;
    return last.m_Terminal || last.m_Truncated ? ExperimentStatus::Success : ExperimentStatus::InvalidInput;
}
}

std::filesystem::path EpisodePath(const std::filesystem::path& directory, const ExperimentId& id)
{
    return directory / ("episode-" + id.m_Value + ".jsonl");
}

ExperimentStatus ReadFailure(const std::filesystem::path& path, EpisodeFailure& output)
{
    std::string bytes;
    auto status = ReadFile(path, MaxLineBytes, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    Data::DataDocument document;
    status = ParseLine(bytes, document);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    const auto root = document.GetRoot();
    EpisodeFailure failure;
    std::uint64_t reason = 0;
    if (HasFields(root, 3) == false || ReadUInt(root, "nextIndex", failure.m_NextIndex) == false
        || failure.m_NextIndex > RunManifest::s_MaxSteps || ReadUInt(root, "status", reason) == false
        || reason == 0 || reason > static_cast<std::uint64_t>(ExperimentStatus::Partial))
    {
        return ExperimentStatus::InvalidInput;
    }
    failure.m_Status = static_cast<ExperimentStatus>(reason);
    output = failure;
    return ExperimentStatus::Success;
}

ExperimentStatus ReadManifest(const std::filesystem::path& directory, RunManifest& output)
{
    std::string bytes;
    auto status = ReadFile(directory / "manifest.json", MaxLineBytes, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    Data::DataDocument document;
    status = ParseLine(bytes, document, ExperimentSchema::s_UnboundedVersion);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    const auto root = document.GetRoot();
    RunManifest manifest;
    Data::DataElement identity;
    Data::DataElement report;
    const bool hasIdentity = root.TryFind("identity", identity);
    const bool hasReport = root.TryFind("replayReport", report);
    if (HasFields(root, 10u + hasIdentity + hasReport) == false
        || ReadUInt(root, "version", manifest.m_Schema.m_Version) == false || ReadText(root, "run", manifest.m_RunId.m_Value) == false
        || ReadText(root, "environment", manifest.m_Environment) == false
        || ReadText(root, "randomEngine", manifest.m_RandomEngine) == false
        || ReadUInt(root, "seed", manifest.m_Seed) == false || ReadNumber(root, "fixedDeltaSeconds", manifest.m_FixedDeltaSeconds) == false
        || ReadUInt(root, "maxSteps", manifest.m_MaxSteps) == false || ReadUInt(root, "maxEpisodeBytes", manifest.m_MaxEpisodeBytes) == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    if (hasIdentity)
    {
        auto& value = manifest.m_ReplayIdentity.emplace();
        if (HasFields(identity, 4) == false || ReadText(identity, "implementation", value.m_Implementation) == false
            || ReadText(identity, "asset", value.m_Asset) == false || ReadText(identity, "model", value.m_Model) == false
            || ReadText(identity, "execution", value.m_Execution) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
    }
    if (hasReport)
    {
        auto& value = manifest.m_ReplayReport.emplace();
        std::uint64_t replayStatus = 0;
        if (HasFields(report, 11) == false || ReadText(report, "run", value.m_SourceRun.m_Value) == false
            || ReadText(report, "episode", value.m_SourceEpisode.m_Value) == false
            || ReadUInt(report, "status", replayStatus) == false
            || replayStatus > static_cast<std::uint64_t>(ExperimentStatus::Partial)
            || ReadUInt(report, "steps", value.m_ComparedSteps) == false
            || ReadUInt(report, "tick", value.m_FirstMismatchTick) == false
            || ReadText(report, "field", value.m_FirstMismatchField) == false
            || ReadNumber(report, "maxError", value.m_MaxAbsoluteError) == false
            || ReadNumber(report, "absolute", value.m_Tolerance.m_Absolute) == false
            || ReadNumber(report, "relative", value.m_Tolerance.m_Relative) == false
            || ReadNumber(report, "scale", value.m_Tolerance.m_Scale) == false
            || ReadBool(report, "bitwise", value.m_Tolerance.m_Bitwise) == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        value.m_Status = static_cast<ExperimentStatus>(replayStatus);
    }
    const bool canBeUnbounded = manifest.m_Schema.m_Version == ExperimentSchema::s_UnboundedVersion;
    status = ReadSpecs(root, "features", canBeUnbounded, manifest.m_Schema.m_Features);
    if (status == ExperimentStatus::Success)
    {
        status = ReadSpecs(root, "actions", false, manifest.m_Schema.m_Actions);
    }
    if (status == ExperimentStatus::Success)
    {
        status = manifest.Validate();
    }
    if (status == ExperimentStatus::Success)
    {
        output = std::move(manifest);
    }
    return status;
}

ExperimentStatus ValidateRecord(const RunManifest& manifest, const ExperimentId& id,
    const EpisodeRecord* pPrevious, const EpisodeRecord& record)
{
    if (record.m_RunId != manifest.m_RunId || record.m_EpisodeId != id || record.m_BranchId.IsValid() == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    if (record.m_Index >= manifest.m_MaxSteps)
    {
        return ExperimentStatus::LimitReached;
    }
    if (pPrevious == nullptr)
    {
        if (record.m_Index != 0)
        {
            return ExperimentStatus::InvalidInput;
        }
    }
    else if (pPrevious->m_Result.m_Terminal || pPrevious->m_Result.m_Truncated
        || record.m_Index != pPrevious->m_Index + 1 || record.m_BranchId != pPrevious->m_BranchId
        || record.m_Parent.has_value() || record.m_Result.m_DecisionTick <= pPrevious->m_Result.m_DecisionTick
        || record.m_Result.m_PhysicsTick < pPrevious->m_Result.m_PhysicsTick)
    {
        return ExperimentStatus::InvalidInput;
    }

    if (pPrevious != nullptr && pPrevious->m_Replay.has_value() != record.m_Replay.has_value())
    {
        return ExperimentStatus::InvalidInput;
    }
    if (record.m_Replay)
    {
        const auto& replay = *record.m_Replay;
        const auto& request = replay.m_RequestedAction.m_Values;
        if (manifest.m_ReplayIdentity.has_value() == false || record.m_Parent || replay.m_Before.m_Missing.empty() == false
            || request.size() != record.m_Action.m_Values.size()
            || (pPrevious != nullptr && (replay.m_Seed != pPrevious->m_Replay->m_Seed
                || replay.m_Before.m_Values != pPrevious->m_Result.m_Observation.m_Values)))
        {
            return ExperimentStatus::InvalidInput;
        }
        for (const double value : request)
        {
            if (std::isfinite(value) == false)
            {
                return ExperimentStatus::NumericalFailure;
            }
        }
        const auto before = replay.m_Before.Validate(manifest.m_Schema);
        if (before != ExperimentStatus::Success)
        {
            return before;
        }
    }

    const auto status = record.m_Action.Validate(manifest.m_Schema);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    const auto result = record.m_Result.Validate(manifest.m_Schema);
    return result == ExperimentStatus::Partial ? ExperimentStatus::InvalidInput : result;
}

ExperimentStatus ValidateParent(const std::filesystem::path& directory, const RunManifest& manifest,
    const EpisodeRecord& record)
{
    // 親は確定済みの別episodeを参照する。外部ファイルの循環参照や深い連鎖で再帰しない。
    std::set<std::string> visited{record.m_EpisodeId.m_Value};
    auto parent = record.m_Parent;
    auto branch = record.m_BranchId;
    while (parent)
    {
        if (visited.size() > MaxBranchDepth)
        {
            return ExperimentStatus::LimitReached;
        }
        if (parent->m_EpisodeId.IsValid() == false || parent->m_BranchId == branch
            || visited.insert(parent->m_EpisodeId.m_Value).second == false)
        {
            return ExperimentStatus::InvalidInput;
        }
        Episode ancestor;
        const auto status = ReadRecords(manifest, parent->m_EpisodeId, EpisodePath(directory, parent->m_EpisodeId), ancestor);
        if (status != ExperimentStatus::Success)
        {
            return status;
        }
        if (parent->m_Index >= ancestor.size() || ancestor.front().m_BranchId != parent->m_BranchId)
        {
            return ExperimentStatus::InvalidInput;
        }
        branch = parent->m_BranchId;
        parent = ancestor.front().m_Parent;
    }
    return ExperimentStatus::Success;
}

ExperimentStatus ReadEpisode(const std::filesystem::path& directory, const RunManifest& manifest,
    const ExperimentId& id, const std::filesystem::path& file, Episode& output)
{
    Episode records;
    auto status = ReadRecords(manifest, id, file, records);
    if (status == ExperimentStatus::Success)
    {
        status = ValidateParent(directory, manifest, records.front());
    }
    if (status == ExperimentStatus::Success)
    {
        output = std::move(records);
    }
    return status;
}
}
