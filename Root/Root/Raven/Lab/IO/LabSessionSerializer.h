#pragma once

#include "Raven/Lab/Core/LabCommand.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Raven::lab
{

// 保存形式の版です。読み込める版は現在の版だけです。
inline constexpr std::uint64_t LabSessionSchemaVersion = 1u;
inline constexpr std::string_view LabSessionFileExtension = ".ravenlab.json";
// 上限の100点を保存したサイズより十分に大きく、誤って選んだ巨大なファイルは読み込まない大きさです。
inline constexpr std::size_t MaxLabSessionFileBytes = 1024u * 1024u;

// 点のID、座標、チーム、領域、種、計算方式をJSONにします。倍精度の値は読み戻しで完全に一致します。
// 入力が不正な場合は値を返さず、outErrorに理由を入れます。
std::optional<std::string> SerializeLabInput(const LabInput& input, std::string& outError);

// 不明な版、破損、未知の項目、範囲外の値、IDの重複、上限の超過を拒否します。
// 失敗した場合は値を返さないため、呼び出し側は現在の入力を保持できます。
std::optional<LabInput> DeserializeLabInput(std::string_view text, std::string& outError);

// 拡張子を除いたファイル名をUTF-8で検証します。Folderの指定とWindowsで使えない名前は拒否します。
bool IsValidLabFileName(std::string_view name);
// 名前は検証済みのUTF-8です。
std::filesystem::path MakeLabFilePath(const std::filesystem::path& directory, std::string_view name, std::string_view extension);

enum class LabFileSaveResult
{
    Saved,
    // 既存のファイルを変更していません。
    AlreadyExists,
    Failed
};

// 同じFolderの一時ファイルへ書いてから置き換えるため、失敗しても既存のファイルは壊れません。
LabFileSaveResult SaveLabTextFile(const std::filesystem::path& path, std::string_view text, bool canOverwrite, std::string& outError);
std::optional<std::string> LoadLabTextFile(const std::filesystem::path& path, std::string& outError);

}
