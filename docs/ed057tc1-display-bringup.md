# ED057TC1 · 5.7 寸黑白黄屏

> 本文保留面板适配记录。部分历史测试脚本只用于内部验证，社区版可执行的测试见[测试说明](../src/test/README.md)。

**选屏。** 在「设备配置 → 屏幕选择」中选 **ID 57 · ED057TC1 · 5.7 寸黑白黄 · 600×448**。排线标识里是 `ED`，不要误选 `EL057TR1` 黑白红或 `EL057TD1C5-ZBY` 黑白屏。三款尺寸相同，墨色与驱动不同。[对照各款 600×448 屏幕](panel-guide.md)

**显示效果。** 样屏已出图，黑色和黄色偏淡，色彩质量未通过验收。先用白底、黑字、黄色色块确认实际墨色，再看图片。此项只使用全刷。下文保留最初识别时的不确定项和各版时序调整，按日期阅读。

## 初始识别与试验记录

Status, 2026-10-24: user requested an experimental implementation using the
available photos and references. ID57 is now a separate 600x448 BWY, full-only
candidate. Controller, pinout, waveform and VCOM compatibility with the actual
ED057TC1 remain unverified. This is not a manufacturer-certified ED057TC1 driver.
The assistant has not built/flashed firmware or accessed the device. The user
subsequently ran it: BUSY completed, but the stable diagnostic photo has very
faint yellow and nearly invisible black text on white/yellow. Physical display
quality has therefore NOT passed acceptance.

## Evidence

- The user's new front-label photo reads `ED057TC1`, with a suffix appearing to
  read `U1-A7`, and a separate `-2.95` marking. The suffix is not fully legible.
- The other FPC photo shows `E219454`, `ICA-FU-13`, `94V-0 1913`, and connector
  positions `1` and `24`. These do not identify a display controller or prove
  compatibility with the current adapter pinout.
- There is an eight-pin package on the first FPC. Its type and connection have
  not been established. Do not label it EEPROM or flash as a confirmed fact.
- The user has no specification or driver files. No working existing panel ID
  has been reported for this screen.
- The E Ink product table hosted by Ineltek identifies ED057TC1 as 5.65 inches,
  600x448, Spectra B/W/Y, AIO TCON, SPI, without partial-update support.
  The search index still supplies that table; the current direct PDF download
  redirects and returns HTTP 404. A complete PDF was not downloaded this turn.
- Unisystem's current ED057TC1 product page independently lists 5.65 inches,
  600x448, SPI, black/yellow/white and active area 114.90x85.80 mm. It is product
  metadata, not a register-level initialization specification.

## Sources Checked

