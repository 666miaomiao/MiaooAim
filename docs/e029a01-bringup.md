# E029A01-FPCA-V2.0 2.9 寸黑白屏

**选择 ID 68 · E029A01-FPCA-V2.0 / SSD1608 旧版 · 128×296 黑白。** “V2.0” 是排线标记，网页驱动仍选带“旧版”的这一项。竖图按 128 像素宽、296 像素高排版。黑白红的 E029A14-A1 对应 ID 17，墨色与发送方式不同。样屏已点亮，当前使用全刷。

用户提供的同一块长条屏排线可读 `E029A01-FPCA-V2.0`，旧画面有 HelloWorld。固定入口为 **ID68：`EPD_PANEL_E029A01_BW`**，原生 **128×296、黑白、SSD1608／IL3820、SPI**。2026-11-04 用户在接入后明确反馈“已经点亮”，据此登记基础全刷已点亮；完整画质、长期稳定性以及局刷/快刷尚未验收。

## 型号与来源

- [Waveshare 官方裸屏页](https://www.waveshare.com/product/displays/2.9inch-e-paper.htm)和[官方模块页](https://www.waveshare.com/product/displays/2.9inch-e-paper-module.htm)标题列出 `E029A01-FPCA-V2.0` 与 `E029A01-FPC-A1`，属于旧版 2.9 寸黑白系列。
- [Zephyr 官方屏幕表](https://docs.zephyrproject.org/latest/boards/shields/waveshare_epaper/doc/index.html)明确将排线 `E029A01` 对应 `GDEH029A1`、`SSD1608`。
- [GxEPD2 官方型号表](https://github.com/ZinggJM/GxEPD2/blob/master/examples/GxEPD2_Example/GxEPD2_display_selection_new_style.h)将 `E029A01-FPC-A1` 对应 SSD1608／IL3820；这里只交叉核对型号，没有复制其驱动或 LUT。
- [Waveshare V1 规格书](https://files.waveshare.com/upload/e/e6/2.9inch_e-Paper_Datasheet.pdf)，2017-03-02，共 31 页，第 5 页给出原生 128×296，第 7 页给出 24-pin，第 12～16 页给出旧控制器寄存器和含端点 RAM 地址。该规格书自身的版本 2.0 是参考电路修订，并不表示新版控制器。
- 实际移植采用 MIT 许可的 [Waveshare `EPD_2in9.c`](https://github.com/waveshareteam/e-Paper/blob/d28b3c4cfc78eef1c6cd6e6e3013654e449d2864/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_2in9.c)及同目录 `.h`，固定提交 `d28b3c4cfc78eef1c6cd6e6e3013654e449d2864`，许可见 [Waveshare-2in9-MIT.txt](licenses/Waveshare-2in9-MIT.txt)。

**FPC 上的 V2.0 是排线修订号，不能据此选择 `EPD_2in9_V2`／SSD1680。** 也不能使用其他 2.9 寸三色或 UC8151 型号的参数。旧 Texim 厂家文件地址现已失效，不作为本次可下载交付依据。

## 软件约定

- 原生 RAM 128×296，每行 16 字节，每帧 **4,736 字节**，MSB 对应行左端；0 黑、1 白。商品页 296×128 是横向描述，连续 37 字节×128 行不能直接作为本入口的原生帧。
- 单平面写 `24`，不写 `26`；无隐藏 X 偏移、不反色。X 字节窗口 `00..0F`，Y 行窗口 `0000..0127`，光标 0,0；`11 03` 后连续发送一帧。修正旧例程将宽、高直接传成含端点地址的问题。
- 高 200ms →低 2ms →高 200ms 复位，用微秒截止时间确保 RTOS 100Hz 时低脉冲不会被舍成零。
- 初始化沿用来源：`01 27 01 00`、`0C D7 D6 9D`、`2C A8`、`3A 1A`、`3B 08`、`3C 03`、`11 03`，`32` 加载 **2.9 寸自己的 30 字节全刷 LUT**。没有复用 ID66 的 1.54 寸 LUT。
- 激活 `22 C4` →`20` →`FF`；按参考先等待至少 100ms，再确认 BUSY 实际进入忙且回到空闲，成功后才发 `10 01` 深睡。下次完整复位、重载 LUT。
- 默认 BUSY **高忙、低闲**，依照官方产品说明及参考代码。旧规格书第 8 页的 BUSY 低忙段落与两者相冲突，不据该段反转极性。仍保留用户显式保存的 BUSY 设置。
- 首版只公布 FULL；快速、局刷请求回退全刷。旧例程的局刷 LUT 未在本屏验证，本次不启用。
- SPI、GPIO、内存或 BUSY 错误会停止后续命令、清除初始化状态并保留全刷恢复要求；失败不发布显示完成。正常保存的原面板配置和其他面板驱动不因新增入口改变。

## 裸屏引脚与验证

规格书中的 24-pin 主要为 GDR2、RESE3、VGL4、VGH5、BUSY9、RST10、DC11、CS12、SCLK13、MOSI14、VDDIO15、VCI16、GND17、VCOM24。模块板的 5V 兼容描述不等于裸屏逻辑可接 5V；使用现有 ESP32-S3 驱动板和其 3.3V 逻辑。相同 24-pin 数量不能代替电源脚定义核对。

主机测试检查真实 SPI 全部 30 字节 LUT、不对称首尾像素与行边界、4736 字节内存/文件/填充一致、含端点窗口、全刷回退、当前记录和旧 NVS 字段加载、休眠后初始化、错误后重试、SPI/GPIO/分配失败、BUSY 缺失/超时、取消及粗 tick 复位。具体通过状态以本次运行记录为准，测试源码存在不等于已通过；软件检查不能证明电气及光学结果。

在新样屏上选择 ID 68，BUSY 默认空闲低。先看白、黑、横竖条纹、四边框、四角编号及文本，检查完整区域、方向、黑白极性、重复唤醒和实际 BUSY 日志。之后再检查日常页面；实际刷新时间、残影和温度稳定性仍待这块实屏验证。
