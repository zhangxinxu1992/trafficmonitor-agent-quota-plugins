#include "PluginInterface.h"

#include <Windows.h>
#include <cwchar>
#include <iostream>
#include <string>

namespace
{
int failures{};

void Check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

int FakeUsage(int argc, wchar_t* argv[])
{
    if (argc != 3 || std::wcscmp(argv[1], L"usage") || std::wcscmp(argv[2], L"--json"))
    {
        return 2;
    }
    wchar_t mode[8]{};
    GetEnvironmentVariableW(L"TRAFFICMONITOR_AGY_FIXTURE", mode, _countof(mode));
    if (std::wcscmp(mode, L"fail") == 0)
    {
        std::cout << "this is not a JSON report";
        return 0;
    }
    if (std::wcscmp(mode, L"partial") == 0)
    {
        std::cout << R"({"status":"SUCCESS","command":{"name":"usage","data":{"groups":[{"buckets":[
            {"id":"gemini-5h","remaining_fraction":0,"reset_time":null},
            {"id":"gemini-weekly","remaining_fraction":1,"disabled":true}
        ]}]}}})";
        return 0;
    }
    std::cout << R"({"status":"SUCCESS","usage":{"total_tokens":0},"command":{"name":"usage","data":{"groups":[
        {"buckets":[{"id":"3p-weekly","remaining_fraction":0},{"id":"3p-5h","remaining_fraction":0}]},
        {"buckets":[{"id":"gemini-4-argon-5h","remaining_fraction":0}]},
        {"buckets":[{"id":"gemini-weekly","remaining_fraction":0.63,"reset_time":"2099-09-03T01:02:03.123456789Z"},
                    {"id":"gemini-5h","remaining_fraction":0.25,"reset_time":"2099-09-03T01:02:03Z"}]}
    ]}}})";
    return 0;
}

std::wstring Refresh(ITMPlugin& plugin, bool live)
{
    plugin.OnPluginCommand(0, nullptr, nullptr);
    const auto deadline = GetTickCount64() + (live ? 65000 : 3000);
    do
    {
        std::wstring tooltip = plugin.GetTooltipInfo();
        if (tooltip.find(L"Refreshing...") == std::wstring::npos)
        {
            return tooltip;
        }
        Sleep(20);
    } while (GetTickCount64() < deadline);
    Check(false, "manual refresh did not finish");
    return plugin.GetTooltipInfo();
}

void TestPlugin(ITMPlugin& plugin, bool live)
{
    auto* five_hour = plugin.GetItem(0);
    auto* weekly = plugin.GetItem(1);
    Check(five_hour && weekly && !plugin.GetItem(-1) && !plugin.GetItem(2), "exactly two Gemini items");
    if (!five_hour || !weekly)
    {
        return;
    }
    Check(std::wstring(five_hour->GetItemId()) == L"AntigravityQuota5h", "five-hour item id");
    Check(std::wstring(weekly->GetItemId()) == L"AntigravityQuotaWeek", "weekly item id");
    Check(std::wstring(five_hour->GetItemLableText()) == L"AGY 5h:", "five-hour label");
    Check(std::wstring(weekly->GetItemLableText()) == L"AGY 7d:", "weekly label");
    Check(plugin.GetCommandCount() == 1 && plugin.GetCommandName(0), "manual refresh command");

    plugin.DataRequired();
    Check(std::wstring(five_hour->GetItemValueText()) == L" N/A", "periodic host callback leaves quota pending");
    const auto tooltip = Refresh(plugin, live);
    const std::wstring five_hour_value = five_hour->GetItemValueText();
    const std::wstring weekly_value = weekly->GetItemValueText();
    if (live)
    {
        Check(five_hour_value.find(L'%') != std::wstring::npos && weekly_value.find(L'%') != std::wstring::npos,
            "official CLI returns both Gemini windows");
        std::wcout << tooltip << L'\n';
        return;
    }
    Check(five_hour_value.rfind(L" 25% ", 0) == 0 && weekly_value.rfind(L" 63% ", 0) == 0,
        "remaining percentages, countdowns and leading spaces");
    Check(five_hour->GetResourceUsageGraphValue() == 0.75f && weekly->GetResourceUsageGraphValue() == 0.37f,
        "graph shows used quota");

    SetEnvironmentVariableW(L"TRAFFICMONITOR_AGY_FIXTURE", L"fail");
    Check(Refresh(plugin, false).find(L"unreadable quota report") != std::wstring::npos, "report parse failure is visible");
    Check(std::wstring(five_hour->GetItemValueText()).rfind(L" 25% ", 0) == 0, "failed refresh keeps prior values");

    SetEnvironmentVariableW(L"TRAFFICMONITOR_AGY_FIXTURE", L"partial");
    Refresh(plugin, false);
    Check(std::wstring(five_hour->GetItemValueText()) == L" 0%", "zero remains valid without a reset time");
    Check(std::wstring(weekly->GetItemValueText()) == L" N/A", "disabled window is unavailable");
}
}

int wmain(int argc, wchar_t* argv[])
{
    if (argc > 1)
    {
        return FakeUsage(argc, argv);
    }

    wchar_t executable[MAX_PATH]{};
    GetModuleFileNameW(nullptr, executable, _countof(executable));
    std::wstring dll(executable);
    dll.replace(dll.find_last_of(L'\\') + 1, std::wstring::npos, L"TrafficMonitorAntigravityQuota.dll");
    const bool live = GetEnvironmentVariableW(L"TRAFFICMONITOR_ANTIGRAVITY_QUOTA_RUN_LIVE_TEST", nullptr, 0) > 0;

    wchar_t temp_path[MAX_PATH]{}, fixture[MAX_PATH]{};
    std::wstring agy_directory, bin, agy;
    if (!live)
    {
        if (!GetTempPathW(_countof(temp_path), temp_path) || !GetTempFileNameW(temp_path, L"agy", 0, fixture)
            || !DeleteFileW(fixture) || !CreateDirectoryW(fixture, nullptr))
        {
            std::cerr << "Could not create the CLI fixture directory.\n";
            return 1;
        }
        agy_directory = std::wstring(fixture) + L"\\agy";
        bin = agy_directory + L"\\bin";
        agy = bin + L"\\agy.exe";
        Check(CreateDirectoryW(agy_directory.c_str(), nullptr) && CreateDirectoryW(bin.c_str(), nullptr)
            && CopyFileW(executable, agy.c_str(), TRUE), "fixture CLI should be available");
        SetEnvironmentVariableW(L"LOCALAPPDATA", fixture);
        SetEnvironmentVariableW(L"APPDATA", fixture);
        SetEnvironmentVariableW(L"TRAFFICMONITOR_AGY_FIXTURE", nullptr);
    }

    const auto module = LoadLibraryW(dll.c_str());
    Check(module != nullptr, "load Antigravity plugin DLL");
    if (module)
    {
        const auto entry = reinterpret_cast<ITMPlugin*(*)()>(GetProcAddress(module, "TMPluginGetInstance"));
        Check(entry != nullptr, "load the TrafficMonitor entry point");
        if (entry)
        {
            TestPlugin(*entry(), live);
        }
        FreeLibrary(module);
    }
    if (!live)
    {
        DeleteFileW(agy.c_str());
        RemoveDirectoryW(bin.c_str());
        RemoveDirectoryW(agy_directory.c_str());
        RemoveDirectoryW(fixture);
    }
    if (!failures)
    {
        std::cout << "Antigravity plugin smoke tests passed.\n";
    }
    return failures ? 1 : 0;
}
