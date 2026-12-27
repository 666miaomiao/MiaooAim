# EL057TR1 · 5.7 寸黑白红屏

> 本文保留面板适配记录。部分历史测试脚本只用于内部验证，社区版可执行的测试见[测试说明](../src/test/README.md)。

选 **ID 56 · EL057TR1 · 5.7 寸黑白红 · 600×448**。已有月历出图反馈，文字边缘偏软，清晰度仍需实屏对照。测试时先显示黑字、红字和一像素边框，再对照月历，便于区分原生像素表现与页面排版。

同为 600×448，黑白黄 `ED057TC1` 选 [ID 57](ed057tc1-display-bringup.md)，黑白 `EL057TD1C5-ZBY` 选 [ID 62](el057td1-display-bringup.md)。ID 56 日常使用全刷，不具备 ID 62 的自动差分模式。

## 型号依据与验证记录

Status: ID56 basic month-calendar display reported working by the user,
2026-10-23. The user identifies the panel as 5.7 inches and reports soft text
and unsuitable calendar layout. Full electrical/waveform compatibility and
final image quality remain unverified. Existing AC073TC1 work is retained.

## Identified Evidence

- The supplied label reads `EL057TR1`, `M1-A8` and `-1.30`.
- The other supplied FPC photo shows connector positions `1` and `24`, and
  markings including `E219454`, `ICA-FU-13` and `1836`. These markings do not
  establish a display-controller identity or the connection between the photos.
- The user believes the panel is three-color and about 5.83 inches; no driver,
  panel datasheet or previously working configuration is available.
- The user subsequently confirmed that its physical size matches a 5.83-inch
  panel and the package marking cannot be read. This does not settle geometry
  or controller identity; no further package photo is required for this candidate.
- The E Ink product table lists EL057TR1 as 5.65 inches, 600x448, Spectra B/W/R,
  AIO TCON and SPI. This is the best model-specific geometry evidence found.
- The seller lists 640x448 instead. Keep this disagreement explicit; the photos
  do not resolve it by pixel counting.

Sources:

