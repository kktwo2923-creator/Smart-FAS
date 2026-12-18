# P11 前台跟踪与交接验证

本版把游戏识别、帧活动和修改频率拆开。`native/app/main.cpp` 的 Discovery 只持有身份、帧活动和提交队列；不持有 CPU 策略域或频限账本。身份改变时撤销旧队列并重新建锚。提交数据缺失不冒充实际帧；仅有提交不能授权写入。

| 检查点 | 实现与验收 |
| --- | --- |
| 身份与呈现 | `tracking.hpp` 校验包、PID、启动代次、帧连续性和时间。`stages11_test.cpp` 直接检查状态机对旧样本、代次变化和只有提交信号的拒绝。 |
| 已知浮层 | `sfas_hud.inc` 将 Scene 顶条和统计卡分开分类，各最多一个。`dual_test.c` 让真实解析器读取脱敏窗口与帧环，验证 HUD 开/关、6/7/8 层、二次检查、过期和 12 种变异。`hud_test.c` 保留原 R1 负例。不是所有面板都能通过，模拟层数也不是许可条件。 |
| 进入策略 | `session_begin` 不等于写频。健康、身份、驱动和控制条件通过时记录 `control_ready`。`session_test.cpp` 和 `dynamic_session.inc` 复核主簇变化、退出与外部争用。 |
| 真实效果 | `cpu_applied` 是实际频限变更事件。当前 `effective=true` 还需要同代有效进程、活跃快照、非零差异、账本与真实节点身份/值核对。`tracking11_test.cpp` 用内存提交后端和模拟节点做契约检查，不是手机采样；`runtime_test.cpp` 核对历史、时效与归属。 |
| 短时反馈 | `fast11.hpp` 基于实际呈现间隔计算单帧和五帧超预算。`dynamic_session.inc` 场景 22 检查只撤回已持有限制。一次轮询合并响应，不承诺按每帧到达时间实时执行。 |
| 调度冲突 | `coordination.hpp` 读取短期内可信的 Soc 和 powerd 控制状态，明确争用就让位。读不到状态不证明无其他写入者，节点账本仍是最后的保护。 |
| 进程交接 | `worker11_test.cpp` 在私有目录创建子进程和锁，替换映像后验证错误代次、有账本、无账本及退出后陈旧记录。使用 pidfd 发送 SIGTERM，不以纯进程名、SIGKILL 或系统重启强制交接。 |

以上测试已接入 `CMakeLists.txt`；本轮验证使用阿里云 NDK 编译与 ARM64 QEMU 内的独立测试入口，不是本地 CTest。`tests/ui/mock.cjs` 检查工作进程不一致、字段格式、新旧协议和失效状态。机器与测试边界见 `RESULTS.md`。

## 源码版复编

在 Windows 服务器源码根目录，用 NDK r27c、JDK 17、SDK 36、Build Tools 35.0.0。输出目录必须尚不存在。示例：

```powershell
./tools/rebuild-ndk.ps1 -Sdk C:/Android/sdk -Jdk C:/jdk17 -Output C:/build/p11-check
```

不加 `-Package` 只编译。当前保留 P10 模块描述；正式打包工具拒绝版本错配。`P11-VERIFY.sh` 是只读诊断，用于正式安装后核对活动服务，不会自动切换服务。

设计参考：[fas-rs 4.9.2](https://github.com/shadow3aaa/fas-rs/tree/0a98c9579cc4f0404f58abca88f2c2ac33b122d2)、[公开 MI_PERFMGR](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/8a58b40360496c110c198d4f8b51a50edb3a3ccf/drivers/mihw/perfmgr)。未移植上游程序或厂商内核接口。
