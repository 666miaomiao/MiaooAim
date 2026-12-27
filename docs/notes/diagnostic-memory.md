# 清晰度诊断时的缓冲区分配

若「清晰度诊断」或「刷屏修复」提示内存不足，记录面板 ID、分辨率、墨色、可用 PSRAM 和内部最大连续 DMA 块。总空闲堆较大时也可能无法分配连续块。以下记录用 ID 57 的黑白黄面板说明如何去掉未使用的红色平面，并给出故障回归方法。若错误为 BUSY 超时，请先看[超时排查](../uc-display-timeout-check.md)。

## Defect and Reproduction

The old clarity-diagnostic allocator used PSRAM/8-bit buffers only for six- and
seven-color panels. All other panels requested a whole `MALLOC_CAP_DMA` block
for every color plane, including an unused red plane on monochrome/BWY screens.
These allocations compete for internal DMA-capable RAM, not the large PSRAM
pool. Total free heap therefore did not describe the relevant capacity.

For ED057TC1 (ID57, 600x448), one plane is 33600 bytes. Black, unused red, and
yellow requested 100800 bytes of DMA storage. A production-source host test
limited DMA to 65536 bytes and reproduced `ESP_ERR_NO_MEM` on allocation 3,
with zero SPI commands. This reproduces the common allocation defect; it is not
a measurement of the user's board's exact heap at the time of failure.

## Correction

- `diagnostic_plane_alloc` applies PSRAM-first, generic 8-bit fallback to every
  CPU-side diagnostic plane, independent of panel color family.
- Only required planes are allocated: BW=1, BWR/BWY=2, four-color=3,
  six-color=5, seven-color=6. A0's existing row-streamed diagnostic is retained.
- ID57 now uses 67200 bytes of CPU image buffers, preferably PSRAM. Its packed
  writer keeps the existing 300-byte DMA row. Raw-plane drivers already use
  `epd_bulk` and its bounded 4096-byte DMA staging buffer for non-DMA sources.
- Ghost-repair patterns use the same allocator and omit unused red planes.
  All three refresh-comparison implementations use it for baseline/changed
  frames as well.
- Allocation stops at the first missing required buffer. Partial allocations
  are released through the existing error path, with no display success
  reported. BUSY/SPI handling, packing, waveform parameters and refresh commands
  are unchanged.
- Allocation failure logs name the panel, buffer and requested bytes, plus free
  and largest-block sizes for PSRAM, internal memory and DMA memory. The HTTP
  error remains a JSON 500 with `ESP_ERR_NO_MEM`, and the transaction rolls back.

The font test already uses the PSRAM-aware normal framebuffer allocator; clear
operations already use small fill/row buffers. They do not need another large
DMA-plane fix. Genuine memory exhaustion can still fail, including insufficient
space for a small DMA transfer buffer. This change does not suppress that error
or claim that all memory failures are eliminated.

## Validation

`src/test/epd/diagnostic_memory_cases.inc` exercises production diagnostic code with
tracked heap capabilities and ASan/UBSan:

- All 48 valid panel descriptors, each with PSRAM and with a sufficient generic
  fallback heap (96 paths). The PSRAM case limits internal allocation to 8 KiB,
  aggregate DMA to 8 KiB and the largest DMA allocation to 4 KiB. Command/data
  fingerprints must match the unconstrained run.
- Required-plane count at first SPI, every plane-allocation failure, exhausted
  small DMA buffers, missing PSRAM plus insufficient internal memory, and stale
  epoch rejection before allocations or hardware calls.
- Representative BW/BWR/BWY/4C/6C/7C ghost-repair patterns and all three refresh
  comparison panels in fast/partial modes, with identical transfer fingerprints
  and resource cleanup.
- HTTP fixtures additionally assert JSON errors and transaction rollback for
  BW, BWR, BWY, four-color and six-color panels; existing seven-color error cases
  remain covered.

Reproduce from the repository root:

```sh
cmake -S src/test/epd -B output/diagnostic-memory/epd -G Ninja
cmake --build output/diagnostic-memory/epd --parallel 2
ctest --test-dir output/diagnostic-memory/epd --output-on-failure
```

Heap budgets describe the host fixture's allocations, not measured total
ESP-IDF/Wi-Fi/SPI-driver memory usage. Real-panel retry after a user-built firmware
update is still required. This work does not build/package firmware, flash,
open serial ports or operate a device.
