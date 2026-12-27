# 屏幕驱动主机测试

从[驱动维护入口](../../../docs/epd-maintenance.md)按固定 ID 找到驱动，再根据改动选择测试。测试直接包含 `src/main/epd_stub.c` 和 `src/main/epd/` 下的实现，用替身提供 GPIO、SPI、DMA、NVS、锁、时钟和帧缓冲。可以检查命令顺序、编码及超时恢复，真实屏体颜色、灰阶、残影及电气时序需单独验证。

| 测试 | 用途 |
| --- | --- |
| `epd_faults`、`epd_faults_inky`、`epd_faults_qc` | 常规路径及两种初始化选项的驱动故障注入，覆盖编码、等待、资源回收和刷新抢占 |
| `epd_msp42` | 用 `MSP_EDITION_42=1` 在主机模拟 4.2 寸的 9 款型号限制及旧配置恢复。范围仅限公开驱动代码 |
| `epd_unified` | 核对融合版 58 个可选型号、9 款可倒置面板、兼容 ID 39 和切换型号后的方向设置 |
| `panel_catalog_generated` | 核对目录与生成文件 |
| `epd_compatibility` | 与冻结指纹比对，检查已有型号的 SPI、GPIO 和时序变化 |

## Linux 或 WSL 上运行

在 Linux 或 WSL 准备 GCC 或 Clang、CMake、Ninja 和 Python 3。兼容性测试还会直接调用 `cc`。详见[主机环境准备](../README.md#驱动与存储)。在仓库根目录执行下列命令。

```sh
cmake -S src/test/epd -B /tmp/msp-epd-tests -G Ninja
cmake --build /tmp/msp-epd-tests --parallel 1
ctest --test-dir /tmp/msp-epd-tests --output-on-failure
```

默认启用 ASan 和 UBSan。Windows 的 PowerShell 也可从仓库根目录运行 `./src/test/epd/run.ps1`，脚本指定 WSL 发行版名为 `Ubuntu`。发行版名称不同时，直接在相应的 WSL 终端使用上面的命令。

## 如何判断覆盖范围

- 初始化失败后重试不得重复注册 SPI 总线与设备。分别覆盖帧缓冲写入、文件写入、清屏、色卡和修复图案。
- 模拟 BUSY 一直空闲、卡忙及重试恢复。测试 UC8176、UC8179、UC8253 局刷遇错后的恢复路径。ID 30 另测四位像素打包、DMA 分配失败和显式 BUSY 设置。
- 当等待互斥锁期间请求已被替换，校验旧任务不再执行 SPI/GPIO，不发完成通知，不改强制全刷状态，并释放自己持有的缓冲区。
- `test_gray42_lab` 覆盖九个 4.2 寸选项和兼容 ID 39。色卡命令成功不代表所有样屏都可分辨 16 档。ID 37 另有智能时钟、失败重试和窗口刷新用例。
- `diagnostic_memory_cases.inc` 在可用 PSRAM、内部堆 8 KiB、最大 DMA 块 4 KiB 的模拟场景中检查清晰度、修复和对照图。参见[诊断图内存说明](../../../docs/notes/diagnostic-memory.md)。

若只调试基础 C 用例，可在 Linux 或 WSL 中从仓库根目录单独编译以下目标。这里的 ID 52 和 BUSY 值 1 与主机测试的 [CMake 配置](CMakeLists.txt)一致，仅用于模拟。单独编译不包含其他编译变体、目录生成和兼容性检查。

```sh
gcc -std=gnu11 -I src/test/epd/include -I src/main \
  -DCONFIG_MIAOOAIM_DEFAULT_PANEL_ID=52 -DCONFIG_MIAOOAIM_DEFAULT_BUSY_IDLE=1 \
  -fsanitize=address,undefined -fno-omit-frame-pointer -g \
  src/test/epd/test_epd.c -o /tmp/msp-epd-fault-tests
(cd /tmp && ./msp-epd-fault-tests)
```
