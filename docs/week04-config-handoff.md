> 2026-12-01主程序集成补充：当前功能分支已接入ConfigStore，兼容迁移旧ui-config.json；模型枚举新增YOLOv8Pose（兼容旧值），保存CPU/640×640的实际后端配置，ui扩展保留当前页面字段，保存时保留其他未知扩展。下文为原始个人模块交接。详见[本轮集成说明](会话集成交接_2026-12-01.md)。

# P3/P6 配置持久化交接与schema草案

本配置文件结构为本轮个人实现的提案v1，不代表团队公共schema已经冻结。文件名app-config.json，根字段schemaVersion=1，分区pose、capture、settings。各分区允许额外字段，update会保留它们。未知扩展字段只保存原值，不代表已校验或已被模块应用。

pose字段依据已上传姿态头文件：model为BlazePose/MoveNet/HRNet，confidenceThreshold/nmsThreshold/smoothingAlpha为0–1，keypointPreset为16/17/33，keypointMask以字符串保存不超过33位的整数，interpolateMissing/enableNose/useGpu为布尔值，threads为1–64，inputWidth/inputHeight为1–8192的整数。

pose默认采用所提供姿态头文件的0.55/0.40/0.35、MoveNet、17、256×256、4线程等值。UiConfig原默认值不同，接入前必须确定统一默认值，不能把UI旧值默默替换。

capture当前提案width/height为1–8192、fps为1–240的整数、mirror为布尔值，默认1280×720/30fps/不镜像。范围为存储层工程上限，不代表摄像头支持全部值。协议、旋转和预处理等额外字段可先保留，具体校验需与孙梁确认。

settings提案包含非空savePath和language、startupPage为0–5、autoConnect/showFpsOverlay为布尔值。默认data、简体中文、首页、自动连接/显示帧率。完整AppSettings/UI设置可作为额外字段保留，接入前需补充字段与验证约定。配置里的savePath不改变配置文件本身所在目录，也不会自动移动已有数据。

## 当前可调用的接口

ConfigStore只依赖QtCore，不包含旧core/types.h。通过CMake的analysis_config目标或将ConfigStore.cpp加入主工程构建。不要将两版core/types.h混入同一组件。

```cpp
motion::ConfigStore store(configDirectory);
QJsonObject config;
auto loaded = store.load(config);
if (loaded.status == motion::ConfigStatus::NotFound) {
    config = motion::ConfigStore::defaults(); // 首次默认值只在内存使用
} else if (!loaded.ok()) {
    // 显示错误，保留坏文件；可以给用户明确的恢复入口
}
// P3用户保存一个字段。成功后UI再更新内存草稿/状态。
auto saved = store.update({{"pose", QJsonObject{{"confidenceThreshold", 0.7}}}});
```

状态包括Ok、NotFound、InvalidData、UnsupportedVersion、IoError、Busy。Busy也可能表示锁文件无法创建，需显示原错误提示，不能无限自动重试。完整save替换快照，update更适合多个配置页面的局部更新。

## 必须共同确认的事项

陈柯睿确认P3/P6完整字段、默认值、错误反馈和保存后界面同步。尤其UiConfig.smoothing需明确表示EMA系数还是平滑强度，不能直接假定与smoothingAlpha等价。

张在庆确认PoseConfig序列化键名、掩码表示、参数上下界、模型枚举和配置应用成功/失败通知。已存在core::PoseConfig.toJson时，应在适配层进行明确键名转换，不假定存储提案与其字节格式相同。

孙梁确认采集分辨率、帧率、镜像/旋转、协议的字段与实际支持范围，以及哪些设置需重启采集。需要与UI协商镜像只用于显示还是参与预处理，避免重复镜像。

陈艺夫负责上述schema初稿、存储实现、错误语义和测试。现有IDataManager的类型与错误通道需讨论适配，不在本轮擅自修改公共接口。

## 联合验收

修改参数并保存，关闭主程序，重新打开确认恢复。保存失败保留原值；坏文件启动不覆盖；恢复操作明确触发。然后分别验证相机/模型实际应用参数及失败通知。这些主程序验收尚未执行。
