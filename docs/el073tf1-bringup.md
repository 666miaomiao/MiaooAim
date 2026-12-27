# EL073TF1 / ED2208-GCA · 7.3 寸六色屏

> 本文保留面板适配记录。部分历史测试脚本只用于内部验证，社区版可执行的测试见[测试说明](../src/test/README.md)。

选择 **ID 54 · EL073TF1 / ED2208-GCA · 7.3 寸六色 · 800×480**，使用全刷。按实际排线与适配板核对。[ID 55 AC073TC1 / P730010](p730010-bringup.md) 也是 800×480，但它使用七色编码。

图片偏淡时，先在「上传 → 图片工作区 → 色彩」中比较「标准 Q4」和[其他六色算法](notes/el073tf1-upload-algorithms.md)，每次选择同一张原图。这里的混色依靠网点；灰度、肤色等中间色并非新增的原生墨色。目录将 ID 54 列为参考适配，不能由网页预览推断实际色准。

## Scope and Evidence

This is a display-only integration for the user's EL073TF1 panel and already
connected 50-pin adapter. It is not the EL057TD1 panel investigated earlier.
No device was connected, flashed, reconfigured or powered by the agent.

- Photo label: `EL073TF1`, `ED2208-GCA`, `C6-A9`.
- [E Ink tentative specification hosted by Seeed](https://files.seeedstudio.com/wiki/Other_Display/7.3-E6-color/7.3_E6_eInk_%20Display_%20module_%20Datasheet.pdf):
  800x480, 7.3 inches, six pigments, 50-pin FPC, SPI and active-low BUSY_N.
- [OKRA product specification](https://www.okratechnologies.com/e-ink-display-0730-spectra6.html):
  the same panel family, Spectra 6 and SPI. Its quoted refresh time is a product
  specification, not a measurement of this adapter or firmware.
- [Zephyr ED2208-GCA driver](https://github.com/zephyrproject-rtos/zephyr/blob/main/drivers/display/display_ed2208_gca.c)
  and [palette definitions](https://github.com/zephyrproject-rtos/zephyr/blob/main/include/zephyr/drivers/display/ed2208-gca.h),
  inspected 2026-10-16: references for register values and six-color wire codes.
  Reference source is Copyright (c) 2026 The Zephyr Project Contributors,
  Apache-2.0. The MSP implementation uses its own SPI, allocation, error and
  BUSY-state handling; it does not import the Zephyr driver or a GPL driver.

The tentative 2023 specification lists refresh data `0x01`, while the inspected
Zephyr implementation uses `0x12, 0x00`. This implementation follows the latter
reference sequence. This difference is recorded explicitly; do not alternate
command parameters or waveforms automatically on the user's panel.

## Selection and Format

- Web device configuration: **ID 54, EL073TF1 / ED2208-GCA, 800x480, six-color**.
- menuconfig: `MiaooAim screen defaults -> Default screen model -> ID 54`.
  Existing NVS screen selection still takes precedence; the factory default is
  not changed by adding this driver.
- BUSY_N: idle high (`1`), busy low (`0`). Like the existing E6 profiles, the
  driver uses the panel's fixed polarity even if a stale low-level setting exists.
- SPI: existing MSP mode 0, 2 MHz transport and GPIO assignments are unchanged.
- Image profile: `e6-el073tf1-v1`; black, white, red, yellow, blue and green.
- Application buffers/files retain the existing B/R/Y/blue/green 1bpp planes:
  48,000 bytes per plane. Wire data is separate: 4bpp, left pixel in the high
  nibble, 400 bytes per row, 480 rows, **192,000 bytes per complete frame**.
- Wire color codes: black 0, white 1, yellow 2, red 3, blue 5, green 6.
  No code 4, compact two-pass packing, rotation, or mirrored RAM mapping is used.

## Refresh and Failure Handling

Only full refresh is enabled. Requested fast/partial updates fall back to full.
Boot configures the panel without turning on its drive voltages. Once frame
storage is ready, display sends power-on, waits for BUSY, sends a complete frame,
refreshes, waits for BUSY, powers off, waits again, then sleeps with `0x07/A5`.
The next frame must reset and initialize again.

Power-on, refresh and power-off must each actually enter BUSY and return idle.
A permanently high line is not reported as a successful instantaneous refresh.
The 800 ms busy-assertion limit, 5 s power-stage limits and 120 s refresh ceiling
are software failure bounds, not delays that force a slow panel to finish.
No `0x71` status probe, custom LUT or speculative VCOM tuning is sent.

Files preload each available plane once before power-on, avoiding per-row
SPIFFS seeks. PSRAM allocation may fall back to the ordinary heap. Insufficient
memory or a truncated file returns an error; no incomplete image is refreshed.
SPI/GPIO/BUSY failure invalidates initialization and does not report completion.
The existing display mutex and epoch arbitration still control every public path.

## Software Checks and First Real-Panel Test

Host checks cover full wire-byte equality between framebuffer and file input,
all six inks, row boundaries and corners, missing optional planes, allocation and
SPI failures, stuck/missing BUSY, a 55-second simulated refresh, consecutive
frames, white clear, and an epoch cancelled before hardware I/O. The image tests
exercise native 800x480 six-color PNG input through the production converter.
Browser checks use loopback fixtures only, not the user's device.

These checks do not establish physical color, scan direction, refresh quality,
or electrical compatibility. After separately authorized USB flashing, select
ID 54 and BUSY=1, then display the existing test pattern once. It has six bands
(black/white/red/yellow/blue/green) and TL/TR/BL/BR corner marks. Check the entire
border, colors and orientation. Next display two different images and retain
the `EL073TF1` init, frame byte count, BUSY and completion logs. Stop testing if
a timeout occurs. Do not cycle through unrelated panel drivers.

This earlier adaptation used the historical single-app USB layout.
For the 2.4.4 dual-slot layout, follow the [USB migration guide](RELEASE.md).
Back up user data before changing layouts. An application image alone cannot migrate partitions.

## Validation Record: 2026-10-16

- EPD production-driver host suite: passed with ASan/UBSan, including ID 54.
- Production image conversion and framebuffer primitive host suites: passed
  with ASan/UBSan. Host allocation fakes are not a measurement of ESP32 heap use.
- Browser image-profile checks: 27 passed, including the new six-color profile.
- Config page: six desktop/mobile viewport sizes passed. The EL073TF1 editor
  passed at 1440 and 390 pixels; submitted PNG pixels matched the preview.
- Canvas and message pages: blue/green work with legacy responses lacking
  `image_profile`. No requests were sent to a real device.
  six-color processing parity; no paid image API was called.
- Documentation/resource checks and tracked-file whitespace checks: passed.
- Final ESP-IDF 5.5.4 build exited 0; application is 2,997,264 bytes. The 9 MiB
  application partition has 6,439,920 bytes free. Offline fontfs reconstruction
  matches the built image. Existing unused IST7601 helper warnings remain;
  framebuffer host tests also retain existing signedness warnings in fb_import.
- No physical refresh, serial access, USB write or production deployment done.

## ID 54 Reference-Color Correction

The first ID 54 profile reused the legacy 3.7-inch E6 quantizer. The user's
source image and browser screenshot exposed two software errors: a radius-90
solid-ink matcher locked cyan to green and orange to red, and diffusion used a
darker reference palette while emitting different, brighter RGB values.

ID 54 now uses a separate serpentine, Q4 fixed-point RGB error diffuser. Only
exact native ink values are anchored; photo colors mix inks. Matching and error
feedback use the same six reference values. Neutral source colors stay in B/W,
without clipping all near-white and near-black pixels. This is a reference-RGB
software correction, not a measured reflectance/ICC profile. Cyan remains
limited by the six-ink gamut. There is no physical white-point, saturation or
waveform tuning without real-panel evidence.

The browser Worker, synchronous fallback and local image processor use the
same JS implementation. The device's default FS path matches the JS core's
pixels for identical RGB input, with a shared synthetic fixture fingerprint
`c79595740ed826a4`. Decoder/resizer differences are not covered by that statement.
The existing low-memory nearest-color fallback uses the same reference palette.
PNG passthrough for this panel accepts exact native inks and the known server
calendar ink values, not arbitrary cyan/orange/gray photo swatches. The separate
near-BW threshold shortcut is disabled too, preserving dark/light gray PNGs. Older panel
IDs keep their original algorithms. Wire codes and refresh sequencing do not change.

Checks include `src/test/editor/el073_color_test.cjs`, the image-conversion host
suite, the editor's existing legacy-profile tests,
and the browser EL073TF1 regression with mixed colors. The new JS test is in
`src/tools/run_host_tests.ps1`. Tests need no private customer image or paid API.

For a local reference image and an 800x480 native-ink diagnostic chart:

```text
node src/tools/el073_color_preview.cjs <local-image-path> [output-directory]
```

This writes `source.png`, `corrected.png`, `calibration.png`, and
`calibration-48.png`. The first chart has
six solid inks, cyan/orange/skin/cream mixtures, and neutral grays. It can be
uploaded with the existing ID 54 firmware because the wire palette is unchanged.
Capture it straight-on in even light with the entire panel visible for the next
physical-color comparison. Camera white balance/exposure are not colorimeter data.

The 48-patch chart is spatially dithered using the six supported native inks.
It does not enable 48 native pixel states or prove 48 distinguishable colors on
the physical panel. No undocumented color codes, interrupted refreshes, new LUTs
or drive-voltage changes are used. The six-primary/dithering distinction is
described by Sharp and E Ink in [SID 2025 paper 92-4, section 2](https://sid.org/Portals/sid/Files/SID-Digest/docs/92-4.pdf).
