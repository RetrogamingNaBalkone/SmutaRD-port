#pragma once
#include <string>
#include <string_view>

namespace smutard {
// The original level bytes are retained. The renderer requests the current display language.
std::wstring noticeText(std::string_view levelText, bool russian);
} // namespace smutard
