# 屏幕驱动维护入口

## 先选实物，再查代码

仅需选屏时，先查[全型号选型指南](panel-guide.md)和[屏幕支持矩阵](supported-panels.md)。记录排线字样、驱动型号、墨色与分辨率，找到对应的固定 ID。同尺寸、同分辨率仍可能使用不同控制器。厂商和参考方案名也不能代替固定 ID。

| 要核对的内容 | 从哪里查 | 容易混淆的地方 |
| --- | --- | --- |
| 哪些屏可以选择 | `src/config/edition.txt` 和 `src/config/panels.json` | 公开源码统一为 `all`，可选 58 款。兼容 ID 39 归一到 38，不单独列出 |
| 空白板的默认型号 | `idf.py menuconfig` → `MiaooAim screen defaults` → `Default screen model` | 默认 ID 0。设备已保存有效配置时，优先使用 NVS 中的型号 |
| 当前使用哪个型号 | `GET /panel_config` 的 `active_panel` 和 `busy_idle` | `panel` 与 `pending_panel` 反映已保存的目标。切换后等重启，再对照运行值 |
| 哪些照片效果可用 | `GET /status` 返回的 `panel`、`panel_width`、`panel_height` 和 `image_profile` | 基础配置描述墨色。照片灰阶、L04 兼容性等还要看运行时能力 |
| 更新方式 | 融合版使用 USB 更新 | 选择 4.2 寸面板不会切换为官方固件 |

新驱动基于 `main` 开发。完整固件与官方适用范围见[下载说明](download.md)。

### 从 ID 追到驱动

例如威峰 WFH0420CZ35 对应 ID 26。查目录中的 `enum` 和 `binding`，在 `src/main/epd/generated/panel_specs.inc` 核对 `s_specs` 与 `s_image_profiles`。按 `init`、`refresh`、`cursor_home` 的函数名搜索 `src/main/epd/drivers/`。ID 26 与三色 ID 27 共用 UC 系列代码，仍需分别检查墨色、传输方式和能力。

`src/main/epd.h` 的 `epd_gray42_method()` 控制手动试刷。ID 26 的日常「16 阶照片」由 `epd_panel_supports_photo_gray16()` 控制，ID 0、36 的三色色阶与兼容 ID 37 的四色模式另行判断。不要用色卡格数推断日常模式。其他尺寸也有独立判断，例如 [ID 61 的灰阶与低颗粒](hink-e0583a51-bringup.md)。

## 查找代码

`src/main/epd_stub.c` 是兼容编译入口，统一包含 `src/main/epd/` 的私有实现，不再承载所有驱动代码。`.inc` 文件共同组成一个 C 编译单元，内部函数仍为 `static`，不能单独加入 CMake 的 `SRCS`。

| 位置 | 责任 |
|---|---|
| `epd_internal.h`、`state.inc` | 私有类型、状态、前向声明、旧帧与错误状态 |
| `catalog.inc`、`generated/` | 登记查询、能力与生成的固定 ID/描述符/profile |
| `config.inc` | NVS、初始化方案选择和兼容迁移 |
| `transport.inc` | SPI/GPIO、复位、BUSY 与有界等待 |
| `packing.inc` | 各协议的像素编码、平面和原始文件传输 |
| `drivers/` | SSD16xx、UC81xx、JD79xx、E6、ACeP 七色、ATC/Solum 的具体初始化与刷新 |
| `runtime.inc` | 显示入口、锁、epoch 仲裁、清屏与刷新模式选择 |
| `diagnostics.inc` | 诊断图、修复图案与隔离的实验刷新 |

按型号搜索函数名或固定 ID 即可定位。具体型号的寄存器、LUT、扫描方向和收尾顺序保留独立实现；相同控制器不意味着可以混用参数。

## 型号登记与列表顺序

[src/config/panels.json](../src/config/panels.json) 是面板登记源。执行 [generate_panel_catalog.py](../src/tools/generate_panel_catalog.py) 会核对或生成以下内容。

- `src/main/epd/generated/panel_ids.inc`、`panel_specs.inc`、`panel_features.inc` 及 `src/main/epd.h` 的引用。
- `src/main/Kconfig.projbuild` 默认屏幕选项和 `src/web/config.html` 的网页选屏选项。
- `src/web/image_processor.js`、`src/web/ui.js` 的能力表，主机测试所用的 `src/config/panel_profiles.json`，以及[支持矩阵](supported-panels.md)。

