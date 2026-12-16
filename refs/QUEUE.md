# P9：游戏提交尝试计数（可选）

只观察 Android arm64 系统 `/system/lib64/libgui.so` 的 ANativeWindow 提交入口 `android::Surface::hook_queueBuffer(ANativeWindow*, ANativeWindowBuffer*, int)`。只精确匹配 `_ZN7android7Surface16hook_queueBufferEP13ANativeWindowP19ANativeWindowBufferi`；不会再挂 `queueBuffer` 各重载、Internal、Impl、批量或旧入口。厂商改名、隐藏、内联或绕过该入口可能导致缺失；不猜符号或硬编码地址。通过 ELF64 小端 AArch64 ET_DYN 动态符号表及可执行 PT_LOAD 将符号虚拟地址换算为文件偏移。只读打开固定系统文件、检查属主与模式，用已解析的同一 fd 路径创建事件，不加载该库。

**一次命中只代表一次入口调用**，含失败尝试、游戏 UI 和同进程其他 Surface。不读取函数参数、返回值、栈、目标内存、图像或图层；不能识别主画面、实际呈现、GPU 完成、卡顿责任或真实游戏 FPS。按 CPU 的差分只是提交线程当时运行位置的辅助证据，不代表主要算力开销。零命中也可能是路径不适用、内核漏报或进程暂时未提交，不能按慢帧处理。

## 调用和撤销

- 调用方先独立确认当前唯一前台白名单游戏、包名、UID、进程组长 PID 和 `/proc/PID/stat` 第 22 字段 `start_ticks`，再传给 `sfas_queue_open`。需使用与内核 TGID 一致的 Android PID 命名空间。单所有者、串行调用；前台失效、切换、代次变化或退出立即 `sfas_queue_close`，不要向子进程转交 fd。该接口无权自行确认包名或前台，也不能识别传入之前已发生的同 tick 同 PID 碰撞或同代 exec。
- 强制 `pidfd_open`；在创建、绑定、启用前后核对 start_ticks 和 pidfd 存活。只开一个 `perf_event_open(pid, cpu=-1)` uprobe，关闭继承，不做系统范围附着；BPF 首先比较当前 TGID，非目标直接退出。仅维护一个按 possible CPU 分配的私有数组项。只用公开接口，不改 sysctl、tracefs、资源限制或权限，无固定驻留对象。设备不支持就跳过本功能。
- `open` 成功 `0`，失败 `*out=NULL`。`read` 成功 `0`，给出自本次附着以来的累计 `count`、最近一次 `last_ns`（`CLOCK_MONOTONIC` 纳秒，不含休眠）和 `by_cpu[0..127]`。尚无事件时全部为零。最多四次读取取连续相同的两份快照，降低并发撕裂风险，不承诺跨 CPU 原子快照；读取前查 pidfd，返回前再次验证代次。只对同一句柄差分，首次读建基线。读取失败时清空样本；运行期错误立即撤销并锁存错误，调用方仍须 `close` 释放句柄。`close(NULL)` 安全。
- `sfas_queue_status(rc)` 仅返回固定字符串：`attached`、`denied`、`unsupported`（含缺 pidfd 系统调用、错误 ELF、非连续或超 128 个 possible CPU）、`identity_lost`、`missing_symbol`、`unavailable`、`invalid`、`read_error`。任何失败均不扩展附着范围；上层应继续原有观测并避免热循环重试，不复用失效样本。

## 真机自有窗口验证（不进入安装包）

`tests/queue_self.c` 仅操作 getpid()，检查同一进程的附着、空读及关闭；`tests/queue_offscreen.c` 在自己的 AImageReader 中生成 32×32 离屏缓冲区，预热完成后主线程和工作线程各执行 24 次 ANativeWindow 提交，核对两段计数和关闭前后的描述符数量。后者需 Android ARM64 平台的 libnativewindow、libmediandk 与 bionic 导出，不能当作普通 Linux 桌面测试或跨版本兼容承诺。二者均与 `native/probe/sfas_queue.c` 链接，不接收目标 PID。`local_evidence.cpp` 和 `queue_symbol.c` 是不附着的本进程驻留及库入口自检。所有测试结果的适用范围见 [RESULTS](../RESULTS.md)。

## 离线测试

`tests/queue_test.c` 直接包含 `../native/probe/sfas_queue.c`，单独编译，不重复链接实现。`cc -std=c11 -UNDEBUG -Wall -Wextra -Wpedantic tests/queue_test.c -o queue_test && ./queue_test`。测试使用合成 ELF、模拟进程/文件、pidfd、perf、ioctl 和 BPF，不调用真实探针系统调用；覆盖符号与段边界、指令过滤、代次竞争、权限拒绝、计数快照和 fd 清理。离线通过不能证明设备内核允许或该游戏经过此入口。
