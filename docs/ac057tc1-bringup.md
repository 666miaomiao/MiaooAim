# AC057TC1 / AB1024-EGA · 5.65 寸七色屏

> 本文保留面板适配记录。部分历史测试脚本只用于内部验证，社区版可执行的测试见[测试说明](../src/test/README.md)。

选择 **ID 58 · 5.65 寸 · AC057TC1 / AB1024-EGA · 七色 · 600×448**。同分辨率的 ID 56、57、62 分别为黑白红、黑白黄、黑白，不能用它们替代此屏。选型对照见[全屏指南](panel-guide.md)。

**显示与排查。** 样屏已出图，纯黑偏蓝的问题仍待光学验收。先用「设备配置 → 屏幕选择 → 清晰度诊断」查看原生色块。若黑色实块也偏蓝，照片饱和度和抖色参数无法校正这一现象。「AC057初始化方案」改变屏幕初始化，「上传」页的色板与抖色只改变图像转换。比较方案时请固定同一张原图和观看光线，每次只改变一个选项。日常使用整屏刷新。

## 驱动核对与实测记录

2026-10-24. New saved panel ID **58**, separate from ID57 ED057TC1 B/W/Y.
The user's label reads AC057TC1, AB1024-EGA, M1-A7 and -1.20. The label value
is not converted into a guessed VCOM register. The earlier ED057TC1 work is
paused and its source, saved ID and driver are retained.

## References and Limits

- User-supplied `AC057TC1 AB1024-EGA Product Spec Ver 1.0_20210119 v1.pdf`,
  E Ink final revision 1.0, 2021-01-19, 21 PDF pages, document P-511-887(V:1).
  SHA256 `8f365257ee6d4a2dd1ef80d53cf3eb43c46f57bf99a9baefa7dd3a1d8b6ad371`.
  The original PDF is not redistributed in this repository. Its optical table
  and power-sequence figures were rendered and inspected, not just text-extracted.
