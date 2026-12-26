<p align="center">
  <img src="icons/128x128/xmn-monitor.png" width="96" height="96" alt="Nyamonitor 图标">
</p>

# Nyamonitor

Nyamonitor 是一款为 **Arch Linux x86_64** 桌面开发的中文系统监视工具。你可以从一次 CPU 占用峰值查到当时最忙的进程，拖入一个目录找出正在使用它的程序，也可以在同一个窗口里用 `yay` 管理软件包。

[下载 1.8.1](https://github.com/XMN457/xmn-monitor/releases/tag/v1.8.1) · [使用手册](docs/guide.md) · [反馈问题](https://github.com/XMN457/xmn-monitor/issues)

## 安装与更新

在 [v1.8.1 发布页](https://github.com/XMN457/xmn-monitor/releases/tag/v1.8.1) 的 **Assets** 中下载以下两个文件，放在同一目录：

- [xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst](https://github.com/XMN457/xmn-monitor/releases/download/v1.8.1/xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst) — Arch Linux 安装包
- [xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst.sha256](https://github.com/XMN457/xmn-monitor/releases/download/v1.8.1/xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst.sha256) — SHA-256 校验文件

在下载目录打开终端。以下命令会在校验通过后安装或更新软件包：

```sh
sha256sum -c xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst.sha256 &&
  sudo pacman -U ./xmn-monitor-1.8.1-1-x86_64.pkg.tar.zst
```

从应用菜单打开 **Nyamonitor**，或以普通用户运行 `xmn-monitor`。预编译包需要 Qt 6.12 或更新版本。`yay` 是可选依赖，日常监控无需安装它。

> **从 `~/.local` 手动安装版迁移？** 先从托盘退出旧实例，再运行 `/usr/bin/xmn-monitor`。若菜单仍打开旧版，请检查 `~/.local/share/applications/xmn-monitor.desktop` 的 `Exec` 路径。两种安装方式共用同一份用户设置和历史记录。

## 从哪里开始

| 想做的事 | 操作 |
| --- | --- |
| 找出刚才卡顿的原因 | 按 `Ctrl+3` 打开历史记录，点击峰值附近的曲线，查看该时刻 CPU 和内存占用靠前的进程。 |
| 查看一个窗口属于哪个进程 | 在 `Ctrl+1` 进程页点击「定位」，再点目标窗口。此功能需要 KDE KWin；按 `Esc` 取消。 |
| 观察某块磁盘或显卡 | 按 `Ctrl+2`，从设备列表选择硬件。曲线显示最近 60 秒，下面列出实时指标。 |
| 查找端口或文件的占用者 | 在 `Ctrl+6` 搜索端口，或将文件、目录拖入 `Ctrl+7`。双击结果可跳到对应进程。 |
| 管理登录后启动的程序 | `Ctrl+4` 可启停用户服务；`Ctrl+5` 可调整个人和系统启动项。系统启动项通过个人配置覆盖。 |
| 调整刷新频率、主题或托盘 | 按 `Ctrl+9` 打开设置。默认关闭窗口即退出，启用托盘后可在后台继续记录。 |

在监控页按 `空格` 暂停或恢复采样。`Ctrl+F` 聚焦搜索框，`Ctrl+N` 打开「运行新任务」。

## 用 yay 管理软件包

按 `Ctrl+8` 打开「yay 管理」，点击「刷新列表」查看已安装和可更新的软件包，或切换到「搜索安装」。可按全部来源、官方仓库或 AUR 筛选。

- 进入页面不会自动检查更新。「刷新列表」只读查询，和「刷新包数据库」是两个独立操作。
- 安装、卸载、升级和清理缓存前会显示完整命令。确认后，在内嵌终端回答提示或按 `Ctrl+C` 中断。请在构建 AUR 包前审阅 `PKGBUILD`。
- 已安装列表依据 `yay -Qm` 标记 AUR，因此手动安装的本地包也可能归到这一类。更新系统时建议使用「系统完整升级」，避免 [Arch Linux 部分升级](https://wiki.archlinux.org/title/System_maintenance#Partial_upgrades_are_unsupported)。

## 数据与权限

历史记录默认开启，仅在程序运行时采样，滚动保留最近 **24 小时**。数据保存在本机 SQLite 数据库中，包含系统读数和高占用进程的名称、PID、CPU 与常驻内存。命令行、网络端点和打开的文件路径不会写入历史库。可在设置中关闭记录或清空已有数据。

| 内容 | 默认路径 |
| --- | --- |
| 设置 | `~/.config/xmnOS/xmn-monitor.conf` |
| 历史记录 | `~/.local/share/xmnOS/xmn-monitor/activity.sqlite3` |

主程序以普通用户身份运行。传感器不可用或权限不足时，部分读数会显示 `—`。CPU 功耗是处理器封装的平均功耗；如需授权读取，可选装 `perf` 和 `polkit`。更多说明见[数据来源与限制](docs/guide.md#数据来源与限制)。

## 从源码打包

项目使用 C++20、Qt 6 和 CMake。[PKGBUILD](packaging/arch/PKGBUILD) 直接编译所在仓库的源码，需要完整检出项目。以下命令构建与发布页对应的版本：

```sh
sudo pacman -S --needed base-devel git
git clone --branch v1.8.1 --depth 1 https://github.com/XMN457/xmn-monitor.git
cd xmn-monitor/packaging/arch
makepkg -si
```

以普通用户执行 `makepkg`。它会安装缺少的依赖、检查桌面入口、运行测试，并在安装软件包前请求确认。仅需生成软件包时用 `makepkg -s`。开发调试可参考[本机构建与测试](docs/guide.md#本机构建与测试)。

## 卸载

退出 Nyamonitor 后执行 `sudo pacman -R xmn-monitor`。个人设置和历史库会保留，手动安装版的移除方法见[使用手册](docs/guide.md#卸载)。

## 致谢

Nyamonitor 的使用场景参考了 [Ray-lea/Argus](https://github.com/Ray-lea/Argus)。界面和数据采集代码由本项目独立实现。
