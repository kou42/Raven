#include "Raven/Lab/UI/LabDockLayout.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr std::uint64_t RootSplitId = 1u;
constexpr std::uint64_t UpperSplitId = 2u;
constexpr std::uint64_t CanvasLeafId = 3u;
constexpr std::uint64_t InspectorLeafId = 4u;
constexpr std::uint64_t ResultsLeafId = 5u;
constexpr std::uint64_t RightSplitId = 6u;
constexpr std::uint64_t GeometryLeafId = 7u;

UIDockTabRecord CreateTabRecord(std::uint64_t leafId, LabDockTabId id)
{
    // 閉じるButtonはPanelの中身を破棄するため付けません。表示の切り替えはView Menuで行います。
    return { leafId, { static_cast<std::uint64_t>(id), GetLabDockTabTitle(id), false } };
}

bool TryLoad(const std::string& filePath, UIDockSpaceSnapshot& outSnapshot, std::string& outError)
{
    UIDockSpaceSnapshot loaded;
    if (LoadDockSnapshot(filePath, loaded, &outError) == false)
    {
        return false;
    }
    if (IsLabDockLayoutUsable(loaded) == false)
    {
        outError = "Unknown or duplicated tab in " + filePath;
        return false;
    }
    for (UIDockTabRecord& record : loaded.Tabs)
    {
        // 表示名と閉じるButtonの有無は、保存した値より現在の実装を優先します。
        record = CreateTabRecord(record.LeafId, static_cast<LabDockTabId>(record.Tab.Id));
    }
    outSnapshot = std::move(loaded);
    return true;
}
}

const char* GetLabDockTabTitle(LabDockTabId id)
{
    switch (id)
    {
    case LabDockTabId::Canvas:
        return "Canvas";
    case LabDockTabId::Inspector:
        return "Inspector";
    case LabDockTabId::Results:
        return "Results";
    case LabDockTabId::Geometry:
        return "Geometry";
    }
    return "Lab Panel";
}

UIDockSpaceSnapshot CreateDefaultLabDockLayout()
{
    UIDockSpaceSnapshot snapshot;
    // 親、First、Secondの順に記録します。Horizontalは左右、Verticalは上下の分割です。
    snapshot.Structure =
    {
        { RootSplitId, UIDockNodeKind::Split, UIDockSplitAxis::Vertical, 0.76f, 0u },
        { UpperSplitId, UIDockNodeKind::Split, UIDockSplitAxis::Horizontal, 0.76f, 1u },
        { CanvasLeafId, UIDockNodeKind::Tabs, UIDockSplitAxis::Horizontal, 0.5f, 2u },
        { RightSplitId, UIDockNodeKind::Split, UIDockSplitAxis::Vertical, 0.42f, 2u },
        { InspectorLeafId, UIDockNodeKind::Tabs, UIDockSplitAxis::Horizontal, 0.5f, 3u },
        { GeometryLeafId, UIDockNodeKind::Tabs, UIDockSplitAxis::Horizontal, 0.5f, 3u },
        { ResultsLeafId, UIDockNodeKind::Tabs, UIDockSplitAxis::Horizontal, 0.5f, 1u }
    };
    snapshot.Tabs =
    {
        CreateTabRecord(CanvasLeafId, LabDockTabId::Canvas),
        CreateTabRecord(InspectorLeafId, LabDockTabId::Inspector),
        CreateTabRecord(GeometryLeafId, LabDockTabId::Geometry),
        CreateTabRecord(ResultsLeafId, LabDockTabId::Results)
    };
    snapshot.Selections =
    {
        { CanvasLeafId, static_cast<std::uint64_t>(LabDockTabId::Canvas) },
        { InspectorLeafId, static_cast<std::uint64_t>(LabDockTabId::Inspector) },
        { GeometryLeafId, static_cast<std::uint64_t>(LabDockTabId::Geometry) },
        { ResultsLeafId, static_cast<std::uint64_t>(LabDockTabId::Results) }
    };
    return snapshot;
}

bool IsLabDockLayoutUsable(const UIDockSpaceSnapshot& snapshot)
{
    std::unordered_set<std::uint64_t> ids;
    return std::all_of(snapshot.Tabs.begin(), snapshot.Tabs.end(),
        [&ids](const UIDockTabRecord& record)
        {
            const bool isKnown = std::any_of(std::begin(LabDockTabIds), std::end(LabDockTabIds),
                [&record](LabDockTabId id) { return static_cast<std::uint64_t>(id) == record.Tab.Id; });
            return isKnown == true && ids.insert(record.Tab.Id).second == true;
        });
}

std::string LoadLabDockLayoutOrDefault(const std::string& filePath, UIDockSpaceSnapshot& outSnapshot)
{
    const std::string backupPath = filePath + ".bak";
    std::error_code error;
    const bool hasPrimary = std::filesystem::exists(filePath, error);
    const bool hasBackup = std::filesystem::exists(backupPath, error);
    std::string primaryError;
    if (hasPrimary == true && TryLoad(filePath, outSnapshot, primaryError) == true)
    {
        return {};
    }
    std::string backupError;
    if (hasBackup == true && TryLoad(backupPath, outSnapshot, backupError) == true)
    {
        return hasPrimary == true ? primaryError : "Restored from backup: " + backupPath;
    }
    outSnapshot = CreateDefaultLabDockLayout();
    if (primaryError.empty() == false && backupError.empty() == false)
    {
        return primaryError + " / " + backupError;
    }
    return primaryError + backupError;
}

}
