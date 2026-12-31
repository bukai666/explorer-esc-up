# ExplorerEscUp

让 Windows 文件资源管理器支持按 `Esc` 直接返回上一级文件夹。

一个很小的原生 Win32 后台工具（C++，静态运行库）：无主窗口、不联网、默认不写日志，登录 Windows 后自动启动。

## 功能

- 文件资源管理器在前台时，按 `Esc` 返回当前文件夹的上一级目录。
- 焦点在地址栏、搜索框或重命名输入框时，`Esc` 保持原有行为（取消输入 / 关闭输入框）。
- 打开菜单、按住修饰键或正在移动/缩放窗口时，`Esc` 不会被拦截。
- 其他程序在前台时完全不影响 `Esc`。
- 单实例运行，重复启动不会产生多个进程。

## 安装

系统要求：Windows 10 / 11（64 位），无需管理员权限，也无需 .NET Framework。

在项目目录打开 PowerShell，执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1
```

安装脚本会：

1. 将 `ExplorerEscUp.exe` 复制到 `%LOCALAPPDATA%\Programs\ExplorerEscUp`；
2. 在当前用户的注册表启动项 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 写入 `ExplorerEscUp`，实现登录自启动；
3. 清理旧版本使用的“启动”文件夹快捷方式和计划任务；
4. 通过 Windows 管理服务（WMI）以独立进程启动后台助手，使它不会随安装脚本所在的终端会话一起被关闭。

检查是否在运行：

```powershell
Get-Process ExplorerEscUp
Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name ExplorerEscUp
```

重新执行 `Install.ps1` 可重新安装并启动。安装后默认不生成日志。需要排查问题时可手动停止助手，再带 `--log` 启动：

```powershell
& "$env:LOCALAPPDATA\Programs\ExplorerEscUp\ExplorerEscUp.exe" --log "$env:TEMP\ExplorerEscUp.log"
```

日志会记录热键注册和导航结果，超过 256 KB 自动截断。

## 卸载

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Uninstall.ps1
```

卸载脚本会停止进程、删除登录自启动项和旧启动快捷方式，以及安装目录，`Esc` 随即恢复系统默认行为。

## 从源码构建

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Build.ps1
```

构建脚本使用 Visual Studio 的 MSVC 工具链（需要 C++ 生成工具和 Windows SDK）编译为 64 位原生程序，并静态链接 C 运行库，因此目标机器无需安装 Visual Studio 或 .NET。

## 工作原理

1. 后台进程用 `SetWinEventHook` 监听前台窗口、键盘焦点、菜单和移动/缩放事件，并保留每 250 ms 一次的低频兜底检查，替代原版每 50 ms 的高频轮询。
2. 仅当标准文件资源管理器窗口（`CabinetWClass` / `ExploreWClass`）在前台，且焦点不在编辑框、菜单或移动/缩放状态，且没有按住 `Shift` / `Ctrl` / `Alt` / `Win` 时，才用 `RegisterHotKey` 临时注册无修饰键的 `Esc`。
3. 收到 `WM_HOTKEY` 后，通过 `IShellWindows` / `IWebBrowser2::Navigate2` 按窗口句柄找到当前资源管理器窗口，读取当前文件夹的父目录并导航返回上一级。
4. 如果无法通过 Shell COM 获取父目录，则回退为模拟 `Alt + Up`。

> 直接通过 Shell COM 导航，不依赖模拟按键；部分安全软件会拦截注入的键盘事件。

## 文件说明

| 文件 | 说明 |
| --- | --- |
| `ExplorerEscUp.cpp` | 原生 Win32 主程序源码 |
| `ExplorerEscUp.exe` | 编译好的 64 位可执行文件 |
| `Install.ps1` | 安装并设置登录（注册表 Run 项）自启动 |
| `Uninstall.ps1` | 卸载并清理 |
| `Build.ps1` | 用 MSVC 从源码重新编译 |

## 已知限制

- 只支持 Windows 10 / 11 的标准文件资源管理器窗口。
- 没有父目录的项目（例如“此电脑”“回收站”等根位置）按 `Esc` 不会跳转。
- 若系统或其它工具已占用 `Esc` 热键，注册会失败，此时 `Esc` 保持正常行为。
- 焦点位于资源管理器内部编辑框、菜单或移动/缩放状态时，`Esc` 按系统默认行为处理。

## 隐私

程序不访问网络、不收集数据，默认不写任何日志。仅当手动传入 `--log <路径>` 时才写入少量运行状态。
