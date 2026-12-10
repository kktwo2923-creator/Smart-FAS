# CPU Energy Model 只读诊断

`model.hpp` 按 Linux v6.12 `kernel/power/energy_model.c` 解释 `/sys/kernel/debug/energy_model/cpuN/{flags,cpus,ps:<kHz>/{frequency,performance,power}}`。这是 debugfs 检视路径，不承诺其它内核布局；不挂载、不写、不改权限。

只匹配唯一 CPU 域，`cpus` 必须严格等于 policy 的 `related_cpus`，频率集合须完整等于普通 OPP（不猜、不混 boost）。确认微瓦 bit、非人工 bit、文件和状态合法且容量非递减后才允许 `model_reference`。频率/目录名互相校验；功率可非单调，择容量/模型功率最大的档，平局低频。电源项是**模型中一个 CPU**的数，不是其任意负载的测量；不跨簇比较，不用于实际选档。布局、单位、掩码、数据不明确都不给数。

Debugfs 文件分别读取并非运行时模型快照，结果仅供查看；代码不使用 `cost` 当实际焦耳，不通过 trace 频点反推耗电。参见 `refs/EFFICIENCY.md` 和 `tests/em_test.cpp`。
