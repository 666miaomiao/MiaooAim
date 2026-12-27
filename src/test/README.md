# 融合版软件测试

[编译工程](../../docs/RELEASE.md) · [驱动测试说明](epd/README.md) · [面板选型](../../docs/panel-guide.md)

| 修改内容 | 优先验证 |
| --- | --- |
| 面板驱动 | [驱动故障模拟](epd/README.md)、配置暂存与重启 |
| 设备网页 | 选屏、灰阶上传及刷新偏好三项浏览器用例 |
| 图片转换 | [图片量化回归](image_quant/README.md)及图片标记 |
| 文件存储 | [首次挂载测试](spiffs/run_tests.py) |
| 设备统计 | [断网、跨日与写入失败](device_usage/run.py) |

下面的每组命令都从仓库根目录开始，即同时包含 `CMakeLists.txt` 和 `src/` 的目录。按改动选择测试即可。驱动模拟和网页用例可在没有开发板的电脑上运行。旧适配记录中提到的部分 `src/test/web/` 脚本未随公开源码提供，当前可运行的网页用例在 `src/test/ux/`。

## 从仓库根目录检查

运行 `python -B src/test/tools/test_fetch_open_fonts.py` 可离线核对字库缓存路径和失败提示。在装有 GCC、ASan、UBSan 和 `libcrypto.so.3` 的 Linux 或 WSL 终端运行 `python3 -B src/test/device_usage/run.py`，可模拟统计成功后写入失败、离线补写、跨日和重启，全程不向服务器发送请求。

在 ESP-IDF 终端中，面板表和画布图标可直接检查。以下命令只比对已提交的生成文件。

```sh
python -B src/tools/generate_panel_catalog.py --check
python -B src/tools/generate_canvas_icons.py --check
```

网页资源由构建过程自动生成。按[编译教程](../../docs/RELEASE.md)完成 `idf.py build` 后，在同一 Python 环境检查 `build/generated-http/http_static_generated.inc`。

```sh
python -B src/tools/generate_http_assets.py --check
```

若使用 `idf.py -B build-clean build`，请改用下面这条检查命令。省略 `--out` 会检查默认的 `build/`，可能读到旧文件。检查成功时脚本会打印资源数量、原始字节数和压缩字节数。

```sh
python -B src/tools/generate_http_assets.py --check --out build-clean/generated-http/http_static_generated.inc
```

## 驱动与存储

在 Linux 或 WSL 的终端中执行。需要 GCC（含 `cc` 命令和 ASan、UBSan 运行库）、CMake、Ninja 及 Python 3。Windows 上可在 Ubuntu WSL 中进入同一份工程，确认能看到 `src/test/epd/CMakeLists.txt`。Ubuntu 缺少工具时，可用 `sudo apt install build-essential cmake ninja-build python3` 安装。

```sh
cmake -S src/test/epd -B output/epd -G Ninja
cmake --build output/epd --parallel 2
ctest --test-dir output/epd --output-on-failure
python3 -B src/test/epd/run_panel_stage.py
python3 -B src/test/spiffs/run_tests.py
```

`ctest` 应报告全部通过，其中 `epd_unified` 验证 58 个型号、9 款可倒置面板、旧 ID 39 和切换屏幕后方向设置的隔离。随后两条 Python 命令分别检查配置暂存与重启、用户文件区首次挂载。驱动套件还覆盖 BUSY 超时、关电与失败重试。主机模拟无法代替实屏画质和电气验证。

## 设备网页

先安装带 npm 的 Node.js。下面的示例一次准备浏览器测试所需的 Playwright 和 Chromium，以及图片对照工具所需的 `sharp`。只测网页时可省略 `sharp`。只生成图片对照时，第一行仅安装 `sharp`，跳过第二行。已在当前环境装好依赖即可跳过安装。

```sh
npm install --prefix . --no-save --package-lock=false playwright sharp
npx playwright install chromium
```

安装与运行请使用同一平台的 Node.js。若还要运行下一节的图片测试，建议统一在 Linux 或 WSL 中安装和执行，避免混用 Windows 和 Linux 的 `sharp` 二进制文件。Linux 上若提示 Chromium 缺少系统库，可运行 `npx playwright install --with-deps chromium`。

以下三个用例会启动 Chromium 并模拟设备接口，无需设备 IP 或本地网页服务器。

```sh
node src/test/ux/unified_panels.cjs
node src/test/ux/jd37_tone.cjs
node src/test/ux/jd37_refresh.cjs
```

| 脚本 | 核对内容 |
| --- | --- |
| `unified_panels.cjs` | 选屏、正常与倒置、旧配置和窄屏布局 |
| `jd37_tone.cjs` | 16 阶、人像、净背景、上传标记与兼容回退 |
| `jd37_refresh.cjs` | 时钟智能刷新偏好的读取和保存 |

## 图片处理

先完成一次 ESP-IDF 编译，让仓库根目录的 `managed_components/` 中有对应版本的 libpng、zlib 和 esp_new_jpeg。按[驱动与存储](#驱动与存储)准备主机工具，并按[设备网页](#设备网页)准备 Node.js 和 `sharp`。只运行[图片量化回归](image_quant/README.md)可跳过 Node.js 和浏览器依赖。

以下命令在 Linux 或 WSL 中依次执行。第一行切换到 `src/`，后面的路径都以它为起点。`profile_test.cjs` 会读取上一步生成的 JSON 和相对当前目录的测试文件。

```sh
cd src
mkdir -p output/host-tests
sh test/editor/probe.sh > output/host-tests/image-profiles.json
node test/editor/profile_test.cjs
sh test/image_quant/run.sh
node tools/jd42_photo_compare.mjs
python3 -B test/image_quant/run_jd42_generated.py
```

最后两行先生成 ID 37 对照图，再用两种解码配置验证生成的 PNG。若提示缺少或过期的对照图，请在 `src/` 下重新运行 `node tools/jd42_photo_compare.mjs`。
