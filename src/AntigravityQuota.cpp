#include "AntigravityQuota.h"

#include <Windows.h>
#include <roapi.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cwchar>
#include <memory>
#include <string_view>
#include <vector>

namespace
{
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;
using antigravityquota::QuotaSource;

long long ParseResetTime(const winrt::hstring& timestamp)
{
    const std::wstring_view text(timestamp);
    const auto end = text.size();
    if (end < 20 || text.back() != L'Z')
    {
        return 0;
    }
    if (end > 20 && (end < 22 || text[19] != L'.'
        || text.substr(20, end - 21).find_first_not_of(L"0123456789") != std::wstring_view::npos))
    {
        return 0;
    }

    SYSTEMTIME utc{};
    FILETIME file_time{};
    const std::wstring date_time(text.substr(0, 19));
    if (swscanf_s(date_time.c_str(), L"%4hu-%2hu-%2huT%2hu:%2hu:%2hu",
        &utc.wYear, &utc.wMonth, &utc.wDay, &utc.wHour, &utc.wMinute, &utc.wSecond) != 6
        || !SystemTimeToFileTime(&utc, &file_time))
    {
        return 0;
    }
    const ULARGE_INTEGER ticks{{file_time.dwLowDateTime, file_time.dwHighDateTime}};
    constexpr unsigned long long unix_epoch = 116444736000000000ULL;
    if (ticks.QuadPart <= unix_epoch)
    {
        return 0;
    }
    return static_cast<long long>((ticks.QuadPart - unix_epoch) / 10000000);
}

JsonObject GetQuotaPayload(const JsonObject& report, QuotaSource source)
{
    if (source == QuotaSource::Desktop)
    {
        if (const auto response = report.GetNamedObject(L"response", nullptr))
        {
            return response;
        }
        return report.GetNamedObject(L"summary", report);
    }
    const auto command = report.GetNamedObject(L"command", nullptr);
    if (report.GetNamedString(L"status", L"") == L"SUCCESS" && command && command.GetNamedString(L"name", L"") == L"usage")
    {
        return command.GetNamedObject(L"data", nullptr);
    }
    return nullptr;
}

double RemainingFraction(const JsonObject& bucket, QuotaSource source)
{
    if (source == QuotaSource::Cli)
    {
        return bucket.GetNamedNumber(L"remaining_fraction", -1);
    }
    const auto direct = bucket.GetNamedNumber(L"remainingFraction", -1);
    if (direct >= 0)
    {
        return direct;
    }
    if (const auto amount = bucket.GetNamedObject(L"remaining", nullptr))
    {
        if (amount.GetNamedString(L"case", L"") == L"remainingFraction")
        {
            return amount.GetNamedNumber(L"value", -1);
        }
        return amount.GetNamedNumber(L"remainingFraction", -1);
    }
    return -1;
}

std::optional<antigravityquota::GeminiWindows> ParseUsage(const JsonObject& payload, QuotaSource source)
{
    if (!payload)
    {
        return std::nullopt;
    }
    antigravityquota::GeminiWindows windows{};
    const auto groups = payload.GetNamedArray(L"groups");
    for (const auto& group : groups)
    {
        for (const auto& entry : group.GetObject().GetNamedArray(L"buckets"))
        {
            const auto bucket = entry.GetObject();
            auto id = bucket.GetNamedString(L"id", L"");
            if (source == QuotaSource::Desktop)
            {
                id = bucket.GetNamedString(L"bucketId", id);
            }
            if (id != L"gemini-5h" && id != L"gemini-weekly")
            {
                continue;
            }

            try
            {
                const auto remaining = RemainingFraction(bucket, source);
                if (remaining >= 0 && remaining <= 1 && !bucket.GetNamedBoolean(L"disabled", false))
                {
                    const size_t index = id == L"gemini-5h" ? 0 : 1;
                    const auto reset = bucket.GetNamedValue(source == QuotaSource::Desktop ? L"resetTime" : L"reset_time", nullptr);
                    windows[index] = {true, (1 - remaining) * 100, index == 0 ? 18000 : 604800,
                        reset && reset.ValueType() == JsonValueType::String ? ParseResetTime(reset.GetString()) : 0};
                }
            }
            catch (const winrt::hresult_error&)
            {
                // A malformed Gemini bucket must not replace the other window.
            }
        }
    }
    if (!windows[0].present && !windows[1].present)
    {
        return std::nullopt;
    }
    return windows;
}

std::vector<wchar_t> CliEnvironment()
{
    const std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> inherited(GetEnvironmentStringsW(), FreeEnvironmentStringsW);
    if (!inherited)
    {
        return {};
    }
    constexpr std::wstring_view updater_key = L"AGY_CLI_DISABLE_AUTO_UPDATE=";
    constexpr std::wstring_view browser_key = L"BROWSER=";
    std::vector<std::wstring_view> entries{L"AGY_CLI_DISABLE_AUTO_UPDATE=true", L"BROWSER=false"};
    for (const wchar_t* item = inherited.get(); *item;)
    {
        const std::wstring_view setting(item);
        if (_wcsnicmp(item, updater_key.data(), updater_key.size()) != 0
            && _wcsnicmp(item, browser_key.data(), browser_key.size()) != 0)
        {
            entries.push_back(setting);
        }
        item += setting.size() + 1;
    }
    std::sort(entries.begin(), entries.end(), [](const auto left, const auto right) {
        return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_LESS_THAN;
    });
    std::vector<wchar_t> environment;
    for (const auto entry : entries)
    {
        environment.insert(environment.end(), entry.begin(), entry.end());
        environment.push_back(L'\0');
    }
    environment.push_back(L'\0');
    return environment;
}

bool SameWindowsUser(HANDLE first, HANDLE second)
{
    alignas(TOKEN_USER) BYTE first_user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    alignas(TOKEN_USER) BYTE second_user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD size{};
    return GetTokenInformation(first, TokenUser, first_user, sizeof(first_user), &size)
        && GetTokenInformation(second, TokenUser, second_user, sizeof(second_user), &size)
        && EqualSid(reinterpret_cast<const TOKEN_USER*>(first_user)->User.Sid,
            reinterpret_cast<const TOKEN_USER*>(second_user)->User.Sid);
}

bool StartCli(const std::wstring& executable, const std::wstring& directory, HANDLE writer, HANDLE null_stream,
    PROCESS_INFORMATION& process, std::wstring& error)
{
    const auto launch_failed = [&error](const wchar_t* stage) {
        const auto code = GetLastError();
        error = std::wstring(stage) + L" (Windows error " + std::to_wstring(code) + L").";
        return false;
    };
    HANDLE current_token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &current_token))
    {
        return launch_failed(L"Could not check TrafficMonitor's process privileges");
    }
    const winrt::handle token{current_token};
    TOKEN_ELEVATION elevation{};
    DWORD length{};
    if (!GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &length))
    {
        return launch_failed(L"Could not read TrafficMonitor's process privileges");
    }
    auto environment = CliEnvironment();
    if (environment.empty())
    {
        return false;
    }
    winrt::handle shell;
    struct ShellHandles
    {
        HANDLE process{};
        HANDLE values[2]{};

        ~ShellHandles()
        {
            for (const auto handle : values)
            {
                if (handle)
                {
                    DuplicateHandle(process, handle, nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
                }
            }
        }
    } shell_handles;
    HANDLE child_handles[]{writer, null_stream};
    if (elevation.TokenIsElevated)
    {
        DWORD shell_pid{};
        GetWindowThreadProcessId(GetShellWindow(), &shell_pid);
        shell.attach(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_CREATE_PROCESS | PROCESS_DUP_HANDLE,
            FALSE, shell_pid));
        HANDLE shell_token{};
        if (!shell || !OpenProcessToken(shell.get(), TOKEN_QUERY, &shell_token))
        {
            return launch_failed(L"Could not access the Windows desktop session");
        }
        const winrt::handle interactive{shell_token};
        if (!GetTokenInformation(interactive.get(), TokenElevation, &elevation, sizeof(elevation), &length)
            || elevation.TokenIsElevated || !SameWindowsUser(token.get(), interactive.get()))
        {
            error = L"The ordinary Windows desktop sign-in could not be verified.";
            return false;
        }
        shell_handles.process = shell.get();
        for (size_t i = 0; i < _countof(child_handles); ++i)
        {
            if (!DuplicateHandle(GetCurrentProcess(), child_handles[i], shell.get(), &shell_handles.values[i],
                0, TRUE, DUPLICATE_SAME_ACCESS))
            {
                return launch_failed(L"Could not redirect agy's output from the Windows desktop session");
            }
            child_handles[i] = shell_handles.values[i];
        }
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = child_handles[1];
    startup.StartupInfo.hStdError = child_handles[1];
    startup.StartupInfo.hStdOutput = child_handles[0];
    SIZE_T attribute_size{};
    const DWORD attribute_count = shell ? 2 : 1;
    InitializeProcThreadAttributeList(nullptr, attribute_count, 0, &attribute_size);
    std::vector<std::byte> attributes(attribute_size);
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, attribute_count, 0, &attribute_size))
    {
        return launch_failed(L"Could not initialize Windows process attributes");
    }
    const auto attribute_list = std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)>(
        startup.lpAttributeList, DeleteProcThreadAttributeList);
    auto parent = shell.get();
    // Inherit the desktop shell's ordinary session and give the child only its redirected streams.
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
        child_handles, sizeof(child_handles), nullptr, nullptr)
        || (shell && !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
            &parent, sizeof(parent), nullptr, nullptr)))
    {
        return launch_failed(L"Could not set Windows process attributes");
    }

    std::wstring command_line = L"\"" + executable + L"\" usage --json";
    constexpr DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT;
    if (!CreateProcessW(executable.c_str(), command_line.data(), nullptr, nullptr, TRUE, flags,
        environment.data(), directory.c_str(), &startup.StartupInfo, &process))
    {
        return launch_failed(L"Could not start agy with ordinary user privileges");
    }
    return true;
}

