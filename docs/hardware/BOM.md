# MiaooAim 2.4.4 硬件准备

配套外壳与主板面向 4.2 寸设备。主板设计见[嘉立创 4.2 寸硬件工程](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1)。本仓库提供硬件兼容要求和接线说明，不含供应商、单价或采购订单。

**外壳文件**可在喵哎官方 QQ 交流群 **1102708081** 的「群文件」中下载。

## 选择主板与原理图

在[嘉立创设计图](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1)中切换「E-ink 外置驱动」和「E-ink 板载集成」。两种方案的屏幕接口不同，复刻前请对照所选工程的原理图和[物料清单](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#2)。点击图片可查看大图。

| 外置驱动 | 板载集成 |
| :---: | :---: |
| [![外置驱动版 PCB](../images/hardware/external-pcb.webp)](../images/hardware/external-pcb.webp) | [![板载集成版 PCB](../images/hardware/onboard-pcb.webp)](../images/hardware/onboard-pcb.webp) |
| [![外置驱动版原理图](../images/hardware/external-schematic.webp)](../images/hardware/external-schematic.webp) | [![板载集成版原理图](../images/hardware/onboard-schematic.webp)](../images/hardware/onboard-schematic.webp) |

四张预览图来自[喵哎 E-ink / 喵哎/MiaooAim 的嘉立创工程](https://oshwhub.com/team_voosogmo/project_fxbcjhaa)，原图未修改，采用 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/) 许可。制板请使用工程内的设计文件。

## 先核对三项

1. **主控与存储。** 推荐 ESP32-S3 N16R8，含 16 MiB Flash 和 8 MiB Octal PSRAM。两款完整镜像均为 16 MiB，不能直接写入只有 8 MiB Flash 的 N8 模组。无 PSRAM 设备的可用功能受限，尤其是大屏、多色画面和图片解码。
2. **屏幕与转接板。** 对照排线或背贴、分辨率、墨色与控制器查看[全型号选屏手册](../panel-guide.md)和[面板参数表](../supported-panels.md)。同尺寸屏幕可能使用不同电平、驱动或连接方式。使用融合版时，还要确认屏体、转接板和外壳的机械与电气兼容性。
3. **接线与供电。** 按[接线图](../images/wiring-diagram.png)和[引脚表](#引脚表)核对板卡。检查按键是否能用于预期的唤醒方式，保持供电稳定。低功耗表现需在成品板上实测。

## 引脚表

| 屏幕信号 | SCK | MOSI | DC | CS | RST | BUSY |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GPIO | 4 | 5 | 7 | 15 | 6 | 16 |

三个按键依次接 GPIO 9、46、3，对应上一页、刷新、下一页。BUSY 空闲电平随面板变化，首次选屏请使用对应默认值。

## 装好后验证

- 先在[硬件兼容核对表](BOM_ACTUAL.md)核对板卡与镜像，再按[USB 初装说明](../download.md)写入对应固件。整片写入会清除设备上的配置和用户文件。
- 如果使用官方包，进入「设备配置 → 4.2 寸屏幕」。融合版进入「设备配置 → 屏幕选择」，搜索排线号、分辨率或 ID，勾选「更多屏幕」查看所有型号，选择后保存并重启。
- 先用「屏幕选择 → 更多设置 → 清晰度诊断」检查文字、边框和适用的色块，再上传一张照片。异常时记录面板 ID、排线、BUSY 空闲电平和诊断报告，详见[故障排查](../SUPPORT.md)。

[使用说明书](../使用说明书.md) · [工程文档](../../README.md) · [分区表](../../partitions.csv)
