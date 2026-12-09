# motionDetecter · 动作捕捉检测系统

## 可配置动作评分（0.6.0，2026-12-09）

P5 点击“计算 / 调整评分”，选择拍摄视角，配置幅度、一致性、躯干分项的阈值与权重后计算。提供逐次动作评分、100分制会话均分、A/B/C参考等级、未评分原因与改进提示；双击动作行定位录像。归档录像的规则快照、结果及最近40次参数变更前的结果会持久化，HTML/Markdown和独立评分CSV均携带规则与来源。

本功能按用户选择实现为工程试验评分，未经真人评分校准。正面模式基于站立校准后的髋部升降辅助识别循环，只提供二维观测一致性分项，不输出蹲深分、躯干分或综合分；侧面/斜侧面仍要求周期内双膝、躯干角度完整。正面辅助逻辑用于P5离线评分，P1实时计次仍沿用膝角规则。使用和计算公式见[动作评分说明](docs/动作评分实现_2026-12-09.md)。

## 计次与角度曲线修复（2026-12-09，0.5.2）

修复视频结束/停止后累计次数被清零，以及推理帧率低于录像帧率时 P4/P5 曲线为空、离线计次被打断的问题。曲线和分析区分“未做推理”和“已推理但人体/角度无效”：未处理的视频帧不再打断有效采样，真正丢失人体及超过500ms的中断仍断开。孤立角度显示为点，旧录像读取时重新计算派生指标，无需重录。

累计次数保留至下一次开始输入；界面明确显示现有完整深蹲规则（左膝≥160°→≤120°→≥160°，周期至少0.5秒）。阈值未修改，不把其他动作或未达到阈值的角度变化计作完整深蹲。本轮 Qt 测试43项界面、14项会话通过，5项实体设备测试跳过；分析/配置/数据 CTest 7/7通过。详见[修复说明](docs/计次与角度曲线修复_2026-12-09.md)。

## 视频与摄像头修复（2026-12-09，0.5.1）

整合 `week06-video-camera-fixes`、`fix/local-video-media-time`（PR #7）和 `camera-4.2` 的修复，并补齐非对齐宽度视频的回放：

- P4 支持打开程序生成的录像清单/MP4，以及没有会话元数据的普通 MP4、MOV、MKV、AVI；普通视频预览不生成姿态或角度曲线。
- 录像和普通视频解码后统一使用连续 BGR 像素，解决部分宽度（例如 810 像素）的视频回放报 `memoryview` 错误。
- P1 本地视频遇到负值、非有限、重复或倒退时间戳时按视频帧率恢复，避免采集退出。收到视频画面后，在 P3 点击“启动 ONNX 姿态”开始识别。
- 电脑/手机摄像头收到画面后自动启动真实模型；合成姿态回放可以重新切换到摄像头，手动停止模型后不会因同一视频流的后续状态事件自动重启。

本轮相机 Python 测试 31 项通过；Qt 界面测试 40 项通过、5 项实体设备测试跳过；会话测试 14 项通过，包含普通 MP4 回放、录像重启恢复，以及连续两次“合成姿态回放→摄像头输入→真实 ONNX”软件回归。摄像头切换回归使用固定视频代替摄像头像素，未据此声明实体摄像头或手机已经验收。构建、复现和限制见 [本轮修复说明](docs/视频与摄像头修复_2026-12-09.md)。

## 真实模型可运行版本（2026-12-01，0.5.0）

本地`codex/model-runtime-integration`已准备并验证官方YOLOv8n-pose ONNX和ONNX Runtime1.20.1。`output/motionDetecter.app`内附带模型/运行库/许可，P3留空可自动发现资源，显式点击“启动ONNX姿态”后运行真实识别。新增P1“本地视频”输入，真实姿态可录制、归档并回放。原相机Python环境仍为采集/解码依赖。

公开真人图片、空白帧、奇数补边、Python/C++输出一致性、原生主程序视频链路及打包后无环境变量加载已实际验证。当前CPU单帧约72～91ms，未达到25fps目标；实体设备、真人运动准确率与评分仍待验收。完整来源、操作和复现见[模型与运行库接入](docs/模型与运行库接入_2026-12-01.md)。下文为各阶段历史记录。

