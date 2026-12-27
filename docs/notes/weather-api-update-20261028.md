# 天气设置与地点确认

初次配网后先选天气源并确认地点，再保存显示。两种天气源的接入条件不同。Open-Meteo 无需密钥，和风需要自己的 API Host 和 API Key。地点仍不正确时，请核对[地区目录](weather-location-data.md)和[查询诊断](weather-lookup-diagnostics-20261030.md)。支持多种排版的屏幕见[天气样式](weather-layouts.md)。

## 使用流程

1. 选择天气源。Open-Meteo 不需要 Key；和风填写专属 API Host 和 API Key。
2. 按省、市、区县/部分乡镇选范围，或选择“直接搜索地点”。在服务商返回的候选中核对上级地区并确认；位置参数自动填写。
3. 对乡镇、村或其他具体位置，可选择名称+坐标方式。位置名称只是显示标签，不代表有独立村级观测站；也不自动转换坐标系。
4. 点击“保存并显示”，一次完成配置提交和天气显示。也保留“保存设置”和“刷新”。

字段编辑和地点查询不会自动保存。切换父级或修改查询条件会使旧候选失效；迟到响应不能覆盖新选择。保存失败不继续显示；保存过程中又有编辑时，不会把旧提交当作新位置直接显示。Key 默认隐藏，不回显已保存值，不写入浏览器 localStorage；更换 Host 或切回无法确认凭据归属的来源时要求重新输入 Key。

三套主题与现有天气读数保持同样的配色、按钮和边框。当前新增流程让设置区变长；参考目录故障时仍能使用直接搜索，不要求目录可用才能配置天气。

## 官方接口核对

