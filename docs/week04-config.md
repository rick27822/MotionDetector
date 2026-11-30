# 第四周 M3：配置持久化个人模块

分支week04-config，从chenyifu创建。第三周P1真实联调继续保留为待队友配合事项。本轮只实现配置存储，不更改摄像头、姿态或UI源码。

## 已参考的资料

原始分工第4.4节、第四周M3及P3/P6责任矩阵。核对camera_interface.py、PoseModule-v1.1-src.zip中的PoseConfig/AppSettings，以及UI阶段一的UiConfig。Pose输入包与此前姿态样例主要用于分析，不需要引入配置模块构建。

资料显示字段尚未完全统一：旧AppConfig、姿态PoseConfig/AppSettings和UiConfig三者不同；默认置信度和平滑值也不同。因此本轮用独立版本化JSON存储边界，不修改core/types.h，不复制队友源码。

## 本轮交付

modules/analysis/ConfigStore.h/.cpp，tests/config_tests.cpp，examples/config_demo.cpp，config.pro、config_test.pro、week4.pro，CMake可选目标及本文档/日志。

ConfigStore提供load、save、update、reset。Qt QSaveFile原子提交，禁用直接覆盖回退。QLockFile协调遵循相同约定的写入者，失败明确返回错误。配置通过JSON和字段校验后才替换旧文件。没有配置时load返回NotFound，不自动写盘；调用方可以使用defaults，但不要在异常启动时自动保存默认值。

update在锁内重新读取最新文件并递归合并指定字段，保留其他字段和扩展字段。save为完整快照替换；reset为明确恢复默认，会删除扩展字段。

损坏文件下普通save/update/reset拒绝覆盖，只有显式reset(true)才恢复损坏内容。高版本文件连reset(true)也拒绝降级。读取失败不改变调用方原有输出对象。文件大小限制1MiB，空目录输入拒绝。

## 验证结果

Windows x64、Qt6.5.3、MSVC19.44.35217、C++17、Ninja Release，/W4 /WX /EHsc /utf-8，6/6组CTest通过。其中配置测试34条检查，包括独立子进程读取、中文目录、扩展字段、先后写入不丢字段、损坏文件、未来版本、锁冲突、类型/范围校验、错误路径和超大文件。

独立演示先用进程A保存fps=60和目录data/demo-sessions，再由进程B重新读取，值一致。证据见[配置测试日志](week04-validation.log)和[示例配置](week04-config-example.json)。这属于配置持久化验收，不代表P3/P6已经完成联合验收。

## 仍需对接

ConfigStore是实际文件存储实现，但目前尚未接到旧IDataManager或Qt P3/P6控制器。旧IDataManager的AppConfig字段更少，loadConfig也没有错误返回通道；强行转换会丢失姿态/采集字段或隐藏损坏文件状态。下一步共同确认配置schema和错误处理接口后，由数据管理适配层和UI控制器接入。

保存成功只意味着磁盘写入成功。设备/模型配置下发和生效通知分别由孙梁、张在庆和陈柯睿负责，必须区分保存失败、下发失败及已经生效。

业务会话存储、CSV/报告仍按后续计划，本轮未实现；第三周真实相机/模型/P1联合测试仍待完成。

## 构建

VS x64开发者终端运行：

```bat
cmake -S . -B build-week4 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMOTION_ENABLE_CONFIG_STORE=ON -DCMAKE_PREFIX_PATH=D:/QT/6.5.3/msvc2019_64
cmake --build build-week4
set "PATH=D:\QT\6.5.3\msvc2019_64\bin;%PATH%"
ctest --test-dir build-week4 --output-on-failure
build-week4\config_demo.exe data/config-demo --write-demo
build-week4\config_demo.exe data/config-demo --read
```

MOTION_ENABLE_CONFIG_STORE默认OFF，原纯C++构建不增加Qt依赖。Qt Creator/qmake入口week4.pro。

## 2026-11-30后续补充

旧IDataManager已新增DataManager兼容实现并接入ConfigStore，覆盖其有限配置字段；完整P3/P6配置仍走ConfigStore，尚未接入主UI。最新接口和边界见week05-data-handoff.md，上文“未接旧IDataManager”为此前阶段记录。
