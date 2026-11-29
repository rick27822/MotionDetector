# PoseResult 输入契约 v1.0

PoseModule → 动作分析 / UI 的输入对齐说明。
对应《PC 端动作捕捉检测工具 · 分工与接口契约 v1.0》§4.3，维护人：张在庆。

> 本文只描述**接口与语义**。字段定义以 `core/types.h` 为准，样例见
> [`docs/samples/pose-result-sample.json`](samples/pose-result-sample.json)。

---

## 1. 六个确认项（速查）

| 问题 | 结论 |
|---|---|
| 数据结构 | `core::PoseResult`：33 个关键点槽位 + 12 路角度 + 有效位掩码 |
| 膝角定义 | 髋—膝—踝**三点内角**，膝为顶点；0~180°，180° 为完全伸直；单位 **度**；**2D 图像平面角**（非 3D 空间角） |
| 时间戳单位 | **毫秒**（`qint64`）。采集端起算的单调时间，不是 Unix 时间戳 |
| 会话 / 帧标识 | 帧：`PoseResult.frameId`（递增帧序号）；会话：`SessionRecord.id`（落库时分配，**不在** `PoseResult` 里） |
| 无效角度表示 | `validAngles` 位掩码 + `hasAngle()`；无效时 `angles[i] == 0`，但 **0 也可能是合法值**（躯干竖直 = 0°） |
| 是否要再滤波 | 不需要。角度是在 EMA 平滑后的关键点上算出来的，已含平滑 |

---

## 2. 结构定义（`core/types.h` 原文）

```cpp
constexpr int kKeypointCount = 33;   // BlazePose 33 关键点（MoveNet/HRNet 映射到此索引）
constexpr int kAngleCount    = 12;   // 关节角度通道数

struct Keypoint {
    float x = 0.0f;           // 归一化 [0,1]，左→右
    float y = 0.0f;           // 归一化 [0,1]，上→下
    float confidence = 0.0f;  // [0,1]
    bool  valid = false;      // 置信度过滤 / 预设未启用 / 丢点未补全 → false
};

struct PoseResult {
    qint64 timestampMs = 0;   // 采集端起算毫秒
    int    frameId = 0;       // 帧序号，从 1 开始
    bool   detected = false;  // 本帧是否至少有一个有效关键点
    int    keypointCount = kKeypointCount;  // 当前预设 16 / 17 / 33
    QVector<Keypoint> keypoints;            // 固定 33 个，未启用的 valid=false
    std::array<float, kAngleCount> angles{}; // 12 路角度（度）
    quint32 validAngles = 0;                 // 位掩码：bit(i) = 第 i 路有效
    float   inferenceMs = 0.0f;
    QString modelName;

    bool  hasAngle(JointAngle j) const;      // 推荐用它判断
    float angle(JointAngle j) const;         // 无效时返回 0，见 §5
    const Keypoint &kp(int index) const;
    bool  hasKeypoint(int index) const;
};

/// 落库/分析用的采样点（DataManager 持久化，IAnalysisService 消费）
struct AngleSample {
    qint64 t = 0;                                  // 距会话开始的毫秒
    std::array<float, kAngleCount> deg{};
    quint32 valid = 0;                             // 与 PoseResult::validAngles 同义
    bool  hasAngle(JointAngle j) const;
    float angle(JointAngle j) const;
};
```

---

## 3. 十二路角度定义

`a—b—c` 中 **b 是顶点**，角度 = 向量 `b→a` 与 `b→c` 的夹角（余弦定理），范围 0~180，单位度。

| 索引 | 枚举 | 名称 | JSON 键 | 三点（a — b — c） | 说明 |
|---|---|---|---|---|---|
| 0 | `LeftKnee` | 左膝 | `leftKnee` | 左髋 — **左膝** — 左踝 | 180°=伸直，蹲底约 85~95° |
| 1 | `RightKnee` | 右膝 | `rightKnee` | 右髋 — **右膝** — 右踝 | 同上 |
| 2 | `LeftHip` | 左髋 | `leftHip` | 左肩 — **左髋** — 左膝 | 躯干与大腿夹角 |
| 3 | `RightHip` | 右髋 | `rightHip` | 右肩 — **右髋** — 右膝 | 同上 |
| 4 | `Trunk` | 躯干 | `trunk` | 中肩 — 中髋 | 躯干连线与**竖直方向**夹角，0~90°，竖直=0° |
| 5 | `LeftElbow` | 左肘 | `leftElbow` | 左肩 — **左肘** — 左腕 | |
| 6 | `RightElbow` | 右肘 | `rightElbow` | 右肩 — **右肘** — 右腕 | |
| 7 | `LeftShoulder` | 左肩 | `leftShoulder` | 左肘 — **左肩** — 左髋 | |
| 8 | `RightShoulder` | 右肩 | `rightShoulder` | 右肘 — **右肩** — 右髋 | |
| 9 | `Neck` | 颈部 | `neck` | 鼻 — 中肩 — 中髋 | 依赖鼻尖；`enableNose=false` 或 16 点预设时**无值** |
| 10 | `LeftAnkle` | 左踝 | `leftAnkle` | 左膝 — **左踝** — 左脚趾 | |
| 11 | `RightAnkle` | 右踝 | `rightAnkle` | 右膝 — **右踝** — 右脚趾 | |

