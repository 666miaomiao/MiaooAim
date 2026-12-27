# 从零编译 MiaooAim 固件

[返回中文首页](../README.zh-CN.md) · [下载成品固件](download.md) · [使用手册](使用说明书.md) · [遇到报错](#常见编译问题)

**只想用设备，直接下载成品即可。** 编译是把源代码变成固件，在电脑上就能完成。烧录才会把固件写进设备。第一次学习可以先做到编译成功，暂时不用接开发板。

| 你想做什么 | 先下载什么 | 接下来 |
| --- | --- | --- |
| 用现成设备传照片 | 无需下载 | [连接手机](download.md#连接手机) |
| 给新板装正式固件 | [v2.4.4 发行页](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) 的完整 BIN | [按型号选包并安装](download.md#给空白板安装固件)，跳过本教程 |
| 第一次自己编译正式版 | [v2.4.4 源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip) | [安装环境](#准备环境) → [解压源码](#获取工程) → [三行命令](#第一次编译) |
| 在 Windows 双击脚本编译 | [main 开发版源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip) | [安装环境](#准备环境) → [解压源码](#获取工程) → [一键脚本](#一键脚本) |

> [!IMPORTANT]
> 公开源码编译出来的是**融合版**，后续使用 USB 更新，选中 4.2 寸屏也一样。需要官方 OTA 的配套 4.2 寸设备，请选[官方固件](download.md#选一个文件)。`main` 包含开发中的改动，正式版 `v2.4.4` 不含新加的一键脚本。

## 准备环境

### Windows 第一次安装

1. 打开[乐鑫 ESP-IDF 下载页](https://dl.espressif.com/dl/esp-idf/)，下载 **Universal Online Installer**。安装器自己的版本号和 ESP-IDF 版本号是两回事。
2. 选择安装或下载 **ESP-IDF v5.5.4**，勾选 ESP32-S3 工具链，保留 Git、Python、CMake 和 Ninja。安装目录建议用 `C:\Espressif`，不要用带空格和括号的路径。找不到安装选项时看[乐鑫 Windows 安装图解](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.4/esp32s3/get-started/windows-setup.html)。
3. 安装完成后，从 Windows 开始菜单打开 **ESP-IDF PowerShell**，如果有多个版本，选 5.5.4。先输入下面的命令，按回车。

```powershell
idf.py --version
```

看到 `ESP-IDF v5.5.4` 就可以继续。若提示找不到 `idf.py`，先确认窗口是 ESP-IDF PowerShell。后面的命令都在**同一个窗口**里运行。

<details>
<summary>已经在用 VS Code、macOS 或 Linux？</summary>

- **VS Code** 用户请安装 Espressif 的 ESP-IDF 扩展。在命令面板运行 `ESP-IDF: Select Current ESP-IDF Version` 选择 5.5.4。用「打开文件夹」打开整个工程，再用扩展提供的 ESP-IDF 终端执行命令。[扩展官方说明](https://docs.espressif.com/projects/vscode-esp-idf-extension/en/latest/installation.html)
- **macOS / Linux** 用户请按[乐鑫环境指南](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/get-started/index.html)安装并激活 v5.5.4。将下文的 Windows 路径换成自己的路径，用 `cd` 进入工程。安装依赖和编译命令相同，批处理脚本仅适用于 Windows。

</details>

## 获取工程

### 下载 ZIP

1. [下载 v2.4.4 正式版源码](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)。想用一键脚本则选 [main 开发版源码](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip)。**二选一**，分别解压到新文件夹，不要相互覆盖。
2. 右键 ZIP，选择「全部解压」。打开解压后的文件夹，如果里面还有一层 `MiaooAim-2.4.4` 或 `MiaooAim-main`，继续点进去。
3. 找到同时有 `CMakeLists.txt`、`partitions.csv` 和 `src` 的那层，称为**工程根目录**。建议放在盘符下的简短英文路径，例如 `D:\msp`。没有 D 盘也可以使用 `C:\msp`。不要在压缩包中直接双击脚本。

```text
D:\msp\                     ← 示例工程根目录，命令在这里运行
├── CMakeLists.txt
├── partitions.csv
├── sdkconfig.defaults
├── src\
│   ├── main\
│   ├── tools\
│   │   └── requirements-fonts.txt
│   └── web\
└── docs\
```

如果只看到两份 BIN 和校验清单，你下载的是成品合集。请回到本节第一步选源码 ZIP。

<details>
<summary>已安装 Git，想用命令下载源码？</summary>

已经解压 ZIP 就跳过这一步。否则在准备存放源码的位置执行下面两行。

```powershell
git clone --branch v2.4.4 --depth 1 https://github.com/666miaomiao/MiaooAim.git MiaooAim
Set-Location .\MiaooAim
```

看到 `detached HEAD` 是检出固定标签时的正常提示。接下来从「第一次编译」的第二行开始。需要开发版时，把第一行中的 `v2.4.4` 改成 `main`，确保当前目录下没有同名的 `MiaooAim` 文件夹。

</details>

## 第一次编译

适用于正式版和开发版。请把第一行的路径换成你的工程根目录。可以在资源管理器地址栏复制该路径。**每次只执行一行，等待命令结束再继续。** 如果前一行报错，先解决它。

```powershell
Set-Location "D:\msp"
python -m pip install -r src/tools/requirements-fonts.txt
idf.py build
```

| 命令 | 做什么 | 怎样判断成功 |
| --- | --- | --- |
| `Set-Location` | 进入工程根目录 | 运行 `Test-Path .\src\tools\requirements-fonts.txt` 返回 `True`，并且当前目录有 `CMakeLists.txt` |
| `python -m pip install …` | 给当前 IDF 的 Python 安装指定版本的 Pillow、fontTools | 出现 `Successfully installed` 或 `Requirement already satisfied`，没有 `ERROR` |
| `idf.py build` | 编译程序、打包设备网页和生成字库 | 看到 `Project build complete`，工程目录出现 `build` 文件夹 |

首次编译会联网下载组件和字体。工程默认目标是 `esp32s3`，不需要先运行 `set-target` 或 `menuconfig`。正式版首次配置时可看到 `version=2.4.4 build=202040401`。开发版可运行 `python -B src/tools/version_manager.py show` 查看 `version` 和 `community`。

**只想编译，到这里就完成了。** 下次修改源码后，在同一个终端执行 `idf.py build` 即可。关闭过窗口则重新打开 ESP-IDF PowerShell，先进入工程根目录。

<details>
<summary>这个 IDF 环境还给其他项目用，怎样避免更换已有的 Python 包？</summary>

在安装依赖前决定是否使用这个方法。先进入工程根目录，用下面三行替换上面的安装和构建步骤。它们只把这两项独立依赖安装到当前工程的 `output\font-deps`。首次请用尚未存在的目录。重新打开终端后，进入工程目录并重新执行第二行，再编译或合并。

```powershell
python -m pip install --no-deps --target .\output\font-deps -r src/tools/requirements-fonts.txt
$env:PYTHONPATH = (Resolve-Path .\output\font-deps).Path
idf.py build
```

</details>

- 电脑连接空白开发板，想直接写入 → [用 ESP-IDF 烧录](#写入空白测试板)。
- 需要把一个 BIN 交给别人或交给烧录工具 → [合并完整固件](#合并完整固件)。
- 想试着改一个网页按钮 → [第一次修改网页](#第一次修改网页)。

## 一键脚本

**只在 [main 开发版源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip) 中提供。** 请先安装 ESP-IDF 5.5.4，解压整个工程。双击根目录里的脚本即可。三个脚本都不访问串口、不烧录开发板。

| 双击文件 | 适合什么时候用 | 结果 |
| --- | --- | --- |
| [一键检查环境.bat](../一键检查环境.bat) | 首次使用，先确认工具是否齐全 | 显示 IDF、Python、编译工具、版本和字库依赖状态，不安装依赖 |
| [一键编译固件.bat](../一键编译固件.bat) | 修改代码后想验证能否编译 | 编译后提示应用分段的路径 |
| [一键生成完整BIN.bat](../一键生成完整BIN.bat) | 需要一份可以交给烧录工具的整包 | 自动先编译，再检查分区、版本、构建号、字库和镜像，输出 BIN 和校验清单 |

**不必按顺序跑完三个脚本。** 要整包就直接运行第三个。出现「待安装」表示字库工具还没就绪，第二、三个脚本会按需下载到工程的 `output\python\`，不会替换系统或 IDF 原有的 Python 包。第一次使用需要联网。

桌面双击找不到 IDF 时，从开始菜单打开 ESP-IDF PowerShell，进入工程目录后再运行需要的脚本。以下以生成整包为例。

```powershell
Set-Location "D:\msp"
.\一键生成完整BIN.bat
```

等到窗口显示「完成」和 SHA-256。打开 `output\usb\`，进入本次生成的日期时间文件夹。每次打包都会新建目录，旧文件继续保留。

```text
output\usb\日期时间\
├── MiaooAim-All-v版本号-full-16MiB.bin
└── SHA256SUMS
```

## 合并完整固件

### 用 IDF 合并

正式版和开发版都可以用这条命令。已经通过脚本生成完整 BIN，或准备直接用 IDF 烧录的用户可以跳过。请在工程根目录、激活的 ESP-IDF 环境下运行。

```powershell
idf.py merge-bin --fill-flash-size 16MB -o MiaooAim-All-local-16MiB.bin
```

`-o` 后面只写文件名，默认输出目录是 `build`。用下面两条命令检查大小和哈希。

```powershell
(Get-Item .\build\MiaooAim-All-local-16MiB.bin).Length
Get-FileHash .\build\MiaooAim-All-local-16MiB.bin -Algorithm SHA256
```

第一条应返回 **16777216**。第二条给出本次构建的 SHA-256，传输后可再算一次比较。编译时间、配置、源码都会影响摘要，自编译文件无需与发行包的摘要相同。

| 看到的文件 | 能否单独从 `0x0` 写入 |
| --- | --- |
| 脚本生成的 `MiaooAim-All-v版本号-full-16MiB.bin` 或手动合并的 `MiaooAim-All-local-16MiB.bin` | 核对大小、来源和校验值后可以 |
| `build/epaper_uploader.bin` | **不可以**，它只含应用程序 |
| `partition_table/partition-table.bin`、`ota_data_initial.bin`、`fontfs.bin` | 不可以，它们只是分区表、启动槽初始数据和字库 |
| `bootloader/bootloader.bin` | 只是引导程序，单独写入不能完成整机安装 |

> [!WARNING]
> 完整镜像会覆盖整片 Flash，包括设置、图库和画布。已有设备请先[备份](#设备已有内容时)。使用 [Flash Download Tool](download.md#写入开发板) 时只选完整 BIN 一份，地址填 `0x0`。请勿将全量 BIN 当作 OTA 升级包。

## 写入空白测试板

**下面的命令会写入设备。** 只想生成固件请跳过。请确认是 ESP32-S3、16 MiB 闪存，推荐 N16R8。已装好官方固件、希望保留 OTA 的设备，先查看[已有设备怎么更新](download.md#已有设备怎么更新)。

1. 用能传数据的 USB 线连接开发板。打开 Windows「设备管理器 → 端口（COM 和 LPT）」，观察插拔时出现的端口号。
2. 退出占用该端口的串口助手。将下面的 `COM3` 换成你自己的端口号。
3. 在工程根目录运行以下命令。IDF 按本次构建的 `build/flash_args` 写入所需分段，无需先合并整包。

```powershell
idf.py -p COM3 build flash monitor
```

看到启动日志后按 `Ctrl+]` 退出。重启设备，连接 `MiaooAim_XXXXXX` 热点，初始密码 `12345678`。手机提示没有互联网时保持连接，打开 [192.168.4.1](http://192.168.4.1/)，在「设备配置 → 屏幕型号」选屏，保存并重启。最后到「设备配置 → 备份与版本」核对构建号。

[手机连接与选屏图解](download.md#连接手机) · [显示第一张照片](download.md#显示第一张照片)

## 设备已有内容时

先[导出配置 JSON 和图库 ZIP](download.md#已有设备怎么更新)，保存原始 ZIP，另存画布素材，记下屏幕型号、方向和网络设置。配置导入会在选择文件后开始写入，恢复前先确认选对了文件。更换固件系列或分区布局前先确认恢复办法，不能保证直接重刷保留数据。

## 第一次修改网页

用一次小改动熟悉“页面文件 → 网页资源 → 固件”的关系。以下步骤在自己的工程副本中完成。请先按手动编译路线装好依赖。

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

### 窗口报错先看哪里

从末尾向上找到第一条包含 `ERROR`、`CMake Error`、`FAILED` 或 `ModuleNotFoundError` 的信息。最后的 `ninja: build stopped` 只说明构建中止。脚本窗口出现失败提示时请先看上面的具体原因，确认成功前不要使用旧的 BIN。

| 现象 | 建议操作 |
| --- | --- |
| `idf.py` 打开了编辑器 | 在 ESP-IDF PowerShell 中用 `python "$env:IDF_PATH\tools\idf.py" build`，直接让 IDF 环境的 Python 运行脚本 |
| v2.4.4 出现 `defined but not used` | 两个图像打包辅助函数在该版可能有未使用警告。请看最后是否有 `Project build complete` |
| 激活环境时提示存在旧工具 | 先看 `idf.py --version`。无需为编译这个工程卸载其他项目使用的工具 |
| 解压后没有三个 BAT | `v2.4.4` 没有脚本，这是正常的。要编正式版请用[三行命令](#第一次编译)，要双击脚本请用 [main 源码](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip) |
| 双击脚本提示未能载入 IDF | 脚本会尝试已激活的环境及常见安装目录。自定义路径或多版本环境请先打开 ESP-IDF 5.5.4 PowerShell，进入根目录，运行 `.\一键检查环境.bat` |
| 提示无法识别 `idf.py` 或 Python | 关闭普通终端，从开始菜单打开 ESP-IDF PowerShell，先检查 `idf.py --version` 和 `python --version`。本项目实测 Python 3.11 |
| 找不到 CMakeLists.txt 或 requirements-fonts.txt | 运行下方的路径检查。两个结果都应为 `True`。如果有 `False`，检查 ZIP 是否完整解压、是否多了一层文件夹 |
| 路径有空格、括号或工具无法识别中文路径 | 另选一个短英文目录重新解压，例如 `D:\msp`，不要把原来的 `build` 目录复制过去 |
| 手动编译提示找不到 `PIL` 或 `fontTools` | 在用于编译的同一个终端执行 `python -m pip install -r src/tools/requirements-fonts.txt`。脚本缓存仅供脚本使用 |
| 组件解析或下载失败 | 检查网络和 IDF 版本，保留项目自带的锁文件。正式标签中是根目录的 `dependencies.lock`，开发版中是 `src/config/dependencies.lock` |
| 字体下载超时或摘要不匹配 | 按[字库说明](fonts.md#下载失败处理)补齐两套缓存。普通字体放在 `src/tools/fonts/noto/`，黄历字体放在 `src/tools/fonts/almanac/`。v2.4.4 的旧提示可能漏写 `src/` |
| 提示 SDK 源码不匹配 | 核对使用的是 ESP-IDF 5.5.4，检查是否改动过 SDK。不要跳过构建检查 |
| 找不到串口或一直等待连接 | 仅编译无需串口。烧录时确认 USB 线可传输数据，关闭占用端口的串口助手，重新检查端口号 |
| 生成的 BIN 小于 16 MiB | 很可能拿到应用分段。先[合并完整固件](#合并完整固件)，再核对 16,777,216 字节 |

在 PowerShell 里检查当前目录，以下两行不会改动任何文件。

```powershell
Test-Path .\CMakeLists.txt
Test-Path .\src\tools\requirements-fonts.txt
```

还没解决时，请在 [GitHub Issues](https://github.com/666miaomiao/MiaooAim/issues/new/choose) 提供操作系统、源码版本、`idf.py --version`、运行的命令及第一条报错的上下文。请隐去个人路径、设备编号、网络和密钥。

### 默认芯片和屏幕

新下载的工程已经选择 ESP32-S3，开机默认屏幕为 ID 0。要更改空白板的默认值，可在编译前运行 `idf.py menuconfig`，找到 `MiaooAim screen defaults → Default screen model`。设备中已有的有效选屏设置优先。若显示的目标是 `esp32` 或其他芯片，优先在新目录解压干净的源码，用正确的 IDF 终端重试，避免丢失之前的配置。

### 之前编译过其他目录或旧版本

如果 CMake 提示缓存来自另一个路径，可以使用新的构建目录。使用以下命令前，先按[手动编译](#第一次编译)安装依赖。后续检查、合并和烧录都应指向同一个目录。

```powershell
idf.py -B build-clean build
python -B src/tools/generate_http_assets.py --check --out build-clean/generated-http/http_static_generated.inc
```

要合并整包可运行 `idf.py -B build-clean merge-bin --fill-flash-size 16MB -o MiaooAim-All-local-16MiB.bin`，结果在 `build-clean/`。对空白测试板使用 IDF 时可运行 `idf.py -B build-clean -p COM3 flash monitor`，请换成实际端口。一键脚本固定使用默认的 `build/`。

## 开发版检查和打包

以下命令仅适用于 `main`。普通用户无需修改版本号或更新日志。先在 ESP-IDF 终端完成[手动编译](#第一次编译)，再检查版本和生成完整镜像。

```powershell
python -B src/tools/version_manager.py check
python -B src/tools/package_usb.py --build build --out output/usb/manual-01
```

打包脚本会核对芯片、版本、分区布局、字库和镜像完整性。输出目录必须尚不存在。再次运行可以把 `manual-01` 换成 `manual-02`。GitHub Actions 会对开发分支运行自动检查，并为成功构建的 `main` 保存 14 天的测试制品。正式固件请从 [Releases](https://github.com/666miaomiao/MiaooAim/releases) 获取。

<details>
<summary>维护者更新版本信息</summary>

[version.json](../version.json) 中 `version` 表示开发版本，`stable` 表示已发布版本，`changes` 记录可公开的更新内容。数字版本包含三段。测试标签后缀不改变设备构建号。修改清单后依次运行以下命令，更新受标记的说明区段，检查一致性并预览更新说明。

```powershell
python -B src/tools/version_manager.py sync
python -B src/tools/version_manager.py check
python -B src/tools/version_manager.py notes
```

</details>

[中文首页](../README.zh-CN.md) · [源码导览](../src/README.md) · [主机测试](../src/test/README.md) · [安全反馈](../SECURITY.md)
