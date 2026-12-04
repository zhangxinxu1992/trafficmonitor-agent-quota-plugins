#include "AntigravityQuota.h"

#include <winsock2.h>
#include <Windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <winternl.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace
{
using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

struct DesktopArguments
{
    std::wstring csrf_token;
    INTERNET_PORT https_port{};
};

DesktopArguments ReadDesktopArguments(HANDLE process)
{
    using QueryProcess = NTSTATUS(NTAPI*)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<QueryProcess>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!query)
    {
        return {};
    }
    // This process information class returns a UNICODE_STRING with its data in the caller's buffer.
    constexpr auto command_line_information = static_cast<PROCESSINFOCLASS>(60);
    ULONG required{};
    query(process, command_line_information, nullptr, 0, &required);
    if (required < sizeof(UNICODE_STRING) || required > 128 * 1024)
    {
        return {};
    }
    std::vector<std::byte> buffer(required);
    if (query(process, command_line_information, buffer.data(), required, &required) != 0)
    {
        return {};
    }
    const auto& command = *reinterpret_cast<const UNICODE_STRING*>(buffer.data());
    const auto start = reinterpret_cast<uintptr_t>(buffer.data());
    const auto text = reinterpret_cast<uintptr_t>(command.Buffer);
    if (text < start || text - start > buffer.size() || command.Length > buffer.size() - (text - start)
        || text % alignof(wchar_t) != 0 || command.Length % sizeof(wchar_t) != 0)
    {
        return {};
    }

    const std::wstring command_line(command.Buffer, command.Length / sizeof(wchar_t));
    int count{};
    const std::unique_ptr<wchar_t*, decltype(&LocalFree)> args(CommandLineToArgvW(command_line.c_str(), &count), LocalFree);
    if (!args)
    {
        return {};
    }
    DesktopArguments result;
    for (int i = 1; i < count; ++i)
    {
        std::wstring_view arg = args.get()[i];
        const auto equals = arg.find(L'=');
        const auto flag = arg.substr(0, equals);
        if (flag != L"--csrf_token" && flag != L"--https_server_port")
        {
            continue;
        }
        const auto value = equals != arg.npos ? arg.substr(equals + 1)
            : i + 1 < count ? std::wstring_view(args.get()[++i]) : std::wstring_view{};
        if (flag == L"--csrf_token" && !value.empty() && value.size() <= 512
            && value.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.~+/=") == arg.npos)
        {
            result.csrf_token = value;
        }
        if (flag == L"--https_server_port" && !value.empty() && value.size() <= 5
            && value.find_first_not_of(L"0123456789") == arg.npos)
        {
            const auto port = std::stoul(std::wstring(value));
            if (port <= 65535)
            {
                result.https_port = static_cast<INTERNET_PORT>(port);
            }
        }
    }
    return result;
}

std::vector<INTERNET_PORT> LoopbackListeners(DWORD pid)
{
    DWORD size{};
    if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != ERROR_INSUFFICIENT_BUFFER)
    {
        return {};
    }
    std::vector<std::byte> buffer(size);
    if (GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR)
    {
        return {};
    }
    const auto& table = *reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buffer.data());
    std::vector<INTERNET_PORT> ports;
    for (DWORD i = 0; i < table.dwNumEntries; ++i)
    {
        const auto& row = table.table[i];
        if (row.dwOwningPid == pid && ntohl(row.dwLocalAddr) == INADDR_LOOPBACK)
        {
            ports.push_back(ntohs(static_cast<u_short>(row.dwLocalPort)));
        }
    }
    return ports;
}

std::optional<std::string> RequestDesktopQuota(HINTERNET session, INTERNET_PORT port, const std::wstring& csrf_token)
{
    const HttpHandle connection(WinHttpConnect(session, L"127.0.0.1", port, 0), WinHttpCloseHandle);
    if (!connection)
    {
        return std::nullopt;
    }
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"POST",
        L"/exa.language_server_pb.LanguageServerService/RetrieveUserQuotaSummary", nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    if (!request)
    {
        return std::nullopt;
    }
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    // The verified desktop process's loopback HTTPS listener uses a private certificate.
    DWORD security = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))
        || !WinHttpSetOption(request.get(), WINHTTP_OPTION_SECURITY_FLAGS, &security, sizeof(security)))
    {
        return std::nullopt;
    }
    const std::wstring headers = L"Content-Type: application/json\r\nConnect-Protocol-Version: 1\r\nX-Codeium-Csrf-Token: "
        + csrf_token + L"\r\n";
    char body[] = "{}";
    if (!WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(-1), body, sizeof(body) - 1, sizeof(body) - 1, 0)
        || !WinHttpReceiveResponse(request.get(), nullptr))
    {
        return std::nullopt;
    }
    DWORD status{}, status_size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
        &status, &status_size, WINHTTP_NO_HEADER_INDEX) || status != HTTP_STATUS_OK)
    {
        return std::nullopt;
    }
    std::string response;
    std::array<char, 4096> chunk{};
    const auto deadline = GetTickCount64() + 4000;
    while (GetTickCount64() < deadline)
    {
        DWORD count{};
        if (!WinHttpReadData(request.get(), chunk.data(), static_cast<DWORD>(chunk.size()), &count)
            || response.size() + count > 1024 * 1024)
        {
            return std::nullopt;
        }
        if (!count)
        {
            return response;
        }
        response.append(chunk.data(), count);
    }
    return std::nullopt;
}
}

std::optional<std::string> antigravityquota::ReadDesktopQuotaJson(const std::wstring& local_app_data)
{
    const auto image = local_app_data + L"\\Programs\\Antigravity\\resources\\bin\\language_server.exe";
    const HANDLE snapshot_handle = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot_handle == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }
    const winrt::handle snapshot{snapshot_handle};
    DWORD our_session{};
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &our_session))
    {
        return std::nullopt;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.get(), &entry))
    {
        return std::nullopt;
    }
    do
    {
        DWORD session_id{};
        const auto pid = entry.th32ProcessID;
        if (_wcsicmp(entry.szExeFile, L"language_server.exe") != 0
            || !ProcessIdToSessionId(pid, &session_id) || session_id != our_session)
        {
            continue;
        }
        const winrt::handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)};
        wchar_t path[32768]{};
        DWORD length = _countof(path);
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, path, &length) || _wcsicmp(path, image.c_str()) != 0)
        {
            continue;
        }
        const auto args = ReadDesktopArguments(process.get());
        if (args.csrf_token.empty())
        {
            continue;
        }
        auto ports = LoopbackListeners(pid);
        if (const auto port = std::find(ports.begin(), ports.end(), args.https_port); port != ports.end())
        {
            std::iter_swap(ports.begin(), port);
        }
        const HttpHandle session(WinHttpOpen(L"TrafficMonitor Antigravity Quota", WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle);
        if (!session || !WinHttpSetTimeouts(session.get(), 1000, 1000, 1000, 2000))
        {
            return std::nullopt;
        }
        for (size_t index = 0; index < ports.size() && index < 4; ++index)
        {
            if (WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT)
            {
                break;
            }
            if (auto response = RequestDesktopQuota(session.get(), ports[index], args.csrf_token))
            {
                return response;
            }
        }
    } while (Process32NextW(snapshot.get(), &entry));
    return std::nullopt;
}