## 会话数据集成版本（2026-12-01）

本地功能分支 `codex/session-data-integration` 在主分支 `18ad183` 上接入 PR #6（`week05-data`，`8d8c8a7`）和相机分支 `2e64214`。主程序版本为0.4.0。以下历史章节保留各阶段证据；当前能力以本节和[本轮交接](docs/会话集成交接_2026-12-01.md)为准。

- P1录制完成后异步调用正式SessionStore归档视频引用、逐帧索引、已完成推理的完整姿态与指标；关闭时等待录像收尾与已排队归档。保存成功后，P4/P5出现同一会话，重启后可恢复。
- P4显示实际录像角度曲线；播放、拖动、倍速、点击曲线定位使用视频PTS，按源帧号/采集毫秒读取骨架；无人体/缺失姿态清空骨架。新增“打开合成录像样例”入口。
- P5读取正式会话指标，调用正式服务导出CSV、带SVG曲线的HTML及Markdown摘要。评分标准v0.1仍是关闭的提案，PDF尚未实现。
- P3/P6使用ConfigStore，兼容迁移原UI配置并保留旧文件及未知扩展。录像期间禁止更改配置或切换模型。新Mac应用包包含QtSql与QSQLITE插件。
- 原始录像中允许不同源帧共享同一采集毫秒；原时间、帧号和PTS均不改写。分析将这些同毫秒帧组视为缺失，避免虚假速度和计次，报告说明该处理。

本机应用：`output/motionDetecter.app`。P4点击“打开合成录像样例”可验收归档、回放、分析和导出；样例为生成画面与合成角度，不代表真人识别。相机/解码仍依赖项目Python环境；真实ONNX仍需匹配模型与当前平台运行库。

```sh
cmake -S motiondetecter -B motiondetecter/build-session \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build motiondetecter/build-session -j 4
ctest --test-dir motiondetecter/build-session --output-on-failure
python3 motiondetecter/tools/package_macos.py --build motiondetecter/build-session --replace
```

## 姿态接入版本（2026-11-30）

开发分支 `codex/pose-integration` 已同步主分支 `4d0cd66` 中张在庆的源码包，将推理后端、角度计算与相机帧接入六页主程序。P3 新增模型选择、显式启动/停止、配置下发与真实加载状态；P1 使用同一源帧显示骨架、HUD和计次，录像按原帧号写角度。合成姿态仅可在“演示视频”输入上显式启用，**不识别人像**。

本地新应用为 `output/motionDetecter.app`。先在 P1 选择“演示视频”，再到 P3 点“合成姿态联调”，返回 P1 验证骨架和角度。ONNX 入口需要匹配的 YOLOv8-pose 模型及当前平台 ONNX Runtime；仓库和交付 ZIP 尚不包含这些运行资源，不能据此宣称真人识别已验收。

P5 同时切换为陈艺夫已提交的 `AnalysisEngine`，显示由当前角度序列计算的最大左膝角、ROM、角速度、双膝ROM对称性和完整动作次数。支持导入短片段姿态JSON/角度JSONL（本次运行保留），合成与外部来源分别标注；缺失指标显示“—”，规则未启用时显示“未评分”。CSV和HTML指标摘要由UI导出，正式数据库与报告服务仍待陈艺夫交付。

构建入口与下文相同，将构建目录替换为 `motiondetecter/build-pose`。新增姿态源码使用当前 Qt 的 AUTOMOC，不使用包内 Windows 预生成文件。具体已验证范围、缺项责任人和文件要求见 [姿态接入与缺项清单](docs/姿态接入与依赖清单_2026-11-30.md)。下文是11月29日相机阶段的运行基线。

## 当前集成版本（2026-11-29）

主分支已整合本次成果；开发来源：`codex/ui-camera-integration`。在 UI 提交 `823175a` 上整合孙梁相机分支 `7951e59` 的模块及 P1/P2/P4/P6 补丁，并补齐 Mac 设备枚举、运行路径发现、输入源切换与回放错误恢复。

