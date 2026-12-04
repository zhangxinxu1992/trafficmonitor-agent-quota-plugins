#include "AntigravityQuota.h"
#include "AntigravityQuotaResource.h"
#include "PluginInterface.h"
#include "PluginVersion.h"

#include <Windows.h>
#include <ctime>
#include <exception>
#include <mutex>
#include <utility>

namespace
{
constexpr unsigned int show_used = 1;
constexpr unsigned int show_local_time = 2;
constexpr unsigned int hide_reset = 4;
constexpr wchar_t plugin_name[] = L"TrafficMonitor Antigravity Quota";
constexpr wchar_t refresh_label[] = L"Refresh Gemini quota";
int module_anchor;

std::wstring ConfigDirectory()
{
    wchar_t appdata[32768]{};
    const auto length = GetEnvironmentVariableW(L"APPDATA", appdata, _countof(appdata));
    if (!length || length >= _countof(appdata))
    {
        return {};
    }
    return std::wstring(appdata, length) + L"\\TrafficMonitorAntigravityQuota";
}

unsigned int LoadDisplayOptions()
{
    const auto directory = ConfigDirectory();
    if (directory.empty())
    {
        return 0;
    }
    return GetPrivateProfileIntW(L"Display", L"Options", 0, (directory + L"\\config.ini").c_str())
        & (show_used | show_local_time | hide_reset);
}

bool SaveDisplayOptions(unsigned int options)
{
    const auto directory = ConfigDirectory();
    return !directory.empty()
        && (CreateDirectoryW(directory.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)
        && WritePrivateProfileStringW(L"Display", L"Options", std::to_wstring(options).c_str(),
            (directory + L"\\config.ini").c_str());
}

codexquota::DisplayOptions DisplayOptions(unsigned int options)
{
    return {
        options & show_used ? codexquota::QuotaDisplayMode::Used : codexquota::QuotaDisplayMode::Remaining,
        options & show_local_time ? codexquota::ResetDisplayMode::Time : codexquota::ResetDisplayMode::Countdown,
        (options & hide_reset) == 0,
    };
}

INT_PTR CALLBACK OptionsDialog(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_INITDIALOG)
    {
        const auto options = static_cast<unsigned int>(lparam);
        CheckDlgButton(window, IDC_AGY_USED, options & show_used ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(window, IDC_AGY_SHOW_RESET, options & hide_reset ? BST_UNCHECKED : BST_CHECKED);
        CheckDlgButton(window, IDC_AGY_LOCAL_RESET, options & show_local_time ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(window, IDC_AGY_LOCAL_RESET), (options & hide_reset) == 0);
        return TRUE;
    }
    if (message != WM_COMMAND)
    {
        return FALSE;
    }
    switch (LOWORD(wparam))
    {
    case IDC_AGY_SHOW_RESET:
        EnableWindow(GetDlgItem(window, IDC_AGY_LOCAL_RESET), IsDlgButtonChecked(window, IDC_AGY_SHOW_RESET) == BST_CHECKED);
        return TRUE;
    case IDOK:
    {
        unsigned int options{};
        if (IsDlgButtonChecked(window, IDC_AGY_USED) == BST_CHECKED)
        {
            options |= show_used;
        }
        if (IsDlgButtonChecked(window, IDC_AGY_LOCAL_RESET) == BST_CHECKED)
        {
            options |= show_local_time;
        }
        if (IsDlgButtonChecked(window, IDC_AGY_SHOW_RESET) != BST_CHECKED)
        {
            options |= hide_reset;
        }
        EndDialog(window, options);
        return TRUE;
    }
    case IDC_AGY_REFRESH:
    case IDCANCEL:
        EndDialog(window, LOWORD(wparam) == IDC_AGY_REFRESH ? IDC_AGY_REFRESH : -1);
        return TRUE;
    default:
        return FALSE;
    }
}

class AntigravityQuotaItem final : public IPluginItem
{
public:
    explicit AntigravityQuotaItem(size_t index) : m_index(index) {}

    const wchar_t* GetItemName() const override { return m_index == 0 ? L"Antigravity Gemini 5h" : L"Antigravity Gemini Week"; }
    const wchar_t* GetItemId() const override { return m_index == 0 ? L"AntigravityQuota5h" : L"AntigravityQuotaWeek"; }
    const wchar_t* GetItemLableText() const override { return m_index == 0 ? L"AGY 5h:" : L"AGY 7d:"; }
    const wchar_t* GetItemValueText() const override;
    const wchar_t* GetItemValueSampleText() const override;
    int IsDrawResourceUsageGraph() const override { return 1; }
    float GetResourceUsageGraphValue() const override;

private:
    size_t m_index;
    mutable std::wstring m_value;
};

class AntigravityQuotaPlugin final : public ITMPlugin
{
public:
    static AntigravityQuotaPlugin& Instance()
    {
        static AntigravityQuotaPlugin instance;
        return instance;
    }

    IPluginItem* GetItem(int index) override
    {
        return index >= 0 && index < 2 ? &m_items[index] : nullptr;
    }

    // Google recommends refreshing the live quota only on explicit user action.
    void DataRequired() override {}

    int GetCommandCount() override { return 1; }
    const wchar_t* GetCommandName(int index) override { return index == 0 ? refresh_label : nullptr; }
    void OnPluginCommand(int index, void*, void*) override
    {
        if (index == 0)
        {
            Refresh();
        }
    }

    const wchar_t* GetInfo(PluginInfoIndex index) override
    {
        switch (index)
        {
        case TMI_NAME: return plugin_name;
        case TMI_DESCRIPTION: return L"Displays the Antigravity Gemini 5-hour and weekly quota.";
        case TMI_AUTHOR: return L"zhangxinxu";
        case TMI_COPYRIGHT: return L"MIT";
        case TMI_VERSION: return kTrafficMonitorQuotaPluginVersion;
        case TMI_URL: return L"https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins";
        default: return L"";
        }
    }

    OptionReturn ShowOptionsDialog(void* parent) override
    {
        const unsigned int previous_options = Options();
        HMODULE module{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&module_anchor), &module))
        {
            return OR_OPTION_UNCHANGED;
        }
        const auto window = static_cast<HWND>(parent);
        const auto choice = DialogBoxParamW(module, MAKEINTRESOURCEW(IDD_AGY_OPTIONS), window, OptionsDialog, previous_options);
        if (choice == IDC_AGY_REFRESH)
        {
            Refresh();
            return OR_OPTION_UNCHANGED;
        }
        if (choice < 0 || choice == previous_options)
        {
            return OR_OPTION_UNCHANGED;
        }
        const auto options = static_cast<unsigned int>(choice);
        if (!SaveDisplayOptions(options))
        {
            MessageBoxW(window, L"Could not save the display settings.", plugin_name, MB_OK | MB_ICONERROR);
            return OR_OPTION_UNCHANGED;
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        m_options = options;
        return OR_OPTION_CHANGED;
    }

    const wchar_t* GetTooltipInfo() override
    {
        const auto now = std::time(nullptr);
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tooltip = L"Antigravity Gemini quota";
        if (m_updated)
        {
            m_tooltip += L"\n5h: " + WindowText(0, now) + L"\n7d: " + WindowText(1, now);
            m_tooltip += L"\nUpdated " + codexquota::FormatResetTime(m_updated, now);
        }
        if (m_refreshing)
        {
            m_tooltip += L"\nRefreshing...";
        }
        else if (!m_error.empty())
        {
            m_tooltip += L"\n" + m_error;
        }
        else if (!m_updated || (m_windows[0].reset_at > 0 && m_windows[0].reset_at <= now)
            || (m_windows[1].reset_at > 0 && m_windows[1].reset_at <= now))
        {
            m_tooltip += L"\nChoose Refresh Gemini quota to update.";
        }
        return m_tooltip.c_str();
    }

    std::wstring Value(size_t index)
    {
        const auto now = std::time(nullptr);
        std::lock_guard<std::mutex> lock(m_mutex);
        return L" " + WindowText(index, now);
    }

    float Graph(size_t index)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_windows[index].present ? codexquota::FormatResourceGraphValue(m_windows[index].used_percent, {}) : 0;
    }

