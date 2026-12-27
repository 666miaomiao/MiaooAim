# 屏幕型号与画布图标

- [panels.json](panels.json) 定义面板编号、尺寸、颜色、驱动和 BUSY 默认值。新增型号前先查编号和别名，避免影响已保存的配置。
- [panel_profiles.json](panel_profiles.json) 由面板目录生成。改完型号后，在仓库根目录执行 `python -B src/tools/generate_panel_catalog.py`。
- [canvas_icons.json](canvas_icons.json) 保存画布图标配置。修改后执行 `python -B src/tools/generate_canvas_icons.py`。
- [dependencies.lock](dependencies.lock) 固定构建所需组件的版本，随完整工程下载即可。文件末尾的 version 表示锁文件格式，固件版本以 [CMakeLists.txt](../../CMakeLists.txt) 中的 PROJECT_VER 为准。
- [edition.txt](edition.txt) 标记公开工程为融合版。

只想修改设备上正在使用的型号，请在设备网页操作。[选屏指南](../../docs/panel-guide.md)

[查看完整面板表](../../docs/supported-panels.md) · [添加屏幕驱动](../../docs/epd-maintenance.md)

[返回源码目录](../README.md) · [编译步骤](../../docs/RELEASE.md) · [项目首页](../../README.md)
