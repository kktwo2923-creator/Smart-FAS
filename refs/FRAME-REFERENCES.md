# 帧反馈合同：哪些可用于 Smart FAS 外环

**结论：用呈现间隔评价体验，用同场景对照评价调频是否有益；不要用呈现间隔冒充游戏工作耗时，更不要因一次尾帧直接提频。** 以下区分上游事实、现有指标和建议；均为源码/文档核验，没有操作手机或验证实机收益。

| 一手实现 | 原始合同 | 外环可借鉴什么 |
|---|---|---|
| **fas-rs v4.9.1**（作者的[发布][rel]，不是泛称“FAS v4”） | `Looper::recv_message` 收 `(pid, frametime)`；锁定的 `frame-analyzer 0.3.4` 在指定 PID 的 `Surface::queueBuffer` **入口**采样。`AnalyzeTarget::update` 按事件键差分时间，优先样本最多、并列时累计间隔最短的一路；不是显示 fence，更非逐帧 CPU 用时。[锁文件][lock]、[入口][probe]、[选择][select] | 借鉴按帧更新的思路，不移植附着、选最快队列或 100 ms 接收超时后以 `additional_frametime` 运行策略的做法。外部轮询没新数据不是游戏交了一张慢帧。[事件循环][loop] |
| **fas-rs 短长窗及“死区”** | `push_frametime` 容量为 `5×已选目标FPS`（未知按 144）；`calculate_current_fps` 长窗用全缓冲，短窗取匹配档位个间隔（未匹配用全缓冲），都是平均间隔取倒数，不是固定 1/5 秒定时器或 1% low。`calculate_control` 至少要 60 个间隔；P 项用最新间隔（或与等待时间取大），不是短均 FPS 作 P 项；长均 `< 热修正目标−2 FPS` 是 `is_janked` 分支，不是截止期计数。`margin_fps=目标/60×base` 可逐档覆盖；随包默认 base 为省电/均衡/性能/极速 `3/1/0.3/0`，是**下移控制目标**，不是对称死区。利用率偏移每秒检查，`0.55<util<0.65` 不更新偏移；这不是停止全部调频。[缓冲][buf]、[计算/档位切换清历史][calc]、[控制][ctl]、[随包配置][cfg] | `target_fps()` 的 `current≤候选+3 FPS` 是从已配置列表选档，不是达标线；低于 `max(首档−10,10)` 可返回无目标，换目标清缓冲。可借鉴换段重置；不移植动态降目标或 `−2 FPS` 判法。[匹配与清窗][calc]、[控制][ctl] |
| **Android ADPF** | Java `createHintSession(tids,targetNs)` 绑定自己工作负载的一组相关长寿命线程；`updateTargetWorkDuration` 更新每周期工作目标，`reportActualWorkDuration` 由调用者每周期报告上一周期实际完成工作的时长，系统**尝试**调整调度。Java 起于 API 31，NDK 基础接口 API 33，API 35 可报告工作开始时间、总/CPU/GPU 时长。`getPreferredUpdateRateNanos` 是设备偏好，不是显示周期。[Java API][api]、[Java 源码][java]、[NDK 头][ndk]、[分项时长][work] | 独立守护没有游戏的工作边界，不能用自己的线程或相邻 present 代报游戏。公开契约要求本进程线程组；Android 15 服务也按 caller UID/TGID 并识别归属的 isolated processes，非任意第三方 TID。会话是提示，不是固定 OPP/锁频或 FPS 保证。[会话文档][ses]、[服务端][svc] |
| **Android Frame Pacing / Swappy** | 游戏渲染循环整合 Choreographer、presentation timestamps 与 sync fences，控制何时 swap/present，避免队列塞满。此提交 `FrameDurations::hasEnoughSamples` 要时间跨度 **>2 s**；miss 来自库内 `mCurrentFrame > mTargetFrame`，百分比四舍五入；`updateSwapInterval` 在 **>10%** 时尝试减慢，**0%** 且更快档可行、留足余裕时才尝试加快。`FRAME_MARGIN=1 ms`，并非 Android 通用丢帧线；改变的是 **swap 间隔/流水线，不是 CPU 频率**。[官方原文][sw]、[常量][sh]、[miss 输入][miss]、[比例][spct]、[决策][sc] | 可以只读借鉴“不对称门槛＋配置改变清窗”；不能从守护调用另一个游戏的 Swappy，也不能把其 miss 百分比换算为本项目 1% low。[SwappyStats 四类直方图][stats] |

