# SFAS 原生只读探针

C11，公开头 `sfas_probe.h` 可由 C++ 使用。生产只编译 `sfas_probe.c`，或 `add_subdirectory(native/probe)` 后 `target_link_libraries(目标 PRIVATE sfas_probe)`；无 libbpf、libelf、BTF、clang BPF backend、C++ runtime 或后台线程依赖。`test_probe.c` 仅作独立测试，不要 glob 进生产目标。

```sh
# 从 native/probe 运行；仅测试 /tmp fixture，不需 root，不读取实机跟踪点
cmake -S . -B /tmp/sfas-probe -DSFAS_PROBE_TESTS=ON
cmake --build /tmp/sfas-probe && ctest --test-dir /tmp/sfas-probe --output-on-failure
# 使用宿主已安装的现代 Android NDK，主控负责最终链接/打包
cmake -S . -B /tmp/sfas-probe-android -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26
cmake --build /tmp/sfas-probe-android --target sfas_probe
```

- `sfas_topology_read(NULL,&t,&e)` 读 `/sys/devices/system/cpu`；传 fixture 根可测试。`policyN` 是 cpufreq 控制域，不是物理簇。`related_cpus` 为域成员（可含离线核），`affected_cpus` 为当前受影响集合。可列出空集合；字段失败由自己的 `status` 表示。OPP 仅含驱动公开的 `scaling_available_frequencies`（boost 表单列），不兜底插值，也不把历史驻留表视为可设 OPP。`min_khz/max_khz` 是发现当时两个 sysfs 限值的分别读取，不是出厂值或跨文件原子快照；硬件上下限另外存。热插拔/策略变化后重新发现，控制器写入前应自行另存/核验所需基线。
- `cpus` 只列真正的 `cpuN` 目录，`cluster_id`、`physical_package_id`、`cpu_capacity` 各自读取，缺失、无权、非法不会推成 0 或 big/mid/little。应先看 `.status`；若需跨 package 区分簇，使用两个已知 id 的组合或显示未知。`sfas_topology_free(t)` 释放全部列表。本实现未导出簇的人工分组或预估容量。
- `sfas_freq_open(&m,&e)` 在标准 tracefs 或 debugfs 下读 `events/power/cpu_frequency/{format,id}`。仅接受 `state` 与 `cpu_id` 两个对齐、无符号、4 字节标量（允许字段顺序/偏移变化）。生成标准 eBPF `TRACEPOINT` 指令，`perf_event_open` + `PERF_EVENT_IOC_SET_BPF` + ENABLE 附着，监测的是系统级驱动事件，不需定位/访问游戏进程。只有自己的 perf FD 被启用，关闭即解绑；不 pin map，不挂载文件系统，不设置全局 tracing/权限/限频/SELinux。当前不挂可选 `cpu_frequency_limits`。
- CPU 来自事件的 `cpu_id`，**不是回调执行所在 CPU**。一个 perf FD 锚定在线 CPU；标准 Linux 将静态跟踪点 BPF 挂到 trace event 的全局程序数组（见 Linux `include/trace/perf.h`、`kernel/trace/bpf_trace.c`；libbpf `perf_event_open_tracepoint` 同样只打开一个 FD）。不要按 CPU 重复附着程序。BPF 按 `(上报目标 CPU, 发射 CPU)` 原子替换独立哈希记录；`sfas_freq_read(m,cpu,&x,&e)` 将各发射 CPU 的累计通知数求和，取最近 `bpf_ktime_get_ns()` 时间戳及其频率。等时间戳的先后不可区分；并发事件下，不同条目的读取不是全机原子快照。读取不清零，连续相同 kHz 也计数。map 更新损失会使后续读返回 `IO`，而非伪装完整。`sfas_freq_close(m)` 释放所有 FD；同一 handle 由调用方串行使用。
- `cpu_frequency` 是**驱动上报，不是实时硬件时钟计**。没有事件可能是未变频、驱动不发、只为某个 policy 代表 CPU 上报等；不得将代表 CPU 的事件冒充同域每个 CPU 的实测值。内核跳过的递归 trace BPF 事件无法由本程序统计。时间是纳秒 `CLOCK_MONOTONIC` 域，不含 suspend，不可直接与 BOOTTIME 或墙钟相减。
- `OK`=成功；成功挂上后仍可能 `NO_EVENT`=此 possible CPU 尚无记录。`DENIED`=API/sysfs 返回 EPERM/EACCES，`UNSUPPORTED`=已可见 events 树上缺目标事件、格式不兼容或内核拒绝本功能；`UNAVAILABLE`=路径/在线 CPU 不可见等，不能推断内核是否编入。`BAD_DATA`/`BAD_ARG`/`LIMIT`/`IO` 分别对应畸形内容、调用错误、上界与系统/资源错误；诊断见 `sfas_probe_error.detail/sys_errno`。概览成功不等于每字段成功。内核诊断和权限取决于 SKU/SELinux/perf_event_paranoid/BPF 状态；本组件不提升特权或绕过策略。不允许执行 perf/BPF syscall 的 Android 沙箱（可能有 SECCOMP_RET_TRAP/SIGSYS）不应直接调用 `sfas_freq_open`；应由具备合规系统授权且允许系统调用的 native 服务宿主调用。只发现拓扑无需 BPF。常见未挂载 tracefs 不会返回 `NO_EVENT`。
- 文本 <128 KiB，单列表最多 16384 输入项；eBPF 目标为手机、最大 128 个 possible CPU，超出明确报 `LIMIT`；不依赖 CPU 编号连续。在线 CPU 热插拔造成 open 失败时可重试。驱动不公开离散表、CPU topology 文件或 tracepoint 时不猜测。Linux/Android UAPI 头需含 tracepoint BPF/perf 标准定义。

Fixture 包括稀疏/乱序 policy、空/缺失字段、越界/畸形数据、非默认 tracepoint 偏移和错误格式，以及**执行实际生成指令**的受限用户态解释器（远端 CPU 上报、重复值计数、最新时间戳、map 更新失败）。这些不是实机内核 verifier/挂载测试。此交付只做本地编译及 fixture，不操作生产设备、不宣称已在目标手机成功附着。
