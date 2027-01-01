#include "Raven/Experiment/Recording/RunStore.h"
#include "Raven/Experiment/Recording/EpisodeReader.h"
#include "Raven/Experiment/Recording/EpisodeWriter.h"

#include <fstream>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Raven::experiment
{
namespace
{
using Path = std::filesystem::path;

// ロックはOSがプロセス終了時に解放する。ファイルの存在を所有権の判定に使うと、
// 異常終了後に復旧処理まで拒否してしまう。
class WriterLock final
{
public:
    WriterLock() = default;
    WriterLock(const WriterLock&) = delete;
    WriterLock& operator=(const WriterLock&) = delete;

    ~WriterLock()
    {
#ifdef _WIN32
        if (m_Handle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(m_Handle);
        }
#else
        if (m_Descriptor >= 0)
        {
            close(m_Descriptor);
        }
#endif
    }

    bool Acquire(const Path& directory)
    {
        const auto file = directory / ".writer.lock";
#ifdef _WIN32
        m_Handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        return m_Handle != INVALID_HANDLE_VALUE;
#else
        m_Descriptor = open(file.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
        return m_Descriptor >= 0 && flock(m_Descriptor, LOCK_EX | LOCK_NB) == 0;
#endif
    }

private:
#ifdef _WIN32
    HANDLE m_Handle = INVALID_HANDLE_VALUE;
#else
    int m_Descriptor = -1;
#endif
};

bool IsAbsent(const Path& path)
{
    std::error_code error;
    return std::filesystem::symlink_status(path, error).type() == std::filesystem::file_type::not_found;
}

Path FailurePath(const Path& directory, const ExperimentId& id)
{
    return directory / ("episode-" + id.m_Value + ".failure.json");
}

ExperimentStatus Publish(const Path& pending, const Path& destination)
{
    // 同じディレクトリ内のhard linkで完成済みの内容を一度に公開する。
    // renameが既存ファイルを置換する環境でも、確定済みの記録を上書きしない。
    std::error_code error;
    std::filesystem::create_hard_link(pending, destination, error);
    if (error)
    {
        return ExperimentStatus::IOFailure;
    }
    // 公開後の後片付けに失敗しても、確定済みの記録を再書き込みさせない。
    std::filesystem::remove(pending, error);
    return ExperimentStatus::Success;
}

ExperimentStatus ResolveDirectory(const Path& directory, Path& output)
{
    if (directory.empty())
    {
        return ExperimentStatus::InvalidInput;
    }
    std::error_code error;
    output = std::filesystem::absolute(directory, error);
    if (error || std::filesystem::is_directory(std::filesystem::symlink_status(output, error)) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    return ExperimentStatus::Success;
}
}

struct EpisodeWriter::State
{
    State(const Path& directory, const RunManifest& manifest, const ExperimentId& id)
        : m_Directory(directory), m_Manifest(manifest), m_Id(id),
          m_Destination(detail::EpisodePath(directory, id)), m_Pending(directory / ("episode-" + id.m_Value + ".part"))
    {
    }

    // RunStoreの破棄後も書き込みを完了できるように、検証に必要な値を所有する。
    const Path m_Directory;
    const RunManifest m_Manifest;
    const ExperimentId m_Id;
    const Path m_Destination;
    const Path m_Pending;
    WriterLock m_Lock;
    std::ofstream m_Stream;
    std::optional<EpisodeRecord> m_Previous;
    std::uint64_t m_Bytes = 0;
};

RunStore::RunStore(Path directory, RunManifest manifest)
    : m_Directory(std::move(directory)), m_Manifest(std::move(manifest))
{
}

ExperimentStatus RunStore::Create(const Path& runDirectory, const RunManifest& manifest,
    std::unique_ptr<RunStore>& output)
{
    auto status = manifest.Validate();
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    std::string bytes;
    status = detail::EncodeManifest(manifest, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    if (runDirectory.empty())
    {
        return ExperimentStatus::InvalidInput;
    }
    std::error_code error;
    std::filesystem::create_directory(runDirectory, error);
    Path directory;
    if (error || ResolveDirectory(runDirectory, directory) != ExperimentStatus::Success)
    {
        return ExperimentStatus::IOFailure;
    }
    WriterLock lock;
    if (lock.Acquire(directory) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    const auto destination = directory / "manifest.json";
    const auto pending = directory / ".manifest.part";
    if (IsAbsent(destination) == false || IsAbsent(pending) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    auto store = std::unique_ptr<RunStore>(new RunStore(directory, manifest));
    std::ofstream stream(pending, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    status = stream ? Publish(pending, destination) : ExperimentStatus::IOFailure;
    if (status != ExperimentStatus::Success)
    {
        std::filesystem::remove(pending, error);
        return status;
    }
    output = std::move(store);
    return ExperimentStatus::Success;
}

ExperimentStatus RunStore::Open(const Path& runDirectory, std::unique_ptr<RunStore>& output)
{
    Path directory;
    auto status = ResolveDirectory(runDirectory, directory);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    RunManifest manifest;
    status = detail::ReadManifest(directory, manifest);
    if (status == ExperimentStatus::Success)
    {
        output.reset(new RunStore(std::move(directory), std::move(manifest)));
    }
    return status;
}

const RunManifest& RunStore::GetManifest() const
{
    return m_Manifest;
}

ExperimentStatus RunStore::BeginEpisode(const ExperimentId& id, std::unique_ptr<EpisodeWriter>& output) const
{
    if (id.IsValid() == false || output != nullptr)
    {
        return ExperimentStatus::InvalidInput;
    }
    auto state = std::make_unique<EpisodeWriter::State>(m_Directory, m_Manifest, id);
    if (state->m_Lock.Acquire(m_Directory) == false || IsAbsent(state->m_Destination) == false
        || IsAbsent(state->m_Pending) == false || IsAbsent(FailurePath(m_Directory, id)) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    state->m_Stream.open(state->m_Pending, std::ios::binary);
    if (state->m_Stream.is_open() == false)
    {
        return ExperimentStatus::IOFailure;
    }
    output.reset(new EpisodeWriter(std::move(state)));
    return ExperimentStatus::Success;
}

ExperimentStatus RunStore::ReadEpisode(const ExperimentId& id, Episode& output) const
{
    if (id.IsValid() == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    return detail::ReadEpisode(m_Directory, m_Manifest, id, detail::EpisodePath(m_Directory, id), output);
}

ExperimentStatus RunStore::ReadEpisodeFailure(const ExperimentId& id, EpisodeFailure& output) const
{
    if (id.IsValid() == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    return detail::ReadFailure(FailurePath(m_Directory, id), output);
}

ExperimentStatus RunStore::ExportCsv(const ExperimentId& id, std::string& output) const
{
    Episode episode;
    const auto status = ReadEpisode(id, episode);
    return status == ExperimentStatus::Success ? detail::EncodeCsv(m_Manifest, episode, output) : status;
}

ExperimentStatus RunStore::RecoverEpisode(const ExperimentId& id) const
{
    if (id.IsValid() == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    WriterLock lock;
    if (lock.Acquire(m_Directory) == false || IsAbsent(FailurePath(m_Directory, id)) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    const auto pending = m_Directory / ("episode-" + id.m_Value + ".part");
    Episode records;
    const auto status = detail::ReadEpisode(m_Directory, m_Manifest, id, pending, records);
    return status == ExperimentStatus::Success ? Publish(pending, detail::EpisodePath(m_Directory, id)) : status;
}

EpisodeWriter::EpisodeWriter(std::unique_ptr<State> state)
    : m_State(std::move(state))
{
}

EpisodeWriter::~EpisodeWriter() = default;

ExperimentStatus EpisodeWriter::Append(const EpisodeRecord& record)
{
    if (m_State == nullptr)
    {
        return ExperimentStatus::StaleResult;
    }
    auto& state = *m_State;
    auto status = detail::ValidateRecord(state.m_Manifest, state.m_Id,
        state.m_Previous ? &*state.m_Previous : nullptr, record);
    if (status == ExperimentStatus::Success && record.m_Parent)
    {
        status = detail::ValidateParent(state.m_Directory, state.m_Manifest, record);
    }
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    std::string bytes;
    status = detail::EncodeRecord(record, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    if (bytes.size() > state.m_Manifest.m_MaxEpisodeBytes - state.m_Bytes)
    {
        return ExperimentStatus::LimitReached;
    }
    // 書き込み後にコピーが失敗して同じindexを再送しないよう、先に所有値を確保する。
    EpisodeRecord next = record;
    state.m_Stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    state.m_Stream.flush();
    if (state.m_Stream.fail())
    {
        m_State.reset();
        return ExperimentStatus::IOFailure;
    }
    state.m_Bytes += bytes.size();
    state.m_Previous = std::move(next);
    return ExperimentStatus::Success;
}

ExperimentStatus EpisodeWriter::Finalize()
{
    if (m_State == nullptr)
    {
        return ExperimentStatus::StaleResult;
    }
    const auto& previous = m_State->m_Previous;
    if (previous.has_value() == false || (previous->m_Result.m_Terminal == false && previous->m_Result.m_Truncated == false))
    {
        return ExperimentStatus::InvalidInput;
    }
    m_State->m_Stream.close();
    const auto status = m_State->m_Stream ? Publish(m_State->m_Pending, m_State->m_Destination)
        : ExperimentStatus::IOFailure;
    m_State.reset();
    return status;
}

ExperimentStatus EpisodeWriter::Abort(ExperimentStatus reason)
{
    if (m_State == nullptr)
    {
        return ExperimentStatus::StaleResult;
    }
    if (reason == ExperimentStatus::Success || static_cast<unsigned>(reason) > static_cast<unsigned>(ExperimentStatus::Partial))
    {
        return ExperimentStatus::InvalidInput;
    }
    if (m_State->m_Previous && (m_State->m_Previous->m_Result.m_Terminal || m_State->m_Previous->m_Result.m_Truncated))
    {
        return ExperimentStatus::InvalidInput;
    }
    auto state = std::move(m_State);
    state->m_Stream.close();
    const EpisodeFailure failure{state->m_Previous ? state->m_Previous->m_Index + 1 : 0, reason};
    std::string bytes;
    const auto status = detail::EncodeFailure(failure, bytes);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    const auto destination = FailurePath(state->m_Directory, state->m_Id);
    auto pending = destination;
    pending += ".part";
    if (IsAbsent(pending) == false || IsAbsent(destination) == false)
    {
        return ExperimentStatus::IOFailure;
    }
    std::ofstream stream(pending, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    return stream ? Publish(pending, destination) : ExperimentStatus::IOFailure;
}

void EpisodeWriter::Cancel()
{
    if (m_State != nullptr)
    {
        m_State->m_Stream.close();
        std::error_code error;
        std::filesystem::remove(m_State->m_Pending, error);
        m_State.reset();
    }
}
}
