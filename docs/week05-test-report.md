# 数据、评分与报告模块验收记录

2026-11-30，Windows x64、Qt6.5.3、MSVC19.44.35217、C++17、Ninja Release，/W4 /WX /EHsc /utf-8。

## 实际完成

SessionStore实现SQLite保存、元数据列表、加载、更新和独立进程恢复；DataManager实现既有IDataManager兼容入口；ConfigStore负责实际配置。完整姿态与视频索引按采集会话+源帧号+毫秒严格对应。已有AnalysisEngine复用，不重写计次算法。正式CSV/HTML/Markdown导出生成实际文件，HTML包含SVG曲线。

7/7组CTest通过，新增46条数据检查；另有第四周34条配置检查和原有分析/实时回归。完整证据见week05-validation.log。测试计数为断言，不是覆盖率。

检查覆盖独立子进程重启、33关键点往返、视频PTS与非零采集起点区分、跨会话/错时间/重复帧拒绝、无人体优先覆盖陈旧角度、角度-only不伪造骨架、显式规则与默认未评分、失败不覆盖已存会话、CSV行数和BOM、HTML转义/曲线、Markdown、源录像/数据库不可覆盖、上游录像清单导入、既有接口和配置兼容、未来数据库拒绝降级及损坏文件处理。

缺省规则字段首次读取曾导致null回写，已修正为明确空对象并回归。测试中不满500ms的动作样例已改为完整周期，没有修改算法阈值。为排除旧构建缓存，本轮最终执行清理构建产物后完整重编译。

## 独立示例验证

两个独立data_demo进程先保存再读取同一会话，均输出1次、最大170°、最小90°、ROM80°、峰值250°/s、对称性1、未评分。示例是5帧合成姿态，含33个测试关键点，不含真人视频。

独立Python读取SQLite并解析CSV/SVG，确认5个完整姿态、每帧33槽位、CSV5行、采集4200ms和视频0ms分离、HTML中SVG为合法XML。证据与样例位于samples/data-service。

## 尚未执行

未将新服务接入最新主UI，未在Mac运行。未验证真实手机+真实ONNX+录像完整链路、真人计次/坐标精度、实时吞吐、弱网/锁屏或长时间稳定性。录像导入测试使用格式真实但视频为占位的合成fixture，不代表MP4解码验收。完整姿态转换使用契约Mock，需与真实PoseResult联调。

本版本是短片段全量事务存储，不是录制期间增量日志；上限和崩溃边界见session-schema-v1.md。评分提案尚待团队确认，默认仍关闭。PDF未实现，HTML/Markdown已实现。

## 复现

VS x64开发者终端：

```bat
cmake -S . -B build-data -G Ninja -DCMAKE_BUILD_TYPE=Release -DMOTION_ENABLE_DATA_STORE=ON -DCMAKE_PREFIX_PATH=D:/QT/6.5.3/msvc2019_64
cmake --build build-data
set "PATH=D:\QT\6.5.3\msvc2019_64\bin;%PATH%"
ctest --test-dir build-data --output-on-failure
data_demo <目录> --write-demo
data_demo <同目录> --read
```

两个data_demo命令位于build-data目录。Qt Creator/qmake入口week5.pro（本轮实际验证CMake，未另跑qmake）。导出与SQLite使用Qt插件，部署需要QSQLITE。
