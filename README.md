# TrafficMonitor Agent Quota Plugins

English | [简体中文](README.zh-CN.md)

TrafficMonitor x64 plugins for showing Codex, Claude, GitHub Copilot, and Antigravity Gemini quota in the
TrafficMonitor taskbar window.

This is an unofficial project. It is not affiliated with OpenAI, Anthropic, GitHub, Google, or the
TrafficMonitor project.

## Plugins

| Plugin DLL | Shows | Setup |
| --- | --- | --- |
| `TrafficMonitorCodexQuota.dll` | `CX 5h:`、`CX 7d:`、公司账户的 `CX 1mo:` 额度窗口，以及 `CX cr:` 剩余 credit 点数 | Sign in with the Codex CLI first. |
| `TrafficMonitorClaudeQuota.dll` | `CL 5h:`, `CL 7d:`, and Enterprise `CL 1mo:` Claude quota windows | Open the plugin options; if needed, the plugin starts `claude auth login` before showing settings. |
| `TrafficMonitorGitHubCopilotQuota.dll` | `GC:` GitHub Copilot quota | Open the plugin options and choose `Sign in with GitHub`. |
| `TrafficMonitorAntigravityQuota.dll` | `AGY 5h:` and `AGY 7d:` for Antigravity's Gemini model group | Open Antigravity. For CLI fallback, install the current Antigravity CLI in its default location and sign in with Google. |

The default display uses remaining quota and a compact reset countdown. Plugin
options can switch the percentage to used quota, hide reset information, or
show the reset suffix as local reset time instead of a countdown. The GitHub
Copilot plugin can also show or hide remaining credits. When TrafficMonitor's
resource usage graph is enabled, the plugins provide graph values for the used
quota percentage, so low remaining quota produces a mostly filled graph.

Example taskbar text:

```text
CX 5h: 69% 42m
CX 7d: 89% 6d 1h
CX 1mo: 97% 2w 4d
CX cr: 59438
CL 1mo: 92% 2w 4d
GC: 82% 1.2kcr 12d
AGY 5h: 69% 42m
AGY 7d: 89% 6d 1h
```

## Install

Download the latest release from
[GitHub Releases](https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/releases).

1. Download `trafficmonitor-agent-quota-plugins-v<version>.zip`.
2. Extract the ZIP file.
3. Copy the DLL files you want to use into the `plugins` directory beside
   `TrafficMonitor.exe`, for example:

   ```text
   TrafficMonitor
   |-- TrafficMonitor.exe
   `-- plugins
       |-- TrafficMonitorCodexQuota.dll
       |-- TrafficMonitorClaudeQuota.dll
       |-- TrafficMonitorGitHubCopilotQuota.dll
       `-- TrafficMonitorAntigravityQuota.dll
   ```

4. Restart TrafficMonitor.

TrafficMonitor's official plugin documentation gives the same installation
model: use a plugin DLL that matches the TrafficMonitor architecture, place it
in the `plugins` directory under the TrafficMonitor program directory, restart
TrafficMonitor, then check the plugin manager and enable the desired taskbar
display items. This project publishes x64 plugin DLLs.
See the official
[TrafficMonitor plugin features guide](https://github.com/zhongyang219/TrafficMonitor/wiki/%E6%8F%92%E4%BB%B6%E5%8A%9F%E8%83%BD)
or the [TrafficMonitor site](https://trafficmonitor.org/) for more details.

## Enable Display Items

After restarting TrafficMonitor:

1. Open TrafficMonitor's plugin manager and confirm the DLLs are loaded.
2. Open the taskbar window display settings.
3. Enable the items you want:
   - `CodexQuota5h`
   - `CodexQuotaWeek`
   - `CodexQuotaMonth`
   - `CodexQuotaCredits`
   - `ClaudeQuota5h`
   - `ClaudeQuotaWeek`
   - `ClaudeQuotaMonth`
   - `GitHubCopilotQuotaAI`
   - `AntigravityQuota5h`
   - `AntigravityQuotaWeek`

You can install any combination of the DLLs.

## Configure

For Codex quota, make sure Codex is already authenticated on the same Windows
user account. The plugin reads the local Codex auth file and refreshes quota in
the background. Personal plans normally provide the 5-hour and 7-day windows;
Business and Enterprise workspaces can instead provide a monthly spend-control
window, which is shown by `CodexQuotaMonth` as `CX 1mo:`.
When `HTTPS_PROXY` or `HTTP_PROXY` is set, the plugin uses that proxy for the
quota request; otherwise it uses the Windows system proxy configuration.

`CodexQuotaCredits` 是现有 Codex DLL 内可单独启用的显示项，共用用量请求与 5 分钟刷新。
`CX cr:` 始终表示剩余 credit 点数：任务栏向下取整，悬浮提示保留两位小数。
未知余额显示 `N/A`，明确的零余额显示 `0`，无限额显示 `UNL`；此项不显示进度条或重置时间。

For Claude quota, install Claude Code and authenticate with `claude auth login`.
The plugin reads the `claudeAiOauth` credentials from
`~/.claude/.credentials.json` and calls Claude Code's OAuth usage endpoint,
including its Enterprise `extra_usage` monthly spend-limit fields. When the
access token is expiring, the plugin uses Claude Code's saved refresh token and
atomically updates only the `claudeAiOauth` credentials. API rate limits honor
the server's `Retry-After` delay instead of retrying every minute. When the
plugin options are opened without a valid Claude Code login, the plugin offers
to start `claude auth login` in a new console and opens the display settings only
after authentication succeeds.

A claude.ai web `sessionKey` provider may be added later as a supplementary data
source if the OAuth usage endpoint stops exposing a required field. It is not
supported by the current plugin because Claude Code login already supplies the
5-hour, 7-day, and Enterprise monthly quota data without copying browser cookies.

For GitHub Copilot quota, open the TrafficMonitor plugin options dialog and use
`Sign in with GitHub`. The plugin stores the OAuth token in Windows Credential
Manager as a TrafficMonitor-scoped local credential.

The Antigravity plugin refreshes on the first TrafficMonitor update and every five minutes
thereafter. It tries the local Antigravity desktop quota service first. When that service
cannot supply Gemini quota, the plugin runs `agy usage --json` with the saved CLI sign-in.
Install the current [Antigravity CLI](https://antigravity.google/docs/getting-started) in its
default location to use the fallback. The tooltip shows the source and last successful update.

Each plugin's options dialog controls whether to show remaining quota or used
quota, whether reset information is shown at all, and whether visible reset
information is shown as a countdown or a local time.

## Release Package

Each release ZIP contains:

```text
TrafficMonitorCodexQuota.dll
TrafficMonitorClaudeQuota.dll
TrafficMonitorGitHubCopilotQuota.dll
TrafficMonitorAntigravityQuota.dll
README.md
README.zh-CN.md
LICENSE
THIRD_PARTY_NOTICES.md
```

Only the DLL files are required at runtime. The text files are included so the
downloaded package carries its license and usage notes.

## Development

Build, test, release, and implementation details are kept out of this README:

- [Development guide](docs/development.md)
- [Implementation notes](docs/implementation-notes.md)
- [Codex and Claude plugin design](docs/design.md)

## License

The plugin code is released under the MIT license. The copied TrafficMonitor
plugin interface header keeps its upstream copyright and license; see
`THIRD_PARTY_NOTICES.md`.