### 四个不可互换的时间量

- **刷新周期/目标预算**：`R=1/Hz` 是显示模式，`B=1/F目标` 是目标**呈现间隔**。如 120 Hz 面板上游戏目标 60 FPS，`R≈8.33 ms`、`B≈16.67 ms`，两次刷新一次新画面不是丢帧。`Choreographer.FrameTimeline.getDeadlineNanos()` 是该帧须准备好的绝对时间；`getExpectedPresentationTimeNanos()` 是预计呈现时间；二者皆非实际呈现。应用剩余预算应看所选时间线的 deadline 减当前同一时钟时间，不是恒定 `B`。[Choreographer][chrono]、[Frame Pacing][sw]
- **submit / present / deadline miss**：queueBuffer 入口与 GPU 完成、SF 合成、屏幕呈现是不同事件。AOSP `SurfaceFlinger::dumpStats` 首行是 HWC 周期，按层名输出；`FrameTracker::dumpStats` 三列依次 `desiredPresentTime / actualPresentTime / frameReadyTime`。第 2 列是 SF 记录值，不保证每行都有硬件 fence：有效时用 present fence；当前述 fence 无效且物理显示已连接时，[Layer 源码](https://android.googlesource.com/platform/frameworks/native/+/f7274fca5e36082674740bc6c976f73c4578d009/services/surfaceflinger/Layer.cpp#4103) 还可按 HWC present timestamp 和 vsync 周期估算。只差分同层连续有效第 2 列；它度量该层**有记录的新呈现之间的间隔**，不计屏幕重复扫描，不能反推没提交了几帧、游戏逻辑 FPS、输入延迟或 CPU 责任。Perfetto 的 app actual 结束点是 `max(GPU完成,post)`，还区分 SF 延迟、BufferStuffing（可流畅但高延迟）；该文档对 SurfaceView 明列覆盖限制，不能默认游戏有完整 FrameTimeline。[SF][sf]、[三列及有效性][ft]、[Perfetto][pf]
- **平均与 1% low**：本项目对 `N` 个正的 present 间隔（须 `N+1` 个连续时间戳），平均 FPS=`N/Σdt秒`；`k=ceil(N/100)`，低帧=`k/Σ最慢k个dt秒`。不是 `1/P99(dt)`、最低瞬时 FPS、每秒 FPS 的低分位或“错过截止期百分比”。300 个间隔尾部只有 3 个。例：360 个间隔中 359 个为 1/60 秒、一个为 4/60 秒，平均约 **59.50**，1% low **34.29**；它是真尾部，但不证明提 CPU 有效。正式窗仍须 **N≥300 且 Σdt≥6 秒**，两项用户下限都过。[本项目指标](../native/tuner/sfas_tuner.cpp) `sfas_measure_frames`、[窗口](../native/app/session.hpp) `Session::prepare/step`；与 [SwappyStats][stats] 定义不同。

### 外环建议（工程启发，不是上游默认值或实机优化结论）

1. **P0　区分无效样本与真实但孤立的尾帧。** 缺锚、哨兵零/未决、过期、切活动/层/刷新率、退出白名单 → 结束该段并归还控制，既不造慢帧也不造通过窗；合格连续时间戳中的一次长间隔 → 若窗有效，原样计入 low，记其集中在哪个子窗，原 OPP 独立复测，不删除尾帧或借重复投票升频。短窗只准为严重持续退化提前**释放约束**，不准授予通过或提档。[本项目帧探针](../native/frames/sfas_frames.c) `collect`、[窗分析](../native/tuner/pacing.hpp) `assess/sustainedLoss`、[显示端数据][ft]。
2. **P0　比较线与动作线分开。** 用户目标若是 60，稳定 59.94 就是严格目标未达；既不四舍五入成通过，也不应为追 0.06 FPS 不断加 floor。近线仅在同配置上复测，可报告“接近目标，未证明更高 OPP 有益”；若产品要接受分数帧率，应由用户显式选目标，不能暗改。搜索器默认 `fps_hysteresis=0.15 FPS` 是近线复测带，不是达标容差；冻结的 Preview 1 搜索与保持分别加 `1e-8` 和 `0.001 FPS`；Preview 2 已统一为严格的 `pacing::targetsMet`，另测 59.94 FPS 不抬档、不冒充达标。0.15 FPS 对 30/120 目标分别是 0.5%/0.125%；若需跨档一致，先对基线重复误差标定相对或时间域复测带，不把它加到验收线上。单列 `周期倍数分布／median预算比／尾部集中或跨窗`；固定半速或一倍/两倍显示周期交替仅标“节奏特征”，不是证明游戏主动锁帧。跨场景/VRR/热状态不合并；不要删除真实的 cadence judder。[目标精度的官方例子][rate]、[fas-rs 的目标修正][ctl]、[Swappy 上下行条件][sc]、[本地搜索](../native/tuner/sfas_tuner.cpp) / [保持](../native/app/session.hpp)。
3. **P1　不以“疑似 CPU 瓶颈”代替因果检验。** 只有白名单与证据都有效、且存在持续失守时，才比较相邻合法 OPP，其他维度不动。在可比场景做 A/B/A/B，每段重新洗掉过渡、达正式双门槛；驱动报告只能证明观察到频率响应，不证明游戏关键线程受益。低帧改善须跨重复窗超过预设的测量噪声，同时没有牺牲另一目标；否则撤回/停止，不叠加更高 floor，更不宣称节能。建议展示“改变 OPP 后尾帧改善可复现 / 无法区分原因”，不要展示“GPU 锁帧/CPU 掉帧”推断。[本地成对实验](../native/tuner/sfas_tuner.cpp) `beginTrial/pairedStep`、[驱动事件局限](../native/probe/README.md)、[应用与合成端分工][pf]。
4. **离线验收建议：** 同包同层构造 120Hz/60FPS、同层主动 30FPS、59.94 对目标 60、单长帧、同样数量长帧但分布在多个子窗、上下交替间隔且均帧相同、丢锚/换层与非白名单样本。分别验“严格双目标的结果”“是否只复测而非提频”“是否及时停止”，记录 `N、Σdt、k、目标、刷新周期、身份与连续性、动作理由`。不要用游戏内 ADPF/Swappy 或全局刷新计数替代这批只读证据。此前未做设备实验；OEM `--latency` 无输出、旧数据或不匹配即不可用。[采样](../native/frames/README.md)、[真实层匹配][sf]、[Swappy 统计][stats]、[会话所有权][svc]。

### 固定版本与证据索引

fas-rs 取作者 `v4.9.1` 解引用到 `eb883c534e92107f536ae8ebc343c99243f5ee4d`；不对别名／“后继工程”做推断。锁定依赖 `frame-analyzer-0.3.4.crate` 的 SHA‑256 实测 `ecf8b73c073dc52621b2026b06d712df02eb17de48a1f7aa85273dd4ec464744` 与 [Cargo.lock][lock] 一致；crate 的 `.cargo_vcs_info.json` 指向 `d10f1fa…`，`uprobe.rs` / `analyze_target.rs` 与作者 Git blob 一致。AOSP 以 Android 15 r1 核对；GameSDK 独立仓库以 `044fd03…` 的 Git 树核对，不冒称该 Android 版本必然集成此版；文档取官方原链接。以上只描述这些版本，不承诺 OEM 调度效果或机型覆盖。

[rel]: https://github.com/shadow3aaa/fas-rs/releases/tag/v4.9.1
[lock]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/Cargo.lock#L804-L817
[probe]: https://github.com/shadow3aaa/frame-analyzer-ebpf/blob/d10f1fa6c1d2cc646cf5dbabf38d156e762f49d4/frame-analyzer/src/uprobe.rs#L39-L58
[select]: https://github.com/shadow3aaa/frame-analyzer-ebpf/blob/d10f1fa6c1d2cc646cf5dbabf38d156e762f49d4/frame-analyzer/src/analyze_target.rs#L42-L75
[loop]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L123-L188
[buf]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/buffer/mod.rs#L118-L156
[calc]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/buffer/calculate.rs#L28-L115
[ctl]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/policy/controll.rs#L27-L113
[cfg]: https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/module/games.toml#L18-L32
[api]: https://developer.android.com/reference/android/os/PerformanceHintManager
[ses]: https://developer.android.com/reference/android/os/PerformanceHintManager.Session
[java]: https://android.googlesource.com/platform/frameworks/base/+/4e43ad12e1b211f15152e9c5b16b0fe88e6b93f3/core/java/android/os/PerformanceHintManager.java#54
[ndk]: https://android.googlesource.com/platform/frameworks/native/+/f7274fca5e36082674740bc6c976f73c4578d009/include/android/performance_hint.h#99
[work]: https://android.googlesource.com/platform/frameworks/native/+/f7274fca5e36082674740bc6c976f73c4578d009/include/android/performance_hint.h#229
[svc]: https://android.googlesource.com/platform/frameworks/base/+/4e43ad12e1b211f15152e9c5b16b0fe88e6b93f3/services/core/java/com/android/server/power/hint/HintManagerService.java#753
[chrono]: https://android.googlesource.com/platform/frameworks/base/+/4e43ad12e1b211f15152e9c5b16b0fe88e6b93f3/core/java/android/view/Choreographer.java#1143
[sf]: https://android.googlesource.com/platform/frameworks/native/+/f7274fca5e36082674740bc6c976f73c4578d009/services/surfaceflinger/SurfaceFlinger.cpp#6431
[ft]: https://android.googlesource.com/platform/frameworks/native/+/f7274fca5e36082674740bc6c976f73c4578d009/services/surfaceflinger/FrameTracker.cpp#227
[sw]: https://developer.android.com/games/sdk/frame-pacing
[sh]: https://android.googlesource.com/platform/frameworks/opt/gamesdk/+/044fd03c4a7d3b75aeb6ca2bd7fb6155d2cdb787/games-frame-pacing/common/SwappyCommon.h#273
[miss]: https://android.googlesource.com/platform/frameworks/opt/gamesdk/+/044fd03c4a7d3b75aeb6ca2bd7fb6155d2cdb787/games-frame-pacing/common/SwappyCommon.cpp#332
[spct]: https://android.googlesource.com/platform/frameworks/opt/gamesdk/+/044fd03c4a7d3b75aeb6ca2bd7fb6155d2cdb787/games-frame-pacing/common/SwappyCommon.cpp#506
[sc]: https://android.googlesource.com/platform/frameworks/opt/gamesdk/+/044fd03c4a7d3b75aeb6ca2bd7fb6155d2cdb787/games-frame-pacing/common/SwappyCommon.cpp#627
[stats]: https://android.googlesource.com/platform/frameworks/opt/gamesdk/+/044fd03c4a7d3b75aeb6ca2bd7fb6155d2cdb787/include/swappy/swappy_common.h#136
[rate]: https://developer.android.com/media/optimize/performance/frame-rate
[pf]: https://github.com/google/perfetto/blob/6151b11f184443b1eb726cac51d670213f7780d9/docs/data-sources/frametimeline.md#L3-L52