- P1 可选择电脑摄像头、手机扫码、RTSP 或明确标注的演示视频，保存 H.264 MP4 和逐帧索引。
- P2 可发现本机摄像头、显示手机配对码、实际收帧尺寸和帧率，并与 P1 共用采集会话。
- P4 可打开该模块生成的录像目录，播放、拖动、倍速，并显示源帧号及已记录的膝角。
- P6 的采集目标、网络协议、弱网策略和默认目录保存到本机；推理设置仍待真实姿态模块接入。
- 仍未装配 PoseEngine/ONNX，P5 仍使用明确标注的样例分析。手机、真人骨架和性能需要在最终平台联合验收。

本机可双击 `output/PoseLab-Camera.app`。此包携带 Qt 依赖，**相机和回放仍使用本仓库的 Python 环境**；移动到别的电脑时需要配置环境，不能只拷贝应用包。

初次配置相机运行环境（推荐 Python 3.12；仅安装到项目 `.venv`）：

```sh
python3 motiondetecter/tools/setup_camera.py
```

构建需要 Qt 6.5+ 和 OpenCV 4 的 C++ core 库（与 Python 的 opencv 包分别安装）。本机已在 `output/deps/opencv` 构建静态核心库，CMake 自动查找；其他电脑安装 OpenCV SDK 或通过 `-DOpenCV_DIR=...` 指定。当前 Mac 实测 Qt 6.11.0。

```sh
cmake -S motiondetecter -B motiondetecter/build-camera \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build motiondetecter/build-camera -j 4
ctest --test-dir motiondetecter/build-camera --output-on-failure
python3 motiondetecter/tools/package_macos.py \
  --build motiondetecter/build-camera --out output/PoseLab-Camera.app --replace
```

普通 CTest 包含不需要设备的 UI 检查；设置相机环境变量后可额外运行进程、录像和配置联调检查。详细步骤、来源和验收边界见 [相机集成交接](docs/相机集成交接_2026-11-29.md)。以下内容保留阶段一和 P1 的历史说明，当前状态以本节及最新验收记录为准。

## 分析模块与独立测试

仓库根目录保留陈艺夫的纯 C++ 分析工程，桌面 UI 位于 `motiondetecter/`，两者分别构建。第一至三周的接口、离线分析、实验评分、实时提示及测试记录见 [第一周](docs/week01-m0.md)、[第二周](docs/week02-analysis.md)、[第三周](docs/week03-realtime.md)。评分规则默认禁用，业务持久化与正式导出仍待完成。

```sh
cmake -S . -B build-analysis -DCMAKE_BUILD_TYPE=Release
cmake --build build-analysis -j 4
ctest --test-dir build-analysis --output-on-failure
```

Windows 使用匹配的 MSVC/Qt 工具链；Qt 小型集成验证见 [qt_smoke](validation/qt_smoke/README.md)。桌面 UI 的构建入口使用上文 `cmake -S motiondetecter`。

源码与联调分支：`feat/chenkerui-ui-stage1`。本次在六页 UI 基础上接入陈艺夫第三周实时动作提示服务。

**新增：P1 动作阶段提示、累计计次、500ms 无帧超时、停止/断线清理和新会话隔离。** 运行后点右上角“姿态回放 → 12次动作合成样例”，可直接验证主程序链路；也可以打开姿态 JSON/角度 JSONL。

完整的分支获取、构建运行、真实 poseReady 接线入口、会话/时钟约定及验证边界见 [P1 实时提示联调交接](docs/P1实时提示联调交接.md)。本地新包为 `output/PoseLab-P1.app`，Git 不包含应用包。真实手机和 PoseEngine/ONNX 尚未装配，视频录制、P4/P5 仍保留阶段一样例边界；文件回放通过不代表真人联合验收通过。

以下保留原阶段一说明及历史证据。

## 直接运行

GitHub分支只包含源码、必要资源与验收材料，不包含`output/`应用包或源码压缩包。克隆后请先按下文“从源码构建”执行；以下双击方式适用于已生成应用包的本地工作区。