- [E Ink product table, hosted by Ineltek](https://www.ineltek.com/wp-content/uploads/2019/04/EINK-Display-Flyer-1.pdf)
- [Seller's EL057TR1 listing](https://xsrupb.com/index.php?route=product/product&product_id=20)

## Related References

The locally available `ED057TC6 Ver 0.2_Preliminary_20161004.pdf` was inspected,
including rendered pages 6 and 26. SHA256:
`d8cdb08ac0d1c453af959790e09a720d6c5cc6cefe63cb734ee34452c93ad23f`.
It describes a different model. No source found establishes that its controller,
waveform, FPC pinout and initialization are interchangeable with EL057TR1 M1-A8.

Relevant ED057TC6 facts for a later comparison:

- Page 4: 600x448 B/W/R, integrated controller and external waveform memory.
- Page 6: a 24-pin interface with separate host-to-memory select and memory
  data-output signals, in addition to the display SPI signals.
- Page 12: two pixels per byte on command 0x10, with black0, white3 and red4
  when the documented DDX setting is used; 600x448 requires 134400 wire bytes.
- Pages 18 and 26: SPI-memory bypass control and bounded power-on sequencing
  are relevant to an eventual port.

The first supplied photo shows an eight-pin package on the FPC. Its marking and
function cannot be read from the image. It is a candidate memory-identification
lead, not proof of a particular flash chip or display controller. The label
`-1.30` has not been converted into a VCOM register setting.

Additional primary reference: [ADI's ED057TC6 evaluation-board guide](https://wiki.analog.com/resources/eval/user-guides/ev-gear-eink1z).
It confirms support for ED057TC6 on that board, not EL057TR1 compatibility.

The pinned [GxEPD2 600x448 BWR reference](https://github.com/ZinggJM/GxEPD2/blob/de82887e77a78528ea386e68bba2cb0291d2c319/src/epd3c/GxEPD2_583c.h)
names GDEW0583Z21 / IL0371. Its geometry and pixel coding alone do not identify
the user's panel. The initial research did not install its parameters. The
subsequent ID56 candidate uses that complete reference setup, explicitly as an
unverified compatibility hypothesis rather than a manufacturer EL057TR1 driver.

## Project Integration Point

The current project already packs this class of black/red planes into a
four-bit stream in `panel_write_uc8159_interleaved`. A 600x448 logical image
needs two 33600-byte planes. These capacity and encoding facts are useful for
tests of the candidate; they do not validate the physical panel protocol.

## ID56 Candidate

The device configuration page and menuconfig now expose EL057TR1 as 5.7 inches,
600x448 black/white/red. The Web entry records basic display working with image
quality still pending. The
saved ID is 56; all previous IDs keep their existing meanings. BUSY defaults to
idle-high as in the reference; an explicit saved override is retained.

`el057tr1_init` uses these independently transcribed reference register facts:

| Command | Data |
| --- | --- |
| 01 | 37 00 |
| 00 | CF 08 |
| 06 | C7 CC 28 |
| 30 / 41 / 50 / 60 | 3C / 00 / 77 / 22 |
| 61 | 02 58 01 C0 |
| 82 / E5 | 28 / 03 |

In particular, 82=28 is the reference VCOM setting, not a calibration derived
from the user's `-1.30` label. The driver does not read the FPC memory through
MFCSB/FMSDO or supply a custom waveform file. Compatibility with this panel's
stored waveform and required VCOM remains a material hardware assumption.

The flow is reset/setup, power-on 04, full 134400-byte 10 stream, existing 11
data-stop, 12 refresh, 02 power-off, 07/A5 sleep. Sleep invalidates initialization
so another frame resets/reinitializes. Full refresh is the only exposed mode.
The refresh must enter BUSY and finish within 90 seconds; completion returns as
soon as BUSY releases. Transfer, allocation and BUSY failures propagate without
publishing display success. Startup skips a redundant white refresh.

Local status reuses `coverage-three-v1` / `bwr` and the existing
black/white/red semantic inks. This avoids requiring a new image-processing
profile in the deployed backend. Job identity still includes panel ID and
dimensions.

Software verification covers the actual production driver with ASan/UBSan,
134400-byte content and row-boundary checks, raw-file/framebuffer parity,
consecutive refresh/sleep, a 35-second BUSY cycle, failures and superseded epochs.
Browser checks cover desktop/mobile, three themes, native three-color PNG,
download/upload agreement and mode switching. Server checks cover heartbeat
identity and shared PNG conversion. These checks do not confirm physical output.

Reproduce software checks with:

```powershell
.\test\epd\run.ps1
.\tools\prepare_web_tests.ps1
node src/test/editor/profile_test.cjs
```

The user retains firmware compilation and flashing. After updating, select
ID56, save/restart, and test the built-in pattern or a native 600x448 BWR PNG.
Capture the EL057TR1 initialization and BUSY logs with the first panel result.
An unchanged picture, timeout or wrong colors leaves compatibility unresolved.
No ESP-IDF firmware build, serial access, flashing, production deployment or
device configuration was performed during implementation.

## ID56 Month-Calendar Layout

The working-screen photo on 2026-10-23 shows the classic local month view.
Its previous generic 600/648-pixel layout always reserved six rows, leaving an
empty sixth week in October 2026. Its 16px lunar text used the small built-in
font path while dates used external 24px cells. The current-date circle was
also close to the two-digit number.

The classic month renderer now selects a dedicated layout only for ID56 at
600x448. It uses the actual four, five or six weeks, 16px side margins, a compact
header/footer, and thin continuous grid lines. Native 32px dates are used when
space permits, with 24px dates in six-week months. Lunar labels, weekdays and
footer use native 24px cells. The current date has a separate underline in the
gap between number and lunar label, with no mark drawn across the number.

Existing `cjk24.mef` and `cjk32.mef` resources are reused. No font file or font
partition size changed. Glyph availability is probed before choosing the native
sizes; missing resources use bounded built-in cells so a 32px fallback cannot
overflow a 24px lunar slot. Fontless fallback is coarser and is not a substitute
for the normal installed font resources.

`src/test/calendar` compiles the production month renderer and real font/framebuffer
code with ASan/UBSan. It checks 192 months, complete holiday labels, all calendar
cell bounds, panel isolation, four/five/six-week examples and absent-font
fallback. Representative 24/32px Chinese and numeric glyphs are compared bit for
bit with their source cells in both black and red, preserving the original
strokes without glyph resampling. Raw rendering of the previous fallback paths
for IDs 0, 10 and 54 remained byte-identical to the captured baseline.

Run `./test/calendar/run.ps1` from the project root. Rendered PPMs are written
under ignored `output/calendar-57/host/`. The native-font comparison uses the
unchanged shared 600x448 layout (ID22) as the left reference and the new ID56
layout as the right side. It is software framebuffer output, not an optical
simulation or a photograph of the screen.

This update does not change voltage settings or refresh waveforms. The user
retains firmware compilation/flashing; physical text sharpness must be checked
after updating. The overview and almanac styles retain their existing layouts.
