#pragma once

#include "Raven/Lab/Core/LabToolId.h"

#include <span>
#include <string_view>

namespace Raven::lab
{

// Tool一覧と見出しに使う静的な情報です。計算処理や状態は持ちません。
struct LabToolDescriptor
{
    LabToolId m_Id = LabToolId::Geometry;
    std::string_view m_Name;
};

std::span<const LabToolDescriptor> GetLabToolDescriptors();

// 登録されていないIDではnullptrを返します。
const LabToolDescriptor* FindLabToolDescriptor(LabToolId id);

}
