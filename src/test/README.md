# 融合版软件测试

[编译工程](../../docs/RELEASE.md) · [驱动测试说明](epd/README.md) · [面板选型](../../docs/panel-guide.md)

## 从仓库根目录检查

在 ESP-IDF 的 Python 环境中运行。网页资源检查读取编译生成的 `build/generated-http/http_static_generated.inc`，请先完成 `idf.py build`。仓库不再存放另一份网页压缩数组。

```sh
python -B src/tools/generate_panel_catalog.py --check
python -B src/tools/generate_canvas_icons.py --check
python -B src/tools/generate_http_assets.py --check
```

## 驱动与存储

Linux 或 WSL 环境需要 CMake、Ninja、Python 3 和 GCC。以下命令也从仓库根目录执行，只使用主机模拟。

```sh
cmake -S src/test/epd -B output/epd -G Ninja
cmake --build output/epd --parallel 2
ctest --test-dir output/epd --output-on-failure
python3 -B src/test/epd/run_panel_stage.py
python3 -B src/test/spiffs/run_tests.py
```

`epd_unified` 验证 58 个型号、9 款可倒置面板、旧 ID 39 和切换屏幕后方向设置的隔离。驱动套件还覆盖 BUSY 超时、关电与失败重试。主机模拟无法代替实屏画质和电气验证。

## 设备网页

准备 Node.js、Playwright 和 Chromium。三个浏览器用例使用本地模拟接口，不连接真实设备。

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

完成一次 ESP-IDF 编译以准备解码组件。在 Linux 或 WSL 中从仓库根目录运行以下命令。Node.js 还需能加载 `sharp` 才能生成对照照片。

```sh
cd src
mkdir -p output/host-tests
sh test/editor/probe.sh > output/host-tests/image-profiles.json
node test/editor/profile_test.cjs
sh test/image_quant/run.sh
node tools/jd42_photo_compare.mjs
python3 -B test/image_quant/run_jd42_generated.py
```