bool ReadUsageProcess(const std::wstring& executable, const std::wstring& directory, std::string& output, std::wstring& error)
{
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read_handle{}, write_handle{};
    if (!CreatePipe(&read_handle, &write_handle, &inheritable, 0))
    {
        return false;
    }
    winrt::handle reader{read_handle};
    winrt::handle writer{write_handle};
    const HANDLE null_handle = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (null_handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    winrt::handle null_stream{null_handle};

    winrt::handle job{CreateJobObjectW(nullptr, nullptr)};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
    {
        return false;
    }

    PROCESS_INFORMATION process_info{};
    if (!StartCli(executable, directory, writer.get(), null_stream.get(), process_info, error))
    {
        return false;
    }
    winrt::handle process{process_info.hProcess};
    winrt::handle thread{process_info.hThread};
    writer.close();
    HANDLE child_token{};
    if (!OpenProcessToken(process.get(), TOKEN_QUERY, &child_token))
    {
        TerminateProcess(process.get(), 1);
        return false;
    }
    const winrt::handle token{child_token};
    TOKEN_ELEVATION elevation{};
    DWORD length{};
    if (!GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &length)
        || elevation.TokenIsElevated)
    {
        TerminateProcess(process.get(), 1);
        error = L"Could not verify that agy has ordinary user privileges.";
        return false;
    }
    if (!AssignProcessToJobObject(job.get(), process.get()))
    {
        TerminateProcess(process.get(), 1);
        return false;
    }
    if (ResumeThread(thread.get()) == static_cast<DWORD>(-1))
    {
        return false;
    }

    const auto deadline = GetTickCount64() + 60000;
    constexpr size_t max_output = 1024 * 1024;
    std::array<char, 4096> chunk{};
    while (GetTickCount64() < deadline)
    {
        DWORD available{};
        if (!PeekNamedPipe(reader.get(), nullptr, 0, nullptr, &available, nullptr)
            && GetLastError() != ERROR_BROKEN_PIPE)
        {
            return false;
        }
        if (available)
        {
            DWORD count{};
            if (!ReadFile(reader.get(), chunk.data(), (std::min)(available, static_cast<DWORD>(chunk.size())), &count, nullptr)
                || output.size() + count > max_output)
            {
                return false;
            }
            output.append(chunk.data(), count);
            continue;
        }
        const auto wait = WaitForSingleObject(process.get(), 20);
        if (wait == WAIT_OBJECT_0)
        {
            // Drain any bytes written between PeekNamedPipe and process exit.
            if (PeekNamedPipe(reader.get(), nullptr, 0, nullptr, &available, nullptr) && available)
            {
                continue;
            }
            DWORD exit_code{};
            if (GetExitCodeProcess(process.get(), &exit_code) && exit_code == 0)
            {
                return true;
            }
            error = L"Quota query failed. Check that 'agy usage --json' works with your Google sign-in.";
            return false;
        }
        if (wait != WAIT_TIMEOUT)
        {
            return false;
        }
    }
    error = L"Quota query timed out.";
    return false;
}
}

