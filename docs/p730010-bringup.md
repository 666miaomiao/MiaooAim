# AC073TC1 / P730010 · 7.3 寸七色屏

**当前选型**为 **ID 55 · AC073TC1 / P730010 · 7.3 寸七色 · 800×480**。相同分辨率的 [ID 54 EL073TF1](el073tf1-bringup.md) 是六色。按排线识别型号，不要按画面尺寸互换。已保存的 ID 55 保持不变。

样屏已出图，颜色和画质仍待验收。图像调整在「上传 → 图片工作区 → 色彩」完成，控制器方案在「设备配置 → 屏幕选择 → 驱动方案」中核对。请优先使用默认方案，先看原生色块，再用原图比较色彩和抖色。此屏使用全刷。

下文是研发记录，靠后的初期六色兼容测试和单应用构建数据仅供追溯。目前使用七色路径。首次安装请选[全屏版完整 BIN](download.md)。

## Hardware integration, 2026-10-22

ID 55 now means **AC073TC1 / P730010, 800x480, seven colors**, not the previous
ID54-compatible experiment. Its NVS numeric ID is unchanged. ID 54 remains
EL073TF1 six-color with its previous pixels and sequence. These notes record
driver work only. Installation instructions are in the [firmware guide](download.md).

The user's completed 35-second BUSY logs and pale/yellow display supersede the
earlier report of generally correct colors. Successful SPI/BUSY completion does
not prove correct ink colors. The supplied AC073TC1 / AB1024-GCA PDF and the
[PhotoPainter reference at aaa5498](https://github.com/waveshareteam/PhotoPainter/blob/aaa5498d07f76fe4351225a64ff6254c78c4e2cb/lib/e-Paper/EPD_7in3f.c)
are the implementation basis. The reference permission notice is retained in
[licenses/PhotoPainter-MIT.txt](licenses/PhotoPainter-MIT.txt).
PDF SHA256: `F6BB46678F8BA4A71C7CBEB10986158BC3FAC76B10E90027E25134BBA4F01BE2`.

## User-supplied panel references, 2026-10-21

The user supplied a local `7色水墨屏` folder with two archives and already
extracted source trees. Only source/text/image data was inspected; no bundled
program, flashing script, debugger or QC executable was run. Original files
were not changed. At that review date these references were not yet driver
selections; the subsequent QC adapter is documented below.

- `AC073TC1_sampleCode_20211119.7z`, SHA256
  `04ec283dc207b4636bffc91183d9dd8a5578cec67243892e7a136853759ff0e0`.
  Its `EL073.c` header states E Ink Holdings copyright, all rights reserved.
  This is not evidence of an MIT license or permission to redistribute it.
- `P730010-QC_大电流-Ncolor（增加蓝色画面）.rar`, SHA256
  `2619759def94ad30089376071d0dbceeb5c4eda3bcf90c48e1f3ff196b344a4a`.
  `Notes.txt` identifies test module P730010 (SPD1657A + N-color), platform
  P000000-TP1-D, V0, 2022-12-01, with horizontal image scanning. This is stronger
  model-specific source evidence, not a readback of this user's physical IC or
  proof that every P730010 revision uses the same settings.

Literal setup and sequencing comparison:

| Item | Existing Waveshare baseline | 2021 AC073TC1 sample | P730010 QC V0 |
| --- | --- | --- | --- |
| BTST2 `06` | `6F 1F 1F 22` | `6F 1F 16 25` | `6F 1F 16 25` |
| PLL `30` | `3C` | `02` | `08` |
| CDI `50` | `3F` | `3F` | `3F` |
| Reset | high20/low5/high20 ms + ready/settle | low at least 30 ms (source comment), then high | high30/low30/high30 ms |
| Refresh | `12/00` | `12/00` | `12/00` |
| After power-off | confirmed ready, immediate sleep command | sleep is separate | picture: 50 ms, solid fill: 5 ms, then `07/A5` |

The 2021 sample is NOT identical to the current Pimoroni adapter: the latter
uses CDI `37` and a different reset. The P730010-specific PLL `08` matches
neither existing selection. Do not infer a frequency, higher voltage, improved
color or safe board current solely from these byte values or the archive name.

Both supplied display sources write 192000 bytes to `10` before `04` power-on,
then `12/00`, then `02/00`, and wait while BUSY is low. The QC header explicitly
maps black0, white1, green2, blue3, red4, yellow5, orange6, consistent with the
existing packing. There is no native purple code in that header.

The 2021 MCU example uses 3-wire/9-bit software SPI (D/C in the bit stream);
the QC source actively drives a separate D/C pin with 8-bit software SPI and
microsecond bit delays. MCU GPIO speed settings are not a measurement of SPI
clock frequency. Neither host-specific transport should replace the ESP32 bus
unchanged. Both supplied BUSY loops are unbounded; retain this project's strict
bounded waits and error propagation in any port. `LargeCurent()` in the QC
main file controls test-fixture GPIOs for a current measurement; it is not an
ESP32 initialization function to copy into this project.

Private-source fingerprints: QC `User/Display_EPD_W21.c`
`c37b6af34d40e7d874fc436985fd71b43c78301fa89315aff6cc53e068bc8501`;
2021 `EL073.c`
`d4c3f91d6d9f4523a693aeed309ae6c0976e76b84337d17addd4910ce58b6060`.
Do not vendor the complete copyrighted packages or test image arrays without
checking redistribution permission.

The QC `Parttern/800x480_3bit_Ghost54_1.png` was decoded locally: 800x480,
exactly seven opaque canonical RGB colors (including orange `255,128,0`).
It is suitable for a native-ink control with neutral image settings.
`800x480_3bit_Ghost54_2.png` has 188 RGBA colors, including intermediate text
edges; despite its filename it is not an untouched seven-RGB control image.

The review identified the P730010 QC sequence as the next separately named,
opt-in candidate. No firmware source or hardware operation changed during
that material review; implementation followed on 2026-10-22 as described below.
Neither review nor software tests establish improved physical color.

## P730010 QC reference adapter, 2026-10-22

An independent third driver is implemented for ID55:
`CONFIG_MIAOOAIM_AC073_P730010_QC_EXPERIMENTAL`, reported as
**p730010-qc-v0-adapter-v1**. It uses the complete inspected QC initialization
table, including BTST2 `6F 1F 16 25`, PLL `08`, CDI `3F`, reset high30/low30/high30
ms, and a 1 ms settling interval after each successful BUSY-ready wait.
Frame write precedes power-on; refresh remains `12/00`, followed by `02/00`,
confirmed ready, 50 ms settling and `07/A5` sleep.

This adapts the QC **picture** path. The vendor solid-fill helper waits only
5 ms before sleep; this implementation consistently uses the picture path's
50 ms for all framebuffer transfers, including clear. QC transport now uses
the byte-framed adapter described below; baseline and Inky retain 2 MHz. Reset and
power waits remain bounded at 5 s; refresh is bounded at 120 s with busy-entry
checks, immediate return on ready, and error propagation. No test-fixture
GPIO/current-measurement code, OTP or undocumented LUT is imported.

The Waveshare baseline remains the initial default. This revision includes all
three drivers in every build; the Web selector below supersedes compile-time-only
selection. `menuconfig` now chooses the initial default only when there is no
valid saved driver. A saved Web choice has priority over that default.

ID54, image algorithms, seven ink codes, profile, partitions and version remain
unchanged. Baseline, Inky and QC host ASan/UBSan driver suites all passed,
including exact setup bytes/reset timing, ready settling, full-frame packing,
consecutive refreshes, BUSY/SPI/allocation errors and stale requests. The same
synthetic 192000-byte frame has CRC32 `01729b58` in all three builds. Browser
checks cover QC identity/timings, three themes, desktop/mobile, all ID55
algorithm/preset options and export/upload parity. No ESP-IDF build, hardware
operation or real-panel color acceptance was performed. Start real-panel
comparison with the unchanged seven-color control and neutral settings, then
the same original photo/composition; do not change driver and quantizer together.

## QC transport and short-delay repair, 2026-10-22

The user reported that the three driver choices still did not resolve physical
display quality. Reinspection of both private source trees confirmed that
Pimoroni is not a literal port of the 2021 `EL073.c`: that example uses 3-wire
9-bit transfers, PLL `02` and CDI `3F`, whereas Inky uses CDI `37` and a different
reset. Do not combine those transports or add an assumed native purple code.

The P730010 QC `User/Display_EPD_W21_spi.c` uses separate D/C, 8-bit software
SPI, 2 us half-bit delays, CS framing for every byte, and a 5 us data hold.
Its GPIO speed enum is not the measured SPI clock. Before this repair all
three project adapters shared 2 MHz row-burst transport; matching registers
alone did not reproduce the QC byte framing.

Only ID55 with QC selected now uses **qc-byte-spi-v1**:

- Mode-0 hardware SPI, configured at **250000 Hz**, one synchronous 8-bit
  transaction per command/data byte, using inline `SPI_TRANS_USE_TXDATA`.
- Half-duplex transmit-only mode enables one CS setup cycle and two hold cycles
  (nominally 4 us / 8 us at the configured clock), followed by at least 2 us
  software CS-high recovery. These deliberately conservative durations are an
  ESP32 adaptation, not a claim to reproduce every GPIO instruction of the
  original bit-banged program or a measured panel timing specification.
- Device reconfiguration is serialized by the display mutex. Removing/adding
  a device can fail explicitly; there is no silent fallback to the other clock.
  Leaving QC restores the regular 2 MHz transaction configuration. The QC
  inline path does not allocate a DMA bounce buffer for each byte.
- Baseline, Inky and other panels keep **row-spi-2mhz-v1** and their former
  burst sizes. Frame bytes, ink codes, quantizers, profile, gallery, partitions
  and voltage/register settings are unchanged by this transport repair.

There was also a confirmed timing bug: the current SDK config uses
`CONFIG_FREERTOS_HZ=100`; `pdMS_TO_TICKS(1)` and `(5)` become zero. The prior
host fixture used 1 ms ticks and did not expose this. ID55 reset/settling delays
now use an `esp_timer_get_time()` deadline: sleep for most of a long delay,
then finish the remainder with `esp_rom_delay_us`. The 1/5 ms pulses and minimum
long waits no longer disappear or finish early on a partial first tick. This
fix applies to all three ID55 adapters, not the shared delay of other panels;
the global RTOS tick rate is unchanged.

Selection ID **p730010-qc-v0-adapter-v1** and its saved NVS value remain stable.
After the user's new build/update, select QC in the Web page and verify:

```text
driver=p730010-qc-v0-adapter-v1 experimental=1 spi_hz=250000 transport=qc-byte-spi-v1
```

`/status`, `/version` and diagnostic replies additionally expose `transport`
and numeric `spi_hz`; the configuration page labels this a configured clock,
not a measured SCLK. Older replies without those fields still render. A log
showing only the old driver ID is not enough to verify this transport change.
Byte framing intentionally increases transfer time: wait for the full attempt
and do not repeatedly press diagnostic/display while it is active.

Use the existing seven-ink **clarity diagnostic** first. It generates native
framebuffer colors locally, without PNG decode, scaling or photo quantization.
Check completed white/black/blue/green bands under the same conditions before
comparing the same gallery picture. Software sends/counts are not a readback
of the controller's RAM and cannot prove physical ink accuracy.

Host tests cover every adapter under three build defaults, 192000-byte frame
equality/CRC, 192000 one-byte QC RAM transactions versus 480 row transactions,
250 kHz/CS flags, device-switch failures, mid-row failure, and 100/1000 Hz
control waits including partial first ticks. HTTP/browser tests cover the new
metadata. Physical SCLK/CS, throughput, supply, optical colors and real-panel
acceptance remain pending. The byte transport was a previously untested
difference, not an established cause of the user's pale/yellow display.
No firmware build, flashing, serial or production operation was performed.

The SPI transaction and CS-delay implementation follows
[ESP-IDF 5.5.4 SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-reference/peripherals/spi_master.html).
The original QC code and arrays remain private; they are not vendored here.

## Web driver selection, 2026-10-22

After the user's one-time firmware update, open **Device configuration -> Screen
settings**, select panel **ID55**, and use the **driver scheme** dropdown near
the panel model. Choices are Waveshare baseline, P730010 QC V0 (experimental),
and Pimoroni reference (experimental). Save/restart applies the selected adapter;
subsequent comparisons no longer need a different firmware build. No NVS/gallery

- `/panel_config` GET and POST responses include `active_ac073_driver`,
  `pending_ac073_driver` and fixed `ac073_driver_options`. The image profile
  remains `ac073tc1-7c-v1`; only ID55 uses the selected adapter.
- POST accepts an optional `ac073_driver` identity string for target ID55 only.
  Unknown identities, malformed types/non-integral panel numbers and driver
  changes for other panels return JSON 400 without writes. Legacy clients that
  omit the field preserve the saved driver. Other panels keep their prior inks,
  init and refresh behavior; switching away from ID55 retains its preference.
- Selection is stored as `epd/ac073_driver` (u8: baseline0, QC1, Pimoroni2),
  alongside the existing panel and BUSY settings. It never changes the active
  driver or BUSY polarity mid-session. Missing or invalid selection falls back
  to the build default; configuration read errors fail explicitly.
- Saving try-locks actual display I/O. A busy screen returns JSON 409; storage
  errors return 500 and do not report success. No hardware init/refresh occurs
  merely to preview or save the dropdown. Authentication still applies, but
  failed panel initialization does not disable configuration recovery: once
  the display mutex is released the user can correct model/BUSY/driver.
  A successful commit uses the validated identity in its response, without a
  second fallible NVS read that could misreport the committed save as failed.
- The delayed panel-reboot task obtains and retains the display mutex before
  restarting, so a refresh started during the delay can finish first. It then
  rechecks saved versus active settings: if the user has reverted, it releases
  the lock and skips the stale reboot. A read error also prevents that reboot.
  Failure to create the reboot task leaves saved settings pending and tells the
  user to restart manually.
- The page displays active/pending choices separately, supports reverting to
  the current driver, preserves form input on save errors, and disables the
  driver selector if the API lacks its required fields or loading fails. On
  older firmware it does not invent or submit a driver choice.

Software checks cover all three runtime adapters under each of three build
defaults with ASan/UBSan, NVS selection/error paths, strict HTTP JSON parsing,
busy/restart ordering, pending/revert behavior, and desktop/mobile in all three
themes. The HTTP runner checks 104 JSON fixtures using real cJSON, including
failed-init recovery and successful commits without a post-commit read.
Same-frame CRC remains `01729b58` for every adapter. Real-panel color
and timing comparison is still pending. No ESP-IDF build, flashing, serial or
production operation was performed; compilation remains user-owned.

## Original compile-time comparison, 2026-10-21

The default remains **ac073-waveshare-v1**. An opt-in
**ac073-inky-a-adapter-v1** is available for ID55 only. It is not a color fix
accepted on P730010, and does not modify the image profile, algorithms, ink
semantics, saved panel ID, firmware version or partitions. No automatic driver
fallback, voltage search or second refresh attempt is performed.

Sources are pinned rather than fetched during a build:

- Baseline: PhotoPainter `aaa5498d07f76fe4351225a64ff6254c78c4e2cb`, linked above.
- Candidate: [Pimoroni Inky AC073TC1A at 9acece6](https://github.com/pimoroni/inky/blob/9acece6cd0f82d0bda433ba3429fbccca28e4504/inky/inky_ac073tc1a.py),
  with its [MIT notice](licenses/Pimoroni-Inky-MIT.txt). AC073TC1A is not proof
  of an exact P730010-MF1-A panel match.
- [Waveshare fading correction 8be47b2](https://github.com/waveshareteam/e-Paper/commit/8be47b27f1a6808fd82ea9ceeac04c172e4ee9a8)
  changes BTST2 `6F 1F 16 25` to `6F 1F 1F 22`, and PLL `02` to `3C`.
  The baseline already includes these settings; reverting them is not assumed
  to improve color. GxEPD2 and Rust drivers were cross-references, not imported.

The candidate ports the complete Inky setup table: BTST2 `6F 1F 16 25`,
PLL `02`, and white-border CDI `(1 << 5) | 17 = 37`; other setup entries match
the pinned source. Its reset is low100/high100/low100/high, followed by a
deterministic 1000 ms settling interval and a bounded ready check.

Intentional MCU-adapter differences, not hidden parameter mixing:

- Both variants retain the project's existing mode-0 **2 MHz** SPI bus; Inky
  uses 5 MHz on its Raspberry Pi host. No other panel's SPI configuration changes.
- Inky's reset wait can warn and continue after one second. The adapter uses
  the explicit settling interval above and returns an error on a stuck BUSY.
- Both retain low-busy/high-idle assertion checks and bounded 5 s power/reset,
  120 s refresh waits, returning as soon as ready. A timeout never counts as
  optical success or causes a retry with the other driver.
- Both write RAM before power-on and use refresh `12/00`, then power-off
  `02/00`. After confirmed power-off, the adapter sends `07/A5` to retain this
  project's low-power policy; Inky's `_update` itself does not send deep sleep.

### Original selection method (superseded)

The original comparison required `menuconfig` and rebuilding for each driver.
The current Web selector above replaces that workflow. `menuconfig` retains the
choice as a first-boot default; it does not override a saved Web selection.
There is no network upgrade; use the Web baseline option for normal comparisons,
or your own USB recovery workflow when the device cannot start.

### Read-only diagnostics

`/status` and `/version` add `epd_driver` (null on other panels). Its `id` and
`experimental` identify the active adapter independently from
`image_profile.id=ac073tc1-7c-v1`. `/version` supplies identity only. `/status`
tries the display mutex without waiting: `last_frame` is null while display I/O
is active, before the first completed driver attempt, or after changing panels.
No partial snapshot or cached successful frame is substituted while busy.

The diagnostic fields themselves remain read-only, separate from the new saved
selection dropdown. The diagnostic POST captures that call's snapshot while
holding the display lock; a superseded queued request is rejected before GPIO/SPI.

Each accepted ID55 attempt records a sequence number, result, frame bytes,
CRC32/ISO-HDLC and ink-pixel counts in wire-code order. CRC and counts cover
only rows whose SPI call succeeded; a failed transaction may have physically
sent a partial row, which software cannot measure. A full frame is 192000 bytes
and 384000 pixels. `frame_complete=true` means frame transfer completed, not
that refresh, power-off, sleep or actual color succeeded; inspect `result` too.
Allocation failure replaces the previous good snapshot with an incomplete,
failed attempt. Stale requests rejected before entering display I/O have no
new frame record.

Timing is in microseconds: init includes reset/setup, pack includes CRC and
counts, SPI includes RAM-write command/data, then power-on/refresh/power-off.
Total covers the driver attempt including sleep, not HTTP receipt, PNG decoding
or all caller cleanup. Init can be zero if boot already initialized the panel.
The CRC uses the ESP ROM streaming implementation and the existing 400-byte
DMA row; diagnostics do not allocate another 192000-byte image buffer.

Compare the same built-in seven-ink chart or the same exported native seven-ink
PNG across Web driver selections. Freeze all image settings. Record driver ID, frame CRC,
length, ink counts, temperature, lighting and a completed-refresh photo.
CRC/counts must match before interpreting an optical difference as a driver
effect. Test white/black/blue/green first, then two images; do not repeatedly
refresh an abnormal panel or compensate a wrong solid ink by changing photos.

Software verification covers each actual compiled variant under ASan/UBSan,
full setup/reset/refresh order, known CRC vector, same frame bytes, row failure,
55 s BUSY, timeout, allocation failure replacing a good frame, nonblocking
snapshots, panel changes and supersession. HTTP tests use the production
serializer/handlers, including version identity, JSON bounds and errors.
These checks do not establish real-panel color or performance. Firmware
compilation and physical comparison remain user-owned.

2026-10-21 software results: both compiled host variants passed the full EPD
ASan/UBSan suite, with the fixed synthetic frame CRC `01729b58` and 192000
identical bytes. The production HTTP handler suite passed; all 14 diagnostic
and version responses parsed as JSON. Kconfig parsing verified baseline default,
experimental opt-in and mutual exclusion. AC073 conversion parity and all 16
EL073 color checks passed. Browser fixtures passed for IDs54/55 at 1440/390 px,
all three themes; the added read-only panel also passed 360-1440 px layout and
plain-text/error/busy-state checks. Public resource/route/partition checks
passed. Historical release-package checks do not validate a new build. No
ESP-IDF application build, packaging, serial access or flashing was performed.

## Driver contract

- Independent initialization: reset high20/low5/high20 ms, ready wait and 30 ms
  settling; `0x06=6F 1F 1F 22`, `0x30=3C`, `0x84=00`, plus the complete reference table.
- Wire codes: black0, white1, green2, blue3, red4, yellow5, orange6. Code7 is
  unavailable and never emitted. Purple uses red/blue mixing, not a new ink.
- `0x10` frame write precedes `0x04` power-on; then `0x12/00` refresh,
  `0x02/00` power-off and `0x07/A5` sleep. One row-major frame is 192000 bytes;
  the left pixel is the high nibble.
- **Deliberate reference difference:** the PDF lists `0x12/01`; this revision
  chooses `0x12/00` from PhotoPainter's complete sequence. No automatic alternate
  sequence, LUT guessing or voltage experiments.
- BUSY low=busy/high=ready, assertion required for power/refresh phases. Bounded
  waits are 5 s for power and reset, 120 s for refresh, returning immediately
  when ready. Timeout/SPI/allocation/stale-epoch failures do not commit success.

## Image contract

Profile `ac073tc1-7c-v1`, `color_type=e7`, semantic order
black/white/red/yellow/blue/green/orange:
`000000 FFFFFF FF0000 FFFF00 0000FF 00FF00 FF8000`.
These are semantic RGB values, not measured panel reflectance.

Raw framebuffer order is black/red/yellow/blue/green/orange. Orange is an
independent 48000-byte plane allocated only for ID55; full raw storage is 288000
bytes. Existing one-to-five-plane files zero-fill missing planes; incomplete or
oversized seven-color raw files fail. Old six-color and calendar PNG inks map
semantically without rewriting gallery images. Original lost detail requires
uploading the original photo again.

Native PNGs retain the libpng one-decode/no-full-RGBA path. General PNG/JPEG/BMP
conversion uses the seven-color quantizer; JPEG host tests validate adapters and
MCU boundaries, not actual Espressif silicon decoding.

Default is serpentine fixed-point Floyd-Steinberg with neutral tone settings.
Near-neutral means chroma <=16 and chroma/max <=0.4; pure gray is always neutral.
Neutral pixels use black/white and luminance-only diffusion. All four algorithm
choices and four presets remain available. Old ID55 tuning is invalidated by
the profile change. Live composition is preserved. The firmware default
matches the tested browser output pixel for pixel.

profile. Use a new task after switching profiles.

## Optional noise reduction, 2026-10-20 follow-up

The supplied white-background original is 2048x1152 RGB, not transparent white.
Sampled background values are about 234-238. Faithful seven-ink halftoning
represents that light gray with black dots; it is not a PNG decoder failure.

The upload workspace now adds two **ID55/e7-only** choices:

- Effect preset **low-noise illustration** (`lowNoise` / `低噪插画`): retains the
  selected algorithm and neutral tone settings, sets grain suppression to 70.
- Algorithm **OpenDisplay Atkinson** (`opendisplay-atkinson`): runs the existing
  pinned MIT OpenDisplay 6.1.1 implementation in a Worker. No new vendor bundle,
  CDN, model, paid API or firmware-side algorithm is added.

Recommended starting point for this image is **natural seven-color FS +
low-noise illustration**. Grain suppression is reversible from 0 to 100.
Zero preserves the previous Q4 pixels and its C/JS fingerprint. The natural
default and existing saved preferences are not silently replaced.

Suppression uses a bounded near-neutral endpoint curve before quantization:
at strength s (0-1), highlights above 208 are stretched toward white with slope
47/(47-32s), and shadows below 48 toward black with slope 48/(48-12s). Midtones
and pixels outside the existing neutral gate are not adjusted. There is no
whole-image blur. Native seven-ink PNGs and legacy semantic-ink PNGs still pass
through unchanged in neutral tone settings.

This intentionally removes light-gray paper shading and some faint neutral
detail; it is **not a lossless color improvement or object/background detector**.
Use natural / suppression 0 when that shading matters. Atkinson is a contrast
trade-off: its reduced diffusion can make the image cleaner but can flatten
highlights and increase skin-tone error, so it is optional rather than default.

Also corrected the seven-color OpenDisplay adapter: neutral regions formerly
used an unconditional Bayer8 postpass for every choice. They now use the
selected upstream diffusion kernel on a BW-only layer. This keeps gray neutral
without forcing a grid texture. DBS retains its Burkes neutral kernel; its
two-pass color refinement remains bounded. Extra BW processing stays in the
Worker; the adapter adds one panel-sized RGBA scratch buffer plus the upstream
library's working buffers, not device PSRAM.

References reviewed:

- [OpenDisplay, pinned commit 778a9638](https://github.com/OpenDisplay/epaper-dithering/blob/778a9638c377894ec417523db2e96b526adbf08b/packages/javascript/README.md):
  seven-color/custom palettes, Atkinson, Worker execution and DBS trade-offs.
  The existing bundle retains MIT and third-party notices.
- [EPD Optimize, commit 8643a930](https://github.com/paperlesspaper/epdoptimize/blob/8643a930af4ba7f8262568eec6bb794bd5df6e0f/README.md):
  white preservation, low-noise intent and edge-aware processing. Reviewed as
  design context only; no code/assets from this Apache-licensed project were
  copied or bundled, and no other panel's measured color palette was adopted.

Local comparison (`node src/tools/ac073_noise_compare.cjs INPUT`) uses 800x480
contain for every option and writes only ignored output:

| Sample | Natural FS | Low-noise FS | Low-noise Atkinson |
| --- | ---: | ---: | ---: |
| Left paper, nonwhite pixels | 6.380% | 0% | 0% |
| Right paper, nonwhite pixels | 6.886% | 0% | 0% |
| Skin patch, mean RGB error | 1.347 | 1.785 | 18.439 |

Region coordinates and full parameters are in `output/ac073-noise/metrics.json`.
The paper's mean RGB error rises intentionally because light gray is mapped to
white. The original image is not changed or committed. The comparison and
browser checks are software evidence only, not real-panel color calibration.
The C driver, color codes, default native conversion, version and partitions
are unchanged in this follow-up; firmware compilation remains user-owned.

## Hair hue investigation, 2026-10-20

The later 1048x741 original has muted blue hair. A common source color in the
rectangle x=520..639, y=60..159 is RGB (123,153,207). A controlled 128x128
constant-color test with natural/default settings gives:

| Ink coverage | ID54 six-color | ID55 seven-color |
| --- | ---: | ---: |
| White | 41.46% | 43.27% |
| Blue | 53.10% | 38.04% |
| Green | 2.76% | 12.24% |
| Yellow | 0% | 3.91% |
| Orange | unavailable | 1.12% |

These are local software counts, **not a capture of the user's transmitted
frame**; the actual chosen algorithm/settings were not supplied. Nevertheless,
the larger green/yellow contribution is a concrete candidate for the reported
cyan/green cast. Canonical e7 RGB currently serves as both output encoding and
matching palette. It is not a physical calibration.

Re-inspected the retained PDF page 19 (printed page 16) optical table: at 24 C,
nominal Lab is blue (28.0,9.2,-25.0), green (38.3,-26.0,13.4),
white (70.6,-0.4,2.4); typical white reflectance 41%, update time 30 s.
These are measured optical quantities, not RGB byte triplets. The table uses
45-degree illumination / perpendicular detection and White -> Black -> White
-> Picture conditioning. That measurement sequence is not an instruction to
add four full refreshes to every upload. The original WeChat temporary PDF
path is no longer present; retained page images and extracted text were used.

Wire blue=3 and green=2 still match the pinned PhotoPainter reference. The
known refresh-data discrepancy (PDF 01 versus PhotoPainter 00) remains recorded;
BUSY success alone does not validate the optical result. No electrical/init/
waveform changes were made in this investigation.

Next physical discriminator: show the existing un-dithered seven-ink chart,
especially separate black/white/blue/green, in neutral lighting. If the blue
swatch itself is wrong, investigate panel/reference/timing/power first. If
solid inks are correct but this photo is wrong, develop a separate matching
palette and gamut mapping based on the PDF's nominal optical data, then verify
against real-panel measurements. Do not silently replace canonical export RGB
with appearance colors or claim a phone photograph is a colorimeter reading.

## Diagnostic allocation failure

The user then reported immediate `ESP_ERR_NO_MEM` transaction rollback from
the diagnostic button, with no frame/refresh logs. The diagnostic function
requested five 48000-byte planes with `MALLOC_CAP_DMA` (240000 bytes of internal
DMA memory), plus a separate orange plane. Free PSRAM does not satisfy a DMA
capability request. This explains why normal PSRAM-backed image uploads could
work while the diagnostic could not allocate its buffers.

Packed six/seven-color diagnostic planes now prefer PSRAM, with ordinary
8-bit heap fallback. They are read by CPU packers; only the small packed
transfer row needs DMA memory (400 bytes for ID54/55, plus command/bounce
buffers used by the existing transport). Other non-packed diagnostic
allocations retain their previous policy. Failed allocations use the shared
cleanup/error path, release the mutex and do not start a refresh.

The second bug was an HTTP500 plain-text `EPD test failed` response parsed by
the page as JSON. The handler now returns JSON with the actual ESP error and
panel ID, and the page also accepts older text failures, shows HTTP/error
details safely, prevents duplicate clicks and restores the button afterward.

Verification passed: EPD ASan/UBSan tests with a simulated 64 KiB DMA budget,
PSRAM fallback and failures at every plane; extracted production HTTP-handler
tests with JSON parsing; browser tests for NO_MEM, timeout, old plain text,
401/409, malformed responses, safe text rendering, and duplicate-click gating.
No ESP-IDF firmware build or device operation was performed.

For a normal-upload workaround, `node src/tools/ac073_color_chart.cjs` generates
`output/ac073-diagnostic/AC073TC1-ID55-seven-native-inks-800x480.png`. It contains
only seven exact native colors, integer bitmap labels and no antialiasing.
PNG lossless roundtrip and ID55 natural-processing byte parity are checked.
Upload it normally with ID55, natural settings and unchanged composition;
this avoids the old diagnostic allocator, not any hardware refresh failure.

## Original optical reference and REA audit (v1)

The subsequent real-panel diagnostic photograph shows distinguishable black,
white, red, yellow, blue, green and orange bands. No obvious blue/green swap is
visible. This confirms a visible diagnostic result, not conformance to the
optical table, correct waveform under every condition, or a calibrated photo.

The upload algorithm menu now includes **specification-palette FS (trial)**
(`ac073-spec-fs`, `规格书色板 FS（试用）`), only for ID55/e7. It is not the default.
It uses the same pinned OpenDisplay FS kernel, but separates:

- Matching RGB derived from the PDF's nominal Lab values.
- Native PNG RGB, unchanged from the e7 contract.
- The optional effect-preview appearance, which must never be exported.

The PDF page does not specify a reference white. This candidate explicitly
assumes D65; it is not CSS `lab()`'s D50 conversion and not a colorimeter fit.
The reference-white distinction and conversion steps are described in
[W3C CSS Color 4](https://www.w3.org/TR/css-color-4/#color-conversion-code).
The derived matching RGB, in semantic B/W/R/Y/Blue/Green/Orange order, is:
`(49,40,56) (174,173,168) (146,61,62) (173,160,73) (57,63,104) (48,101,68) (160,83,65)`.
The original v1 adapter used fixed tone compression 1 and upstream automatic gamut mapping.
Neutral regions use the corresponding optical black/white palette, while
output remains native black/white. Exact native anchors and already-quantized
PNG images are protected. The effect-view status identifies the D65 assumption
and lack of measured calibration; pixel view/export/upload remain native.

For the controlled RGB (123,153,207) blue sample, the original v1 candidate changed green
coverage from 12.24% to 0%, blue from 38.04% to 59.33%, and uses 40.67% white.
This is software evidence for that sample, not a measured improvement of the
whole panel. Model-rendered full-image comparisons show changes in skin and
flower colors as well as hair. Overall superiority is not established, so the
old natural default, presets and ID54 behavior remain unchanged. Test both
algorithms with the same original image/composition and natural settings first.
Do not use an already-exported seven-ink image to test quantization differences.

`node src/tools/ac073_reference_compare.cjs INPUT` writes encoded and nominal-model
comparison images plus metrics to ignored `output/ac073-reference/`. The model
preview is not a camera photograph. Firmware-side direct conversion remains unchanged; only explicit upload-workspace selection
activates the candidate. No firmware build, flashing or deployment occurred.

REA was actually run locally using installed `rea-agents 6.5.0` and Node 24.19.0:

- Initial analysis of selected web inputs parsed 2 JS files; the tool explicitly
  reported that inline scripts were not analyzed.
- `python src/tools/rea_extract_web.py` creates inert copies of both inline scripts
  plus the processor/vendor bundle, with original hashes and source-line origins.
- A second bounded static analysis parsed 4 JS files, visited 25418 AST nodes
  and reported 0 parse failures. Application coverage is partial; semantic
  coverage is unknown. This is not proof that the code has no bugs.
- The analysis identified processing, appearance, completion, download and
  upload functions; browser execution tests separately verify their behavior.
  REA did not execute the app, analyze live hardware or decompile ESP32 firmware.
- Full evidence and the small projection are in ignored `output/rea-ac073/`,
  including `analysis-inline.json`, `findings.json` and the source manifest.
  Original web-input hashes remained unchanged by the analysis.

To repeat, run the existing REA launcher on `output/rea-ac073/extracted` with
`analyze-javascript-application`, `--max-heap-mb 256`,
`--analysis-timeout-ms 30000`, `--max-semantic-nodes 30000`, `--format json`.
Keep full JSON on disk and inspect projections instead of truncating evidence.
The candidate passed the AC073 synthetic/palette/preview-separation tests,
29 profile tests, 16 unchanged ID54 tests and 19 processor tests.
ID55 browser checks covered all six algorithms, five presets, three
themes, desktop/mobile layouts, restore/undo/redo and native export/upload
equality while the effect preview used optical RGB. ID54 browser regression
also passed. Real-panel A/B comparison of this candidate remains pending.

## Verification and real-panel acceptance

### Blue chart correction, 2026-10-23

The user supplied an original 800x480 RGB chart plus a real-panel photograph
and a screenshot confirming specification-palette FS/natural settings. The
photograph is not used as a measured RGB calibration. Reprocessing the original
PNG with v1 reproduced two software losses before any hardware operation:

- Ice blue `#F0F8FF` passed the broad near-gray gate: the sampled interior was
  95.536% white and 4.464% black, with no blue.
- Pure blue `#0000FF` and deep blue `#000080` both became 100% native blue.
  Their source brightness distinction was lost in the generated upload pixels.

Only the opt-in **specification-palette FS v2 (trial)** is changed. It maps
source linear RGB into the nominal optical black/white interval before using
the unchanged upstream FS kernel, with upstream tone/gamut compression off
to avoid applying another range mapping. Neutral BW diffusion uses the same
relative target mapping. A narrow near-white blue-tint exception (highlight
at least 208, blue-red at least 8, blue-green at least 4) keeps those highlights
out of the near-gray and paper-cleanup paths. Dark/mid gray rules remain intact.
This is an explicit display-rendering choice, not a fit to the phone photograph.
Recognized native anchors feed their optical matching coordinates to the kernel,
then retain their semantic export pixels. Feeding photographic range-mapped
coordinates for those anchors was found to diffuse an incorrect color residual
into adjacent pale-blue pixels (orange beside native red); mixed-anchor
regressions now cover that case. The unchanged upstream kernel can still
suppress very weak tints in pixel-scale interleavings with pinned inks. The
large-patch improvements below do not claim that this fine-pattern limitation
or all photographic color errors are solved.

Sampled 100x28 interiors, same coordinates/source/settings:

| Patch | v1 output | v2 output |
| --- | --- | --- |
| 01 ice blue | white95.536%, black4.464%, blue0% | white95.857%, blue4.143%, black0% |
| 06 sky blue | white71.893%, blue28.107% | white70.893%, blue29.107% |
| 11 pure blue | blue100% | blue100% |
| 12 deep blue | blue100% | blue81.286%, black18.714% |

Most middle blue swatches change only slightly. Do not describe this as making
all sky blues vivid, increasing the physical color gamut, or proving an optical
improvement. The nominal D65 assumption and seven actual inks still limit the
model. The 257148 exact native source pixels, including the lower blue/white
ratio controls, remain unchanged. Semantic export RGB and physical wire codes
are not replaced by appearance-preview colors.

The stable selection ID remains `ac073-spec-fs`; its label and effect status
now identify **v2**. Successful Worker results must carry implementation token
`ac073-relative-v2`. A mismatched Worker or an older cached processor is rejected
with a hard-refresh message, keeping upload disabled instead of silently using
a v1 result under the v2 label. Existing non-specification algorithms, ID54,
device-side quantization, default server processing, driver and partitions stay
unchanged. Production services were not deployed.

Reproduction: `node src/tools/ac073_blue_compare.cjs INPUT [OLD_ENCODED_PNG]`.
It validates native anchors and writes reference-model/native outputs and
sample coverage to ignored `output/ac073-blue/`; private input is not committed.
Synthetic regressions cover pale-blue ordering, dark/pure-blue separation,
native ratio controls, neutral backgrounds and all existing palette contracts.
Actual v2 hardware color remains pending. No ESP-IDF build or flashing was done;
the user retains compilation and physical testing.

### Illustration clean option, 2026-10-23

The user confirmed that the FS v2 preview and real display broadly correspond,
but the portrait still has grainy dark clothing/skin and weak blue hair. Added
an opt-in **specification-palette Atkinson (clean)** algorithm,
`ac073-spec-atkinson`, only for ID55/e7. It uses the same nominal optical palette,
relative black/white mapping and native anchors as FS v2, with the pinned
OpenDisplay Atkinson kernel for both color and neutral regions. No new engine
or library version is introduced. FS v2 and all defaults remain available.

The algorithm and preset remain independent: for the supplied illustration,
use the new algorithm with the existing `lowNoise` preset (grain suppression70,
neutral brightness/contrast/gamma/saturation). Changing a preset preserves the
algorithm. The worker implementation token is `ac073-relative-atkinson-v1`;
stale FS results are rejected, and export/upload use the completed native frame.
A cached main-thread processor cannot normalize the new selection to Q4:
selection, presets and restored settings retain it and block processing/upload
until the implementation revision matches. The fine-color/warmer-pink warning
is visible beside the controls on both desktop and mobile.

Software comparison on the original 1048x741 portrait, identical 800x480 contain
composition, with fixed source-pixel masks (see the analysis script):

| Region statistic | FS v2 + natural | Reference Atkinson + lowNoise |
| --- | ---: | ---: |
| Dark-coat white pixels | 4.483% | 0% |
| Dark-coat black pixels | 94.678% | 99.600% |
| Blue-hair blue pixels | 66.093% | 69.803% |
| Blue-hair green pixels | 1.130% | 1.833% |
| Skin blue pixels | 2.755% | 0.061% |
| Pink-area orange pixels | 1.848% | 8.969% |

These are encoded-ink counts, not a physical color measurement. The model looks
cleaner in dark areas, but pink regions can become warmer and some weak color
components disappear. In synthetic tests ice blue `#F0F8FF` can become white,
and violet `76,50,167` can lose its weak red component. This is a deliberate
clean-illustration tradeoff, not a replacement for the FS v2 blue-card correction
or a claim of better photo fidelity. The UI identifies possible fine-color loss.
Use FS v2 when subtle gradients or faint highlights matter more.

Reproduce locally with `node src/tools/ac073_illustration_compare.cjs INPUT`.
The script writes native/reference PNGs, a left-FS/right-clean comparison and
metrics to ignored `output/ac073-illustration/final/`. The private source is
not added to the repository. Browser tests cover selection/presets, current
worker identity, native export/upload agreement, undo/redo and three themes.
Hardware acceptance remains pending; no firmware build, flashing or production
deployment was performed.

### Optional blue compensation, 2026-10-23

The upload workspace now has a `blueBoost` slider (0-100, default 0) for ID55's
two specification-palette algorithms only. Zero preserves the previous output
and Worker revision. Positive values append `-blue-v1` to the revision; stale
src/main/Worker scripts cannot silently drop the requested setting or enable upload.
The setting participates in undo/redo, persistence and current-frame export.
Selecting an effect preset resets it to zero; a manual change is labeled custom.
Other panels, default algorithms, firmware conversion and drivers are unchanged.

This is a bounded source-color preference before the existing upstream dither,
not a new calibrated palette or waveform. Smooth hue/chroma gates protect
neutrals, skin/pink, cyan, violet, saturated deep blue and very faint highlights.
Canonical native inks still bypass adjustment, including anchors in mixed RGB
images. Stronger blue coverage necessarily trades some lightness in the model;
the workspace warns about this on both desktop and mobile.

On the private portrait with FS v2/natural and identical contain composition:

| Hair region statistic | 0 | 60 | 100 |
| --- | ---: | ---: | ---: |
| Blue pixels | 66.093% | 74.887% | 79.991% |
| Green pixels | 1.130% | 0.252% | 0.140% |
| White pixels | 31.427% | 23.623% | 18.755% |
| Nominal model linear luminance | 0.16879 | 0.13998 | 0.12224 |

At 60 the modeled hair luminance is about 17% lower, not higher. Skin and pink
region ink shares change by less than 0.2 percentage points in this image;
diffusion can change neighboring pixels even though their source RGB is not
adjusted. No general per-pixel isolation or measured panel color gain is claimed.
Atkinson/lowNoise also supports the control, retaining its documented gradient
loss and warmer-pink tradeoffs. Start a real-panel comparison at 30-60, not 100.

Reproduce the private comparison with
`node src/tools/ac073_illustration_compare.cjs INPUT --blue`; output stays in ignored
`output/ac073-blue-boost/final/`. The main comparison is FS at 0/60/100 from left
to right. Source images are not added to the repository.

The two user archives were rechecked directly during this change. The 2021
MSP430 example and STM32 QC project provide panel setup, transport and test
patterns, not an arbitrary RGB photograph quantizer. The QC main program's
additional blue test invokes `EPD_73_Display_ALL(PIC_Blue)`, which writes `0x33`;
it is not a blue-enhancement algorithm. Its setup is already represented by the
QC adapter. The 2021 example is not a separate exact port; the Inky option is
not interchangeable with it. The QC `800x480_3bit_Ghost54_1.png` was rechecked
as seven opaque canonical colors and passes through the new processing unchanged.
Bundled vendor executables, test-fixture code and hardware were not run.

Source/host/browser checks only; the user retains firmware build/flash control.

After [building the firmware](RELEASE.md), run the public checks from the repository root in Linux or WSL with Node.js available.

```sh
node src/test/editor/ac073_color_test.cjs
node src/test/editor/ac073_blue_boost_test.cjs
sh src/test/image_quant/run.sh
```

See the [image tests](../src/test/README.md#图片处理) for the profile probe and generated fixtures.

Driver tests include the complete initialization table, all seven wire codes,
legacy raw imports, row boundaries, consecutive frames, clear, long BUSY,
missing/stuck BUSY, SPI/allocation failures and stale epochs. Framebuffer tests
exercise actual primitives, allocation, raw export/import and orange cleanup.
Private-image comparisons can be reproduced with
`node src/tools/ac073_quality_compare.cjs INPUT`, writing only ignored `output/`.
Do not commit private images or treat semantic RGB errors as measured ink errors.

After the user's build, select ID55 and first check white, black and all seven
solid bands using the existing panel-test action, at the PDF's 15-35 C range.
Then display two different images and compare the original photo. A still-yellow
solid chart calls for reference-version/timing/power investigation, not more
photo saturation. Real-panel color acceptance remains pending.

## Current software results

- EPD ASan/UBSan suite: passed, including ID54 unchanged wire output and new ID55
  complete init/frame/error tests.
- Actual framebuffer ASan/UBSan suite: passed (11760 primitive cases plus
  six-plane lifecycle/raw-file/allocation checks).
- Image conversion: LodePNG and pinned libpng/zlib configurations passed under
  ASan/UBSan. ID55 native/indexed/transparent/16-bit/interlaced PNG, file/memory
  paths, legacy inks, BMP, JPEG callbacks and official-adapter mocks are covered.
  Native 800x480 PNG asserts one decode, no full RGBA and tracked decode peak
  below 128 KiB. This statistic does not include all framebuffer memory.
- C/JS default AC073 plane fingerprint: `962f7a48e27845ba`; unchanged EL073:
  `c79595740ed826a4`. 29 profile and 16 EL073 color checks passed; new AC073
  checks cover all algorithms, native orange, old RGB aliases and neutral pixels.
- Display/startup: 36 tests passed. HTTP upload/space/queue/ownership/scheduler,
- Browser fixtures: ID54 and ID55 both passed at 1440px and 390px in all three
  themes, including algorithm/preset switching, undo/redo, worker failure,
  export/upload equality, config, canvas and message capabilities.
  compatibility and rejecting old-profile task reuse. No paid provider called.
- Local almanac tests and public documentation/resource checks passed;
  `git diff --check` passed. Documentation checks of historical release binaries
  are not verification of a newly built application.

Private-source 800x480 stretch comparison (both use the same source/composition):

| Region, x/y/w/h | Before | After |
| --- | ---: | ---: |
| Near-gray background 70/55/105/105, chromatic pixels | 6.277% | 0.145% |
| Purple 245/270/20/20, mean RGB Euclidean error | 36.297 | 2.085 |
| Skin 290/330/20/20, mean RGB Euclidean error | 0.592 | 1.516 |

The background and purple goals improved, but the strict "skin mean error must
not increase" target is **not met in this small patch**. The increase is recorded,
not hidden by choosing a different patch or metric. This is a semantic RGB
comparison (0-255 channels), not a measured physical-panel color calibration.
Both dot images were visually inspected; boundaries and fine features are still
present, with unavoidable seven-ink halftoning. Physical skin tones, ink density,
yellow cast and consecutive-refresh quality remain to be judged on the panel.

No ESP-IDF build or size measurement of the new app was performed, per the
user's instruction to compile personally. The previous desktop compatibility
BIN does not contain these changes. Build the current source before testing.

---

## Archived six-color attempt (superseded, not current behavior)

The following records the earlier compatibility attempt and its old build.
That BIN is **not** the native seven-color fix.

## Evidence and scope

- User photos received 2026-10-20: FPC `P730010-MF1-A`, markings 1 and 50;
  rear marking read as `NEGM073001F01-S157`, `P730010-A05N-8BCS-E`.
- The user identifies a 7.3-inch panel and reports that existing **ID 54**
  displays it with generally correct colors and direction.
- The user suspects a seventh, purple ink. No exact public datasheet or
  native purple command/pixel code has been established for these markings.
  This integration does not claim seven native inks or a confirmed controller.

The existing EL073TF1 path and its references are described in
[el073tf1-bringup.md](el073tf1-bringup.md). Public Waveshare
[7in3e](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_7in3e.c)
and [7in3f](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_7in3f.h)
sources were compared: their color maps differ. Neither file identifies this
exact panel. No seven-color command sequence or undocumented code is imported.

## Selection and behavior

- New panel **ID 55**, `P730010-MF1-A`, 800x480, **ID54-compatible six-color mode**.
- NVS selection remains authoritative; adding the preset does not change the
  factory default or automatically migrate devices using ID 54.
- Identical initialization, reset, BUSY handling, power sequencing and full
  refresh to the user's working ID 54. Fixed BUSY idle high/busy low.
- Same 4bpp row-major wire format: 192000 bytes. Valid transmitted codes remain
  black 0, white 1, yellow 2, red 3, blue 5, green 6. No code 4 is guessed.
- Independent image profile `e6-p730010-compat-v1`; image conversion, PNG direct
  packing, algorithms/presets, message colors and canvas share ID 54 behavior.
- Logs identify P730010. Separate ID/profile allows later verified corrections
  without changing the existing EL073TF1 panel.

## Color and orientation check

The existing device-config color-test action shows six labeled color bands,
four corner markers and a patch labeled **PURPLE: R+B MIX**. That patch is a
one-pixel red/blue checkerboard, not a seventh native pigment. Software tests
check its actual wire codes and confirm no undocumented code is transmitted.

After selecting ID 55 and restarting, check full borders, labeled colors and
corner positions, then display two different images. Report `P730010` init,
192000-byte transfer and BUSY completion logs alongside the visible result.
Determining a separate purple ink needs a verified vendor color map or a
known-native reference; a purple appearance alone cannot establish it.

## Integration and validation boundaries

- Driver tests cover both IDs through buffer/file paths, all six codes, BUSY
  faults, consecutive frames, allocation errors, stale epochs and white clear.
- Official/legacy PNG conversion tests cover ID 55 and exact ID 54 parity.
- Browser tests exercise config, upload, algorithm switching, presets, canvas
  and message rendering at desktop/mobile widths using loopback fixtures.
- This is compatibility-mode integration, not verified seven-color support.
  Real-panel color, refresh quality and independent purple remain unverified.

## Validation record: 2026-10-20

- EPD host suite passed with both ID 54 and ID 55, including exact wire equality
  for image buffers and files and the explicit red/blue checkerboard test.
- Official and legacy PNG/image suites passed under ASan/UBSan; 29 image-profile
  tests and 16 existing EL073 color tests passed.
- Framebuffer primitives and 36 display/startup tests passed. Browser config,
  upload, four algorithms and four presets passed at 1440px and 390px for ID 55.
- ESP-IDF 5.5.4 build succeeded: application 3,433,744 bytes in a 5 MiB partition.
  Fontfs reconstruction and complete 16 MiB package validation passed.
- Use the [USB image guide](download.md) for a fresh install.
  A full flash write overwrites settings and gallery data.
