# MiaooAim v2.4.4

[下载官方固件与融合版](download.md) · [源码目录](../src/README.md) · [编译步骤](RELEASE.md)

## 工程目录

固件主程序、驱动、设备网页与测试统一放在 `src/`。文档归入 [docs](README.md)。ESP-IDF 仍从仓库根目录编译。

## 版本说明

- 融合版源码在 `main` 分支开发。正式固件和校验清单见 [GitHub Release v2.4.4](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)。
- 融合版保留 58 个可选型号与原有固定 ID。9 款 4.2 寸面板支持 0° / 180°。其他尺寸保持原有驱动方向。ID 39 继续按 ID 38 处理。
- 4.2 寸四色 JD79668（ID 37）支持兼容 L04 的[四色原生 16 阶](web-preview.md#四色原生-16-阶)，包括纯原生灰阶、柔和抖色、人像细节和可选净背景。
- 保留天气时钟开机预取和网络延迟时的天气补画。ID 37 保留时钟智能刷新，图库、照片和页面切换仍用完整刷新。
- 两款新版固件均保留[设备统计](project/SECURITY.md#设备统计)。自行编译的融合版使用 USB 更新。官方固件保留 OTA 和官方联网功能。
