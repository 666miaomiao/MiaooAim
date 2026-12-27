# 字库说明

[编译教程](RELEASE.md) · [下载失败处理](#下载失败处理) · [资源生成工具](../src/tools/README.md)

使用现成的全量固件时，字库已随固件提供。自己编译时，构建脚本会分别准备**通用字体和黄历字体**。第一次编译请打开 ESP-IDF 终端，进入仓库根目录安装 [Python 依赖](../src/tools/requirements-fonts.txt)。

```sh
python -m pip install -r src/tools/requirements-fonts.txt
```

| 文字显示场景 | 字库或资源 |
| --- | --- |
| 启动、小字号和缺字回退 | `src/main/font_data.h` 内置 95 个 8×16 ASCII 字符和 6814 个 16×16 中文字符 |
| 4.2 寸密集界面、欢迎页、日历、待办和倒计时 | `src/main/calendar_font_data.h` 内置 16 px 位图，覆盖 ASCII 和常用 CJK 基本区 |
| 4.26 寸专用界面 | `src/main/ui426_font_data.inc` 内置 Noto Sans SC 位图 |
| 正文、标题、数字和黄历 | 构建生成的 `fontfs` 分区，内容见下表 |
| 网页画板和留言 | 浏览器可将本机字体渲染为图片后上传，无需把每款字体内置到设备 |

## 字体来源

- [通用字体脚本](../src/tools/fetch_open_fonts.py)准备霞鹜 975 圆体简体版和 Noto Sans Mono，分别提供主要字形和等宽字符等备用字形。
- [黄历字体脚本](../src/tools/fetch_almanac_font.py)从固定版本的 Noto Sans SC 可变字体提取所需字符，生成字重 700 的 `AlmanacSans700.ttf`。
- [内置小字生成脚本](../src/tools/gen_calendar_font.py)使用仓库内的 `src/tools/unifont.hex.gz`。内置字库已经随源码提交，日常构建无需手动运行这些生成脚本。

LXGW 和 Noto 字体采用 SIL Open Font License 1.1。[GNU Unifont](https://www.unifoundry.com/unifont/index.html) 16.0.02 提供 SIL OFL 1.1 或 GPLv2+ 含字体嵌入例外的双许可。下载缓存位于 `src/tools/fonts/`，由 Git 忽略。

## 分区与生成

按[构建规则](../CMakeLists.txt)，ESP-IDF 把 `src/spiffs_image/` 中的文件打包为 `build/fontfs.bin`。MEF 是设备读取的位图字库格式。下表中的 MEF 文件都在 `src/spiffs_image/fonts/`。

| 用途 | 文件 |
| --- | --- |
| 通用正文、列表、标题和数字 | `cjk24.mef`、`cjk32.mef` |
| 按黄历字符表生成的两档字库 | `almanac16.mef`、`almanac48.mef` |
| 由黄历专用字体生成的五档字库 | `alm16.mef`、`alm24.mef`、`alm32.mef`、`alm48.mef`、`almanac84.mef` |

字库分区还包含黄历数据 `almanac.bin`、预览字体、字形度量、清单及许可文件。通用小字改用内置位图时，移除 `cjk16.mef` 曾节省约 250 KB。当前构建会清理旧的 `cjk16.mef` 和 `cjk48.mef`，大字可缩放通用字形。表中的 16 px 和 48 px 文件只覆盖专用字符集。

[分区表](../partitions.csv)中的 `dual-ota-4m5-v1` 布局将 `fontfs` 放在 `0x940000`，大小为 `0x2E0000`（2.875 MiB）。两个应用槽共用这份字库。配置页和上传页的 SPIFFS 进度条只统计图库、画布等用户文件区。早期单应用版的地址不同，切换前请核对[分区与迁移说明](RELEASE.md)。

## 发布注意

不要用 Windows 系统字体（微软雅黑、黑体、宋体、等线等）生成公开固件资源。网页留言/画板可以让浏览器临时渲染用户本机字体成图片，但固件内置资源必须来自可再分发字体。若以后替换字体，应同时更新本文件、生成脚本说明和 release 合并说明。

## 下载失败处理

先看报错中的脚本名。**`MIAOO_FONT_SOURCE_DIR` 只供通用字体脚本使用。** 若编译机无法访问字体站点，需要同时准备以下两组文件。Python 依赖和 ESP-IDF 托管组件需要另行准备。

### 通用字体

`fetch_open_fonts.py` 会先尝试本地来源，联网时按顺序尝试 jsDelivr 镜像和 GitHub 原始文件。可从同版工程的缓存复制以下两个文件，或在能联网的电脑上下载，直接放进 `src/tools/fonts/noto/`。

- [LXGW975YuanSC-400W.ttf](https://cdn.jsdelivr.net/gh/lxgw/975maru@26.06.20/TTF/LXGW975YuanSC-400W.ttf)
- [NotoSansMono-Regular.ttf](https://cdn.jsdelivr.net/gh/notofonts/noto-fonts@main/hinted/ttf/NotoSansMono/NotoSansMono-Regular.ttf)

在 v2.4.4 标签的源码中，手动运行脚本时请在仓库根目录指定 `--out-dir src/tools/fonts/noto`，即使报错提示省略了 `src/`，也请按这个路径补齐文件。`main` 已修正默认缓存位置和失败提示，从其他目录运行时也能找到脚本旁的 `fonts/noto/`。

如果这两个文件已经在另一处目录，可在当前 PowerShell 窗口设置来源，让脚本复制到工程缓存。

```powershell
$env:MIAOO_FONT_SOURCE_DIR = Read-Host "请输入本地开源字体缓存目录"
```

### 黄历字体

`fetch_almanac_font.py` 单独访问 GitHub 原始文件。可在能联网的电脑上下载下表中的两个文件，或从同版工程的黄历缓存复制。放入 `src/tools/fonts/almanac/`，缺少目录时先创建它。

| 固定版本的源文件 | 缓存文件名 |
| --- | --- |
| [Noto Sans SC 可变字体](https://raw.githubusercontent.com/google/fonts/bd8f81ddb5c74d5c8897b36ad88b440266245103/ofl/notosanssc/NotoSansSC%5Bwght%5D.ttf) `NotoSansSC[wght].ttf` | `NotoSansSC-VF.ttf` |
| [OFL.txt](https://raw.githubusercontent.com/google/fonts/bd8f81ddb5c74d5c8897b36ad88b440266245103/ofl/notosanssc/OFL.txt) | `OFL.txt` |

脚本会验证两个文件的 SHA-256。若出现 `Pinned font/license hash mismatch`，请按报错路径替换对应文件，再试一次。保留原始文件字节和换行格式，不能用 `docs/licenses/AlmanacSans-OFL.txt` 替换上表中的许可文件。

### 检查缓存并继续编译

从仓库根目录逐行执行。前两行会检查缓存、按需联网准备缺失文件并生成字体子集。两行都成功后再编译。

```sh
python -B src/tools/fetch_open_fonts.py --out-dir src/tools/fonts/noto
python -B src/tools/fetch_almanac_font.py --out-dir src/tools/fonts/almanac
idf.py build
```
