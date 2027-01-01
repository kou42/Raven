#pragma once

#include "Raven/Experiment/Recording/EpisodeRecord.h"

#include <filesystem>

namespace Raven::experiment::detail
{
constexpr std::uint32_t MaxLineBytes = 1024 * 1024;
constexpr std::size_t MaxBranchDepth = 32;

std::filesystem::path EpisodePath(const std::filesystem::path& directory, const ExperimentId& id);
ExperimentStatus ReadManifest(const std::filesystem::path& directory, RunManifest& output);
ExperimentStatus ReadEpisode(const std::filesystem::path& directory, const RunManifest& manifest,
    const ExperimentId& id, const std::filesystem::path& file, Episode& output);
ExperimentStatus ValidateRecord(const RunManifest& manifest, const ExperimentId& id,
    const EpisodeRecord* pPrevious, const EpisodeRecord& record);
ExperimentStatus ValidateParent(const std::filesystem::path& directory, const RunManifest& manifest,
    const EpisodeRecord& record);
ExperimentStatus ReadFailure(const std::filesystem::path& path, EpisodeFailure& output);
ExperimentStatus EncodeFailure(const EpisodeFailure& failure, std::string& output);
ExperimentStatus EncodeManifest(const RunManifest& manifest, std::string& output);
ExperimentStatus EncodeRecord(const EpisodeRecord& record, std::string& output);
ExperimentStatus EncodeCsv(const RunManifest& manifest, const Episode& episode, std::string& output);
}
