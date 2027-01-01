#pragma once

#include "Raven/Experiment/Recording/EpisodeWriter.h"

#include <filesystem>
#include <memory>

namespace Raven::experiment
{
// runDirectoryは呼び出し側が管理する信頼済みの専用ディレクトリ。
// 同じrunを複数回Openしても書き込みは排他的。読み取りは確定済みのファイルだけを対象とする。
// 公開には同一ディレクトリ内でhard linkを作成できるファイルシステムが必要。
class RunStore final
{
public:
    static ExperimentStatus Create(const std::filesystem::path& runDirectory, const RunManifest& manifest,
        std::unique_ptr<RunStore>& output);
    static ExperimentStatus Open(const std::filesystem::path& runDirectory, std::unique_ptr<RunStore>& output);

    const RunManifest& GetManifest() const;
    ExperimentStatus BeginEpisode(const ExperimentId& id, std::unique_ptr<EpisodeWriter>& output) const;
    ExperimentStatus ReadEpisode(const ExperimentId& id, Episode& output) const;
    ExperimentStatus ReadEpisodeFailure(const ExperimentId& id, EpisodeFailure& output) const;
    // CSVの識別子は表計算の自動変換を避けるため、先頭にアポストロフィを1文字付ける。
    ExperimentStatus ExportCsv(const ExperimentId& id, std::string& output) const;

    // 中断された一時ファイルを検証する。終端まで揃った場合に限り公開し、破損時は原本を残す。
    ExperimentStatus RecoverEpisode(const ExperimentId& id) const;

private:
    RunStore(std::filesystem::path directory, RunManifest manifest);
    const std::filesystem::path m_Directory;
    const RunManifest m_Manifest;
};
}
