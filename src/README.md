# MiaooAim 融合版源码 · v2.4.4

这里是设备端源码。只想给设备烧录，请直接[下载固件](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)。二次开发请[下载完整工程](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)，保留根目录的构建文件。

**[主程序](main/app_main.c) · [屏幕驱动](main/epd/drivers/) · [设备网页](web/) · [面板配置](config/panels.json) · [编译步骤](../docs/RELEASE.md)**

## 项目结构

| 目录 | 里面有什么 | 常用文件 |
| --- | --- | --- |
| [main](main/) | ESP32-S3 固件，启动、配网、按键、低功耗与各个功能页 | [启动流程](main/app_main.c) · [任务调度](main/scheduler.c) |
| [main/epd](main/epd/) | 屏幕驱动、传输、像素打包和刷新控制 | [入口](main/epd_stub.c) · [传输](main/epd/transport.inc) · [驱动目录](main/epd/drivers/) |
| [web](web/) | 手机与电脑访问的设备管理页面，构建时嵌入固件 | [上传页](web/index.html) · [配置页](web/config.html) · [画布](web/board.html) |
| [config](config/) | 面板固定 ID、墨色、分辨率和图标 | [面板配置](config/panels.json) · [画布图标](config/canvas_icons.json) |
| [tools](tools/) | 面板目录、字库和压缩网页生成脚本 | [选屏生成器](tools/generate_panel_catalog.py) · [网页打包](tools/generate_http_assets.py) |
| [test](test/) | 驱动主机测试和浏览器回归 | [测试命令](test/README.md) |
| [cmake](cmake/) · [vendor](vendor/) | 编译辅助、第三方数据与补丁 | [第三方声明](../docs/project/NOTICE.md) |

## 按功能找代码

| 功能 | 浏览器页面 | 设备端 |
| --- | --- | --- |
| 图片与图库 | [图片处理](web/image_processor.js) · [图库](web/gallery.html) | [图片转换](main/image_convert.c) · [图库存储](main/gallery_store.c) |
| 天气、时钟与日历 | [天气](web/weather.html) · [时钟](web/clock.html) · [日历](web/calendar.html) | [天气](main/weather.c) · [时钟](main/clock_display.c) · [日历](main/calendar_display.c) |
| 日程 | [课程表](web/timetable.html) · [待办](web/todo.html) · [倒计时](web/countdown.html) | [课程表](main/timetable.c) · [待办](main/todo.c) · [倒计时](main/countdown.c) |
| 留言与画布 | [文字](web/message.html) · [画布](web/board.html) | [文字](main/message_board.c) · [画布](main/canvas_board.c) |

## 从哪里编译

在上一级[仓库根目录](../)运行 `idf.py build`。根目录的 [CMakeLists.txt](../CMakeLists.txt) 负责加载 `src/main`。[sdkconfig.defaults](../sdkconfig.defaults) 保存默认配置，[partitions.csv](../partitions.csv) 定义闪存分区，[dependencies.lock](../dependencies.lock) 固定托管组件版本。

[返回项目首页](../README.md) · [开发文档](../docs/README.md) · [驱动开发](../docs/epd-maintenance.md) · [反馈问题](https://github.com/666miaomiao/MiaooAim/issues)
