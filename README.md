# qfastgh

qfastgh 是 [fastgh](https://github.com/howdy213/fastgh) 的 Qt 6 / C++ 桌面实现，提供完整的仓库浏览、镜像方案管理、测速排序和下载列表。

## 功能

- **项目列表**：输入 `owner/repo`、GitHub 链接或 `owner/repo@branch`，支持分支枚举。
- **仓库视图**：基本信息、README、文件树、文件内容、Tag / Release、资产下载、
  分支/Tag 归档 ZIP 下载。
- **镜像方案**：
  - 内置方案只有 jsDelivr 与 GitHub Raw 直连。
  - 支持从 JSON 导入方案。
  - 支持新建/复制/重命名/删除方案，导出当前方案。
  - 镜像可启用/禁用、拖动排序、提高/降低优先级。
  - 支持单个/全部测速，测速后可按延迟自动排序。
- **下载列表**：聚合主服务与各仓库 Tab 的下载记录，支持取消、打开文件/文件夹、
  清空历史。
- **缓存与懒加载**：`Load/*` 控制首次加载哪些模块，`Cache/*` 控制缓存开关，
  `Cache/Persist` 控制是否落盘。

## 配置与数据

| 路径                            | 内容                         |
| ------------------------------- | ---------------------------- |
| `<configDir>/settings.json`     | WConfig 持久化的设置         |
| `<configDir>/schemes/<id>.json` | 一份镜像方案一个文件         |
| `<dataDir>/projects.json`       | 最近打开的项目（最多 50 条） |
| `<dataDir>/cache/`              | 缓存目录                     |

## 构建

依赖：

- Qt 6.5+
- WECore

## 说明

使用前先导入 `gh-proxies.json` 来使用更多镜像站。

本工具的正常使用依赖于 GitHub 镜像站稳定性，并不需要能连接到 github.com / raw.githubusercontent.com。

> 请勿滥用镜像站服务，不要在使用镜像站时上传敏感信息

## 许可证

本项目采用 LGPLv3 许可证，详情参见 [LICENSE](LICENSE) 与 [LICENSE.LESSER](LICENSE.LESSER) 文件。

第三方许可证：

- WidgetExplorer: [Apache License 2.0](licenses/LICENSE-WidgetExplorer)
- Qt: [LGPLv3 许可证](licenses/LICENSE.LESSER-Qt)
- WECore: [Apache License 2.0](licenses/LICENSE-WECore)
- 字体采用 HarmonyOS_Sans_SC_Light: [HarmonyOS-Sans-LICENSE](src/fonts/HarmonyOS-Sans-LICENSE.txt)