std::optional<antigravityquota::GeminiWindows> antigravityquota::ParseGeminiWindows(
    const std::string& json, QuotaSource source, std::wstring& error)
{
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED)))
    {
        error = L"Could not initialize the Windows JSON parser.";
        return std::nullopt;
    }
    struct Apartment
    {
        ~Apartment()
        {
            // Release the JSON activation factory before the refresh apartment exits.
            winrt::clear_factory_cache();
            RoUninitialize();
        }
    } apartment;
    try
    {
        JsonObject report{nullptr};
        if (!JsonObject::TryParse(winrt::to_hstring(json), report))
        {
            error = L"Antigravity returned an unreadable quota report.";
            return std::nullopt;
        }
        if (auto windows = ParseUsage(GetQuotaPayload(report, source), source))
        {
            error.clear();
            return windows;
        }
        error = L"No Gemini quota windows were available.";
    }
    catch (const winrt::hresult_error&)
    {
        error = L"Antigravity returned an unreadable quota report.";
    }
    return std::nullopt;
}

std::optional<antigravityquota::GeminiQuota> antigravityquota::FetchGeminiQuota(std::wstring& error)
{
    wchar_t directory[32768]{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", directory, _countof(directory));
    if (!length || length >= _countof(directory))
    {
        error = L"Windows local app data directory is unavailable.";
        return std::nullopt;
    }
    const std::wstring local_app_data(directory, length);
    if (const auto desktop = ReadDesktopQuotaJson(local_app_data))
    {
        if (const auto windows = ParseGeminiWindows(*desktop, QuotaSource::Desktop, error))
        {
            return GeminiQuota{*windows, QuotaSource::Desktop};
        }
    }

    const auto executable = local_app_data + L"\\agy\\bin\\agy.exe";
    if (GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        error = L"Desktop quota unavailable. Install the current Antigravity CLI in its default location and sign in with Google.";
        return std::nullopt;
    }
    error = L"Could not run the Antigravity CLI quota query.";
    std::string output;
    if (ReadUsageProcess(executable, local_app_data, output, error))
    {
        if (const auto windows = ParseGeminiWindows(output, QuotaSource::Cli, error))
        {
            return GeminiQuota{*windows, QuotaSource::Cli};
        }
    }
    return std::nullopt;
}