**有效性规则**：三点都满足 `valid == true` 且 `confidence >= max(0.35, confidenceThreshold × 0.8)`
才计算，否则该路角度本帧无效（不影响其它角度）。默认阈值 0.55 时门槛为 0.44。

**平滑说明**：EMA 作用在关键点坐标上（`smoothingAlpha`，越小越平滑），角度在这些平滑后的点上计算，
因此角度曲线本身就是平滑的，分析侧**不要再叠加低通滤波**，否则峰值角速度会被压掉。

---

## 4. 时间戳与标识

| 字段 | 含义 | 单位 | 起点 |
|---|---|---|---|
| `PoseResult.timestampMs` | 采集端起算的**单调**时间（`QElapsedTimer`） | ms | 本次开始采集/推流时；换视频源会重新计时 |
| `PoseResult.frameId` | 帧序号，每处理一帧 +1 | — | 每路推理从 1 开始；**丢帧会跳号**（队列满丢最旧帧时不产生 frameId） |
| `AngleSample.t` | 距本次录制**第一帧**的毫秒 | ms | 录制开始时归零，单调递增 |
| `SessionRecord.id` | 会话主键（SQLite `qint64`） | — | `DataManager::saveSession()` 返回 |

落库转换（`AppController::onPose`）：

```cpp
core::AngleSample s;
s.t     = pose.timestampMs - m_recordStartMs;  // 相对会话起点
s.deg   = pose.angles;
s.valid = pose.validAngles;
```

> `PoseResult` 里**没有** sessionId：未录制时也在逐帧推理，帧不属于任何会话。
> 会话归属由 `DataManager` 在保存时建立，分析侧拿到的永远是 `(sessionId, AngleSample)` 二元组。

---

## 5. 无效值的正确判断方式

```cpp
// 推荐
if (r.hasAngle(core::JointAngle::LeftKnee)) {
    const float deg = r.angle(core::JointAngle::LeftKnee);   // 0~180
}

// 不要这样：0 可能是躯干竖直、也可能是无效
if (r.angle(core::JointAngle::LeftKnee) > 0.0f) { /* ... */ }
```

三点注意：

1. **`0` 不是哨兵值**。躯干竖直时 `Trunk == 0.0` 是合法值（见样例 t=0 帧）。
2. **未启用的关键点仍带坐标**（上一帧插值结果），但 `valid == false`，不要参与任何几何计算。
3. **预设联动**：16/17 点预设下，被关闭的点 `valid=false`，依赖它的角度自动无效。
   例如 16 点（无鼻）时 `Neck` 恒无效，`Trunk` 不受影响。

---

## 6. 样例

生成方式（可复现，走正式链路 `PoseEngine → PoseWorker → poseReady`）：

```bat
build\pose_dump.exe docs\samples\pose-result-sample.json
```

> `pose_dump.exe` 在主工程的 `tools/` 下（独立包 `pose-module` 里只带导出结果，不带工具）。

`docs/samples/pose-result-sample.json` 含 3 帧（站直 / 蹲底 / 起身），每帧含全部 33 个关键点与 12 路角度。
`angles` 中 `null` 表示该路无效；`angleValid` 是布尔对照。

| 采样 | timestampMs | 左膝 | 右膝 | 躯干 | 颈部 |
|---|---|---|---|---|---|
| 站直 | 0 | 170.5° | 176.6° | 0.0° | 148.6° |
| 蹲底 | 1716 | 93.2° | 92.3° | 15.4° | 154.6° |
| 起身 | 2640 | 121.0° | 119.4° | 8.6° | 151.6° |

> 数值来自 **MoveNet 演示数据源（合成人体）**。接入真实模型后字段与语义不变、数值会变；
> 用同一个 `pose_dump.exe` 重新导出即可，分析侧代码不需要改。

