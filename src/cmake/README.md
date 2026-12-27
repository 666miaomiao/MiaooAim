# 构建辅助脚本

工程入口是根目录的 [CMakeLists.txt](../../CMakeLists.txt)。这里的 [sdk_security.cmake](sdk_security.cmake) 配合[检查工具](../tools/sdk_security.py)核对 SDK 源文件，必要时在构建目录生成补丁副本，保留本机 SDK 原文件。

如果构建提示 SDK 版本不匹配，请先核对已激活的 ESP-IDF 环境和工程使用的版本。

[查看构建检查脚本](sdk_security.cmake) · [查看上游补丁说明](../vendor/patches/esp-idf-dhcp.json)

[返回源码目录](../README.md) · [编译步骤](../../docs/RELEASE.md) · [项目首页](../../README.md)