    unsigned int Options()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_options;
    }

private:
    static DWORD WINAPI FetchOnThread(void* module)
    {
        Instance().Fetch();
        FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
    }

    void Refresh()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_refreshing)
        {
            return;
        }
        // Hold the DLL loaded until the refresh thread finishes.
        HMODULE module{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&module_anchor), &module))
        {
            const auto thread = CreateThread(nullptr, 0, FetchOnThread, module, 0, nullptr);
            if (thread)
            {
                m_refreshing = true;
                CloseHandle(thread);
                return;
            }
            FreeLibrary(module);
        }
        m_error = L"Could not start the quota refresh.";
    }

    void Fetch()
    {
        std::wstring error;
        std::optional<antigravityquota::GeminiWindows> windows;
        try
        {
            windows = antigravityquota::FetchGeminiWindows(error);
        }
        catch (const std::exception&)
        {
            error = L"Could not finish the quota query.";
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        if (windows)
        {
            m_windows = *windows;
            m_updated = std::time(nullptr);
        }
        m_error = std::move(error);
        m_refreshing = false;
    }

    std::wstring WindowText(size_t index, std::time_t now) const
    {
        const auto& window = m_windows[index];
        if (!window.present)
        {
            return m_refreshing && !m_updated ? L"..." : L"N/A";
        }
        return codexquota::FormatWindowText(window.used_percent, window.reset_at > now ? window.reset_at : 0,
            now, DisplayOptions(m_options));
    }

    AntigravityQuotaItem m_items[2]{AntigravityQuotaItem(0), AntigravityQuotaItem(1)};
    std::mutex m_mutex;
    antigravityquota::GeminiWindows m_windows{};
    unsigned int m_options{LoadDisplayOptions()};
    std::time_t m_updated{};
    bool m_refreshing{};
    std::wstring m_error;
    std::wstring m_tooltip;
};

const wchar_t* AntigravityQuotaItem::GetItemValueText() const
{
    m_value = AntigravityQuotaPlugin::Instance().Value(m_index);
    return m_value.c_str();
}

const wchar_t* AntigravityQuotaItem::GetItemValueSampleText() const
{
    const auto options = AntigravityQuotaPlugin::Instance().Options();
    if (options & hide_reset)
    {
        return L" 100%";
    }
    if (options & show_local_time)
    {
        return L" 100% 12-31 23:59";
    }
    return m_index == 0 ? L" 100% 4h 59m" : L" 100% 6d 23h";
}

float AntigravityQuotaItem::GetResourceUsageGraphValue() const
{
    return AntigravityQuotaPlugin::Instance().Graph(m_index);
}
}

extern "C" __declspec(dllexport) ITMPlugin* TMPluginGetInstance()
{
    return &AntigravityQuotaPlugin::Instance();
}