关键点片段（站直帧）：

```json
{ "index": 11, "name": "左肩", "x": 0.4542, "y": 0.3997, "confidence": 0.927, "valid": true }
{ "index": 23, "name": "左髋", "x": 0.4493, "y": 0.5975, "confidence": 0.900, "valid": true }
{ "index": 25, "name": "左膝", "x": 0.4556, "y": 0.7479, "confidence": 0.930, "valid": true }
{ "index": 27, "name": "左踝", "x": 0.4892, "y": 0.9069, "confidence": 0.851, "valid": true }
```

> `angles` 的键固定用 ASCII（`leftKnee`、`trunk` …，见 §3 表），`keypoints[].name` 只是中文展示名，
> 代码里请按 `index` 取点。

---

## 7. 已知限制（分析侧请知悉）

1. **2D 投影角**：只有图像平面内的角度，没有 3D / 世界坐标。侧视机位下评估深蹲足够，
   正面机位会被透视压扁。
2. **角度已按画面宽高比校正**：归一化坐标的 x、y 量纲不同（x×W、y×H），
   计算前会把 x 乘以 `W/H` 还原成像素等比空间，所以角度就是**画面里看到的夹角**。
   宽高比取自实际帧（`PoseWorker` 传帧尺寸，`pose_image` 传图片尺寸），
   16:9、4:3、竖屏都一致。
3. **平滑与阈值耦合**：`confidenceThreshold` 同时影响关键点有效性、角度有效性与 HUD 显示，
   调参时三者会一起变。
4. **单目标**：当前只输出一个人；多人场景取置信度最高者（NMS 预留）。
5. **真模型只输出 17 个点**：接入 `yolov8n-pose`（COCO-17）后，33 个槽位中只有
   鼻、双眼、双耳、双肩、双肘、双腕、双髋、双膝、双踝这 17 个有效；
   手指（17–22）、脚趾（29–32）、嘴（9–10）、内外眼角（1/3/4/6）保持 `valid=false`。
   影响：`leftAnkle` / `rightAnkle`（需要脚趾）恒无效；`neck`（鼻）与其余角度正常。
   分析侧请按 `hasAngle()` 取用，不要假设 12 路齐全。

---

## 8. 变更约定

- 字段**只增不改**：新增角度通道 = 新增枚举 + `kAngleCount` + 位掩码位，分析侧按 `hasAngle()` 兼容。
- `core/types.h` 是四人共担文件，改它要组会确认。
- 需要 3D、世界坐标或速度通道时，另起接口，不塞进 `PoseResult`。

---

## 9. 连续序列样例（验证周期识别 / 峰值角速度用）

文件：`docs/samples/squat-series-3reps.jsonl`（3 个完整深蹲周期，12.57 s，382 帧，实测 30.3 Hz）
伴随元信息：`squat-series-3reps.jsonl.meta.json`

**JSONL 每行一个 `AngleSample`**，保留原始输出频率（不快进、不抽帧）：

```json
{"frameId":1,"t":0,"inferMs":4,"validMask":4095,"deg":{"leftKnee":170.45,"rightKnee":176.60,"trunk":0,...}}
```

| 字段 | 对应 `AngleSample` | 说明 |
|---|---|---|
| `t` | `t` | 距序列首帧毫秒，单调递增 |
| `deg` | `deg` | 12 路角度，键名同 §3；无效通道为 `null` |
| `validMask` | `valid` | 位掩码，等价于 `validAngles` |
| `frameId` | — | 调试用；**丢帧会跳号**，不要拿它算帧率 |
| `inferMs` | — | 该帧推理耗时 |

实测特征（可用于对拍）：

- 序列 12.57 s，382 帧，平均 30.3 Hz；
- 左膝区间 **91.3° ~ 179.8°**，三个蹲底分别在 t ≈ 1.48 s / 5.70 s / 10.10 s；
- 单周期 4.2 s：0~1.43 s 下蹲，1.43~1.93 s 蹲底停顿，1.93~3.36 s 起身，其后站立。

用同一命令可重导（真模型接入后执行同一条）：

```bat
build\pose_series.exe docs\samples\squat-series-3reps.jsonl 3
```

> 同上，`pose_series.exe` 在主工程 `tools/` 下；独立包里只带已导出的序列。

> 峰值角速度请基于 `t` 的实际间隔求导（≈33 ms/帧），不要假设恒定 30 fps——
> 采集抖动会让瞬时帧间隔出现 ±3 ms 波动，直接除以固定帧长会把峰值算高。