若改动了网页生成块，在仓库根目录运行 `idf.py build` 即可重新打包网页。构建目录中的压缩数组由 CMake 生成，无需提交。

网页、menuconfig 和支持矩阵统一按尺寸数值从小到大排列，同尺寸按固定 ID 保持稳定顺序。网页下拉框沿用尺寸段分组：1.3–3.7 寸、3.98 寸、4.2–4.3 寸、5.65–7.5 寸、9.7–10.2 寸；组内仍按尺寸排序，5.7 寸和 7.3 寸归入 5.65–7.5 寸。适配状态见[屏幕支持矩阵](supported-panels.md)。旧 ID 39 继续归一到 38，网页不重复显示兼容项。

网页屏幕下拉只显示尺寸、颜色、型号和分辨率，不追加适配状态。可选的 `display_model` 只用于这处简洁型号展示，不改变技术型号、固件名称、固定 ID、驱动绑定或图像配置。

适配记录仍采用主测、已点亮、参考、实验、旧兼容，并保留在目录数据、详情和支持矩阵中。“已点亮”只表示对应样屏有真实出图反馈，画质、残影、长期稳定性及其它批次是否通过验收由备注分别说明。状态说明必须引用已有资料或真实反馈；主机回归通过不能据此改成实屏通过。存在样屏异常时保留问题说明，不自动归因到驱动。

## 新增或更新屏幕

1. 在对应驱动系列添加独立实现，保持公共 `epd_*` API 不变。已有共享传输不能直接表达新编码时，在打包模块新增独立入口，不改变旧模式。
   新增系列私有文件时，由兼容入口显式包含；不要作为独立 C 文件编译。绑定回调的声明由登记表生成，其他跨模块私有 helper 声明集中放在内部头文件。
2. 在登记表增加一条记录：使用未占用的新固定 ID；保留全部已有枚举、ID、别名与归一关系。如果 ID 超出现有枚举范围，同步调整 `panel_count`。完整填写逻辑尺寸、原生颜色/profile、默认 BUSY、能力、回调关联、验证状态和资料来源。需要预留的 ID 空洞继续保留。
3. 从仓库根目录执行 `python -B src/tools/generate_panel_catalog.py`，检查所有生成差异。不要手改 `generated/`、网页选项块或 Kconfig 生成块。
4. 执行下述检查，并为新屏增加编码／边界／失败路径测试。新增型号时有意识地扩展兼容记录；不要覆盖已有记录来掩盖驱动改变。

面板目录生成器只用 Python 标准库，不联网、不读取设备，也不需要 WSL。面板表及各文件中的选项块随源码保存。ESP-IDF 配置阶段对面板表和画布图标执行 `--check`，过期时会提示生成命令，不自动改写源码。

## 刷新与恢复验证

- ID38、ID40、ID41 的硬复位低电平保持至少 2 ms。ID39 仍归一到 ID38。复位和 BUSY 测试覆盖固件使用的 100 Hz FreeRTOS 节拍。
- ID45 的上电和关电先等待 BUSY 进入忙态，再等待释放。若关电超时，本轮停止发送深睡命令。
- ID37 L04 的原生 16 阶每次写波形前均复验签名。已确认的 L04 遇到瞬时通信错误时可重新提交。首次探测暂时失败时，可先用普通四色画面触发重新探测。
- 固定 BUSY 极性的屏幕按驱动的有效值保存和比较。当前格式的屏幕记录结构损坏时，可在设备后台显式恢复该记录。

## 检查命令

在仓库根目录运行以下命令。面板表可直接检查。网页检查会读取本次编译生成的压缩数组，请先按[编译教程](RELEASE.md)准备 ESP-IDF 环境并完成构建。已用同一份源码完成构建时，可跳过中间一行。

```powershell
python -B src/tools/generate_panel_catalog.py --check
idf.py build
python -B src/tools/generate_http_assets.py --check
```

使用自定义构建目录时，按[生成文件检查](../src/test/README.md#从仓库根目录检查)指定对应的 `--out`。再根据改动运行[驱动与存储测试](../src/test/README.md#驱动与存储)和[设备网页模拟](../src/test/README.md#设备网页)。[驱动测试说明](../src/test/epd/README.md)列出测试变体和覆盖范围。

[拆分时的兼容性记录](notes/epd-reorganization-validation.md)保留当时的型号数量和验证范围。新增型号仍需补充独立用例和实屏照片。提交时分开列出主机测试、固件编译、实机启动及具体屏幕的验证结果。
