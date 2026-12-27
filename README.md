# MiaooAim · 喵哎

**[简体中文](README.zh-CN.md)** · [Firmware](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) · [Project website](https://miaooaim.me/) · **[PCB designs on OSHWHub](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1)**

[![Release](https://img.shields.io/badge/firmware-v2.4.4-207d57)](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)
[![Firmware](https://github.com/666miaomiao/MiaooAim/actions/workflows/firmware.yml/badge.svg?branch=main)](https://github.com/666miaomiao/MiaooAim/actions/workflows/firmware.yml)
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.4-d34836)](docs/RELEASE.md)
[![PolyForm Noncommercial](https://img.shields.io/badge/license-PolyForm%20Noncommercial-545a77)](LICENSE)

MiaooAim turns an ESP32-S3 and an e-paper display into a desktop photo frame, clock and planner. Open the device page on your phone to crop a photo, draw a note or set up a calendar. The web interface runs on the device and uses Chinese labels.

<p align="center">
  <a href="docs/images/photo-cat-color.jpg"><img width="49%" src="docs/images/photo-cat-color.jpg" alt="MiaooAim displaying a cat illustration in red and black"></a>
  <a href="docs/images/photo-calendar-accent.jpg"><img width="49%" src="docs/images/photo-calendar-accent.jpg" alt="MiaooAim monthly calendar with weekends highlighted in red"></a>
</p>

## Choose your firmware

<!-- miaooaim:version -->
`main` builds **v2.4.5 for development** (USB build `202040501`). The latest published firmware is **v2.4.4**.
<!-- /miaooaim:version -->

| Hardware | v2.4.4 USB image | Build | Updates |
| --- | --- | --- | --- |
| Matching board and one of the nine supported 4.2-inch panels | [Official 4.2″](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-4.2-v2.4.4-full-16MiB.bin) | `102040400` | Official OTA on eligible devices |
| Other panels, including 4.26″, or custom builds | [Community](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/MiaooAim-All-v2.4.4-full-16MiB.bin) | `202040401` | USB only |

[Release notes](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) · [SHA-256 checksums](https://github.com/666miaomiao/MiaooAim/releases/download/v2.4.4/SHA256SUMS) · [Stable source ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)

The community firmware offers 58 panel choices. Of these, 26 have a recorded display test, 11 are reference entries and 21 are experimental. Match the controller, ribbon marking and ink colors using the [panel guide](docs/panel-guide.md) and [test records](docs/supported-panels.md). Resolution alone cannot establish compatibility.

> [!WARNING]
> Each full image is 16 MiB. Flashing it at `0x0` erases network settings, photos and drawings. Back up existing devices first. On an eligible official device, check for updates under **设备配置 → 备份与版本**. Never upload a full USB image as an OTA update.

## Display a photo

1. Use an ESP32-S3 with 16 MiB of flash. We recommend N16R8 with 8 MiB PSRAM. Check the [wiring](docs/hardware/BOM.md) and follow the [installation guide](docs/download.md) for a new board.
2. Connect to the `MiaooAim_XXXXXX` Wi-Fi hotspot with the initial password `12345678`. Open [192.168.4.1](http://192.168.4.1/) and stay connected if your phone reports no internet.
3. Select the panel under **设备配置 → 屏幕型号**, save and reboot. Reconnect, choose a photo, preview it and tap **上传并显示**.
4. For weather and time sync, join a 2.4 GHz Wi-Fi network. Use the device's new local IP address from a phone on the same network.

<p align="center">
  <a href="docs/images/photo-portrait-contrast.jpg"><img width="49%" src="docs/images/photo-portrait-contrast.jpg" alt="A monochrome portrait on the e-paper display"></a>
  <a href="docs/images/photo-clock.jpg"><img width="49%" src="docs/images/photo-clock.jpg" alt="The e-paper clock with a three-day weather forecast"></a>
</p>

[Device gallery](docs/web-preview.md) · [User manual](docs/使用说明书.md) · [Troubleshooting](docs/SUPPORT.md)

## PCB designs

The [MiaooAim 4.2″ hardware project](https://oshwhub.com/team_voosogmo/project_fxbcjhaa) has two board layouts. Click either image to open the design section, then select the matching tab.

| External driver<br>外置驱动 | Onboard driver<br>板载集成 |
| :---: | :---: |
| [![PCB with a header for a separate display driver](docs/images/hardware/external-pcb.webp)](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) | [![PCB with integrated display driver circuitry and a 24-pin FPC connector](docs/images/hardware/onboard-pcb.webp)](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) |
| [Full PCB](docs/images/hardware/external-pcb.webp) · [Schematic](docs/images/hardware/external-schematic.webp) | [Full PCB](docs/images/hardware/onboard-pcb.webp) · [Schematic](docs/images/hardware/onboard-schematic.webp) |

**Enclosure files** are available in the official MiaooAim QQ group **1102708081**. Join the group and open **群文件** (Group Files) to download them.

[PCB designs](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#1) · [Bill of materials](https://oshwhub.com/team_voosogmo/project_fxbcjhaa#2) · [Wiring and pinout](docs/hardware/BOM.md)

PCB and schematic previews © 喵哎 E-ink / 喵哎/MiaooAim. Reproduced unchanged under [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/).

## Build from source

Start in an activated ESP-IDF 5.5.4 terminal. These commands build the stable community firmware. The first build downloads components and fonts.

```sh
git clone --branch v2.4.4 --depth 1 https://github.com/666miaomiao/MiaooAim.git
cd MiaooAim
python -m pip install -r src/tools/requirements-fonts.txt
idf.py build
```

For development, clone the default branch without `--branch v2.4.4 --depth 1`. Run the build from the repository root. The generated `build/epaper_uploader.bin` is an application partition and cannot be flashed at `0x0`. The official OTA client and private backend are outside this repository.

| Area | Start here |
| --- | --- |
| Firmware | [Boot sequence](src/main/app_main.c) · [HTTP handlers](src/main/http_app.c) |
| Displays | [Panel registry](src/config/panels.json) · [Drivers](src/main/epd/drivers) |
| Web UI | [Upload](src/web/index.html) · [Settings](src/web/config.html) · [Photo processing](src/web/image_processor.js) |
| Development | [Build guide](docs/RELEASE.md) · [Tests](src/test/README.md) · [Changelog](docs/CHANGELOG.md) |

## Privacy and contributions

Both editions include device counting. After Wi-Fi and time sync, the device sends a stable digest derived from its Wi-Fi MAC address over HTTPS. The service deduplicates activity daily and estimates the province from the network's public IP. The count request excludes the raw MAC address, photos, text and Wi-Fi name. [More about device statistics](docs/project/SECURITY.md)

Please read the [contributing guide](CONTRIBUTING.md) before opening a [pull request](https://github.com/666miaomiao/MiaooAim/pulls). For a display issue, include the panel marking, firmware build and a photo with personal details removed. [Report a bug](https://github.com/666miaomiao/MiaooAim/issues/new/choose) · [Report a security issue privately](SECURITY.md)

## License

Source is available under the [PolyForm Noncommercial License 1.0.0](LICENSE). Commercial use requires separate written permission from the rights holder. Keep the required attribution and third-party notices when redistributing.

[Commercial licensing](docs/project/COMMERCIAL_LICENSE.md) · [Third-party notices](docs/project/NOTICE.md) · [Code of conduct](CODE_OF_CONDUCT.md)
