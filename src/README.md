# MiaooAim 融合版源码 · v2.4.5 预发布

第一次读代码，从 [app_main.c](main/app_main.c) 开始。想改手机上的界面，打开 [web](web/README.md)。想接一块新屏，先看[面板配置](config/README.md)。

首次使用建议[下载 v2.4.4 正式固件](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4)或[获取 v2.4.4 源码](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip)。

开发测试可用 [main 预发布源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip)。在仓库根目录编译得到 v2.4.5 预发布融合版，构建号 `202040501`，仅通过 USB 更新。

## 第一次打开这个工程

第一次使用 ESP-IDF，先[装好环境](../docs/RELEASE.md#准备环境)，再[照着三行命令编译](../docs/RELEASE.md#第一次编译)。想试着改代码，可以先[改一下上传页的标题](../docs/RELEASE.md#第一次修改网页)。

一张图片从上传到显示，会经过下面几个地方。

1. [上传页](web/index.html)接收用户选图和裁剪操作，[图片处理](web/image_processor.js)生成预览与上传内容。
2. [图库接口](main/http_gallery.c)处理保存和显示请求，[图库存储](main/gallery_store.c)管理文件。
3. [图像转换](main/image_convert.c)与[显示服务](main/display_service.c)负责准备画面、安排刷新，再交给[屏幕驱动](main/epd_stub.c)。

排查“图库里有图，屏幕没变化”时，先区分文件是否已保存和显示请求是否成功，再追踪对应的处理步骤。

## 项目结构

读代码可以先看 [main 里的启动流程](main/README.md)、[web 里的页面清单](web/README.md)和 [config 里的型号定义](config/README.md)。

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

[从安装环境开始](../docs/RELEASE.md) · [合成 16 MiB 整包](../docs/RELEASE.md#合并完整固件) · [常见编译问题](../docs/RELEASE.md#常见编译问题)

在上一级[仓库根目录](../)运行 `idf.py build`。根目录的 [CMakeLists.txt](../CMakeLists.txt) 负责加载 `src/main`。[sdkconfig.defaults](../sdkconfig.defaults) 保存默认配置，[partitions.csv](../partitions.csv) 定义闪存分区，[组件版本](config/dependencies.lock) 固定托管组件版本。

[返回项目首页](../README.md) · [开发文档](../docs/README.md) · [驱动开发](../docs/epd-maintenance.md) · [反馈问题](https://github.com/666miaomiao/MiaooAim/issues)
