# EL073TF1 本地开源算法对比

这是 P0/P1 评测工具，不是客户固件的新默认算法。只处理本地图片，不连接设备、不开串口、不调用生图 API、不部署服务。
下方示例会将原图和结果写入被 Git 忽略的 `src/output/`。不要将包含用户图片的输出目录作为公开测试素材提交。

## 依赖与运行边界

- `dependencies.json` 固定官方 npm 包版本、SHA-512 完整性值和源提交。
- `prepare.cjs` 只下载/核验归档和许可证，不运行 npm 安装脚本，不安装声明中的 GitHub 依赖。
- 解压只接受 `package/` 内普通文件/目录，每次运行前逐文件与已验证归档比对。
- OpenDisplay 使用 `6.1.1` 发布包，提交 `778a9638c377894ec417523db2e96b526adbf08b`，MIT。
- epdoptimize 使用 `1.3.0` 发布包，提交 `cc15cc5fa5541c626b50fd5dd107c692a745fdac`，Apache-2.0。
  这不是规划调研时 main 分支的提交；评测以实际发布包 API 为准。
- OpenDisplay 发布归档漏带许可证正文，已从同一固定源提交补存 LICENSE 和 THIRD_PARTY_NOTICES。
- epdoptimize 声明了未固定版本的 GitHub RgbQuant 依赖；当前分发 JS 已内联该代码，源码映射包含 Leon Sorokin 的 MIT 标记。
  本次只执行固定色板路径，不执行图像提取调色板。生产分发前仍须补齐捆绑依赖的完整声明和许可核验，不能把本目录当成已完成的分发审计。
- 评测工具不会修改 `src/web/`、`src/main/` 或服务器依赖。图像处理需要 `sharp`，浏览器测试还需 Playwright 和 Chromium。安装命令见[测试环境说明](../../test/README.md#设备网页)。

## 运行

在仓库根目录打开 PowerShell，准备支持 `fetch`、Worker 和 WebAssembly 的 Node.js 及 `tar`。第一次准备依赖需要联网。下面第一行进入 `src/`，后面的命令都在这里运行，先用自动生成的测试图验证流程。

```powershell
Set-Location -LiteralPath src
node tools/el073-color-lab/prepare.cjs
node --test tools/el073-color-lab/core.test.cjs
node tools/el073-color-lab/run.cjs --out output/el073-color-lab/my-run
node tools/el073-color-lab/verify.cjs output/el073-color-lab/my-run
node tools/el073-color-lab/browser.test.cjs output/el073-color-lab/my-run/index.html
```

若要额外测试自己的照片，在 `run.cjs` 的命令末尾加上 `--input "本地图片的完整路径"`。`--out` 必须是新目录，重复运行时请同步修改后两条命令中的报告路径。
`--iterations 3` 是默认值，范围 1 到 10。同一候选每轮输出必须一致。
可用 `--shipped-package <旧测试包目录>` 记录并核验旧应用 BIN 的摘要。
若 Playwright 不在当前 Node 搜索路径中，设置 `NODE_PATH` 指向现有运行时的 `node_modules`，不需要安装到固件工程。

浏览器测试的本地 HTTP fixture 只监听 `127.0.0.1`，拒绝非 GET 请求，测试后退出。
最终 `index.html` 是静态报告，直接打开即可，不需要常驻开发服务器。

## 对比设计

1. 所有候选接收同一份白底、sRGB、800×480 RGBA，不允许各自另做构图或缩放。
2. 当前 Q4 自然算法为基线；饱和度 130% 是工作区未交付的鲜艳原型，报告明确区分。
3. 同色板组使用 MSP 的六种原色表示，关闭候选的色调/色域增强，比较算法差异。
4. 参考流程组共同使用 OpenDisplay V2 参考色板，开启各自色调/色域处理；它不是用户实屏的测色数据。
5. 保色候选使用固定色板和较轻的饱和度，DBS 单列实验配置，最多两遍，不默认启用。
6. 两个库的输出按墨色名称映射到 MSP 六色 PNG，绝不把 OpenDisplay 协议枚举或色板位置直接发送给设备。
7. 整张图片已经是六种 MSP 原色时，适配器保持像素直通；报告计时标记为 passthrough，不冒充抖动计算速度。

报告的“统一参考外观”和原生 PNG 来自同一份索引。
参考外观用于在同一个假设下看差异，不代表已模拟准确的实屏，也不能用于上传。
下载链接始终指向真正的六色原生 PNG。

## 证据与测量限制

- 每次运行保存当前生产输入及评测工具快照/摘要；运行结束前检查它们未发生变化。
- 固定归档、入口文件、许可证补件的大小和摘要记录于 dependency-report / report.json。
- 每份输出包含 PNG 摘要、索引摘要、墨色比例、三次转换耗时、模块初始化耗时和内存记录。
- 计时不含源图解码、文件 I/O 和 PNG 编码；包含本工具的输入验证、原色识别和语义映射，不能当作纯算法内核基准。
- Node Worker 的 V8 old-space 上限为 128 MiB，单任务 60 秒截止；WASM 提交内存单独观察。
- RSS 是整个 Node 进程的采样峰值，不是 Worker 独占内存；JS heap 上限不等于 WASM/进程上限。
- 第三方库在不同设置下的亮度、灰阶和色板假设不同，不能只凭白点减少、颜色更浓或单个误差数值选型。
- 当前结论只覆盖所选图片和生成测试图；浏览器桌面/手机视口不是手机芯片性能实测。

## 验证

`core.test.cjs` 验证输入约束、六原色直通、命名映射、输入不变性、重复结果和参考视图一致性。
`browser.test.cjs` 使用真正的 OffscreenCanvas、ESM 和 Web Worker，对比 Node 适配器输出；不是只比较两份手写算法。
`verify.cjs` 从保存的 PNG 重新解码，验证尺寸、六种合法墨色、索引摘要、参考色映射及快照摘要。
现阶段未修改固件行为，因此不因运行评测工具而重复构建或打包固件。

后续已在正式上传页加入同图算法与效果预设选择，无需预先导入本报告的候选 PNG。见[上传页接入记录](../../../docs/notes/el073tf1-upload-algorithms.md)。早期的 EL073TF1 整页回归脚本未随当前公开源码提供。本页的 `browser.test.cjs` 只验证算法适配器和评测报告，不能据此确认整个上传工作区通过回归。没有实屏色板和足够场景证据前，不自动替换当前默认算法。

`bundle-browser.cjs` 是单独的生产资源生成工具：读取上述固定归档与补齐的许可证，先校验摘要，再生成 `web/opendisplay_dither.js`；`--check` 仅验证字节一致。评测脚本本身仍不改生产代码或构建固件。
