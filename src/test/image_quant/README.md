# 图片量化与上传回归

按[编译步骤](../../../docs/RELEASE.md)完成一次构建，确保仓库根目录的 `managed_components/` 已有 libpng、zlib 和 esp_new_jpeg。然后在同一份工程的根目录按[运行说明](#run)执行主机测试。只跑这个脚本无需 Node.js、浏览器或开发板。

[完整测试入口](../README.md) · [面板选择](../../../docs/panel-guide.md) · [四色图片模式记录](../../../docs/notes/jd-four-color-images.md)

早期工作区预览服务和 JD75 专项回归脚本未随当前公开源码提供。现有[网页模拟用例](../README.md#设备网页)和[图片处理测试](../README.md#图片处理)各自覆盖的范围见测试入口。

主机模拟只能检查图像数据。实际的灰阶、闪烁、残影和色偏需要在对应面板上观察。

## Host test implementation

These tests include the entire current `src/main/image_convert.c` in the test
translation unit and link the real `src/main/lodepng.c` and `src/main/image_png_decode.c`. ESP allocation, logging,
timer, and panel selection are stubbed. JPEG ROM decoding is unavailable on
the host; its production output callbacks and band flushing are tested with
decoded MCU blocks. No quantizer implementation is copied into the tests.

## Standard four-color profiles

| Exact panel | Chromatic BW threshold | Chromatic FS gain | Red gain | Yellow gain |
| --- | ---: | ---: | ---: | ---: |
| JD79665 ID34 | 104 | 192/256 | 280/256 | 288/256 |
| JD79668 ID37 | 104 | 256/256 | 256/256 | 256/256 |

Each has its own explicit profile. Both use source RGB max-minus-min <=20 for
neutral classification, threshold 128 and full 256/256 serpentine FS for neutral
tones. Target profiles retain Q4 residual precision and mirror 7/3/5/1 diffusion
on odd destination rows. Exact source black and white absorb incoming error and
remain exact. The Bayer fallback uses bin-centered thresholds `bayer8 + 2` for
neutrals, without the legacy -40 or chromatic BW offset. Color planes are exclusive.

Exact prequantized PNGs are packed before quantization with no second dither.
For these two IDs only, non-extreme neutrals no longer qualify as prequantized,
and the loose BW threshold heuristic is bypassed. Other IDs retain their old
profile and PNG heuristics; E6 retains its palette and separate FS/nearest paths.

## Run

在 Linux 或 WSL 中按[主机环境说明](../README.md#驱动与存储)准备 GCC、CMake 和 Ninja。以下两种运行方式任选其一。在 Windows PowerShell 中，若 WSL 发行版名为 `Ubuntu`，可从仓库根目录执行以下命令。

```powershell
wsl -d Ubuntu --exec sh src/test/image_quant/run.sh
```

在 Linux 或 WSL 终端中，从仓库根目录运行以下命令。

```sh
sh src/test/image_quant/run.sh
```

脚本在临时目录依次构建 `IMAGE_QUANT_OFFICIAL=OFF` 和 `ON` 两种主机测试，启用 AddressSanitizer 和 UBSan，Release 构建也保留断言。两次 CTest 都应通过。若第一组通过、第二组提示 `Resolve the pinned IDF components`，请先检查当前工程的 `managed_components/`。脚本本身不会编译固件。

## Coverage

- All 256 grayscale patches: monotonic white-dot density and simulated luminance
  within 3/255 of source, including exact all-black and all-white endpoints.
- Explicit ID34/ID37 gains, 104/128 judgment, source-chroma boundary at 20/21,
  mirrored diffusion weights and undiminished neutral error gain.
- Near-neutral ramps adjacent to saturated red/yellow, sharp black/white borders,
  incoming error, stale accent bits, exclusive planes and saturated color coverage.
- Real encoded PNG memory/file conversion at 800x480 and 400x300, including gray
  extremes previously flattened by PNG heuristics, a mostly-white image with a
  tonal ramp that satisfies the old threshold-only heuristic, and exact
  prequantized planes.
- Injected FS allocation failures verify the actual PNG and BMP Bayer fallback.
- Real BMP decoding and production JPEG MCU callbacks across odd band boundaries.
- Pre-change production output fingerprints for every other numeric panel ID at
  identical 400x300 geometry/capabilities, including E6 FS and nearest output.
  The fixture combines a gray ramp, saturated red/yellow, borders and seeded RGB.

The dot-density luminance model assumes ideal black=0 and white=255; these are
software regression checks, not measured reflectance or a guarantee of panel
quality. Waveforms, voltages and physical panel testing are outside this change.

The yellow-message regression also checks the browser ink RGB `[255,232,0]`
on ID34/37/43/44 with thin stroke masks. Real encoded PNGs are decoded through
both the raw-file and `image_convert_to_epd_fb()` production paths, then all
available bit planes are compared. Framebuffer allocation is a host stub;
packing and decoding are not copied. ASan/UBSan cover cleanup on completion.
