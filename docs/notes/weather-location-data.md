# 天气设置的地区辅助目录

用户可按省、市、区县选择搜索范围。除行政名称外，部分地区还有区域参考坐标。当天气源查不到名称或查询失败时，网页可列出同名地区的参考位置，用户确认后才使用。它不代表手机当前位置，也不是和风天气 Location ID。

## 来源与许可

使用社区项目 [modood/Administrative-divisions-of-China](https://github.com/modood/Administrative-divisions-of-China)，不是实时官方行政区划接口。固定提交为 `c49d495b40ac73eb1a66f6eeae5f8fd10696f035`。

- 原始三级文件：[dist/pca-code.json](https://github.com/modood/Administrative-divisions-of-China/blob/c49d495b40ac73eb1a66f6eeae5f8fd10696f035/dist/pca-code.json)。
- 许可：[WTFPL v2](https://github.com/modood/Administrative-divisions-of-China/blob/c49d495b40ac73eb1a66f6eeae5f8fd10696f035/LICENSE)，原文保存在 `src/vendor/weather-regions/LICENSE`。
- 上游[来源说明](https://github.com/modood/Administrative-divisions-of-China/blob/c49d495b40ac73eb1a66f6eeae5f8fd10696f035/README.md)说明数据截止 **2023-06-30**、发布时间 **2023-09-11**，并明确项目已停止更新。因此当前名称/归属可能已变更，不能标为“2026 最新行政区划”。
- 原始 JSON、许可和 README 均按字节保留于 `src/vendor/weather-regions/`；`manifest.json` 记录固定提交、取得日期、原始大小与 SHA-256。生成器离线校验这三个输入，无需天气凭据或网络。

没有嵌入和风 LocationList，也没有调用 GeoAPI 批量建立地区索引。和风的[城市搜索](https://dev.qweather.com/docs/api/geoapi/city-lookup/)是受参数限制的地点搜索，`adm` 用于上级区域过滤；它不是完整下级行政区划枚举接口。

区域参考坐标来自 [chinese_province_city_area_mapper](https://github.com/DQinYuan/chinese_province_city_area_mapper/tree/9bdfd6e8694b44ca3de0730bd9122c6df5916133)。生成器校验 `src/vendor/weather-regions/centres/manifest.json` 中登记的数据和 MIT 许可文件，以代码与名称同时匹配，坐标按 0.01 度精度编码。没有匹配的节点不提供参考点。

## 实际覆盖

| 级别 | 数量/边界 |
|---|---|
| 省级选择项 | 31，原始数据不含香港、澳门、台湾 |
| 二级选择项 | 342，保持上游树中的名称和归属 |
| 末级选择项 | 3,056 |
| 其中六位县级代码 | 2,974 |
| 其中九位乡级代码 | 82；主要为上游三层树中直接列出的街道/镇等例外，保留 `level: township`，不伪称县区 |
| 完整乡镇/村目录 | 未包含，也不作完整性承诺 |

所有源节点名称、代码、次序和父子关系均保持不变。没有从缺失代码推断或补造地区。末级选框宜使用“区县/乡镇”等能够涵盖原始例外的标签；当用户需要目录外地点、港澳台或新设区域时，应允许直接搜索其他地点。村镇细分不能仅凭这份历史辅助目录宣称已经定位，仍需实际天气服务候选或明确坐标。

## 生成及校验

```powershell
python -B src/tools/generate_weather_regions.py
python -B src/tools/generate_weather_regions.py --check
```

生成目标为 `src/web/weather_regions.json`，不需要 Node/npm 或运行时网络。生成器限制输出不超过 **200 KiB**，拒绝重复代码、错误父级、非预期字段和额外深层节点，并校验许可和数据摘要。不要直接编辑生成文件；更新时先明确新的上游版本与数据覆盖，再更新原始文件、manifest 和验收边界。

当前输出 **201,127 字节**，SHA-256 为 `54adb6f040bb593ec1394cb2ff29351fabf9f991193c938b2d2b59550fdac670`。原始 `pca-code.json` 为 **136,996 字节**，SHA-256 为 `83b7536f853ad16beb4d37b92890a3fd7bb9d33d4f37e7c8885fb948749a9bc4`。

前端结构：

```json
{
  "version": 1,
  "source": "固定提交的来源 URL",
  "source_commit": "固定提交 SHA",
  "license": "WTFPL",
  "data_date": "2023-06-30",
  "upstream_updates": false,
  "centres": "按城市和末级条目顺序压缩的区域参考坐标",
  "centres_source": "参考坐标数据的固定版本",
  "coverage": {"complete_township_or_village_list": false},
  "provinces": [{
    "code": "省代码", "name": "省名称",
    "cities": [{
      "code": "市代码", "name": "市名称",
      "districts": [{"code": "末级代码", "name": "原始名称", "level": "county 或 township"}]
    }]
  }]
}
```

历史内部测试验证可重现输出、200 KiB 大小界限、全部原始父子关系保留、明确的覆盖例外，以及输入/许可损坏与遗漏时拒绝生成。测试不证明真实天气查询、最新行政区划或真实固件容量；Web 资源嵌入、接口和具体天气位置确认由天气设置主流程另外验证。
