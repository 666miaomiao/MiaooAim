# 屏幕驱动主机测试

从[驱动维护入口](../../../docs/epd-maintenance.md)按固定 ID 找到驱动，再根据改动选择测试。测试直接包含 `main/epd_stub.c` 和 `main/epd/` 下的实现，用替身提供 GPIO、SPI、DMA、NVS、锁、时钟和帧缓冲。可以检查命令顺序、编码及超时恢复，真实屏体颜色、灰阶、残影及电气时序需单独验证。

| 测试 | 用途 |
| --- | --- |
| `epd_faults`、`epd_faults_inky`、`epd_faults_qc` | 常规路径及两种初始化选项的驱动故障注入，覆盖编码、等待、资源回收和刷新抢占 |
| `epd_msp42` | 通过 `MSP_EDITION_42=1` 测试官方固件的 9 个型号。融合版覆盖 58 款面板 |
| `panel_catalog_generated` | 核对目录与生成文件 |
| `epd_compatibility` | 与冻结指纹比对，检查已有型号的 SPI、GPIO 和时序变化 |


## Linux 或 WSL 上运行

在 Linux 或 WSL 准备 GCC 或 Clang、CMake 和 Ninja。在仓库根目录执行下列命令。

```sh
cd src
cmake -S test/epd -B /tmp/msp-epd-tests -G Ninja
cmake --build /tmp/msp-epd-tests --parallel 1
ctest --test-dir /tmp/msp-epd-tests --output-on-failure
```

默认启用 ASan 和 UBSan。Windows 的 PowerShell 可从仓库根目录运行 `./src/test/epd/run.ps1` 调用 Ubuntu WSL。

## 如何判断覆盖范围

- 初始化失败后重试不得重复注册 SPI 总线与设备。分别覆盖帧缓冲写入、文件写入、清屏、色卡和修复图案。
- 模拟 BUSY 一直空闲、卡忙及重试恢复。测试 UC8176、UC8179、UC8253 局刷遇错后的恢复路径。ID 30 另测四位像素打包、DMA 分配失败和显式 BUSY 设置。
- 当等待互斥锁期间请求已被替换，校验旧任务不再执行 SPI/GPIO，不发完成通知，不改强制全刷状态，并释放自己持有的缓冲区。
- `test_gray42_lab` 覆盖九个 4.2 寸选项和兼容 ID 39。色卡命令成功不代表所有样屏都可分辨 16 档。ID 37 另有智能时钟、失败重试和窗口刷新用例。
- `diagnostic_memory_cases.inc` 在可用 PSRAM、内部堆 8 KiB、最大 DMA 块 4 KiB 的模拟场景中检查清晰度、修复和对照图。参见[诊断图内存说明](../../../docs/notes/diagnostic-memory.md)。

若只调试基础 C 用例，可直接编译以下目标。它不包含其他编译变体、目录生成和兼容性检查。

```sh
gcc -std=gnu11 -I test/epd/include -I main \
  -fsanitize=address,undefined -fno-omit-frame-pointer -g \
  test/epd/test_epd.c -o /tmp/msp-epd-fault-tests
(cd /tmp && ./msp-epd-fault-tests)
```
