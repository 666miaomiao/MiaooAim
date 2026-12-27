# MiaooAim 固件下载 · 2.4.4

配套 4.2 寸设备推荐使用 **官方固件**。其他尺寸或二次开发请选择 **融合版**。

| 固件 | 适用范围 | 更新方式 | 构建号 |
| --- | --- | --- | --- |
| [官方固件 · 2.4.4](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-4.2-v2.4.4-full-16MiB.bin) | 配套 4.2 寸设备，支持 9 款面板 | 官方 OTA | `102040400` |
| [融合版 · 2.4.4](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-All-v2.4.4-full-16MiB.bin) | 58 款面板，含 4.2 寸、4.26 寸和其他尺寸 | USB | `202040401` |

> **全量 BIN 适合新板初装。** 从 `0x0` 写入会覆盖配网、配置、图库和画布。已有设备请先备份，官方固件用户可在「设备配置 → 备份与版本」检查更新。

在 [GitHub Release v2.4.4](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) 的 `Assets` 中选择与面板匹配的一份 BIN，也可下载[两款固件合集](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-v2.4.4-USB-full.zip)并解压。`Source code` 压缩包仅用于[自行编译](RELEASE.md)。

## 写入开发板

1. 确认使用 ESP32-S3 和 16 MiB 闪存，推荐 N16R8。完整 BIN 为 16,777,216 字节。请对照 [SHA256SUMS](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/SHA256SUMS) 核对文件名和 SHA-256 摘要。若不一致，请勿烧录。
2. 用 USB 数据线连接空白开发板。打开 [Flash Download Tool](https://www.espressif.com/zh-hans/support/download/other-tools)，选择 `ESP32-S3` 和 `SPIDownload`，只勾选一份完整 BIN。起始地址填 `0x0`，设置 DIO、80 MHz、16MB。
3. 确认串口，点击 `START`。完成后复位，按[使用说明书](使用说明书.md)连接设备并[选择屏幕](panel-guide.md)。

**已有设备请先备份。** 旧分区布局无法直接通过 OTA 迁移。更换布局或切换固件系列时，请先导出配置、备份图库并另存画布素材，再通过 USB 写入目标固件。不要向设备网页上传全量 BIN。

[项目首页](../README.md) · [设备统计说明](project/SECURITY.md#设备统计) · [反馈问题](https://github.com/666miaomiao/MiaooAim/issues)