在 Finder 中双击 `output/PoseLab-UI.app`。这是当前 arm64 Mac 的本地验收包，带 Qt 运行依赖，不需要 Python、OpenCV 或 ONNX 模型。应用采用本地 ad-hoc 签名，尚未进行 Developer ID 公证；当前已验证平台为 macOS 15.5 / arm64，不承诺其他系统版本。

也可以在工作区终端运行：

```sh
open output/PoseLab-UI.app
```

右上角 **UI 样例 ▾** 可以切换正常、无设备、无会话、连接失败、配置保存失败、录制失败、导出失败场景。失败开关用于检查对应操作的反馈，切回“正常样例”即可恢复。

## 六页如何验收

| 页面 | 可以操作的内容 | 数据边界 |
| --- | --- | --- |
| 实时检测 | 开始/停止、骨架与角度开关、镜像、完整/裁剪画面、样例录制、姿态样例切换 | 默认是静态图片+人工视觉标注；站立/蹲底/起身来自交接JSON，在无对应视频的独立背景显示 |
| 设备连接 | 刷新、连接两台在线样例设备、断开、加载/失败/重试 | 没有真实网络连接；二维码区是明确不可扫描的占位 |
| 检测配置 | 置信度/EMA草稿、插值开关、12个身体关键点、默认值、保存 | 参数实际持久化，关键点选择影响样例叠加；未执行真实推理，未支持模型/NMS禁用 |
| 录像回放 | 样例会话选择、时间轴播放/暂停、拖动、点击曲线定位、0.5/1/1.5/2倍速 | 静态参考画面和人工标注不随时间轴运动；只有角度样例，无MP4解码和连续骨架回放 |
| 数据分析 | 样例曲线、M0模拟指标、百分制评分环、CSV/HTML样例导出、错误反馈 | 曲线来自382帧合成序列；指标来自固定M0 Mock；历史条是明确标注的视觉样例 |
| 系统设置 | 分辨率/帧率/线程数样例参数、镜像、目录选择、自动保存 | 保存本机UI配置；真实推流、GPU、更新、开机启动等能力禁用 |

配置默认写入 Qt 的 `AppLocalDataLocation`，在当前 Mac 通常为 `~/Library/Application Support/MotionDetector/PoseLab-UI/`。可用 `--data-dir` 指定独立验收目录。保存前的P3编辑只影响草稿；保存成功后同步P1/P6；损坏配置不会被启动过程覆盖。

“样例录制”保存的是最多12.57秒的合成角度片段和会话元信息，不产生视频。新增样例会话可跨重启保留。系统设置中的样例文件保存路径控制导出对话框的默认目录；应用配置和会话索引仍由data-dir管理。

样例CSV采用UTF-8 BOM，第一行是标准表头，每条数据含 `source=synthetic-ui-sample`。HTML报告显著注明合成数据与固定Mock指标。它们由UI演示导出器生成，不代表陈艺夫正式导出服务已完成。

## 查看视觉和测试证据

- [六页原生 Mac 截图总览](docs/verification/ui-stage1/six-pages.png)
- [设计稿/界面透明度对照页](docs/verification/ui-stage1/comparison/index.html)（用浏览器打开）
- [原生 Mac 六页截图与控件坐标](docs/verification/ui-stage1/native-screenshots/)
- [加载、失败与空状态截图](docs/verification/ui-stage1/states/)
- [自动测试完整输出](docs/verification/ui-stage1/tests.txt)
- [打包记录](docs/verification/ui-stage1/package-log.txt)
- [样例CSV](docs/verification/ui-stage1/exports/sample-angles.csv)、[样例HTML报告](docs/verification/ui-stage1/exports/sample-report.html)
- [阶段一验收记录与限制](docs/verification/ui-stage1/验收记录.md)

对照1440×900设计稿实现了主框架、布局、颜色、卡片、按钮和曲线风格。没有设计源字体，字形与光栅化可能不同。必要的状态/数据语义已调整；不宣称逐像素一致，也不用像素分数替代人工检查。

## 从源码构建

已验证：AppleClang 17、C++17、CMake、Homebrew Qt 6.11.0。保留Qt6.5最低API要求，但当前执行环境中Qt6.5.3的rcc/uic启动报NEON检测错误，因此实际构建与测试使用6.11.0。

