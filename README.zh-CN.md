# 喵哎 MiaooAim · 桌面墨水屏

**[English](README.md)** · [下载固件](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) · **[新手编译教程](docs/RELEASE.md)** · [项目官网](https://miaooaim.me/) · **[嘉立创 PCB 工程](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1)**

[![Release](https://img.shields.io/badge/firmware-v2.4.4-207d57)](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)
[![Firmware](https://github.com/666miaomiao/MiaooAim/actions/workflows/firmware.yml/badge.svg?branch=main)](https://github.com/666miaomiao/MiaooAim/actions/workflows/firmware.yml)
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.4-d34836)](docs/RELEASE.md)
[![PolyForm Noncommercial](https://img.shields.io/badge/license-PolyForm%20Noncommercial-545a77)](LICENSE)

用手机给墨水屏换一张照片，或让它显示天气、日历和待办事项。MiaooAim 使用 ESP32-S3，设备自带中文网页，连接热点就能传图、裁剪和画画。

<p align="center">
  <a href="docs/images/photo-cat-color.jpg"><img width="49%" src="docs/images/photo-cat-color.jpg" alt="墨水屏上的彩色猫咪插画"></a>
  <a href="docs/images/photo-calendar-accent.jpg"><img width="49%" src="docs/images/photo-calendar-accent.jpg" alt="红色标注周末的月历"></a>
</p>

## 先选固件

<!-- miaooaim:version -->
`main` 编译得到**融合版 v2.4.5 候选版**，构建号 `202040501`，仅通过 USB 更新。当前正式版是 **v2.4.4**。
<!-- /miaooaim:version -->

| 设备 | 下载 2.4.4 全量 BIN | 构建号 | 后续更新 |
| --- | --- | --- | --- |
| 配套主板和 9 款受支持的 4.2 寸屏幕 | [官方固件](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-4.2-v2.4.4-full-16MiB.bin) | `102040400` | 满足面板、分区和启动条件后支持官方 OTA |
| 其他型号、4.26 寸屏幕或自行开发 | [融合版](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-All-v2.4.4-full-16MiB.bin) | `202040401` | 仅 USB 更新 |

[固件合集 ZIP](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-v2.4.4-USB-full.zip) · [SHA-256 校验清单](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/SHA256SUMS) · [正式版源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)

融合版有 58 款可选屏幕，其中 26 款有样屏点亮记录、11 款为参考、21 款为实验。请先核对排线、控制器和墨色。相同分辨率的屏幕也可能使用不同驱动。[选屏指南](docs/panel-guide.md) · [面板实测记录](docs/supported-panels.md)

> [!WARNING]
> 每份完整 BIN 为 16 MiB。从 `0x0` 写入会清空网络配置、图库和画布，已有设备请先备份。配套官方设备可优先在「设备配置 → 备份与版本」检查更新。不要把全量 BIN 当作 OTA 升级包。

## 显示第一张照片

1. 推荐使用 ESP32-S3 N16R8，配备 16 MiB 闪存和 8 MiB PSRAM。空白板先按[硬件接线](docs/hardware/BOM.md)和[图文安装说明](docs/download.md)完成初装。
2. 连接设备热点 `MiaooAim_XXXXXX`，初始密码为 `12345678`。提示无互联网时保持连接，打开 [192.168.4.1](http://192.168.4.1/)。
3. 在「设备配置 → 屏幕型号」选择对应型号，保存并重启。重新连接热点，选择图片，裁剪预览后点「上传并显示」。
4. 需要校时或天气时，再连接家庭 2.4 GHz Wi-Fi。让手机接入同一个网络，使用设备的新 IP 地址打开网页。

<p align="center">
  <a href="docs/images/photo-portrait-contrast.jpg"><img width="49%" src="docs/images/photo-portrait-contrast.jpg" alt="墨水屏上的黑白人物插画"></a>
  <a href="docs/images/photo-clock.jpg"><img width="49%" src="docs/images/photo-clock.jpg" alt="数字时钟与三日天气预报"></a>
</p>

[更多实拍与网页截图](docs/web-preview.md) · [使用说明书](docs/使用说明书.md) · [常见问题](docs/SUPPORT.md)

## 嘉立创 PCB 工程

[喵哎 4.2 寸硬件工程](https://oshwhub.com/team_voosogmo/project_fxbcjhaa)提供两种主板。外置驱动版连接独立驱动板，板载集成版使用 24P 排线座。点击下图进入嘉立创「设计图」，再选择对应的工程标签。

| 外置驱动 | 板载集成 |
| :---: | :---: |
| [![外置驱动版 PCB 布局](docs/images/hardware/external-pcb.webp)](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) | [![板载集成版 PCB 布局](docs/images/hardware/onboard-pcb.webp)](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) |
| [放大 PCB](docs/images/hardware/external-pcb.webp) · [查看原理图](docs/images/hardware/external-schematic.webp) | [放大 PCB](docs/images/hardware/onboard-pcb.webp) · [查看原理图](docs/images/hardware/onboard-schematic.webp) |

**外壳文件**可在喵哎官方 QQ 交流群 **1102708081** 的「群文件」中下载。

[嘉立创设计图](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) · [物料清单](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#2) · [接线与引脚表](docs/hardware/BOM.md)

PCB 与原理图预览由喵哎 E-ink / 喵哎/MiaooAim 提供，按 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/) 原样转载。

## 编译融合版

**第一次用 ESP-IDF？** 先看[从安装到编译的完整教程](docs/RELEASE.md)。只在电脑上编译不需要连接开发板。公开源码编译的是 USB 更新的融合版。想使用官方 OTA，请直接[下载官方固件](docs/download.md#选一个文件)。

### 方法一 · 编译正式版

1. [安装 ESP-IDF 5.5.4](docs/RELEASE.md#准备环境)，从开始菜单打开 **ESP-IDF PowerShell**。
2. [下载 v2.4.4 源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)，全部解压。找到同时有 `CMakeLists.txt` 和 `src` 的文件夹。
3. 把下面第一行换成该文件夹的实际路径。逐行复制到刚才的窗口，每行按一次回车。首次编译需要联网。

```powershell
Set-Location "D:\msp"
python -m pip install -r src/tools/requirements-fonts.txt
idf.py build
```

看到 `Project build complete` 就编译成功了。下次在同一目录执行 `idf.py build` 即可。

### 方法二 · 双击脚本编译开发版

安装同一版本的 ESP-IDF 后，[下载 main 开发版源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip)，完整解压到另一个文件夹，再按目的双击一个脚本。**v2.4.4 正式版源码里没有这些脚本。**

| 双击哪个文件 | 你会得到什么 |
| --- | --- |
| `一键检查环境.bat` | 工具版本和缺失依赖提示 |
| `一键编译固件.bat` | `build` 目录中的编译结果 |
| `一键生成完整BIN.bat` | 先编译，再把 16 MiB 整包和校验清单放到 `output\usb\日期时间\` |

脚本不会写设备。只想生成完整 BIN 时，直接运行第三个就行。[脚本说明](docs/RELEASE.md#一键脚本) · [常见报错](docs/RELEASE.md#常见编译问题)

> **注意**　`build/epaper_uploader.bin` 只是应用分段，不能从 `0x0` 写入。要安装到空白板，请选[直接用 IDF 烧录](docs/RELEASE.md#写入空白测试板)或[生成完整 BIN](docs/RELEASE.md#合并完整固件)。已有设备请先[备份](docs/download.md#已有设备怎么更新)。

## 源码导览

仓库公开融合版源码，官方 OTA 客户端和私有服务端不在公开范围内。

| 方向 | 入口 |
| --- | --- |
| 主程序 | [启动逻辑](src/main/app_main.c) · [设备接口](src/main/http_app.c) |
| 屏幕 | [面板目录](src/config/panels.json) · [驱动代码](src/main/epd/drivers) |
| 设备网页 | [图片上传](src/web/index.html) · [设备配置](src/web/config.html) · [图片处理](src/web/image_processor.js) |
| 工程维护 | [编译教程](docs/RELEASE.md) · [测试入口](src/test/README.md) · [更新记录](docs/CHANGELOG.md) |

## 统计与隐私

两款固件均固定开启设备统计。联网并完成校时后，设备会通过 HTTPS 发送由 Wi-Fi MAC 在本机生成的固定摘要。服务端按天去重，并按出口 IP 估算省级地区。统计请求不含 MAC 原文、照片、文字或 Wi-Fi 名称。[详细说明](docs/project/SECURITY.md)

## 参与和授权

欢迎提交问题和改进。反馈显示问题时，请提供屏幕排线标记、构建号和已遮盖个人信息的照片。[提交问题](https://github.com/666miaomiao/MiaooAim/issues/new/choose) · [贡献指南](CONTRIBUTING.md) · [行为准则](CODE_OF_CONDUCT.md) · [私密安全反馈](SECURITY.md)

本项目采用 [PolyForm Noncommercial 1.0.0](LICENSE)，源码公开，允许非商业使用。商业使用需另行取得著作权人书面授权。再分发请保留必要署名和第三方许可。

[商业授权](docs/project/COMMERCIAL_LICENSE.md) · [第三方声明](docs/project/NOTICE.md) · [全部文档](docs/README.md)
