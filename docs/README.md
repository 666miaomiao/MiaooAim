# MiaooAim 文档

[项目首页](../README.md) · [v2.4.4 正式固件](https://github.com/666miaomiao/MiaooAim/releases/tag/v2.4.4) · [v2.4.4 源码 ZIP](https://github.com/666miaomiao/MiaooAim/archive/refs/tags/v2.4.4.zip) · [开发版源码导览](../src/README.md)

## 直接上手

- **设备已经能开机**　[连上手机](download.md#连接手机) → [选择型号](download.md#选择屏幕型号) → [显示第一张照片](download.md#显示第一张照片)
- **自己组装了空白板**　[选固件并安装](download.md#给空白板安装固件) → [配置设备](download.md#连接手机)
- **已经在用，准备更新**　[查看构建号与备份范围](download.md#已有设备怎么更新)
- **想编译正式版**　[安装 ESP-IDF](RELEASE.md#准备环境) → [下载 v2.4.4 源码](RELEASE.md#获取工程) → [照着三行命令编译](RELEASE.md#第一次编译)
- **想在 Windows 双击生成整包**　[安装 ESP-IDF](RELEASE.md#准备环境) → [下载 main 开发版源码](https://github.com/666miaomiao/MiaooAim/archive/refs/heads/main.zip) → [选择一键脚本](RELEASE.md#一键脚本)
- **已经编译好了**　[烧录到空白板](RELEASE.md#写入空白测试板) · [合并完整 BIN](RELEASE.md#合并完整固件) · [试着改网页](RELEASE.md#第一次修改网页) · [运行测试](../src/test/README.md)

## 日常使用

| 我要做什么 | 查看这里 |
| --- | --- |
| 选固件、下载与烧录 | [官方固件与融合版](download.md) · [USB 烧录参数](download.md#写入开发板) |
| 核对主板、屏幕与排线 | [嘉立创硬件工程](https://oshwhub.com/team_voosogmo/project_fxbcjhaa) · [引脚表](hardware/BOM.md#引脚表) · [屏幕选型](panel-guide.md) · [完整面板表](supported-panels.md) |
| 配网、上传图片、设置轮播和日程 | [使用说明书](使用说明书.md) · [实拍对照](web-preview.md#实拍对照) · [网页预览](web-preview.md#图片上传与图库) · [课程表导入](timetable/COURSE_TABLE_README.md) |
| 使用灰阶和刷新 | [威峰黑白屏](id26-gray4-trial.md) · [四色屏照片](jd79668-gray4-plan.md) · [时钟智能刷新](jd37-refresh-lab.md) |
| 处理异常 | [常见问题](SUPPORT.md) · [无法访问网页](notes/ip-access-20261030.md) · [刷新超时](uc-display-timeout-check.md) · [低功耗唤醒](low-power-wake.md) |

## 修改代码

| 我要做什么 | 查看这里 |
| --- | --- |
| 编译与安装 | [源码目录](../src/README.md) · [ESP-IDF 编译](RELEASE.md) · [编译问题排查](RELEASE.md#常见编译问题) · [分区表](../partitions.csv) |
| 适配屏幕 | [驱动维护入口](epd-maintenance.md) · [驱动源码](../src/main/epd/drivers/) · [测试说明](../src/test/README.md) |
| 修改显示效果 | [字体](fonts.md) · [图片解码](notes/official-image-decoders.md) · [日历](notes/calendar-rendering.md) · [天气](notes/weather-layouts.md) |
| 查看版本与记录 | [更新记录](CHANGELOG.md) · [技术记录](notes/) · [各型号的适配记录](supported-panels.md) |

## 参与和授权

[贡献指南](../CONTRIBUTING.md) · [提交问题](https://github.com/666miaomiao/MiaooAim/issues) · [安全与隐私](project/SECURITY.md) · [协作规范](../CODE_OF_CONDUCT.md)

个人免费复刻，商用请事先取得作者书面授权。[软件许可](../LICENSE) · [商业授权](project/COMMERCIAL_LICENSE.md) · [第三方声明](project/NOTICE.md)
