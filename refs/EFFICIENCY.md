# 能效比：将 CPU 模型、供电轨和实际游戏帧分开

**落地：先满足用户的平均 FPS 与 1% Low，再在同组候选中比较电池能量/实呈帧。** 模型可说明某个 CPU 域可能的能效甜点，不能把它当一局游戏的实际表现。下述阈值是 Smart FAS 预览实现，不是 Linux、Android 或 FEAS 的默认值。

| 一手材料 | 原始约定 | 在 Smart FAS 的用法 |
|---|---|---|
| [Linux v6.12 Energy Model 文档](https://docs.kernel.org/6.12/power/energy-model.html)；[对应头文件](https://github.com/torvalds/linux/blob/v6.12/include/linux/energy_model.h#L14-L94) | 一个性能域各档有 kHz、CPU capacity、单 CPU 或设备模型功率，以及用于估算的 cost。功率可以是 µW，也可以是抽象尺度。没有单位或人工表不能换算为物理焦耳。 | `probe` 只读展示同域、相同 CPU 掩码及完整 OPP 表、明确 µW 且非人工的 `capacity / model_power` 参考点；不同簇不拼榜，没有档位和量纲就不猜。它不进入控制。 |
| [Linux v6.12 EM debugfs](https://github.com/torvalds/linux/blob/v6.12/kernel/power/energy_model.c#L45-L155)、[v6.12 实际 cost 计算](https://github.com/torvalds/linux/blob/v6.12/kernel/power/energy_model.c#L241-L274)、[EAS](https://docs.kernel.org/6.12/scheduler/sched-energy.html) | v6.12 `/sys/kernel/debug/energy_model/` 的域提供 `cpus`、`flags`、`ps:<kHz>/{frequency,power,performance}`；不是稳定用户 ABI。v6.12 普通 cost 是 `10 * power / performance` 的缩放整数，人工表可提供 callback；不要把 `cost` 字段当瓦数或机械套旧版本公式。EAS 用任务利用率、CPU 容量与模型估计改变任务放置的代价，并非帧渲染测量。 | 不使用 cpufreq `time_in_state` 或 eBPF 出现过的频率冒充焦耳；无活跃核、利用率、任务及设备能量归因时，更不能累加各簇峰值模型功率当整机。 |
| [Linux v6.12 power_supply class](https://docs.kernel.org/6.12/power/power_supply_class.html#units) | 电压/电流/电量标准分别 µV、µA、µAh，温度 0.1°C，转换由驱动负责；这里的电池端能量和电荷不是同一个量。 | 优先标准 `power_now`（µW），次算电压×电流；厂商低量级电流只在电量计交叉校准后可用。对与呈现同窗的功率做时间积分，此为设备电池估计，含 CPU/GPU/屏幕/其他负载。 |
| [AOSP PowerStats HAL](https://android.googlesource.com/platform/hardware/interfaces/+/1c396ab8fcb74752f8b433c9051929d7e679b859/power/stats/aidl/android/hardware/power/stats/IPowerStats.aidl)、[EnergyMeasurement](https://android.googlesource.com/platform/hardware/interfaces/+/1c396ab8fcb74752f8b433c9051929d7e679b859/power/stats/aidl/android/hardware/power/stats/EnergyMeasurement.aidl)、[Perfetto Power data sources](https://perfetto.dev/docs/data-sources/battery-counters) | Android 可在支持的设备读到按电源轨／通道累计的 µW·s（1 µJ），不是任意两条轨都能相加。`EnergyMeasurement` 按 `CLOCK_BOOTTIME` 记录 ms，有累计区间和可缺通道；与呈现单调时钟不能未经换算直接相减。 | 当将来有可复核的轨与时钟覆盖可用于归因；本包未接 HAL 或开启 Perfetto，更不把单轨当整机。 |

**本项目的量：**`mJ = ∫ mW × 秒`，`mJ/帧 = ΣmJ / ΣN`，`帧/J = 1000 × ΣN / ΣmJ`。N 个连续呈现间隔以先前锚为起点，闭合 N 个新呈现，不多算锚帧。不是对两个窗口的 FPS/W 取平均。功耗选更低 `ΣmJ / Σ秒`，能效更看每帧做了多少工作；若游戏锁定同一帧率，两个排序通常会趋同。

比较先锁定同一游戏、呈现层、刷新周期与会话；由用户复现相同画质、镜头、负载、网络和场景，产品不从帧率反推出游戏内容相同。电池放电、亮度、温区、热状态、量纲和供电方式对账。组变更、少窗、电量无效或噪声内只保留能证实的结论，不能宣传跨游戏、跨机型甚至绝对最优。以电源仪或经验证的轨做定量验收属于后续。
