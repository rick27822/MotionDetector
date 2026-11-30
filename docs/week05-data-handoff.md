# 会话数据与报告服务交接

2026-11-30，个人分支week05-data，继承第四周未提交的ConfigStore成果。本轮不修改队友UI/相机/姿态源码，不代替主程序集成与真机验收。

## 给陈柯睿

面向主程序，使用modules/analysis/SessionStore.h和FullPoseAdapter.h；这两个入口不包含旧core/types.h。CMake链接analysis_data和QtCore/QtSql，部署QSQLITE插件。将SessionAnalysis.cpp独立编译，它复用根目录AnalysisEngine，不将旧core/types.h搜索路径注入UI。若主工程保留旧M0 Mock，不要把不同版本motion类型跨适配边界混用。

```cpp
// 由存储工作线程持有，构造和全部方法在同一线程运行。
motion::SessionStore store(dataDirectory);
// 推理回调：sourceSession来自对应相机源帧，不能用UI显示名替代。
auto archived = motion::archiveFullPose<core::JointAngle>(pose, sourceSession);
// 保存本段实际录入视频的帧对应姿态，不包含其他录像片段。
QJsonArray recordedPoses; // 累积/交接方式由控制器负责，注意首版短片段限制
recordedPoses.append(archived);
// 收到录像完成事件、确定recording.json所在目录后：
QJsonObject context{{"name",sessionName},{"startedAtUtc",utcIsoTime},{"sourceKind","real-capture"}};
auto saved=store.importRecording(recordingDirectory,recordedPoses,context);
if(saved.ok()) {
    QJsonArray metadata;
    store.listSessions(metadata); // 成功后通知GUI刷新列表
}
QJsonObject session;
store.loadSession(recordingId,session); // 重启后仍可读取完整poses和frames
store.exportCsv(recordingId,csvPath);
store.exportReport(recordingId,htmlPath,"html"); // 或markdown
```

上述为接线示意，尚未在团队主程序运行。录制完成前不要导入仍在写的索引。源帧可能快于推理，只保存实际完成的姿态，遗漏骨架不能补成上一帧。若已有完整pose显示无人体，它优先于录像角度。stop/切换来源/旧结果隔离沿用现有PosePipeline机制。

P4以frames[].pts×timeBase计算视频时间，以sourceFrameId取得对应pose，找不到有效点则清骨架。曲线横轴也用视频时间，点击曲线后交给播放器定位，不能把采集毫秒直接当视频起点。播放器解码和实际页面接线由陈柯睿/孙梁负责。

P5使用存储的metrics或重新analyzeSession。缺失速度/对称性/分数是JSON null，显示“—/未评分”。已有分析算法无需重交。列表与加载失败必须显示错误，不能把数据库错误当空列表。

## 旧IDataManager兼容

DataManager.h/.cpp实现现有个人IDataManager的全部方法。旧SessionRecord只有7路角度，没有关键点，因此此兼容入口明确归档为external-unverified、keypointsAvailable=false；不能靠旧saveSession产生骨架。正式UI请用上述完整SessionStore接口。

loadConfig/listSessions旧签名缺少错误返回，兼容类提供lastError供这些调用后检查。loadSession与导出直接返回Result。core/types.h在旧Status末尾新增IoError、DatabaseError、UnsupportedVersion、Busy，原0–4值不变。这是个人接口提案的扩展，需团队确认后并入公共约定。未修改张同学的core类型。

ConfigStore继续提供完整版本化配置，DataManager将旧AppConfig有限字段映射进去并保留扩展字段。P3/P6全面接入参照week04-config-handoff.md。保存成功和模型/设备实际生效仍需分别通知。

## 给孙梁

已按当前recording.py导入recordingId/sessionId/frames/timeBase/sourceFrameId/timestampMs/pts/anglesDeg，保留录像目录和endReason。请提供一个真实录像目录样例，核对录像结束状态、索引帧数与文件路径。当前导入测试使用上游格式的合成清单和占位视频，只验证数据格式，不验证编码/解码。完整姿态默认存储在数据模块，不要求修改相机索引；如要自包含sidecar再共同冻结扩展方式。

## 给张在庆

FullPoseAdapter按现有PoseResult的33槽位关键点、12路hasAngle和归一化坐标归档；目前转换测试使用契约形状Mock。请用真实输出核对槽位/左右/有效位、模型名及参数版本，并提供可复现真人片段和预期计次数。模型与Mac运行库仍由姿态侧落实。

## 评分与最终验收

默认不启用评分。现有工程规则的目标ROM90°、躯干限制45°、权重0.5/0.3/0.2、A≥8/B≥6为待团队确认提案。analyzeSession启用时必须显式给enabled/version及全部数值参数；参数与结果一同入库，不能把某个布尔字段当团队批准记录。团队确认后填写正式版本和确认记录再启用。HTML/Markdown均注明来源和工程规则边界。

当前支持CSV、HTML（内含左膝曲线SVG）、Markdown；PDF明确返回UnsupportedFormat/NotImplemented。建议先把HTML作为最终报告格式，由团队确认是否需要PDF。Markdown提供文本摘要，完整图表在HTML。

待真人资源到位后用同一片段比较实时次数与离线次数，核对缺失帧和丢帧窗口，不能为追求相同次数而绕过有效性规则。性能以最终平台同时采集/推理/预览/录像测量，不用本机数据服务测试代替。

## 认领与交付安排

陈艺夫本轮认领会话schema、数据管理、配置兼容、规则参数记录、正式导出与测试；2026-11-30个人代码和样例已完成自测。UI联调建议在队友确认schema后一天内完成；真人复核与最终报告在模型、运行库及真实录像样例到位后安排，当前没有可承诺的固定完成日期。
