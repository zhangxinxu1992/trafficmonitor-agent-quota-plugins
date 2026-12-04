# Implementation Notes

## Antigravity quota

`TrafficMonitorAntigravityQuota.dll` refreshes on the first host update and every five
minutes thereafter. It tries the quota summary from the desktop language server's
loopback HTTPS listener when the same-session desktop process provides compatible
connection arguments. If the desktop result is unavailable, the plugin runs
`%LOCALAPPDATA%\agy\bin\agy.exe usage --json`. An elevated TrafficMonitor launches
`agy` through the same user's ordinary Windows desktop session so the CLI can use its
saved sign-in. The tooltip shows the last successful source.
The local endpoint is internal, and Google recommends avoiding unattended CLI polling
for personal accounts. [Google's desktop-companion guidance](https://github.com/google-antigravity/antigravity-cli/issues/2053#issuecomment-7276575602)

The plugin reads the `gemini-5h` and `gemini-weekly` buckets from the quota summary.
A missing or disabled window displays `N/A`. The taskbar uses the returned remaining fraction and
reset timestamp. Options are stored in `%APPDATA%\TrafficMonitorAntigravityQuota\config.ini`.

These notes capture project-specific context from the initial implementation and tuning work so future Codex threads can continue without relying on chat history.

## References

TrafficMonitor plugin API:

- https://github.com/zhongyang219/TrafficMonitor/wiki/%E6%8F%92%E4%BB%B6%E5%BC%80%E5%8F%91%E6%8C%87%E5%8D%97

Codex quota query behavior:

- https://github.com/Finesssee/Win-CodexBar

The plugin follows the Win-CodexBar approach for locating Codex credentials and calling the ChatGPT usage endpoint.

## Data Source

Codex credential lookup:

- Use `%CODEX_HOME%\auth.json` when `CODEX_HOME` is set.
- Otherwise use `%USERPROFILE%\.codex\auth.json`.
- Prefer the `OPENAI_API_KEY` field when it is present in the Codex auth file.
- Otherwise use `tokens.access_token` from `auth.json`.
- Send `ChatGPT-Account-Id` when `tokens.account_id` is present.
- Use `HTTPS_PROXY` or `HTTP_PROXY` when configured; otherwise let WinHTTP use the Windows system proxy configuration.

Usage endpoint:

- `GET https://chatgpt.com/backend-api/wham/usage`

Fields used:

- `rate_limit.primary_window.used_percent`
- `rate_limit.primary_window.reset_at`
- `rate_limit.secondary_window.used_percent`
- `rate_limit.secondary_window.reset_at`
- `spend_control.individual_limit.used_percent`
- `spend_control.individual_limit.remaining_percent`
- `spend_control.individual_limit.limit`
- `spend_control.individual_limit.used`
- `spend_control.individual_limit.reset_at`
- `credits.balance`：顶层剩余 credit 点数，接受数值或数字字符串。
- `credits.unlimited`：无限额状态。

`CodexQuotaCredits` 是 Codex DLL 的第 4 个显示项，标签 `CX cr:`，沿用同一次
`wham/usage` 请求和后台刷新。任务栏向下取整显示完整点数，悬浮提示保留两位小数，
不受百分比和重置选项影响，也不提供资源占用图。未知余额显示 `N/A`，明确的零显示
`0`，无限额显示 `UNL`。仅返回 credit 的响应也可成功；不能把嵌套额度桶或限额重置
次数中的同名 `credits` 当作余额。此字段来自内部用量接口，其后续兼容性需随上游验证。

5 小时和 7 天窗口按 `limit_window_seconds` 归一化：`18000` 秒进入 5 小时槽位，
`604800` 秒进入 7 天槽位。不能把 JSON 字段位置当作稳定的窗口类型；服务端可能在
5 小时限制暂时不可用时，把唯一的 7 天窗口放到 `primary_window`，同时返回
`secondary_window: null`。只有在周期字段缺失时才使用原来的位置映射作为兼容回退。
月度工作区额度仍通过 `spend_control.individual_limit` 识别，不依赖固定月长。

Codex Business and Enterprise workspaces may return `rate_limit: null`. Their
monthly allocation is returned as `spend_control.individual_limit`, with
`source: workspace_spend_controls`. The response includes total, used, and
remaining allocation values, both percentages, and the next calendar-month
reset timestamp. The plugin exposes this as `CodexQuotaMonth` with label
`CX 1mo:`. It derives used percentage from `remaining_percent` or `used / limit`
when `used_percent` is absent.

The default displayed percentage is remaining percentage: `100 - used_percent`. The user can switch the display to the raw used percentage from the plugin options dialog.

Optional Codex display configuration is stored at:

- `%APPDATA%\TrafficMonitorCodexQuota\config.json`

Supported Codex display config keys:

- `quota_display`: `remaining` or `used`.
- `reset_display`: `countdown` or `time`.
- `show_reset_info`: `true` or `false`; when false, the taskbar value omits reset countdown/time.

Missing config uses `remaining` plus `countdown`, with reset info visible.

Codex items implement TrafficMonitor's resource usage graph hook. The returned
graph value is a normalized `0.0` to `1.0` value for used quota, regardless of
whether the visible text is configured to show remaining quota or used quota.
Items return `0.0` until a successful snapshot is available.

## TrafficMonitor GitHub Copilot Quota Plugin

The GitHub Copilot plugin is built as `TrafficMonitorGitHubCopilotQuota.dll`, separate from the Codex plugin. It exposes one TrafficMonitor item:

- `GitHubCopilotQuotaAI` with label `GC:`

The value text starts with one regular space, for example label `GC:` plus value ` 82% 1.2kcr 12d` displays as `GC: 82% 1.2kcr 12d`. Keep the visible spacing in the value because TrafficMonitor trims ordinary whitespace at plugin-label edges.

The plugin follows the Win-CodexBar Copilot provider approach and queries GitHub's Copilot internal user endpoint:

- `GET https://api.github.com/copilot_internal/user`

Token lookup:

- Prefer the plugin-managed GitHub OAuth token in Windows Credential Manager.
- Plaintext `github_token` config and token environment-variable overrides are not supported.

The preferred user setup path is the plugin options dialog:

1. User clicks `Sign in with GitHub`.
2. The plugin requests a GitHub device code from `POST https://github.com/login/device/code`.
3. The plugin displays the returned `user_code`, copies it to the clipboard, and opens the verification URL in the default browser.
4. If GitHub omits `verification_uri_complete`, the plugin appends `user_code` to `verification_uri` so the browser can prefill the device page when supported.
5. The plugin polls `POST https://github.com/login/oauth/access_token` until GitHub returns an OAuth token or the flow fails.
6. The plugin verifies the token with `GET /user` and `GET /copilot_internal/user`.
7. The plugin stores the token only after both verification requests succeed.

The options dialog reads the stored credential's `UserName` field and shows `Status: signed in as <login>.` in bold when that verified login is available. GitHub token environment-variable overrides are not supported.

Device flow details:

- OAuth client id: `Iv1.b507a08c87ecfe98`
- The OAuth app name shown by GitHub is bound to this `client_id`; local request text cannot rename it. The plugin's own windows, User-Agent, and credential target are TrafficMonitor-scoped.
- Scope: `read:user`
- Credential Manager target: `TrafficMonitorGitHubCopilotQuota:GitHubOAuth`
- Credential type: `CRED_TYPE_GENERIC`
- Credential persistence: `CRED_PERSIST_LOCAL_MACHINE`

Request headers intentionally mirror VS Code Copilot Chat:

- `Accept: application/json`
- `Authorization: token <token>`
- `Editor-Version: vscode/1.96.2`
- `Editor-Plugin-Version: copilot-chat/0.26.7`
- `User-Agent: GitHubCopilotChat/0.26.7`
- `X-Github-Api-Version: 2025-04-01`

Response fields used:

- `copilot_plan`
- `quota_reset_date`
- `quota_snapshots.*.entitlement`
- `quota_snapshots.*.remaining`
- `quota_snapshots.*.percent_remaining`
- fallback: `monthly_quotas` plus `limited_user_quotas`

The internal response provides quota totals, remaining values, remaining percentage, and reset date. GitHub billing API allowance fields such as `plan`, `total_credits`, and `billing_day` are not part of the active configuration.

Optional configuration is stored at:

- `%APPDATA%\TrafficMonitorGitHubCopilotQuota\config.json`

Currently useful optional config keys:

- `username`: displayed in the tooltip only; no `/user` request is needed for quota fetching.
- `quota_display`: `remaining` or `used`.
- `reset_display`: `countdown` or `time`.
- `show_reset_info`: `true` or `false`; when false, the taskbar value omits reset countdown/time.
- `show_remaining_credits`: `true` or `false`; the credit count is always remaining credits when shown.

The GitHub Copilot item also implements TrafficMonitor's resource usage graph
hook. Its graph value always represents used quota as
`100 - remaining_percent`, regardless of `quota_display`. It returns `0.0`
before the first successful snapshot.

TrafficMonitor may cache the Copilot plugin label in `C:\Apps\TrafficMonitor\config.ini`:

```ini
GitHubCopilotQuotaAI = GC:
```

Important: `config.ini` is GBK encoded on this machine. Use code page 936 when editing it from scripts. Rewriting it as UTF-8 can garble existing Chinese labels.

## TrafficMonitor Claude Quota Plugin

The Claude plugin is built as `TrafficMonitorClaudeQuota.dll` and exposes:

- `ClaudeQuota5h` with label `CL 5h:`
- `ClaudeQuotaWeek` with label `CL 7d:`
- `ClaudeQuotaMonth` with label `CL 1mo:`

The plugin uses Claude Code as its only authentication source. It reads
`%USERPROFILE%\.claude\.credentials.json`, selects OAuth tokens, expiry,
scopes, client ID, and `rateLimitTier` only from the `claudeAiOauth` object, and calls
`GET https://api.anthropic.com/api/oauth/usage` with
`anthropic-beta: oauth-2025-04-20`. The parser deliberately ignores same-named
fields inside `mcpOAuth`.

When the access token expires within five minutes, the plugin mirrors Claude
Code's refresh request to `POST https://platform.claude.com/v1/oauth/token`.
It persists rotated tokens and expiry with an atomic replacement after checking
that the credentials file has not changed concurrently. Only direct members of
`claudeAiOauth` are updated; `mcpOAuth` and unknown fields are preserved. An
HTTP 401 usage response causes at most one refresh and one usage retry.

Opening Options checks for readable Claude Code OAuth credentials first. When
they are missing, the plugin asks the user whether to start
`claude auth login`, launches it in a new console, waits for completion, and
opens display settings only after the new credentials pass parsing.

The current plugin does not accept or store claude.ai Web `sessionKey` values.
That provider is reserved as a future supplementary source only if Claude Code's
OAuth endpoint stops returning a required quota field.

Response fields used include:

- `five_hour.utilization` and `five_hour.resets_at`
- `seven_day.utilization` and `seven_day.resets_at`
- `extra_usage.monthly_limit`
- `used_credits`
- `is_enabled`

The Enterprise monthly percentage is `used_credits / monthly_limit`.
When the API omits a reset timestamp, the reset is the next UTC calendar-month
boundary, matching a GMT+8 settings-page reset at 08:00 on the first day.

Claude display settings live at
`%APPDATA%\TrafficMonitorClaudeQuota\config.json` and use the same
`quota_display`, `reset_display`, and `show_reset_info` keys as Codex.

## Display Decisions

The taskbar items are:

- `CodexQuota5h` with label `CX 5h:`
- `CodexQuotaWeek` with label `CX 7d:`
- `CodexQuotaMonth` with label `CX 1mo:`
- `CodexQuotaCredits`，标签为 `CX cr:`。
- `ClaudeQuota5h` with label `CL 5h:`
- `ClaudeQuotaWeek` with label `CL 7d:`
- `ClaudeQuotaMonth` with label `CL 1mo:`

Codex has no official short abbreviation in the referenced OpenAI docs. The labels use `CX` as this plugin's compact Codex prefix.

The value text starts with one regular space:

- label `CX 5h:` plus value ` 69% 42m` displays as `CX 5h: 69% 42m`
- label `CX 7d:` plus value ` 89% 6d 1h` displays as `CX 7d: 89% 6d 1h`
- label `CX 1mo:` plus value ` 97% 2w 4d` displays as `CX 1mo: 97% 2w 4d`
- label `CL 1mo:` plus value ` 92% 2w 4d` displays as `CL 1mo: 92% 2w 4d`

Do not move that space into the label. TrafficMonitor trims ordinary whitespace at the leading and trailing edges of plugin labels, so label strings such as `CX 5h: ` or ` CX 5h:` do not reliably show visible spacing.

`GetItemValueSampleText()` follows the current display options so TrafficMonitor does not reserve width for hidden fields. Codex countdown samples:

- ` 100% 4h 59m` for `CodexQuota5h`
- ` 100% 6d 23h` for `CodexQuotaWeek`
- ` 100% 4w 3d` for `CodexQuotaMonth`

Codex reset-time sample:

- ` 100% 12-31 23:59`

Codex hidden-reset sample:

- ` 100%`

Claude uses the same three sample widths as Codex for 5-hour, weekly, and
monthly items.

GitHub Copilot countdown samples:

- ` 100% 20.0kcr 31d 23h` when remaining credits are shown
- ` 100% 31d 23h` when remaining credits are hidden

GitHub Copilot reset-time samples:

- ` 100% 20.0kcr 12-31 23:59` when remaining credits are shown
- ` 100% 12-31 23:59` when remaining credits are hidden

GitHub Copilot hidden-reset samples:

- ` 100% 20.0kcr` when remaining credits are shown
- ` 100%` when remaining credits are hidden

## Reset Countdown

When reset info is visible, the value suffix is a compact reset countdown:

- minutes for the 5-hour window, for example `42m`
- hours and minutes when useful, for example `4h 30m`
- days and hours for the 7-day window, for example `6d 1h`
- weeks for exact or longer week values, for example `1w`

Keep this compact; TrafficMonitor taskbar space is limited.

When `reset_display` is set to `time`, the suffix is local time:

- same local day: `18:30`
- different local day: `06-23 18:30`

## Refresh Behavior

`ITMPlugin::DataRequired()` must not block TrafficMonitor on network I/O. It should start or reuse a background refresh.

Refresh cadence:

- 5 minutes after a successful fetch.
- 1 minute after an error.
- At least the server-provided `Retry-After` delay after HTTP 429.

The initial display value is ` ...`. Error display is ` ERR` unless a previous successful value can still be shown.

## TrafficMonitor Config Notes

A local test install commonly uses:

- `C:\Apps\TrafficMonitor`

Installed plugin path:

- `C:\Apps\TrafficMonitor\plugins\TrafficMonitorCodexQuota.dll`

TrafficMonitor may cache plugin label text in:

- `C:\Apps\TrafficMonitor\config.ini`

Important: `config.ini` is GBK encoded on this machine. Use code page 936 when editing it from scripts. Rewriting it as UTF-8 caused existing Chinese labels to become garbled.

Expected cached labels:

```ini
CodexQuota5h = CX 5h:
CodexQuotaWeek = CX 7d:
CodexQuotaMonth = CX 1mo:
CodexQuotaCredits = CX cr:
ClaudeQuota5h = CL 5h:
ClaudeQuotaWeek = CL 7d:
ClaudeQuotaMonth = CL 1mo:
```

The visible colon spacing is provided by the value text, not this cache.

## Build And Test Notes

`PluginSmokeTests.exe` loads the plugin DLL from the Release output directory:

- `build\x64\Release\TrafficMonitorCodexQuota.dll`

Always rebuild `TrafficMonitorCodexQuota.vcxproj` before running `PluginSmokeTests`, otherwise the smoke test may inspect an older DLL.

Normal verification sequence:

```powershell
$msbuild = 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe'
& $msbuild .\TrafficMonitorCodexQuota.vcxproj /p:Configuration=Release /p:Platform=x64 /m
& $msbuild .\CodexQuotaTests.vcxproj /p:Configuration=Release /p:Platform=x64 /m
& $msbuild .\PluginSmokeTests.vcxproj /p:Configuration=Release /p:Platform=x64 /m
.\build\x64\Release\CodexQuotaTests.exe
.\build\x64\Release\PluginSmokeTests.exe
$env:TRAFFICMONITOR_CODEX_QUOTA_RUN_LIVE_TEST = '1'
.\build\x64\Release\CodexQuotaTests.exe
.\build\x64\Release\PluginSmokeTests.exe
```

## Installation Notes

TrafficMonitor locks the installed DLL while it is running. Stop TrafficMonitor before copying a new DLL.

After copying:

1. Verify the installed DLL hash matches `build\x64\Release\TrafficMonitorCodexQuota.dll`.
2. Verify `config.ini` cached labels if labels changed.
3. Restart TrafficMonitor.

Starting TrafficMonitor from automation can trigger UAC. If the process does not appear after launch, check for a UAC confirmation prompt.
