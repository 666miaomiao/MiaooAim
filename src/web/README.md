# 设备网页

这里的文件随固件一起编译。修改页面后从仓库根目录执行 `idf.py build`，构建过程会重新生成网页资源。

| 页面 | 文件 |
| --- | --- |
| 上传与图库 | [上传首页](index.html) · [图片处理](image_processor.js) · [图库](gallery.html) |
| 设置与备份 | [设备配置](config.html) · [帮助提示](feature_help.js) |
| 天气与时钟 | [天气](weather.html) · [时钟](clock.html) |
| 日程 | [日历](calendar.html) · [课程表](timetable.html) · [待办](todo.html) · [倒计时](countdown.html) |
| 留言 | [文字](message.html) · [画布](board.html) |

公共样式在 [ui.css](ui.css) 和 [ui-mobile.css](ui-mobile.css)，页面共用逻辑在 [ui.js](ui.js)。[查看网页截图](../../docs/web-preview.md)

要修改保存或推屏的行为，请同时核对设备侧的[请求入口](../main/http_app.c)和[图片接口](../main/http_gallery.c)。

[返回源码目录](../README.md) · [编译步骤](../../docs/RELEASE.md) · [项目首页](../../README.md)
