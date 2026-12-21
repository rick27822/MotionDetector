# motionDetecter

motionDetecter 是一套桌面端动作捕捉与姿态分析应用，面向摄像头采集、姿态识别、动作质量评估、录像回放和训练建议。

## 功能

- 连接电脑摄像头、手机摄像头或 RTSP 摄像头
- 读取本地视频并进行姿态识别
- 使用 YOLOv8-pose 和 ONNX Runtime 进行人体关键点推理
- 实时显示关节角度、动作阶段、动作次数和姿态骨架
- 录制 MP4 视频并归档逐帧姿态数据
- 回放视频、骨架、角度曲线和动作评分
- 导入角度数据，导出 CSV、HTML 和 Markdown 报告
- 使用 OpenAI 兼容接口生成动作训练建议

## 构建

```bash
cmake -S motiondetecter -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --config Release
```

应用程序位于 `build/motiondetecter.app`。Qt 6.5 或更高版本、C++17 和 OpenCV Core 是构建依赖。

## 姿态模型

在“检测配置”页选择 YOLOv8-pose ONNX 模型和 ONNX Runtime 动态库。留空时应用会从应用资源目录自动查找以下文件。

```text
pose/models/yolov8n-pose.onnx
pose/runtime/lib/libonnxruntime.dylib
```

也可以通过 `MOCAP_POSE_MODEL` 和 `MOCAP_ORT_LIBRARY` 指定绝对路径。

## 使用流程

1. 在“检测配置”页确认模型、运行库和关键点参数，可提前预加载 ONNX。
2. 在“实时检测”页选择训练动作和视频来源。如需录像，勾选“录制本次”并确认目录。
3. 点击“开始采集”。启用 ONNX 时，模型准备就绪后开始采集。本次选择录像时，收到画面后自动开始录像。
4. 录制完成后，在“录像回放”查看视频和角度曲线。
5. 在“数据分析”计算动作质量评分并生成训练建议。

识别本地视频时，可点击“更换视频”选下一段，再确认训练动作和录制选项后开始采集。配置相同时可复用已经加载的模型，计次从新会话开始。

### 俯卧撑

在“实时检测”右侧的“训练动作”中选择“俯卧撑”再开始采集。让身体左侧朝向镜头，保持左肩、左肘、左腕、左髋和左膝可见。完整动作的计次规则为左肘从至少 155° 下放至 100° 或以下，再推起至至少 155°，周期至少 0.5 秒。

录像归档会保存动作类型，回放显示左右肘角度。分析页按左肘活动幅度和肩—髋—膝对齐程度给出二维参考评分。双肘都有有效观测时显示对称性，AI 建议使用当前会话的动作类型和指标。

### 弓步蹲

开始采集前选择“弓步蹲（左腿在前）”或“弓步蹲（右腿在前）”。从侧面或斜侧面拍摄，保持两脚前后固定，并让双膝和躯干都可见。前膝从至少 145° 下放至 105° 或以下，后膝在同一帧达到 140° 或以下，再起身至前膝至少 145°，周期至少 0.5 秒，计为一次。换腿后用新会话记录。

录像会保存前腿选择。回放显示前后膝角度，分析页按前膝活动幅度和躯干倾角给出二维参考评分，AI 建议使用本次会话的侧别与指标。

## AI 动作建议

打开“系统设置”中的“AI 动作建议”，填写接口地址、模型名称和 API Key。接口使用 OpenAI 兼容的 `POST /chat/completions` 格式，默认地址为 `https://api.openai.com/v1`，默认模型为 `gpt-4o-mini`。

配置保存在应用数据目录的 `app-config.json`。应用只会发送当前会话的动作指标和评分数据，不会发送原始视频帧。

## 数据目录

默认数据目录由 Qt `AppLocalDataLocation` 决定，也可以使用 `--data-dir` 指定目录。

```bash
./build/motiondetecter.app/Contents/MacOS/motiondetecter --data-dir "$HOME/.motionDetecter"
```

常用启动参数如下。

```text
--page 1~6          指定启动页面
--recording FILE    打开本地视频或已归档录像
--video-input FILE  以本地视频作为姿态输入
--start-onnx        与 --video-input 一起启动 ONNX 姿态服务
```