- [E Ink AB1024-EGA product page](https://jp.eink.com/product/detail/AB1024-EGA):
  5.65 inches, 600x448, seven colors, active area 114.9x85.8mm and module outline
  125.4x99.5mm. The 5.7-inch sales label is not a second resolution.
- [BECK AC057TC1 product sheet](https://www.beck-elektronik.de/fileadmin/user_upload/Produkte/BECK_Elektronik/Displays/Downloads/EPD/E-Ink/AC057TC1_Specs.pdf):
  identifies AC057TC1 as AB1024-EGA and lists the 15-35 C operating range.
  Its page 2 resolution row visibly says 600x488, inconsistent with E Ink,
  Waveshare and its own 85.8mm active height / 0.1915mm pixel pitch (about 448
  rows). Treat that row as an apparent typo, not a reason to send 488 rows.
- [Waveshare EPD_5in65f.c](https://github.com/waveshareteam/e-Paper/blob/2613454540e5ee9b7e96d0f74030881a38cd322a/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_5in65f.c),
  pinned commit `2613454540e5ee9b7e96d0f74030881a38cd322a`. Its adjacent header
  supplies the 600x448 geometry and native codes. Permission is retained in
  `docs/licenses/Waveshare-5in65f-MIT.txt`.
- [Soldered Inkplate 6COLOR driver](https://github.com/SolderedElectronics/Inkplate-Arduino-library/blob/master/src/boards/Inkplate6COLOR/Inkplate6COLORDriver.cpp)
  was cross-checked for the low-going power-off handshake. Its different power
  bytes and TCON value are NOT mixed into this baseline; no LGPL code is copied.
- The full DATA MODUL panel specification URL returned HTTP 403 during initial
  bring-up. The user later supplied the final E Ink document above; it supersedes
  the BECK product summary for the facts it covers, but publishes only a small
  command subset rather than a complete initialization recipe.

Local reference copies live in `output/references/ac057tc1/`. SHA256:

| File | SHA256 |
| --- | --- |
| EPD_5in65f.c | aed559fc5b198a826c4c5840f1f653603d3156deee44352b9fe65ce17c7fe964 |
| AC057TC1_Specs.pdf | 863a7f40c24ab52b3cad9c23d11af8e8f9fbdf6f8f1e59776a3064666e3a9d3a |

The implementation is a source-verified reference port, not real-panel
acceptance. Adapter wiring, power integrity and M1-A7 optical performance are
not established by host tests. No device access, serial use or flashing was done.

## Independent Driver

Default driver log: `AC057TC1 init OK: driver=ac057-waveshare-v3`, `busy_poll=rtos`.
ID58 also offers the opt-in `ac057-zephyr-init-v1` initialization comparison
described below. The saved screen ID and pixel profile do not change.

- Reset HIGH 200ms, LOW 2ms, HIGH 200ms, with minimum elapsed-time guarantees.
- Init: `00/EF 08`, `01/37 00 23 23`, `03/00`, `06/C7 C7 1D`, `30/39`,
  `41/00`, `50/37`, `60/22`, `61/02 58 01 C0`, `E3/AA`, wait 100ms, `50/37`.
- Before each full frame, `61/02 58 01 C0`, then `10` and **134400 bytes**.
  600x448, row-major, left pixel in the high nibble. Codes: black 0, white 1,
  green 2, blue 3, red 4, yellow 5, orange 6. Code 7 is never emitted.
- Frame before power-on: `04`, wait busy LOW then ready HIGH; `12` (no data
  byte), wait busy LOW then ready HIGH; `02` (no data), wait **LOW** as in the
  pinned Waveshare implementation. The final E Ink power-off figure instead
  shows LOW followed by HIGH. The user's later native-black log sampled HIGH
  after 64ms and at the end of the settle window (see the A/B follow-up below).
  LOW alone is not proof of complete rail shutdown, nor is GPIO an analog measurement.
- Observe BUSY during the existing 200ms settle + 100ms sleep pre-delay,
  `07/A5`, wait 100ms, hold reset LOW. The 300ms observation is cooperative and
  diagnostic only; a LOW-only or unstable result is logged as unconfirmed.
  The next frame always reinitializes. Only full refresh is enabled.
- Bounded waits: reset/power-on/power-off 5s, refresh 120s, busy entry 800ms.
  No infinite wait, automatic polarity retry, voltage sweep or success after
  SPI/BUSY failure. SPI stays 2MHz mode 0. No `82` VCOM write or EEPROM write.
- Log a software frame CRC; this is not electrical SPI or panel RAM readback.

## Data and UI

- `color_type=e7`, distinct `profileId=ac057tc1-7c-v1`; six CPU bitplanes total
  201600 bytes, including a 33600-byte orange plane. DMA row buffer: 300 bytes.
- Reuse seven-color semantic RGB and normal serpentine FS/neutral protection.
  The AC073-only optical palette and blue-boost algorithms are unavailable.
- Optional `ac057-spec-fs` and `ac057-spec-atkinson` use this panel's final-spec
  optical values. The default remains `q4`; no automatic migration or upload.
- Native seven-color PNG and old semantic ink colors are preserved, including
  once-decoded libpng streaming. Raw order is black/red/yellow/blue/green/orange;
  missing trailing planes are cleared, malformed lengths are rejected.
- Device configuration, picture workspace, message/canvas orange and
  capability reporting recognize ID58.
- Native 600x448 calendar and three weather styles are enabled; no font asset
  or arbitrary glyph scaling changes. Diagnostic corner/text labels do not
  overlap on the shorter seven-color frame.

## Validation and First Screen Check

Host checks target register bytes/order, all pixel codes and row boundaries,
full-only fallback, white/diagnostic/raw paths, consecutive refreshes, minimum
reset delays, opposite POF level, timeout/SPI/allocation failures and stale epochs.
Framebuffer, PNG/JPEG-adapter/BMP and profile tests cover the six-plane path.
Loopback browser checks cover desktop/mobile, three themes, native seven colors,
algorithm switching and preview/export/upload equality; they never reach a device.

For installation, see the [USB image guide](download.md).
After updating, select ID58 (not ID55 or ID57),
confirm the driver log, then run one seven-color diagnostic in the specified
temperature range. Wait for completion and photograph all seven bars/corners.
Do not repeatedly invoke ghost-repair cycles on an unverified panel.

## Completed Local Checks

All listed checks passed on the delivered source state (2026-10-24):

| Check | Outcome |
| --- | --- |
| EPD host tests with ASan/UBSan | 3 build variants passed, including ID58 and all registered-panel memory cases |
| Real framebuffer lifecycle/storage | Passed for ID55 and ID58, plus existing BWY storage |
| Native diagnostic fonts/pixels | Both ID57 and ID58 passed; ID58 seven labels are exact native glyphs |
| Image conversion | LodePNG and pinned libpng/zlib configurations passed; ID58 PNG, transparent/indexed PNG, JPEG adapter, BMP and low-memory paths included |
| Shared browser profiles | 31 tests passed, including rejection of mismatched ID58 geometry/profile and AC073-only calibration |
| Loopback browser | Desktop 1440 and mobile 390, three themes, seven native colors, modes, algorithms and preview/export/upload equality passed |
| Calendar / weather | 6 calendar tests and weather dispatcher/configuration persistence tests passed |
| Device HTTP | Production handlers and 105 real-cJSON configuration cases passed |

Reproduction entry points (no hardware access):

```text
cmake -S src/test/epd -B <host-build>/epd -G Ninja
cmake --build <host-build>/epd --parallel 2
ctest --test-dir <host-build>/epd --output-on-failure
cmake -S src/test/fb_render -B <host-build>/fb -G Ninja
cmake --build <host-build>/fb --parallel 2
ctest --test-dir <host-build>/fb --output-on-failure
cmake -S src/test/epd_native -B <host-build>/native -G Ninja
cmake --build <host-build>/native --parallel 2
ctest --test-dir <host-build>/native --output-on-failure
sh src/test/image_quant/run.sh
node src/test/editor/profile_test.cjs
```

Use Linux/WSL for C host tests, native PowerShell for `.ps1` scripts, and Node 24
with Playwright for browser tests.
The existing build directories were reused: `output/ed057tc1/{epd,fb,native}`.
ID58 native reference artifacts are `ac057tc1-expected.bin/.ppm/.png` in `native`.
Browser report/screenshots are under `output/web-tests/ac057tc1/`.

The preview represents semantic pixel colors, not measured pigment colors.
ESP-IDF compilation, flash-size checks, physical wiring and optical acceptance
are still pending with the user; passing host tests does not complete those gates.

## Task Watchdog Follow-Up (2026-10-24)

The user's v1 log shows the saved selection changing from ID57 to ID58 followed
by a normal configuration reboot. ID58 sends 134400 bytes; power-on completes in
100ms and refresh in approximately 29.75s. Both refresh transactions finish,
but CPU0's IDLE0 watchdog fires every five seconds while `main` is inside
`ac057tc1_wait_level -> delay_ms_minimum -> ets_delay_us`.

Root cause: at the project's 100Hz tick rate, the minimum-duration helper's 10ms
call has one tick. Its short-delay branch uses only ROM busy-wait, so repeating
that call throughout a thirty-second BUSY interval starves IDLE0. Earlier tests
checked reset timing at 100Hz but did not check cooperative scheduling during
the full refresh wait. Host hardware timing now includes both RTOS and ROM time
for ID58, and a new regression fails on v1's missing blocking calls.

V2 changes only polling to `vTaskDelay(max(1, pdMS_TO_TICKS(10)))` in both busy
entry and release loops. Monotonic deadlines, phase polarity, initialization,
reset minimum delays, pixel bytes and sleep sequence are unchanged. No watchdog
settings, watchdog feeding or retries are added. The pixel profile remains
`ac057tc1-7c-v1`, since image processing has not changed.

Regression coverage includes a 30s refresh, missing busy entry, stuck refresh,
power-off LOW completion and stuck power-off at 50/100/1000Hz, both normal and
partial-tick wakeups. Each waiting path must block and must use zero ROM delay.
The regression failed against v1 on its missing RTOS blocking calls, then all
three EPD ASan/UBSan build variants passed after the v2 change (27.51s total).
No image/GUI inputs or processing changed, so their previous checks were not
rerun. No ESP-IDF build, serial operation or flash was performed.
Physical verification of the watchdog fix remains with the user. This defect
does not establish whether the panel's colors or optical contrast are correct.

## Border Observation (2026-10-24)

After the watchdog correction the user reports no errors, but a narrow light
border remains around an otherwise filled photograph. The supplied full-panel
photo appears to reach all four edges of the inner image rectangle. This is
consistent with the border outside the active pixel area; a photo alone is not
a measured pixel-addressing test. Do not increase the resolution to fill glass,
seal/trace areas or a separate border electrode.

The source currently exports 600x448 PNG, contains native-size PNG at offset
0,0 without resizing, and writes every x=0..599/y=0..447 pixel. The existing
diagnostic draws its one-pixel perimeter at those coordinates and labels all
four corners. The native diagnostic remains the edge-addressing check; keep
ID58 and the 600x448 geometry. No runtime code or device settings changed for
this observation.

## Final-Spec Optical and Sequence Audit (2026-10-24)

The user supplied the final specification after the seven-bar photo. Printed
page 13 (PDF page 16) lists the following typical CIELAB values at 24 C:

| Ink | L* | a* | b* | Maximum dE2000 |
| --- | ---: | ---: | ---: | ---: |
| Dark | 21.7 | 5.2 | -10.1 | 7 |
| White | 70.3 | -0.3 | 0.6 | 4 |
| Blue | 29.1 | 6.9 | -20.6 | 5 |
| Green | 39.6 | -25.4 | 11.2 | 7 |
| Red | 37.3 | 32.4 | 11.8 | 5 |
| Yellow | 64.1 | -4.5 | 48.5 | 4 |
| Orange | 46.1 | 24.3 | 23.3 | 5 |

The dark state's positive a* and negative b* already describe a cool, slightly
red/blue-biased dark ink rather than neutral RGB black. Blue is also relatively
dark; orange is lighter and more yellow than red. A blue-purple-looking dark
bar is not by itself evidence of a black/blue code swap. The current mapping
matches the pinned reference header: 0/1/2/3/4/5/6 are black/white/green/blue/
red/yellow/orange. The photo broadly distinguishes those bars, but cannot certify
the numerical color tolerances or contrast ratio.

The specification uses controlled 45-degree illumination, perpendicular
measurement, a CM-25cG instrument and white/black/white/picture preconditioning.
This is a measurement condition, not a requirement to add repeated clearing to
every normal refresh. Typical contrast is 12, minimum 9; photos with uncontrolled
white balance, exposure and reflections are not a dE2000 or contrast measurement.
Printed page 6 recommends 17-31 C for better optics within the 15-35 C operating
range. Printed page 7 qualifies the electrical/optical guarantees by the use of
E Ink's controller and waveform.

At the time of this audit, the generic ID58 quantizer used canonical RGB ink
values, not these optical values. `ac073SpecMatch()` deliberately excludes ID58,
so the AC073 optical calibration is not applied. The optional AC057 matching/
preview modes implemented subsequently are described below; wire codes do not change.
Any Lab-to-sRGB preview must state its reference-white/illumination assumptions;
do not treat the table's colored row labels as calibrated display colors.

Printed page 11 (PDF page 14) draws POF BUSY_N going LOW and returning HIGH at
3*T_VDS_OFF. The current Waveshare-derived sequence only waits for LOW, then
delays 300ms before deep sleep. This is an unresolved reference/spec discrepancy:
the existing logs do not sample the later HIGH transition or the analog rails.
The previous claim of "power-off complete" from LOW alone must not be used to
certify this final-spec sequence. It is not yet established as the cause of the
photographed colors. Initialization register values not documented by this final
spec likewise cannot be fully validated from the PDF alone.

This audit changes documentation only: no voltage, waveform, register, image
algorithm, device configuration or watchdog setting was modified. Existing
geometric and software-test results remain separate from optical acceptance.

## Optical Modes and POF Observation Development (2026-10-24)

After the user confirmed no current errors and requested code development:

- Added ID58-only `ac057-spec-fs` and `ac057-spec-atkinson`, with independent
  revisions `ac057-relative-fs-v1` and `ac057-relative-atkinson-v1`. The old `q4`
  default, composition, rotation, crop, native pixel format and saved panel ID
  are retained. Mode selection is explicit.
- Matching uses the final-spec Lab values above, converted with an explicit D65
  assumption. Canonical black/white input is mapped into the nominal optical
  range before the existing OpenDisplay diffusion kernel. Original native inks
  stay pinned; alpha composites to white; near-neutral pixels remain B/W.
- Approximate optical RGB in semantic order B/W/R/Y/blue/green/orange:
  `[52,50,67], [172,172,171], [139,65,70], [173,156,65], [61,67,100],
  [50,104,74], [157,92,71]`. These are a model, not measurements of the user's
  panel. The preview displays them, but downloads/uploads use the unchanged
  canonical RGB encodings. Firmware PNG passthrough remains applicable.
- ID55 optical modes and blue boost remain exclusive to ID55/e7. Tightened the
  legacy ID55/e6 guard after its regression test caught an accidental acceptance
  of an AC073-only optical mode. Existing supported six-color modes retain their output.
- The browser checks the new algorithm revision in both the loaded processor
  and Worker results. A cached old processor/Worker cannot silently produce
  baseline pixels while claiming the optical mode, or enable export/upload.
- The shared processor contains the new modes for local Node consumers, but the
  deployed to production and no paid generation or device request was made.

Driver v3 records BUSY in the reference's existing 300ms post-LOW window:

```text
AC057TC1 POF observe: window_ms=300 high_seen=... first_high_ms=... final_level=...
```

`first_high_ms` is relative to the start of this observation, not an electrical
edge timestamp. LOW followed by a sampled HIGH still present at the end is
reported as observed. A LOW-only result or a brief HIGH returning LOW is warned
as unconfirmed; the reference sleep sequence is retained in either case. This
is deliberately not a new strict HIGH-completion gate while the published
references disagree. Existing failures to enter/release refresh BUSY, to reach
power-off LOW, or to transmit SPI still propagate as errors. No watchdog reset,
disable, automatic retry, voltage, LUT or register change is introduced.

Software checks cover both new kernels, exact native inks, transparency, gray
protection, anchors, ID55/58 mode isolation, non-mutating appearance, revision
gates, browser/Node pixel equality, undo/redo and preserved composition. Driver
tests cover LOW-only, LOW-to-HIGH and transient-HIGH observation at 50/100/1000Hz
with zero ROM busy-wait and no extra SPI transfers.

Additional reproduction commands:

```text
node src/test/editor/ac057_color_test.cjs
node src/test/editor/ac073_color_test.cjs
node src/test/editor/ac073_blue_boost_test.cjs
node src/tools/ac057_color_compare.cjs INPUT
```

The private input comparison is ignored under `output/ac057-color/`. It uses
the same 600x448 cover composition and the same optical display model for all
three algorithms. It records ink counts and software processing time, not
measured color error. Atkinson's cleaner flat areas can lose weak tonal detail;
neither candidate can make a native solid pigment more saturated by remapping
its code. Physical image acceptance and POF HIGH observation remain pending.

ESP-IDF compilation and flashing remain with the user. These changes require
an updated firmware to embed the new Web processor and controls; refreshing the
browser alone cannot install them. No configuration/gallery data is erased.

Final checks passed for this development step: all three EPD ASan/UBSan variants
(26.58s), the AC057 optical tests, AC073 optical/blue-boost regressions, all 31
profile tests, and both ID58 and ID55 desktop/mobile
browser suites in all three themes. Final screenshots were inspected for fit
and overlap. `git diff --check` passed. No ESP-IDF build or hardware access was
performed; physical color improvement is not claimed from these software tests.

To compare on hardware, use an original RGB image, choose `ac057-spec-fs` with
the natural effect preset and keep the same composition when switching to
`ac057-spec-atkinson` or `q4`. Already-quantized gallery PNGs intentionally keep
their native pixels and cannot recover discarded source color detail. The
defaults and existing gallery are preserved. Request the `AC057TC1 POF observe`
line from the next user-run refresh to assess the unresolved power-off behavior.

## Native Black Report and Full-Field Check (2026-10-24)

The user explicitly clarified that the first `BLACK 0x0` diagnostic band looks
blue to the eye, not merely dark hair/clothing in a photograph. Do not dismiss
that report as photographic white balance or close optical acceptance based on
the typical cool dark-state coordinates. The native diagnostic bypasses image
quantization. Exact pixel-code generation and reference register values still
do not prove correct electrical transfer, waveform/calibration or panel behavior.

Added `src/tools/ac057_native_states.cjs` to generate exact 600x448 full-field PNGs
under ignored `output/ac057-native-states/`. With natural tone settings they
remain byte-identical through q4 and both AC057 optical algorithms. Decoded PNG
pixels and the expected frame CRC are checked, and the actual driver packer is
tested independently for every byte of these fields:

| Field | Native code | Each 4bpp byte | Bytes | Expected frame CRC32 |
| --- | ---: | --- | ---: | --- |
| Black | 0 | 00 | 134400 | 6f0374a9 |
| White | 1 | 11 | 134400 | 2fa3b7c8 |
| Blue | 3 | 33 | 134400 | aee2310a |

The expected CRC is comparable with the existing `AC057TC1 frame sent` log in
v1/v2/v3; it covers software-prepared data, not a panel-RAM or electrical readback.
A matching black CRC with an eye-observed blue field narrows further work away
from picture quantization, but does not by itself diagnose panel aging.

The generator checks and regular EPD ASan/UBSan suite passed (17.60s). Runtime
firmware, analog parameters and Web controls were not changed in this follow-up;
the existing firmware can display the PNGs without recompilation. Start with
one full-black field, natural settings, and the next frame log. The white/blue
files are optional controls, not an automatic repeated repair cycle.

## Confirmed Black Frame and Initialization A/B (2026-10-24)

The user's uploaded native-black test produced the exact expected software
frame: 134400 bytes, CRC32 `6f0374a9`. The accompanying log has one libpng decode,
no RGBA fallback, 103ms power-on and 29749ms refresh. POF observation reports
`high_seen=1 first_high_ms=64 final_level=1` before sleep. This particular run
therefore confirms a prepared all-zero black frame and a sampled POF LOW-to-HIGH
transition before sleep. It does not support blaming picture quantization or
premature sleep for the reported blue-looking black field. CRC is still not
electrical readback, and GPIO timing does not measure analog rail voltages.

Two public implementations use a different initialization register sequence:

- [Zephyr AC057TC1 driver, pinned commit](https://github.com/zephyrproject-rtos/zephyr/blob/8a0f56842e4d987141f24d88e49065a1595fa912/drivers/display/display_ac057tc1.c)
- [Soldered Inkplate 6COLOR driver](https://github.com/SolderedElectronics/Inkplate-Arduino-library/blob/master/src/boards/Inkplate6COLOR/Inkplate6COLORDriver.cpp)
  was cross-checked, but its code is not imported.

| Initialization item | Existing Waveshare baseline | Zephyr comparison |
| --- | --- | --- |
| PWR 01h | 37 00 23 23 | 37 00 05 05 |
| PLL 30h | Explicit 39 | No write; reset/panel defaults apply |
| TCON 60h | 22 | 20 |

These differences are evidence for a controlled comparison, not proof of the
root cause. The local candidate uses Zephyr's complete register list in order:
`00/EF 08`, `01/37 00 05 05`, `03/00`, `06/C7 C7 1D`, `41/00`, `50/37`,
`60/20`, `61/02 58 01 C0`, `E3/AA`, 100ms, `50/37`. The baseline's known reset,
SPI transport, cooperative bounded waits, data packing, refresh, 300ms POF
observation and sleep behavior remain unchanged. This is an initialization-only
adapter, not a claim to reproduce the complete Zephyr board/OS implementation.
No guessed `82` VCOM value, waveform upload, EEPROM rewrite or automatic retry
is introduced. The candidate includes reference power-register changes and is
explicitly experimental; optical/electrical compatibility remains unverified.

Zephyr source SHA256:
`214eea0439825da9cb39e529bf3575c852cc9bda75ddf75570aca2e24f74d574`.
Its Apache-2.0 license and attribution are retained in
`docs/licenses/Zephyr-Apache-2.0.txt` and `Zephyr-AC057-NOTICE.txt`.
The cached source is under `output/references/ac057tc1/`.

### Configuration and Rollback

- Both choices exist in one firmware. Missing/corrupt driver index defaults to
  Waveshare. No automatic switch is made after upgrading.
- `/panel_config` exposes `active_ac057_driver`, `pending_ac057_driver` and
  `ac057_driver_options` when active or pending panel is ID58. Other panels keep
  their prior response contract. Existing `ac073_driver` fields are unchanged.
- POST `ac057_driver` is accepted only for ID58 and only for its two exact IDs.
  Cross-family selections, mixed driver fields, wrong types and unknown names
  are rejected. Save uses the existing display try-lock and one NVS commit with
  panel/BUSY and the optional `epd/ac057_driver` key. Omitting the driver keeps
  its preference, including when selecting another screen.
- Driver selection is applied only on startup, in both early configuration load
  and direct `epd_init()` paths. Saving cannot change the active refresh.
  The existing delayed reboot rechecks pending state under the display lock;
  reverting to the active choice cancels an unnecessary queued restart.
- The existing screen configuration page shows a separate ID58 initializer
  selector, active/pending identities and an experimental save confirmation.
  Old firmware responses without these fields leave the selector unavailable
  and do not cause a fabricated/default driver to be submitted.

For a user-run comparison, compile/update once, keep ID58, select the Zephyr
AC057 initialization test option in device configuration (not the image algorithm
menu), and save/reboot. Confirm `driver=ac057-zephyr-init-v1 experimental=1` in
the next init log, then use the same native-black PNG and natural image settings.
Its frame CRC must remain `6f0374a9`. Return to the Waveshare baseline through
the same selector to reverse the experiment. Do not use image adjustments to
compensate for a native black-field problem, and do not diagnose aging solely
because either candidate fails optical acceptance.

Checks cover both register sequences, identical seven-color frame data, failure
propagation, independent saved preferences, boot activation and restart reverts.
Real-cJSON HTTP checks cover 120 fixtures including new success, bad-input,
storage-read/write and busy cases. Browser checks cover explicit save versus
selection-only, pending/current state, baseline rollback, old-API fallback,
wrong-panel omission, plain-text errors and three themes at 1440/390 widths.
Reproduction: existing EPD suite, `src/test/http_receive/run_tests.py --sanitize`,
`node src/test/web/ac057_driver_regression.cjs`, and the existing ID58 workspace suite.
No firmware build, serial/device operation or production deployment was performed.

Final A/B-source validation passed: three EPD ASan/UBSan build variants (24.54s),
all 120 real-cJSON configuration cases, the dedicated ID58 driver-selector browser
suite at desktop/mobile sizes in three themes, and the existing ID58 workspace /
ID55 configuration regression. Both early and direct initialization loads apply
the saved ID58 preference. Screenshots were inspected and `git diff --check`
passed. This validates software selection and byte sequences, not that the
candidate restores the user's native black optical state.
