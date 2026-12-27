# ESP-IDF 编译教程

**融合版** · ESP32-S3 · ESP-IDF 5.5.4

[下载 v2.4.4 正式版源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip) · [安装 ESP-IDF](#准备环境) · [下载 v2.4.4 正式固件](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)

第一次编译请用 **v2.4.4 标签**。公开源码编译得到的融合版只通过 USB 更新。需要官方 OTA 的配套 4.2 寸设备请[下载官方固件](download.md)。

| 源码 | 版本 | 首次配置日志 |
| --- | --- | --- |
| [v2.4.4 标签](https://github.com/666miaomiao/MiaooAim/tree/v2.4.4) | 正式版 | `version=2.4.4 build=202040401` |
| [main 分支](https://github.com/666miaomiao/MiaooAim/tree/main) | 开发版 | 在仓库根目录运行 <code>python -B src/tools/version_manager.py show</code>，核对 version 和 community |

## 开发版检查和打包

开发分支使用根目录 [version.json](../version.json) 记录开发版本、已发行版本和更新内容。版本以数字三段式填写，构建号由工程生成。标签中的测试后缀不改变设备版本或升级资格。旧标签请按该标签自带的编译说明操作。

维护者只需编辑一次版本清单，再运行以下命令。第一条仅更新受标记的说明区段。第二条会在文档与清单不一致时失败。

~~~sh
python -B src/tools/version_manager.py sync
python -B src/tools/version_manager.py check
python -B src/tools/version_manager.py notes
~~~

激活 ESP-IDF 环境并完成编译后，运行以下命令，输出到一个新目录。

~~~sh
python -B src/tools/package_usb.py --build build --out output/usb
~~~

工具生成一份 16 MiB 融合版全量镜像与 SHA256SUMS。GitHub Actions 只在 main 的构建成功后保存开发制品 14 天，正式固件从 [Releases](https://github.com/666miaomiao/MiaooAim/releases) 获取。开发制品只适用于 USB 测试，全量写入前请先备份。

## 第一次编译

**1. 解压源码。** 找到同时有 `CMakeLists.txt` 和 `src` 的文件夹。这里假设它在 `D:\msp`。

**2. 从开始菜单打开 ESP-IDF PowerShell。** 把第一行换成你的路径。逐行复制，每行按一次回车，等它跑完再继续。

```powershell
cd D:\msp
python -m pip install -r src/tools/requirements-fonts.txt
idf.py build
```

第一行进入工程，第二行安装字库工具，第三行编译。首次需要联网。[遇到报错怎么办](#常见编译问题)

**3. 看结果。** 出现 `Project build complete` 就成功了。编译好的文件在 `build` 文件夹里。只想编译，到这里就可以了，不用接板子。

**以后改完代码**，还在这个窗口就只需执行最后一行。重新打开窗口时，先用 `cd` 进入工程目录。

```powershell
idf.py build
```

[给空白板烧录](#写入空白测试板) · [生成一个完整 BIN](#合并完整固件) · [编译报错怎么办](#常见编译问题)

## 写入空白测试板

已有数据的设备请先看[备份说明](#设备已有内容时)。已经用完整 BIN 安装过就不用再烧一遍。

1. 用 USB 数据线连接 ESP32-S3 开发板，确认闪存是 16 MiB。
2. 打开 Windows「设备管理器 → 端口（COM 和 LPT）」。拔插数据线时多出来的那个端口，就是要用的串口。先关闭占用它的串口助手。
3. 下面以 `COM3` 为例。换成你的串口号，在刚才的工程目录运行这一条。

```powershell
# 编译、烧录并打开串口日志
idf.py -p COM3 build flash monitor
```

看到启动日志后，按 `Ctrl+]` 退出。按[连接手机](download.md#连接手机)打开设备网页，到「设备配置 → 备份与版本」核对版本和构建号，应与本页开头的源码版本表一致。

## 准备环境

### Windows 第一次安装

1. 打开[乐鑫下载页](https://dl.espressif.com/dl/esp-idf/)，下载 **Universal Online Installer**。安装时选择 **ESP-IDF v5.5.4**。
2. 安装路径可用 `C:\Espressif`，保留安装器提供的 Git、Python 和编译工具。找不到对应版本时看[乐鑫安装图解](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.4/esp32s3/get-started/windows-setup.html)。
3. 安装完成后，从开始菜单打开 **ESP-IDF PowerShell**。输入 `idf.py --version`，看到 `ESP-IDF v5.5.4` 就可以[开始编译](#第一次编译)了。

### 已经在用 VS Code

安装 Espressif 的 ESP-IDF 扩展后，按 `Ctrl+Shift+P`，运行 `ESP-IDF: Select Current ESP-IDF Version`，选择 5.5.4。用「文件 → 打开文件夹」打开整个工程，例如 `D:\msp`。[扩展官方说明](https://docs.espressif.com/projects/vscode-esp-idf-extension/en/latest/installation.html)

macOS 和 Linux 用户请按[乐鑫环境指南](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/get-started/index.html)激活 v5.5.4。进入自己的工程目录后，使用相同的 `python -m pip` 和 `idf.py build` 命令。

## 获取工程

**下载 ZIP**　点[下载 v2.4.4 正式版源码](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)，解压到一个新文件夹。建议路径简短，不含空格。不要覆盖以前的工程。

**用 Git 下载**　如果已经解压 ZIP，就跳过下面两行。用 Git 的读者在想存放工程的目录执行下面两行，接着从[第一次编译](#第一次编译)的 `python -m pip` 那行开始。

```sh
git clone --depth 1 --branch v2.4.4 https://github.com/666miaomiao/MiaooAim.git MiaooAim
cd MiaooAim
```

用 Git 获取标签后，看到 `detached HEAD` 提示可以正常编译。需要测试预发布源码时，将命令中的 `--branch v2.4.4` 改成 `--branch main`。

**怎么知道文件夹选对了？** 对照下面这几项。只有两份 BIN 和校验文件，说明下载的是成品固件，请改用上面的源码 ZIP。

```text
D:\msp\                     ← 在这里运行编译命令
├── CMakeLists.txt
├── partitions.csv
├── sdkconfig.defaults
├── src\
│   ├── main\               主程序
│   ├── web\                设备网页
│   └── tools\              字库工具
└── docs\                   使用说明
```

[查看完整源码结构](../src/README.md) · [回到编译步骤](#第一次编译)

## 合并完整固件

如果要用乐鑫 Flash Download Tool，先从工程根目录运行这条命令。直接用 IDF 烧录的用户可以跳过本节。

```sh
idf.py merge-bin --fill-flash-size 16MB -o MiaooAim-All-local-16MiB.bin
```

使用默认构建目录时，文件保存在 `build/MiaooAim-All-local-16MiB.bin`。下面的命令在 PowerShell 检查文件大小和本地校验值。

```powershell
(Get-Item .\build\MiaooAim-All-local-16MiB.bin).Length
Get-FileHash .\build\MiaooAim-All-local-16MiB.bin -Algorithm SHA256
```

**预期大小为 16,777,216 字节。** 这份完整镜像按本次构建的 `flash_args` 合并引导程序、分区表、启动槽初始状态、应用和字库。它用于 USB 初装，不可上传到在线升级后台。编译时间、配置和源码内容会影响摘要，自编译文件不能套用发行包的校验值。

> **写入整包会覆盖用户数据。** 已有内容请先看[如何备份](download.md#已有设备怎么更新)。要安装自编译整包，请按[烧录工具说明](download.md#写入开发板)操作，只选合并后的一个 BIN。

### 想了解 build 文件夹里的文件

| 文件 | 用途 |
| --- | --- |
| `MiaooAim-All-local-16MiB.bin` | 执行上面的合并命令后才有。用烧录工具从 `0x0` 写入 |
| `epaper_uploader.bin` | 仅包含应用，不能从 `0x0` 烧录 |
| `bootloader/bootloader.bin` | 引导程序 |
| `partition_table/partition-table.bin` | 分区表 |
| `ota_data_initial.bin` | 启动槽初始状态 |
| `fontfs.bin` | 字库 |
| `flash_args` | 各文件的烧录地址和参数 |

## 第一次修改网页

用一次小改动熟悉“页面文件 → 网页资源 → 固件”的关系。以下步骤在自己的工程副本中完成。

1. 打开 [src/web/index.html](../src/web/index.html)，搜索 `<span>上传图片</span>`，把其中的「上传图片」改成「我的相册」。保留标签和按钮 ID。
2. 在仓库根目录重新运行下方命令。构建会自动把网页打包进固件。
3. 资源检查会列出文件数量和压缩大小，返回码应为 0。若仅在电脑上学习，到这里即可。若要在设备上看到新标题，请按[测试板写入步骤](#写入空白测试板)安装并重新打开上传页。

```sh
idf.py build
python -B src/tools/generate_http_assets.py --check
```

改 UI 请编辑 `src/web/` 里的源文件。`build/generated-http/http_static_generated.inc` 由构建流程生成，手工改动会被覆盖。

| 下一步想做什么 | 从哪读起 | 怎样检查 |
| --- | --- | --- |
| 调整图片颜色或预览 | [图片处理](../src/web/image_processor.js) → [设备解码](../src/main/image_convert.c) | [图片量化测试](../src/test/image_quant/README.md) |
| 接入一块新屏 | [面板清单](../src/config/panels.json) → [驱动目录](../src/main/epd/drivers/) | [驱动维护步骤](epd-maintenance.md) · [模拟测试](../src/test/epd/README.md) |
| 调整开机显示 | [启动入口](../src/main/app_main.c) → [显示任务](../src/main/display_service.c) | 分别核对冷启动、保存配置和唤醒后的行为 |

## 常见编译问题

**还要运行 `idf.py set-target esp32s3` 吗？** 新下载的工程默认就是 ESP32-S3，可以直接编译。只有旧工程的日志把目标写成 `esp32` 时才需要重新选芯片。先备份自己改过的 `sdkconfig`，再在工程目录执行 `idf.py set-target esp32s3`，然后运行 `idf.py build`。

**需要先选屏幕吗？** 不用。默认是 ID 0，开机后可以在设备网页里改。要改首次启动的默认值，编译前运行 `idf.py menuconfig`，进入 `MiaooAim screen defaults → Default screen model`。设备已保存的有效设置优先。

**怎么核对环境和版本？** 在同一窗口用 `python --version` 和 `python -m pip --version` 检查环境。项目验证使用 Python 3.11。首次配置日志中的 `version` 和 `build` 见本页开头的表格，增量编译时可能不再显示。

| 现象 | 先做什么 |
| --- | --- |
| 找不到 `idf.py` 或 Python | 从开始菜单打开 ESP-IDF PowerShell，重新检查版本 |
| 找不到 `CMakeLists.txt` 或 `src/tools` | 确认已下载完整源码，并在同时包含这两项的根目录编译 |
| 提示缺少 PIL 或 fontTools | 在编译用的终端重新执行 `python -m pip install -r src/tools/requirements-fonts.txt` |
| 停在组件解析或提示组件下载失败 | 检查网络和 ESP-IDF 版本。请保留依赖锁文件，v2.4.4 标签中是根目录的 `dependencies.lock`，`main` 中是 `src/config/dependencies.lock` |
| 普通字库或黄历字体下载超时 | 查看[两套字体的缓存位置](fonts.md#下载失败处理)，按日志里缺失的文件补齐 |
| 显示 SDK 源码不匹配 | 先核对 `idf.py --version` 与所选环境，使用已验证的 ESP-IDF 5.5.4，不要跳过构建检查 |
| 设备已保存型号与编译默认值不同 | 网页设置优先。改「设备配置 → 屏幕型号」后保存并重启即可 |
| 找不到串口、端口占用或等待连接 | 检查数据线和驱动，退出串口助手，重新确认端口号 |
| 最后只有 `ninja: build stopped` | 往上找第一条具体错误，附系统、IDF 版本和脱敏日志到[问题反馈](https://github.com/666miaomiao/MiaooAim/issues) |

### 之前编译过其他目录或旧版本

可以在工程根目录中使用一个新的构建目录。**选了 `build-clean` 后，后续检查、合并或烧录都要指向同一个目录。**

```sh
idf.py -B build-clean build
python -B src/tools/generate_http_assets.py --check --out build-clean/generated-http/http_static_generated.inc
```

需要整包时运行 `idf.py -B build-clean merge-bin --fill-flash-size 16MB -o MiaooAim-All-local-16MiB.bin`，文件在 `build-clean/`。要用 IDF 安装到空白板则运行 `idf.py -B build-clean -p COM3 flash monitor`，记得换串口号。换构建目录不代表已重置设备上的设置。

## 设备已有内容时

先备份配置和图库，另存画布素材并记录屏幕型号、方向与网络设置。配置 JSON 不包含全部数据，选中文件后会直接开始导入。更换分区布局、切换版本系列或覆盖启动选择数据前，先确认恢复方法。

| 区域 | 起始地址 | 空间 |
| --- | --- | --- |
| 应用槽 0 | `0x20000` | 4.5 MiB |
| 应用槽 1 | `0x4A0000` | 4.5 MiB |
| 字库 fontfs | `0x940000` | 2.875 MiB |
| 用户文件 spiffs | `0xC20000` | 3.875 MiB |

两个槽共用字库和用户文件区。完整布局见[分区表](../partitions.csv)。不要公开个人设备的整片闪存读回文件。

[项目首页](../README.md) · [源码导览](../src/README.md) · [主机测试](../src/test/README.md) · [安全说明](project/SECURITY.md)
