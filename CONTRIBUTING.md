# 参与贡献 · Contributing

欢迎用中文或英文提交反馈。请遵守[社区行为准则](CODE_OF_CONDUCT.md)。

We welcome contributions in Chinese or English. Please follow the [code of conduct](CODE_OF_CONDUCT.md).

## 报告问题 · Reporting an issue

先搜索 [Issues](https://github.com/666miaomiao/MiaooAim/issues)，再选择问题报告或功能建议。请为每个独立问题开一条记录。安全漏洞或敏感信息泄露请按[安全政策](SECURITY.md)私下报告。

Search [Issues](https://github.com/666miaomiao/MiaooAim/issues) before opening a bug report or feature request. Keep each report focused on one problem. Use the [security policy](SECURITY.md) for vulnerabilities or exposed data.

## 提交改动 · Pull requests

### 中文

1. Fork 仓库，从默认分支创建工作分支。每个 PR 聚焦一个目标，按需更新测试和文档。
2. 在仓库根目录按[编译指南](docs/RELEASE.md)准备环境，从[测试目录](src/test/README.md)选择相关检查。改动固件时，记录 `idf.py build` 结果和 ESP-IDF 版本。改动网页时，记录浏览器及桌面和手机宽度下的表现。
3. 打开 PR，说明变更原因、兼容性影响和验证结果。标明未测项目。请移除密钥、网络信息、设备标识、照片中的个人信息及本机生成的构建产物。

### English

1. Fork the repository and start a branch from its default branch. Keep each PR focused, with tests and documentation where relevant.
2. Follow the [build guide](docs/RELEASE.md) from the repository root and select [relevant tests](src/test/README.md). For firmware, report the ESP-IDF version and `idf.py build` result. For the web UI, report browser behavior at desktop and phone widths.
3. Explain the reason for the change, compatibility impact, results and remaining gaps. Exclude secrets, network details, device identifiers, personal information in photos and local build outputs.

## 屏幕适配 · Panel support

请按[选型指南](docs/panel-guide.md)检查现有型号，保留已有 ID 和别名。记录板型、排线标识、墨色和供电方式。控制器、引脚和 BUSY 极性须有依据。请分开记录主机模拟和实屏结果，包括方向、颜色、残影及刷新耗时。

Check the [panel guide](docs/panel-guide.md) and preserve existing IDs and aliases. Record the board, cable marking, ink colors and power source. Cite evidence for the controller, pinout and BUSY polarity. Report simulations separately from physical observations of orientation, color, ghosting and refresh time.

## 许可 · License

项目使用 [PolyForm Noncommercial 1.0.0](LICENSE)。请确认你有权在这些条款下贡献代码和素材，保留所需声明。引入第三方材料时，请列明来源、版本和许可。

This project uses [PolyForm Noncommercial 1.0.0](LICENSE). Submit work you have the right to contribute under these terms and retain required notices. Identify the source, version and license of third-party materials.
