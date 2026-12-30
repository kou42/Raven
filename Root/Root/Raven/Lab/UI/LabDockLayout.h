#pragma once

#include "Raven/UI/Docking/UIDockSpace.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Raven::lab
{

// Lab専用の保存先です。Editorの配置ファイルとは共有しません。
inline constexpr std::string_view LabDockLayoutFileName = "RavenLabDock.layout.json";

// 保存した配置からPanelを対応付けるための安定したIDです。既存の値は変更しません。
enum class LabDockTabId : std::uint64_t
{
    Canvas = 2001u,
    Inspector = 2002u,
    Results = 2003u,
    Geometry = 2004u
};

inline constexpr LabDockTabId LabDockTabIds[] =
{
    LabDockTabId::Canvas,
    LabDockTabId::Inspector,
    LabDockTabId::Results,
    LabDockTabId::Geometry
};

const char* GetLabDockTabTitle(LabDockTabId id);

// 左にCanvas、右の上下にInspectorとGeometry、下にResultsを置く既定の配置です。
UIDockSpaceSnapshot CreateDefaultLabDockLayout();

// Labが知っているTabだけで構成され、重複がない場合にtrueを返します。
bool IsLabDockLayoutUsable(const UIDockSpaceSnapshot& snapshot);

// 保存した配置、バックアップ、既定の配置の順に採用します。
// 保存した配置を使えなかった場合は理由を返します。初回起動と正常な読み込みでは空です。
std::string LoadLabDockLayoutOrDefault(const std::string& filePath, UIDockSpaceSnapshot& outSnapshot);

}
