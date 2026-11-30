# MotionDetector

动作捕捉检测系统。Qt桌面端由团队协作实现。

## 开发环境

- Qt 6.5.3、C++17。
- 陈艺夫本机：Windows x64、MSVC2022。
- 队友环境：macOS、Apple Clang17.0.0。Apple编译器不在Windows安装。

## 当前个人分支内容

第一周：接口和Mock，见docs/week01-m0.md。
第二周：左膝离线指标、周期识别、双膝ROM对称性、可配置实验评分、时间适配及测试，见docs/week02-analysis.md。

当前不是完整六页应用。公共类型仍待四人确认，实验评分默认禁用，正式规则仍待团队确认；业务持久化、正式导出和真实相机桥接尚未完成。

## 构建与测试

在已配置MSVC的开发终端中：

```text
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

qmake入口：第一周week1.pro、第二周week2.pro。当前中文路径下qmake/NMake存在编码问题，优先使用CMake+Ninja；若使用qmake，请选英文路径。

validation/qt_smoke提供Qt Widgets/Sql与真实分析引擎的小型集成检查，详见其README。完整校验范围见docs/校验报告.md。

在姓名分支chenyifu汇总，每周任务分支经PR合回姓名分支，再由团队决定向main合并。当前提交状态以Git记录为准。

2026-11-24第二周个人模块技术验收：4组测试通过。详见docs/week02-test-report.md及docs/week02-scoring-proposal.md。

## 第三周个人模块

实时动作提示与逐帧计次见docs/week03-realtime.md，P1交接见docs/week03-ui-handoff.md。独立演示realtime_demo，qmake入口week3.pro。个人模块5组测试通过，真实P1联合验收待完成。

## 第四周配置存储（个人模块）

ConfigStore实际文件存取、原子写入、错误处理和重启恢复已实现。构建开启MOTION_ENABLE_CONFIG_STORE，qmake入口week4.pro。说明见docs/week04-config.md，P3/P6接入与schema待确认项见docs/week04-config-handoff.md。当前未接入主UI或旧IDataManager，不代表配置已下发设备/模型。

## 新安排：会话、完整姿态与正式导出

2026-11-30在week05-data完成个人数据服务，复用分析算法；见docs/session-schema-v1.md、docs/week05-data-handoff.md和docs/week05-test-report.md。DataManager已实现旧IDataManager，完整姿态走独立SessionStore接口。开启MOTION_ENABLE_DATA_STORE构建，qmake入口week5.pro。CSV/HTML/Markdown示例见docs/samples/data-service。UI接线、公共契约确认及真人验收仍待共同完成。