- [E Ink product table, historical Ineltek PDF URL](https://www.ineltek.com/wp-content/uploads/2019/04/EINK-Display-Flyer-1.pdf)
- [Unisystem ED057TC1 product page](https://unisystem.com/product/displays-e-paper/e-paper/ed057tc1-electronic-paper-display-from-e-ink-co)
- [Eukleed ED057TC1 page](https://www.eukleed.fr/en/solution-daffichage/ed057tc1):
  its PDF control has `href="#"` and is hidden in the page markup; it does not
  provide a specification download. The listing's 660x448 contradicts the
  E Ink table and must not override the better-supported 600x448 geometry.
- [GxEPD2 supported-panel list](https://github.com/ZinggJM/GxEPD2#supported-spi-e-paper-panels-from-good-display):
  the reviewed list does not name ED057TC1. Similar-size BW/BWR and seven-color
  drivers are not evidence of electrical or waveform compatibility.
- Public GitHub issue search for exact `ED057TC1` returned zero results. This
  is not an exhaustive authenticated code search and does not establish that
  no implementation exists anywhere.
- The local Downloads folder contains `ED057TC6 Ver 0.2_Preliminary_20161004.pdf`,
  which describes another model. Its red-panel parameters are not TC1 evidence.

## Unverified Hardware Properties

1. Exact ED057TC1 FPC pin assignment and adapter routing, including any memory
   select, memory output, and power pins.
2. Controller identity and model-specific initialization/power sequencing.
3. Black/white/yellow wire encoding and BUSY behavior.
4. Whether a panel-mounted memory supplies the waveform and calibration;
   if so, the documented access protocol and required wiring.
5. Meaning and register encoding of the `-2.95` label. It must not be used as
   supply voltage or converted to a VCOM register by guessing.

## Experimental Reference Implementation

The newly located [Good Display GDEW0583C64 product page](https://www.e-paper-display.com/products_detail/productId=388.html)
documents a different 600x448 BWY / 24-pin SPI panel. Its
[Arduino OTP reference download 766](https://www.e-paper-display.com/download_detail/downloadsId=766.html)
was downloaded and inspected, SHA256:
`0e148e2ded40ca8f4b614fe180f531685226801b16cc772fff6e14eff2911fee`.
Local reference archive: `output/references/ed057tc1/GDEW0583C64_Arduino_OTP.zip`.

Important provenance caveat: the C64-labelled official ZIP contains a directory
and sketch named `GDEW0583Z21_Arduino_20191016/.../GDEW0583Z21_Arduino.ino`,
including comments that still call the accent red. The candidate independently
implements that published command model, mapping its accent code to yellow;
it does not infer that TC1 and Z21 have the same calibration. No demo application
or bundled artwork was imported into the firmware.

Reference commands, in order: `01/37 00`, `00/CF 08`, `30/3A`, `82/28`,
`06/C7 CC 15`, `50/77`, `60/22`, `65/00`, `61/02 58 01 C0`, `E5/03`,
then `04` power on. Reset low/high delays are 10ms each, following the minimum
delay stated in the sample comments instead of its contradictory 1ms calls.
The `82/28` VCOM value is the sample's **uncalibrated reference value**; it is
not calculated from the user's `-2.95` sticker. No LUT upload or panel memory
rewriting is added.

The initial v1 frame transmission was command `10`, 134400 bytes, row-major, first pixel in
the high nibble: black=0, white=3, yellow=4. Refresh is `12`, then `02` power-off;
the published sample does not issue deep-sleep `07/A5`. The v2 change below
adds a data-stop handshake before refresh. Initialization is
repeated for subsequent frames. BUSY defaults to low-busy/high-idle with `71`
status probes; an explicit saved idle-polarity override is preserved. Refresh
must enter busy and finish within 90s. Failure is propagated without retries,
without a success commit and without more SPI commands on a failed bus.

## Data and UI Integration

- ID57 advertises `coverage-three-v1`, `bwy`, black/white/yellow, no red.
- The yellow framebuffer is sent explicitly, never through the unused red plane.
- Raw files use black/yellow (67200 bytes). Black-only and fixed-slot
  black/red-placeholder/yellow files are also accepted; incomplete/oversized
  files are rejected. Existing panels keep their original packing and formats.
- Native-size BWY PNG preserves the once-decoded libpng row path with no full
  RGBA buffer. Generic image conversion uses existing BWY capabilities.
- ID57 joins the native 600x448 month-calendar layout and weather styles A/B/C.
  Red text falls back to black for readability; it is not turned into pale
  yellow text. Yellow remains available for images and the diagnostic chart.
- Web configuration and menuconfig expose the experimental choice.
- The configuration-page diagnostic displays black/white/yellow bars and labels.

## First Physical Test

Compile the source, select ID57 in device configuration, and use the default
BUSY idle-high setting initially. Run the clarity diagnostic once and capture
`ED057TC1 init`, all `BUSY` stages, and the final result. Normal transport logs
are not proof that the colors or electrical settings are correct. If it times
out, stays blank, or displays incorrect colors, do not repeatedly invoke repair
cycles; disconnect power and investigate the recorded stage before more trials.
Confirm bars and border geometry before photographs, repeated refresh, and
sleep/wake acceptance. ID56 and other known-working choices remain available.

## Software Verification (2026-10-24)

Passed with the final sources:

- EPD production-source tests in all three existing driver build variants:
  full frame/row boundaries, reference command bytes, reinitialization,
  35-second simulated refresh, BUSY/SPI/allocation failures, epoch cancellation,
  native diagnostic bars, saved selection and existing-panel regressions.
- Image conversion ASan/UBSan tests with both LodePNG and official libpng/zlib:
  exact native BWY pixels, absent red plane, compact raw-file ordering, and
  libpng once-decoded/no-full-RGBA path.
- Real framebuffer tests, including compact/padded BWY import/export and
  truncated-file rejection.
- Calendar tests (6 cases), weather HTTP/configuration tests and weather
  production-dispatch tests, including ID57 availability.
- Browser settings and image-workspace checks at desktop/mobile sizes and
  three themes: BWY palette, current preview/export/upload byte equality,
  output-mode switching and no browser exceptions. Shared profile tests: 30.

Reproduction entry points: `src/test/epd/CMakeLists.txt`,
`src/test/fb_render/CMakeLists.txt`, `src/test/image_quant/run.sh`,
`src/test/calendar/run.ps1`, `src/test/weather/config_http_test.py`,
`src/test/weather/integration_test.py`, and
`node src/test/web/el057tr1_regression.cjs --bwy` after
`src/tools/prepare_web_tests.ps1`. Browser evidence is under
`output/web-tests/ed057tc1/`.

ESP-IDF compilation, application-size verification and actual panel behavior
remain pending. The user retains compilation/flashing/device-test control.

## Diagnostic Memory Follow-Up (2026-10-24)

The user reported `HTTP 500 / ESP_ERR_NO_MEM` when opening the diagnostic chart.
The shared non-E6 diagnostic path still allocated full DMA planes, including an
unused red plane. This has been reproduced and corrected for all panel families;
ID57 now allocates black/yellow CPU planes with PSRAM preference instead of three
full DMA planes. See [diagnostic memory](notes/diagnostic-memory.md). This allocation
fix does not alter the experimental panel's driver parameters or establish
physical color/waveform compatibility.

## Stable Pale Image and DSP Candidate (2026-10-24)

The user confirmed that the photo was taken after the page reported completion
and the screen stopped changing, using the same main board, adapter and supply
that worked with EL057TR1. This rules out a photograph of an intermediate refresh
state; it does not establish the controller identity, rule out load-dependent
supply behavior, or prove that the ED057TC1 panel itself is healthy.

The earlier driver host fixture substitutes text with rectangles. A new
`src/test/epd_native` test compiles the production pattern function, real framebuffer,
real fonts and actual UC8159 packing. It checks every glyph pixel in the final
134400-byte stream, including a null red-plane pointer. Expected counts:
black 69050, white 133885, yellow 65865. All title/footer/black-on-white and
black-on-yellow text remains code 0; the white-on-black label is code 3. The
generated PNG is a logical-color reference, not a prediction of physical inks.
This checks host-generated bytes, not electrical SPI transmission or panel RAM.

One documented protocol difference was identified: the
[IL0371 command description, DTM1/DSP/DRF](https://cursedhardware.github.io/epd-driver-ic/IL0371.pdf)
and the related ED057TC6 document require Data Stop (`11h`) after the frame,
before Display Refresh (`12h`). The C64-labelled Arduino sample omits it and
v1 deliberately followed that sample. Neither reference identifies ED057TC1
conclusively, so this remains a single-variable compatibility candidate.

The ID57 driver now logs `ed057tc1-bwy-dsp-v2`. Buffer and raw-file paths both
wait for idle, send `11h`, allow a 100ms settling interval and wait for BUSY
release before `12h`. The data-stop wait is bounded by the existing 90-second
ID57 update limit; a failure aborts without issuing refresh. Other UC8159 panels
retain their existing `11h` behavior, without the new ID57 waits.

Only the frame-end handshake changes: VCOM remains `82/28`, and PLL, booster,
flash-related commands, color codes, pixel data and shutdown settings stay
unchanged. In particular, `65/00` in the related E Ink document controls host
flash bypass; it is not sufficient evidence that the panel's waveform memory
was disabled. No `E5` change or voltage sweep has been introduced.

The firmware polls BUSY only. It does NOT read back `DATA_FLAG`, panel RAM,
temperature, VCOM or the panel memory. Host tests cover the DSP ordering and
busy completion/timeout, but only another user-run physical comparison can show
whether v2 improves the pale image. It is not yet a confirmed optical fix.

Reproduce the real-font check:

```sh
cmake -S src/test/epd_native -B output/ed057tc1/native -G Ninja
cmake --build output/ed057tc1/native --parallel 2
ctest --test-dir output/ed057tc1/native --output-on-failure
```

The output directory contains `ed057tc1-expected.bin` and
`ed057tc1-expected.ppm`; the workspace also has a PNG conversion for inspection.

v2 host validation passed in all three EPD build variants, including a simulated
busy interval after DSP and a stuck-DSP timeout that issues no DRF. Native-font
pixel/packing validation passed under ASan/UBSan. Expected frame SHA256:
`d6e63b05d06253251565dafd79f09e9e2319b2e6a0a0f103515e68adb708542e`.
No ESP-IDF firmware build or device operation was performed for this update.

## Minimum Timing Correction (2026-10-24, v3)

The user reports that the image is still pale, rather than an allocation error.
There is no new driver-ID log confirming which binary produced that image, and
no measured ambient temperature was supplied. Do not conclude panel aging or
change the reference PLL based on that report alone.

Re-reading the downloaded Good Display Arduino source exposed a porting gap:
`lcd_chkstatus()` polls BUSY and then calls `driver_delay_xms(200)` before returning.
The candidate polled BUSY after a 100ms delay but had no delay AFTER idle. In
particular, it could send power-off immediately after refresh BUSY released.
The delay before polling is not equivalent to the reference's post-idle delay.

A host regression first failed on the old code because the time from power-on
idle to the initialization return was less than 200ms. The current implementation
now retains at least 200ms after successful power-on, refresh, and power-off waits.
BUSY timeout/SPI failures still return immediately; the settling delay never
turns a failed wait into success. No extra refresh or automatic repair cycle is
introduced.

The actual workspace `sdkconfig` uses `CONFIG_FREERTOS_HZ=100`. A one-tick
`vTaskDelay(pdMS_TO_TICKS(10))` can be shorter than 10ms depending on tick phase.
The reset low/high and explicit control delays now use a monotonic deadline,
reusing the existing minimum-delay implementation previously used by ID55.
ID55's behavior and the ordinary shared `delay_ms()` remain unchanged.

The ID57 log now identifies `ed057tc1-bwy-timing-v3`, with `reset_min_ms=10` and
`idle_settle_ms=200`. Initialization bytes, VCOM `82/28`, PLL `30/3A`, booster,
pixel encoding, 134400-byte payload, 2MHz SPI, v2 Data Stop and diagnostic artwork
are unchanged. This corrects two reference-timing discrepancies, not the still
unverified ED057TC1 waveform/calibration compatibility.

Validation covers minimum reset duration and all three post-idle gaps at
100Hz/1000Hz, including partial-tick wakeups, plus the existing driver regression
variants, errors, raw-file paths and native-font packing test. Physical optical
improvement remains pending a user-run comparison. Compile/flash remain with
the user. After confirming the v3 log, run the same diagnostic once; unchanged
results would mean this timing correction has not visibly fixed the symptom,
not that software and electrical compatibility have been completely ruled out.

Manufacturer/distributor information request, not sent:

> ED057TC1, label U1-A7 (photo available), marking -2.95, 600x448 B/W/Y.
> Please provide the panel datasheet and reference driver, 24-pin FPC pinout,
> initialization/power sequence, BUSY timing, pixel encoding, and the waveform
> memory/VCOM calibration access method for this revision.
