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

std::optional<antigravityquota::GeminiWindows> ParseUsage(const JsonObject& report)
{
    const auto command = report.GetNamedObject(L"command");
    if (report.GetNamedString(L"status") != L"SUCCESS" || command.GetNamedString(L"name") != L"usage")
    {
        return std::nullopt;
    }

    antigravityquota::GeminiWindows windows{};
    const auto groups = command.GetNamedObject(L"data").GetNamedArray(L"groups");
    for (const auto& group : groups)
    {
        for (const auto& entry : group.GetObject().GetNamedArray(L"buckets"))
        {
            const auto bucket = entry.GetObject();
            const auto id = bucket.GetNamedString(L"id", L"");
            if (id != L"gemini-5h" && id != L"gemini-weekly")
            {
                continue;
            }

            try
            {
                const auto remaining = bucket.GetNamedNumber(L"remaining_fraction", -1);
                if (remaining >= 0 && remaining <= 1 && !bucket.GetNamedBoolean(L"disabled", false))
                {
                    const size_t index = id == L"gemini-5h" ? 0 : 1;
                    const auto reset = bucket.GetNamedValue(L"reset_time", nullptr);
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

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = null_stream.get();
    startup.StartupInfo.hStdError = null_stream.get();
    startup.StartupInfo.hStdOutput = writer.get();
    HANDLE child_handles[]{writer.get(), null_stream.get()};
    SIZE_T attribute_size{};
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
    std::vector<std::byte> attributes(attribute_size);
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attribute_size))
    {
        return false;
    }
    const auto attribute_list = std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)>(
        startup.lpAttributeList, DeleteProcThreadAttributeList);
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
        child_handles, sizeof(child_handles), nullptr, nullptr))
    {
        return false;
    }

    winrt::handle job{CreateJobObjectW(nullptr, nullptr)};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
    {
        return false;
    }

    std::wstring command_line = L"\"" + executable + L"\" usage --json";
    PROCESS_INFORMATION process_info{};
    if (!CreateProcessW(executable.c_str(), command_line.data(), nullptr, nullptr, TRUE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, directory.c_str(),
        &startup.StartupInfo, &process_info))
    {
        return false;
    }
    winrt::handle process{process_info.hProcess};
    winrt::handle thread{process_info.hThread};
    writer.close();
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

std::optional<antigravityquota::GeminiWindows> antigravityquota::FetchGeminiWindows(std::wstring& error)
{
    wchar_t directory[32768]{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", directory, _countof(directory));
    if (!length || length >= _countof(directory))
    {
        error = L"Windows local app data directory is unavailable.";
        return std::nullopt;
    }
    const std::wstring executable = std::wstring(directory, length) + L"\\agy\\bin\\agy.exe";
    if (GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        error = L"Install the current Antigravity CLI in its default location and sign in with Google.";
        return std::nullopt;
    }

    error = L"Could not run the Antigravity CLI quota query.";
    std::string output;
    if (!ReadUsageProcess(executable, directory, output, error))
    {
        return std::nullopt;
    }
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
        if (!JsonObject::TryParse(winrt::to_hstring(output), report))
        {
            error = L"The Antigravity CLI returned an unreadable quota report.";
            return std::nullopt;
        }
        if (auto windows = ParseUsage(report))
        {
            error.clear();
            return windows;
        }
        error = L"No Gemini quota windows were available.";
    }
    catch (const winrt::hresult_error&)
    {
        error = L"The Antigravity CLI returned an unreadable quota report.";
    }
    return std::nullopt;
}