- 官方已将 [WebAPI v7 城市实时天气](https://dev.qweather.com/docs/api/weather/weather-now-webapi-v7/) 标为即将弃用。新[实时](https://dev.qweather.com/docs/api/weather/weather-current/)、[每日](https://dev.qweather.com/docs/api/weather/weather-daily-forecast/)、[小时](https://dev.qweather.com/docs/api/weather/weather-hourly-forecast/)路径分别是 `/weather/v1/current/{latitude}/{longitude}`、`/weather/v1/daily/{latitude}/{longitude}`、`/weather/v1/hourly/{latitude}/{longitude}`。
- 新响应是嵌套的测量值、单位和天气状况；湿度为 0–1 比例，风速是 m/s。本项目已分别解析，不能将旧 parser 只换 URL 后继续使用。缺失关键状况或湿度时拒绝当前结果，不编造晴天或 0% 湿度。
- [API Host](https://dev.qweather.com/docs/configuration/api-host/) 应使用控制台分配的专属 `.qweatherapi.com` 域名；原公共域名从 2026 年起逐步停服。本项目限制可信 Host，使用 HTTPS，禁止自动重定向。
- [API Key 认证](https://dev.qweather.com/docs/configuration/authentication/)仍受支持。本项目改为 `X-QW-Api-Key` 请求头，不再拼到 URL。官方推荐 JWT，并预告从 **2027-01-01** 起限制 API Key 的每日请求量；本文没有确认具体额度。当前固件仍是 API Key 方案，没有添加 JWT 私钥存储或签发，不应将 JWT 粘贴到 Key 输入框。
- [GeoAPI 城市搜索](https://dev.qweather.com/docs/api/geoapi/city-lookup/)支持名称及上级范围筛选，单次最多 20 个候选；它不是完整下级行政目录。和风[坐标说明](https://dev.qweather.com/docs/resource/glossary/)要求中国大陆使用 GCJ-02、其他地区使用 WGS-84。新天气路径为纬度/经度，旧 Geo location 为经度、纬度；实现中显式区分。

以上是官方协议与源码适配核对，不代表特定账号已开通全部新接口或真实请求已成功。

## 地区目录边界

辅助目录取自有明确许可的社区固定版本，数据基准为 **2023-06-30**，包含 31 个省级项、342 个二级项、3,056 个末级项。末级中有 2,974 个县级、82 个上游直接列出的乡级例外；不包含完整村级库，也不含港澳台全量目录。最新或目录外地点通过直接搜索查询服务商；直接搜索不限制中国。

目录本身不包含天气坐标或 Location ID，不把行政名称视为已确认天气位置。原始来源、WTFPL v2 许可、固定提交及 SHA-256 见[地区数据说明](weather-location-data.md)。没有批量抓取 GeoAPI 建立索引，也没有把许可不明的和风 LocationList 嵌入固件。

生成资源 `src/web/weather_regions.json` 为 **189,863 字节（约 185.4 KiB）**，静态嵌入固件后由浏览器解析。HTTP 注册当前为 **100 条**，容量为 104，包含新增的 `/weather_regions.json` 和 `POST /weather_locations`；资源与路由检查已同步。

## 保存、网络与兼容

- `weather_config_t`／`config_v1` 大小和旧前缀兼容保留。`location_selected: true` 表示这次明确选择坐标；旧客户端修改 Open-Meteo 城市名而未确认新坐标，仍使旧自动定位缓存失效。
- 和风保存 `lon,lat`，Open-Meteo 保存 `lat,lon`。切源不能原样继承并反向解释旧坐标。旧和风 Location ID 通过 GeoAPI 精确匹配 ID 后迁移；用户已改配置、读取错误或迁移保存失败时不覆盖当前配置。
- 地点查询只返回候选，不保存 NVS、不显示天气，最多返回 20 项。使用已保存 Key 时要求已保存来源与规范化 Host 一致；保存接口同样执行此约束。
- 天气响应有 64 KiB 上限并优先 PSRAM，溢出明确失败。认证/权限/限流错误不自动重试；临时服务错误保留有限重试。
- 地点查询设置 8 秒网络 I/O timeout，并检查回调进度和 perform 返回时的逾期状态；逾期数据流关闭并拒绝结果。**这不是 DNS、TLS、header/body 所有阶段的硬性墙钟总计 8 秒保证。** 浏览器有独立等待上限，超时后不把结果当成功。
- 每日或小时预报失败时保留“当前天气可用、相应预报条数为 0”的降级行为，不把缺失预报标成完整成功。

## 验证证据

| 检查 | 结果与证据 |
|---|---|
| 新地点流程浏览器专项 | 15 组行为、9 个三主题桌面/手机视图、0 页面错误，退出码 0；`output/playwright/weather-setup-20261028/location-report.json` |
| 现有天气布局与配置 | 18 个主题/视口组合及样式、保存中编辑、旧固件、空数据/真实零度、Key 保留和失败流程通过，退出码 0 |
| Weather v1 parser | 新字段、单位、缺失数据拒绝、坐标顺序及旧 ID 精确匹配通过；`output/weather-setup-20261028/backend-final-validation/parsers.log` |
| 真实生产传输/查询函数 | Header Key、路径、重试/重定向、响应上限、进度截止、旧 ID 迁移和查询通过；`backend-final-validation/transport-deadline-final.log` |
| 配置 HTTP / NVS 可靠性 | 绑定凭据、拒绝截断、provider 坐标保护、旧前缀及故障恢复通过；同目录 `config-http.log`、`persistence.log` |
| 原 HTTP 接收回归 | 退出码 0；`output/weather-setup-20261028/backend-validation/http-receive.log` |
| 受影响集成 | 8/8 组 passed，退出码 0，`inputs_unchanged=true`；`output/weather-setup-20261028/integration-checks/report.json` |
| 工具和地区生成 | 213 项工具测试通过（包含新增 5 项目录测试），生成器 `--check` 通过；同目录 `tools.log` |

8 组集成包括工具、天气缓存、原生天气布局、浏览器 profile 准备、API 错误处理、功能页布局、黄历准备及统一 UI。已通过且输入未变的专项没有为凑全量重复执行；本次没有宣称又完成整轮全项目审查。浏览器细节见[天气设置验证](weather-setup-validation.md)。

## 待设备与账号验收

最终 ESP-IDF 编译按当前分工由用户执行，需确认新增地区资源后的镜像容量、完整链接以及实际 PSRAM/内部堆峰值。还需用自己的专属 Host 和 API Key 核对新接口权限、额度、外网 TLS、地点结果及物理屏幕效果。本轮没有新固件包、真实 API 成功记录或硬件内存测量。
