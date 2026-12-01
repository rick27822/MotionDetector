# 正式会话与完整姿态存储格式 v1（实现版，待团队确认）

编制：陈艺夫，2026-11-30。依据主分支18ad183、相机7951e59与姿态v1.1。默认保持孙梁的录像目录不变，在陈艺夫的数据目录保存sessions.sqlite。schema是本轮可运行实现，公共字段和新增错误枚举仍需团队确认后冻结。

## 所有权

孙梁负责video.mp4、recording.json、frames.jsonl的生成、结束状态、解码与稳定性。张在庆负责PoseResult的完整关键点、角度、有效性及推理耗时。陈柯睿负责在同一源帧和采集会话上调用姿态、把结果交给归档服务、录制结束后更新UI。陈艺夫负责完整姿态格式、严格关联校验、SQLite会话/配置存取、分析和正式导出。

首版使用数据库伴随存储，不要求孙梁改写已交付的frames.jsonl。若最终要求录像目录可独立复制，需另议姿态sidecar导出/导入和路径迁移，不把数据库文件直接塞入编码器。

## 录像文件（现有上游）

recording.json schemaVersion=1，含recordingId、sessionId、frames、timeBase=[1,90000]、video=video.mp4、frameIndex=frames.jsonl、codec及endReason等。frames.jsonl每行含sourceFrameId、timestampMs（采集会话相对毫秒）、pts（录像时间轴）、可空sourceMediaSeconds、anglesDeg。没有角度时anglesDeg为空。

2026-12-01集成修订：真实上游样例包含不同源帧落在同一个采集毫秒的情况。源帧号与PTS仍严格递增，timestampMs允许相等、禁止倒退；不改写任何原始时间戳。完整姿态仍须逐帧精确匹配。分析时同毫秒帧组整体按缺失处理，保留于录像、归档、曲线与CSV，并在metrics记录ambiguousTimeFrames和analysisTimePolicy；既有AnalysisEngine仍只接收严格递增时间，算法阈值不变。

采集sessionId与录像recordingId不同。同一次采集可以录制多段。不能把timestampMs重写为PTS，也不能把录像第一帧强行当采集时间0。

## 归档会话JSON

schemaVersion=1，id=recordingId；name、startedAtUtc为非空UTC ISO8601 Z时间；sourceSessionId为采集sessionId；sourceKind取real-capture、synthetic、external-unverified，必须由调用方诚实标注。videoPath、frameIndexPath为外部文件位置，数据库不复制/编码视频。timeBase、frames保留原始索引，poses为仅在实际推理完成的源帧上的完整姿态数组。recordingManifest保留原清单。analysisRule和metrics记录完整规则参数及计算结果。

每个poses对象包含sourceSessionId、sourceFrameId、timestampMs、detected、modelName、keypointsAvailable、keypoints、anglesDeg。适配器另保留keypointPreset、inferenceMs。pose采集会话/帧号/毫秒必须与对应录像严格相同；重复、乱序、无匹配帧或跨采集会话均拒绝。UI在导入前只提供本段录像涵盖的姿态，不能把整个采集期间结果全部塞入。

keypoints为团队标准33槽位数组，位置即关键点ID。每项x/y归一化0–1、confidence、valid。未启用点保留槽位和valid=false。无完整关键点时keypointsAvailable=false且数组为空，不伪造骨架。无人体帧所有点有效位和角度均无效。

anglesDeg使用12个英文键：leftKnee、rightKnee、leftHip、rightHip、trunk、leftElbow、rightElbow、leftShoulder、rightShoulder、neck、leftAnkle、rightAnkle。有效值为度，失效为null或缺键，0°是合法值。躯干0–90°，其余0–180°。null键可重建角度有效位，不用0充当缺失。

没有完整pose的录像帧只可使用原索引角度，骨架必须清空。存在detected=false的完整pose时该pose具有优先权，不沿用索引中可能陈旧的角度。播放器按pts和timeBase找视频帧，按sourceFrameId取得姿态，找不到则保留缺失，不做默认插值。

## SQLite与迁移

数据库user_version=1。sessions表以TEXT id为主键，保存name、started_utc、document JSON；列表只返回元数据，加载才读取序列。一个SQL事务更新一整个会话，失败回滚。空数据库从0创建为1，未知旧表或未来版本拒绝覆盖，已有错误数据库不自动清空。后续迁移另写明确的迁移程序。

当前支持每会话最多100000帧、JSON最多128MiB、非负安全整数不超过2^53−1。面向短片段全量导入，非无限时长流式仓库。没有实现录制过程中实时落盘/崩溃续录，录制结束并提交成功后才保证重启恢复。长视频分块及增量写入需后续扩展，不能把本实现计入实时存储性能验收。

原视频移走或路径改变时数据库仍可加载角度与姿态，播放端应报告视频缺失。不会自动删除/搬运视频。样例见samples/data-service/sample-session.json。
