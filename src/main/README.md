# ESP32-S3 主程序

[app_main.c](app_main.c) 是启动入口。它根据启动和唤醒状态，选择完整启动或快速刷新。

| 功能 | 对应源码 |
| --- | --- |
| 配网和设备网页 | [Wi-Fi](wifi_manager.c) · [HTTP 路由](http_app.c) · [静态网页](http_static.c) |
| 上传和显示照片 | [图库请求](http_gallery.c) · [图片转换](image_convert.c) · [显示服务](display_service.c) |
| 控制墨水屏 | [驱动入口](epd_stub.c) · [面板与方向](epd/config.inc) · [驱动目录](epd/drivers/) |
| 定时任务与低功耗 | [调度](scheduler.c) · [按键](button.c) · [休眠与唤醒](power_mgr.c) |
| 设备诊断 | [复位与显示记录](device_diagnostics.c) · [刷新超时排查](../../docs/uc-display-timeout-check.md) |

查找某个页面的实现，可以从 [HTTP 路由](http_app.c) 找到对应请求，再看[功能处理](http_features.c)和[显示任务](display_service.c)。

[返回源码目录](../README.md) · [编译步骤](../../docs/RELEASE.md) · [项目首页](../../README.md)
