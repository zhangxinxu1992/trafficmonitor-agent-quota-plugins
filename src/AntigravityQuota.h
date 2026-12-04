#pragma once

#include "CodexQuotaCore.h"

#include <array>

namespace antigravityquota
{
using GeminiWindows = std::array<codexquota::RateWindow, 2>;

std::optional<GeminiWindows> FetchGeminiWindows(std::wstring& error);
}
