# HyperTask privacy policy

[中文说明](#中文说明) · HyperTask 1.6.0 · 2027-01-01

HyperTask monitors your PC locally. It does not send monitoring results, usage analytics, or crash reports to the maintainer. **Automatic updates are on by default** and can contact GitHub on first launch.

## Network requests

- **Updates.** HyperTask requests the latest release from `api.github.com` over HTTPS on startup or when you enable automatic updates. It skips automatic checks when an update is staged or a check succeeded within the last six hours. **Check now** can also download an update. GitHub and its download hosts can see your IP address, request time, HyperTask version in the user agent, and requested files. The executable filename identifies the build architecture. The updater does not attach your process list or hardware readings. See the [GitHub Privacy Statement](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement).
- **Search online.** If you choose this command for a process, HyperTask opens your default browser with a Bing query containing `windows process` and the process name. The name may identify private software. Your browser and Bing handle that request under their own settings and policies. See the [Microsoft Privacy Statement](https://www.microsoft.com/en-us/privacy/privacystatement).

To stop future automatic checks, turn off **Settings → General → Automatic updates**. This does not cancel a check in progress or discard a downloaded update. After SHA-256 verification, HyperTask attempts to apply a staged update on startup. A protected folder may require administrator approval.

## Local data and controls

- The app reads process and user names, file paths, running services, startup items, and hardware and resource usage from Windows. Copy commands place the selected process ID or hardware summary on the Windows clipboard.
- The optional `HyperTaskTelemetry` Windows service uses local Windows event tracing. It shares process IDs and network and disk rates in memory readable by authenticated users on this PC. It does not upload these readings. To remove the service or the `HyperTaskAdmin` scheduled task, select **Standard startup** under **Startup and monitoring**. Enabling **Set as default Task Manager** also creates an on-demand scheduled task (`HyperTaskNativeTaskMgr`) that runs `%ProgramFiles%\HyperTask\HyperTask.exe --native-taskmgr` solely to launch `System32\Taskmgr.exe` without repeated UAC prompts; turning off **Set as default Task Manager** removes it.
- Preferences and the time of the last successful update check are stored under `HKEY_CURRENT_USER\Software\HyperTask`. Updates and their version and checksum files are staged under `%LOCALAPPDATA%\HyperTask\update`, or in the temporary directory under `HyperTask\update` if local app data is unavailable.
- Before removing the executable, [undo any system integration](README.md#removing-hypertask). Preferences and cached files can remain after you delete the executable.

## 中文说明

适用于 HyperTask 1.6.0，更新于 2027-01-01。

HyperTask 在本机监控系统，不向维护者发送监控结果、使用统计或崩溃报告。**自动更新默认开启**，首次启动时就可能连接 GitHub。

### 联网行为

- **更新。** 启动程序或开启自动更新后，HyperTask 会通过 HTTPS 向 `api.github.com` 查询最新版本。已有待安装更新或过去 6 小时内成功检查过时，程序会跳过自动检查。手动选择 **立即检查** 也可能下载更新。GitHub 及其下载服务器可以看到 IP 地址、请求时间、用户代理中的 HyperTask 版本和请求的文件名。文件名包含目标架构。更新请求不附带进程列表或硬件读数。详见 [GitHub 隐私声明](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement)。
- **联机搜索。** 选择此命令后，HyperTask 会在默认浏览器中打开 Bing，搜索词包含 `windows process` 和所选进程名。进程名可能透露内部软件名称。浏览器和 Bing 按各自的设置和政策处理请求。详见 [Microsoft 隐私声明](https://www.microsoft.com/en-us/privacy/privacystatement)。

在 **设置 → 常规 → 自动更新** 中关闭开关，可停止后续自动检查。关闭开关不会取消正在进行的检查，也不会清除已下载的更新。通过 SHA-256 校验后，程序会在启动时尝试安装更新。写入受保护目录可能需要管理员批准。

### 本机数据和管理方式

- HyperTask 从 Windows 读取进程名、用户名、文件路径、服务、启动项、硬件信息和资源使用情况。使用复制命令时，程序会将所选进程的 PID 或硬件摘要写入 Windows 剪贴板。
- 可选的 `HyperTaskTelemetry` 服务通过 Windows 事件跟踪获取本机数据。服务将进程 ID、网络和磁盘速率写入本机已通过身份验证的用户可读取的共享内存，不上传这些数据。在 **启动与监控方式** 中选回 **普通启动** 可移除该服务或 `HyperTaskAdmin` 计划任务。开启 **设为默认任务管理器** 时还会创建按需计划任务 `HyperTaskNativeTaskMgr`，仅用于在受保护目录 `%ProgramFiles%\HyperTask\HyperTask.exe` 下启动 `System32\Taskmgr.exe` 以避免重复 UAC，关闭该开关时会自动移除。
- 偏好设置和上次成功检查更新的时间保存在 `HKEY_CURRENT_USER\Software\HyperTask`。更新文件、版本和校验值暂存在 `%LOCALAPPDATA%\HyperTask\update`。本地应用数据目录不可用时，程序会使用临时目录下的 `HyperTask\update`。
- 删除程序前，请先[撤销系统设置](README.zh-CN.md#移除-hypertask)。删除可执行文件后，偏好设置和缓存文件可能仍然保留。
