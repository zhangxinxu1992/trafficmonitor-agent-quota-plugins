#pragma once

#include "CodexQuotaCore.h"

#include <array>

namespace antigravityquota
{
using GeminiWindows = std::array<codexquota::RateWindow, 2>;

enum class QuotaSource
{
    Desktop,
    Cli,
};

struct GeminiQuota
{
    GeminiWindows windows;
    QuotaSource source;
};

std::optional<std::string> ReadDesktopQuotaJson(const std::wstring& local_app_data);
std::optional<GeminiWindows> ParseGeminiWindows(const std::string& json, QuotaSource source, std::wstring& error);
std::optional<GeminiQuota> FetchGeminiQuota(std::wstring& error);
}
