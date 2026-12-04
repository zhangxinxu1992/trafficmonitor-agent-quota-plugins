# Changelog

## v1.11

### 新增

- Windows x64 发布包新增 `TrafficMonitorAntigravityQuota.dll`。任务栏可分别启用 `AGY 5h:` 和 `AGY 7d:`，查看 Antigravity 的 Gemini 剩余额度和重置倒计时。
- 启动后自动查询，此后每 5 分钟刷新。优先读取兼容的 Antigravity 桌面服务，读不到 Gemini 额度时，使用已登录的官方 Antigravity CLI 查询。悬浮提示显示数据来源和上次成功更新时间。

### 使用

- 把 DLL 复制到 TrafficMonitor 的 `plugins` 目录，重启 TrafficMonitor，再在任务栏显示设置中启用 Antigravity 的两个显示项。
- 如需 CLI 回退，将 Antigravity CLI 安装到默认位置并登录 Google 账号。TrafficMonitor 以管理员身份运行时，插件也能使用同一用户的普通桌面会话启动 `agy`。[CLI 安装文档](https://antigravity.google/docs/getting-started)

[完整变更记录](https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.10...v1.11)

## v1.10

### 新增

- Codex DLL 新增 `CodexQuotaCredits` 显示项，以 `CX cr:` 展示账号剩余 credit 点数，共用现有用量请求和刷新机制。
- 任务栏显示向下取整的完整点数，悬浮提示保留两位小数；支持零余额、未知余额和无限额状态。

### 使用

- 更新 `TrafficMonitorCodexQuota.dll` 并重启 TrafficMonitor 后，在任务栏显示设置中勾选 `CodexQuotaCredits`。
- credit 始终表示剩余点数，不受已用百分比和重置选项影响；余额没有可用总额或重置时间，因此不显示资源占用图和重置倒计时。

### 验证

- 新增数字字符串、小数、零余额、无限额、无效余额和嵌套同名字段的解析回归测试，以及插件显示项和示例宽度的冒烟测试。
- 通过三款插件的 Release x64 构建、单元测试和插件冒烟测试，以及 Codex credit 余额的本机实时验证。
- 本机缺少 Claude 登录凭据，未完成 Claude 实时验证。

**完整变更记录**：https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.9...v1.10

## v1.9

### 修复

- Claude Code OAuth access token 即将过期时，插件现在会使用已保存的 refresh token 主动续期；用量请求返回 HTTP 401 时最多刷新并重试一次。
- 刷新后的 token 和过期时间会原子写回 `claudeAiOauth`，并在凭据文件发生并发变化时拒绝覆盖，不会改动 `mcpOAuth` 等无关对象。
- Claude 用量接口返回 HTTP 429 时，下一次刷新会遵守服务端 `Retry-After`，不再固定每分钟重试。

### 验证

- 新增 OAuth 主动刷新、401 刷新重试、429 退避、凭据并发修改及写入失败等 fake transport 回归测试。
- 通过 Claude Release x64 构建、单元测试、插件冒烟测试，以及过期 OAuth token 刷新与用量获取的本机实时验证。

**完整变更记录**：https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.8...v1.9

## v1.8

### 新增

- 新增 `TrafficMonitorClaudeQuota.dll`，提供 `CL 5h:`、`CL 7d:` 和 `CL 1mo:` 三个 Claude 额度显示项。
- 支持读取 Claude Code OAuth usage endpoint 返回的 5 小时、7 天和 Enterprise `extra_usage` 月度 spend limit。
- Claude Options 在未登录时先引导并执行 `claude auth login`，成功后才进入显示设置。

### 变更

- Release ZIP 和 GitHub Actions 发布流程加入 Claude 插件及测试项目。

### 修复

- 修复 Claude Options 窗口在高 DPI 显示器上仍使用固定像素布局，导致文字、输入框和按钮被裁切的问题。
- 修复 `.credentials.json` 中 `mcpOAuth` 位于 `claudeAiOauth` 前面时，插件误读空 MCP `accessToken` 并显示 `ERR` 的问题。

### 验证

- 新增 Claude Options 窗口 DPI 缩放、控件边界和字体大小的插件冒烟回归测试。
- 新增 MCP OAuth token 排在 Claude OAuth token 前面的认证解析回归测试。
- 新增 Claude Release x64 单元测试、插件冒烟测试和可选实时测试。

**完整变更记录**：https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.7...v1.8

## v1.7

### 修复

- 修复 ChatGPT 临时取消 5 小时额度限制时，唯一的 7 天窗口被错误显示为 `CX 5h:`、而 `CX 7d:` 显示 `N/A` 的问题。
- Codex 5 小时和 7 天窗口现在根据 `limit_window_seconds` 归类；周期字段缺失时仍兼容原有的 primary/secondary 位置映射。
- 月度工作区额度继续通过 `spend_control.individual_limit` 识别，不依赖不存在的固定月度周期秒数。

### 验证

- 新增仅有 7 天 primary 窗口、窗口位置互换和周期字段缺失的回归测试，加强实时测试对窗口周期的断言，并让实时插件冒烟等待范围覆盖 WinHTTP 网络超时。

**完整变更记录**：https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.6...v1.7

## v1.6

### 新增

- 新增 `CX 1mo:` TrafficMonitor 显示项，用于展示 Codex Business 和 Enterprise 账户返回的工作区月度支出控制额度。
- 补充解析器、插件冒烟测试和实时测试覆盖，支持用量响应中不包含 5 小时或 7 天限额窗口的账户。

### 变更

- 成功刷新后，不可用的 Codex 额度项现在显示 `N/A`，不再持续显示加载占位符。
- Codex 额度请求现在支持 `HTTPS_PROXY` 和 `HTTP_PROXY`，并在未设置环境变量时回退到 Windows 自动代理配置。

**完整变更记录**：https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.5...v1.6

## v1.5

### Fixed

- Increased the GitHub Copilot countdown sample width so day-plus-hour reset text, such as `7d 19h`, is no longer clipped in the TrafficMonitor taskbar window.
- Added smoke-test coverage for Codex and GitHub Copilot sample-width behavior across countdown, reset-time, and hidden-reset display modes.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.4...v1.5

## v1.4

### Fixed

- TrafficMonitor resource usage graph values now always represent used quota for both Codex and GitHub Copilot, so low remaining quota appears as a mostly filled graph.
- Updated the English and Chinese documentation to describe the used-quota graph behavior.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.3...v1.4

## v1.3

### Added

- Added TrafficMonitor resource usage graph support for the Codex 5-hour item, Codex 7-day item, and GitHub Copilot item.
- Graph values are clamped to TrafficMonitor's `0.0` to `1.0` range and stay empty before the first successful quota snapshot.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.2...v1.3

## v1.2

### Added

- Added options for both plugins to hide reset countdown/reset time text while keeping quota percentage visible.
- Added `show_reset_info` config persistence for Codex and GitHub Copilot display settings.
- Added Simplified Chinese README content and included it in the release package.

### Changed

- Refreshed the public README and development docs for install, configuration, release package, and testing details.
- Updated TrafficMonitor sample-width behavior so hidden reset and hidden credit fields no longer reserve extra taskbar width.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.1...v1.2

## v1.1

### Changed

- Bumped the shared plugin version metadata to `1.1` for the tagged release.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/compare/v1.0...v1.1

## v1.0

### Added

- Initial public release of the TrafficMonitor agent quota plugins package.
- Added `TrafficMonitorCodexQuota.dll` with `CX 5h:` and `CX 7d:` taskbar items for Codex quota windows.
- Added `TrafficMonitorGitHubCopilotQuota.dll` with the `GC:` taskbar item for GitHub Copilot quota.
- Added display options for remaining/used percentage and reset countdown/local reset time.
- Added GitHub Copilot device sign-in, Windows Credential Manager token storage, and Copilot quota fetching.
- Added release automation that builds Release x64 DLLs, runs non-live tests, and uploads the ZIP package.

**Full Changelog**: https://github.com/zhangxinxu1992/trafficmonitor-agent-quota-plugins/commits/v1.0