```sh
cmake -S motiondetecter -B motiondetecter/build-ui-qt611 \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build motiondetecter/build-ui-qt611 -j 4
ctest --test-dir motiondetecter/build-ui-qt611 --output-on-failure
```

Qt Creator 打开 `motiondetecter/CMakeLists.txt`，选择与上述一致的Qt套件。页面布局使用C++和Qt布局管理器构建，便于共用组件、设置稳定objectName并运行确定性测试；原有空白 `mainwindow.ui` 已不参与构建，不要编辑它来修改当前页面。

重新打包（脚本会先检查暂存包，`--replace`只替换生成的应用包）：

```sh
python3 motiondetecter/tools/package_macos.py --replace
```

打包脚本针对本机Homebrew布局，复制必需的Cocoa/offscreen插件、Qt框架与依赖，检查外部动态库引用并执行本地ad-hoc签名。

## 自动截图与验收数据

以下命令均从工作区根目录运行。截图/导出命令默认使用临时数据目录，不覆盖正常运行配置。

```sh
QT_QPA_PLATFORM=offscreen \
  output/PoseLab-UI.app/Contents/MacOS/motiondetecter \
  --capture docs/verification/ui-stage1/screenshots

QT_QPA_PLATFORM=offscreen \
  output/PoseLab-UI.app/Contents/MacOS/motiondetecter \
  --export-samples docs/verification/ui-stage1/exports

POSELAB_EVIDENCE_DIR="$PWD/docs/verification/ui-stage1/states" \
  QT_QPA_PLATFORM=offscreen motiondetecter/build-ui-qt611/ui_tests
```

`tools/compare_screenshots.py` 需要Pillow；可使用Codex已提供的Python运行时。`tools/capture_reference.py` 需要Poppler。应用本身和Qt测试不依赖这些Python工具。

## 主要源码入口

- `mainwindow.*`：主窗口、顶栏、路由、验收场景、控制器装配。
- `app/AppState.h`：共享状态与UI配置。
- `modules/ui/pages/`：六页实现。
- `modules/ui/widgets/`：CardWidget、ToggleField、SliderField/FlatSlider、ScoreRing、VideoView、ChartView。
- `modules/ui/controllers/`：设备、检测、会话、配置控制器；当前为独立UI演示实现。
- `modules/ui/adapters/`：中英文样例解析与M0分析适配。
- `contracts/IAnalysisProvider.h`：分析替换入口。
- `modules/ui/theme/`：样式与颜色/图标工具。
- `core/`、`modules/pose/SkeletonPainter.*`：复用张在庆交付的类型/绘图工具，未导入或运行ONNX后端。
- `vendor/analysis_m0/`：陈艺夫M0类型和Mock，私有头路径已隔离。

后续接真实模块时，需要新增相机桥接、视频解码/录制和真实数据服务适配器，并补齐就绪/失败通知与时间戳契约；不能仅删除“样例”文字就视为完成集成。

实时动作提示与逐帧计次见docs/week03-realtime.md，P1交接见docs/week03-ui-handoff.md。独立演示realtime_demo，qmake入口week3.pro。个人模块5组测试通过，真实P1联合验收待完成。

## 第四周配置存储（个人模块）

ConfigStore实际文件存取、原子写入、错误处理和重启恢复已实现。构建开启MOTION_ENABLE_CONFIG_STORE，qmake入口week4.pro。说明见docs/week04-config.md，P3/P6接入与schema待确认项见docs/week04-config-handoff.md。当前未接入主UI或旧IDataManager，不代表配置已下发设备/模型。

## 新安排：会话、完整姿态与正式导出

2026-11-30在week05-data完成个人数据服务，复用分析算法；见docs/session-schema-v1.md、docs/week05-data-handoff.md和docs/week05-test-report.md。DataManager已实现旧IDataManager，完整姿态走独立SessionStore接口。开启MOTION_ENABLE_DATA_STORE构建，qmake入口week5.pro。CSV/HTML/Markdown示例见docs/samples/data-service。UI接线、公共契约确认及真人验收仍待共同完成。
