# 资源生成工具

日常编译在仓库根目录运行 `idf.py build` 即可。修改资源时，可按下表选择脚本。

| 任务 | 工具 |
| --- | --- |
| 从面板配置生成选项与驱动表 | [generate_panel_catalog.py](generate_panel_catalog.py) |
| 同步画布图标 | [generate_canvas_icons.py](generate_canvas_icons.py) |
| 生成网页压缩资源 | [generate_http_assets.py](generate_http_assets.py) |
| 准备点阵字体 | [fetch_open_fonts.py](fetch_open_fonts.py) · [gen_ext_font.py](gen_ext_font.py) |

从根目录运行 `python -B src/tools/generate_panel_catalog.py --check` 可检查面板表是否需要同步。[更多检查命令](../test/README.md)

字体获取、缓存位置与授权见[字体说明](../../docs/fonts.md)。

[返回源码目录](../README.md) · [编译步骤](../../docs/RELEASE.md) · [项目首页](../../README.md)
