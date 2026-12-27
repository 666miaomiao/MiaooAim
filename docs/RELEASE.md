# 编译融合版 · v2.4.4

公开工程面向 ESP32-S3，包含设备固件和内置网页。默认构建号为 `202040401`，通过 USB 安装和更新。需要官方 OTA 的配套 4.2 寸设备，可直接[下载官方固件](download.md)。

[全部源码](../src/) · [主程序](../src/main/app_main.c) · [屏幕驱动](../src/main/epd/drivers/) · [设备网页](../src/web/)

## 1. 获取完整工程

[下载 v2.4.4 源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip) 后解压，或使用 Git 获取源码。

```sh
git clone --depth 1 --branch v2.4.4 https://github.com/666miaomiao/MiaooAim.git MiaooAim
cd MiaooAim
```

在 VS Code 或 ESP-IDF 终端中打开**仓库根目录**。看到 `CMakeLists.txt`、`partitions.csv` 和 `src/` 才是正确位置。构建入口仍在根目录，固件主组件已整理至 `src/main/`。从旧目录结构更新时，建议使用新的构建目录。

## 2. 编译

使用 ESP-IDF 5.5.4，推荐 ESP32-S3 N16R8。首次构建需联网下载托管组件和公开字体。在已激活的 ESP-IDF 环境中运行以下命令。

```sh
python -m pip install -r src/tools/requirements-fonts.txt
idf.py build
```

工程默认选择 `esp32s3`。需要更改空白板的默认面板时，运行 `idf.py menuconfig`，进入 `MiaooAim screen defaults`。设备已有的选择优先。字体下载失败请看[字体说明](fonts.md)。

| 编译产物 | 用途 |
| --- | --- |
| `build/epaper_uploader.bin` | 应用分段，只能写到相应的应用分区 |
| `build/bootloader/bootloader.bin` | 引导程序 |
| `build/partition_table/partition-table.bin` | 分区表 |
| `build/ota_data_initial.bin` | 启动槽初始状态 |
| `build/fontfs.bin` | 字库资源 |
| `build/flash_args` | 本次生成的各分段、参数与写入地址 |

## 3. 首次写入空白板

确认实际串口和 16 MiB Flash 容量，再将示例中的 `COM3` 换成设备串口。

```sh
idf.py -p COM3 flash monitor
```

在设备网页的「设备配置 → 备份与版本」或 `GET /version` 中核对版本号、构建号和运行槽。应用分段不能写到 `0x0`。若使用免编译全量 BIN，请改用[整包安装说明](download.md#写入开发板)。

## 4. 已有设备与分区

先备份配置和图库，另存画布素材并记录屏幕型号、方向与网络设置。配置 JSON 不包含全部数据，选中文件后会直接开始导入。更换分区布局、切换版本系列或覆盖启动选择数据前，先确认恢复方法。

| 区域 | 起始地址 | 空间 |
| --- | --- | --- |
| 应用槽 0 | `0x20000` | 4.5 MiB |
| 应用槽 1 | `0x4A0000` | 4.5 MiB |
| 字库 fontfs | `0x940000` | 2.875 MiB |
| 用户文件 spiffs | `0xC20000` | 3.875 MiB |

两个槽共用字库和用户文件区。完整布局见[分区表](../partitions.csv)。不要公开个人设备的整片闪存读回文件。

[项目首页](../README.md) · [源码导览](../src/README.md) · [主机测试](../src/test/README.md) · [安全说明](project/SECURITY.md)
