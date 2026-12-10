# 小米 FEAS、社区 FAS 与 Smart FAS：名称、证据和可验证边界

**结论。** 在安卓手机游戏稳帧的语境里，如果说的是「小米 FEAS」「FEAS 2.x」，最有根据的解释是小米产品页所称的**智能稳帧技术**。这不是泛指所有按帧调性能的模块：社区项目 `fas-rs` 明确把自己的 FAS 与 `MI FEAS` 对照。小米公开内核一支确实写出 **Frame Energy Aware Scheduling**，没有 `-based`；在该仓和下列产品文案中没有核实到 **Frame-based Energy Aware Scheduling** 作为正式全称。这里是有出处的用法辨析，不是对所有用户用词的统计。[1–4]

## 证据分层

| 来源 | 已读内容和能证明的事 | 不能证明的事 |
|---|---|---|
| **[1] 小米商城：Redmi K50 Pro、Redmi Note 12 Turbo** | K50 Pro 把「智能稳帧」与「FEAS 2.0」并列；Note 12 Turbo 直接写「FEAS 2.2 智能稳帧」「逐帧调校 CPU 能力，实现更低的功耗和散热体验」。这是机型、版本、技术目标的官方对应。 | 没有给出逐帧调校等于每帧必改频的证据；没有公开这些机型的整套阈值、控制律、稳帧/节能实测普适结论。 |
| **[2] 小米商城：Redmi K60 Pro** | 页面写「FEAS 2.2 自研智能稳帧技术」「毫秒间智能判别运行状况，逐帧优化算力功耗」。与 Note 12 Turbo 互证「逐帧」是宣传口径。 | 这是产品介绍，不是源码、功耗测量方法或算法规范。没把「狂暴引擎」整体等同于 FEAS。 |
| **[3] 厂商公开内核：MiCode/Xiaomi_Kernel_OpenSource，`warsaw-w-oss`** | REDMI K90 Ultra、Android W，提交 `8a58b40360496c110c198d4f8b51a50edb3a3ccf`，2026-08-11。`drivers/mihw/Kconfig` 的 `MI_PERFMGR` 项逐字是 **“Frame Energy Aware Scheduling”**，帮助文字是 **“More power saving while meeting performance”**。同一提交的 `perfmgr_policy.c` 还出现 `FEAS_SF`。不是仅凭缩写反推。 | 这是一个明确设备、版本、子系统的**厂商公开实现**，不等于旧款 FEAS 2.0/2.2 或所有 SoC 的量产用户空间、固件和标定。代码存在也不证明某台手机当前启用。 |
| **[4] 第三方模块原作者：shadow3aaa/fas-rs** | 固定快照 `09ba876fcdf378004305f30243e979c7cea346dc`，2026-07-17；README 称「运行在用户态的 `FAS(Frame Aware Scheduling)` 实现」，同段另称 `MI FEAS`。其游戏包名与目标帧率配置是**该项目**的设计。 | 用户态不等于普通 App 可无特权实现其全部功能。作者的类比不能证明它使用小米代码或和厂商性能等价。 |

**从源码能看到多深？** [3] `perfmgr_ioctl.c` 和 `perfmgr_main.c` 接收缓冲区相关事件并分发给策略；`perfmgr_do_policy` 用单调时钟的相邻时间戳差，跳过首帧，结合目标帧率看单帧和短窗口；`perfmgr_set_freq` 限定档位范围，并有条件地调用上限或上下限相关路径。**这里读到的是具体策略，不是“完全闭源”**，也不等于知道应用真实呈现时间或知道整机算法。`marble-s-oss` 的同路径则是一个反例：在 `48952ed36228217531482b39d5bef13e7fd808ec` 下 `drivers/mihw/` 只列两个空的构建文件；这只表示该目录不能为 Note 12 Turbo 量产实现作证，不能推论整机没有该功能。[5]

## 仅用户态、游戏限定的 Smart FAS 验证（独立方案，非小米算法）

1. **校准帧源和目标。** 只分析获授权的前台游戏，用自有测试程序提供的呈现时间戳或用户已有的呈现 trace。包名、游戏内 FPS 上限、场景、热身、画质、刷新率留档；只看到合成器刷新或 CPU 时间就标为代理量，不能当游戏实际帧率。切后台、换场或丢失可信帧源就停止控制建议。
2. **平均和慢帧各设门槛。** 对同一有效窗口的 `N` 个呈现间隔 `dt`，以毫秒计：`avgFPS = 1000*N/sum(dt)`；本项目若定义 `1% low = 1000/平均(最慢 ceil(0.01*N) 个 dt)`，就显式标注，别与 `1000/p99(dt)` 混用。短窗能告警，不能用一两个慢帧冒充可靠的长窗 1% low；两项都达标才称守住体验。拒绝无时间戳的硬凑数与跨场景拼接。[3] 中的是帧事件间隔，和这里的呈现间隔不是同一仪器。
3. **先降 max，再升 min，只做影子决策。** 在回放记录或仿真器中从合法高 `max` 开始，每次一档、留观察窗；平均或尾部失守即回退上一个候选上限。固定可行 `max` 后，只有低帧指标反复不达标、且有 CPU 恢复不及时的独立佐证时才试上调 `min`，始终 `min ≤ max`，加入滞回与冷却。输出候选值和理由，不写任何系统节点。固定 trace 能测状态机，不可能观察未执行调频的反事实 FPS/功耗；不能据此宣布找到了最佳频点。
4. **对照并分离热/GPU因素。** 用同一游戏同一场景的冷热状态、相同画质与帧率上限做多轮重复；可在游戏正常提供的画质/帧率选项间作授权 A/B。报告每轮两项 FPS、样本时长、温度状态；有可信能量计才报能耗/帧，无则写缺测，不用“频率降了”代替省电。GPU 瓶颈、热限或 IO 停顿证据不足时不持续抬 `min`，不关温控。未实际执行测量。

**不宣称复刻：** 指定商用 ROM 的私有帧信号、游戏识别/白名单、逐机芯片频率电压和热标定、用户态与固件协同，以及发布会性能数据。公开模块中的条件分支或某个表值不能外推到其他机型；Smart FAS 的 game-only 门控、平均/1% low 双目标和 `max→min` 顺序均是独立要求，不是小米披露的算法。

## 原始链接与核验范围

- [1] [K50 Pro 产品页](https://www.mi.com/redmik50pro) · [页面自己的静态文案资源](https://cdn.cnbj1.fds.api.mi-img.com/mi.com-assets/shop/pro/js/product/redmik50pro/index.beb0efb5.js)；[Note 12 Turbo 产品页](https://www.mi.com/redmi-note-12-turbo) · [文案资源](https://cdn.cnbj1.fds.api.mi-img.com/mi.com-assets/shop/pro/js/product/redmi-note-12-turbo/index.cfc09e1b.js)。
- [2] [K60 Pro 产品页](https://www.mi.com/redmi-k60-pro) · [文案资源](https://cdn.cnbj1.fds.api.mi-img.com/mi.com-assets/shop/pro/js/product/redmi-k60-pro/index.1eef46f8.js)。网页无明确文案发布日期，不用抓取时间冒充首发日；核对日期为 2026-12-10。短引按页面阅读顺序合并换行和空格。
- [3] [厂商提交与机型说明](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/commit/8a58b40360496c110c198d4f8b51a50edb3a3ccf) · [Kconfig L5–8](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/8a58b40360496c110c198d4f8b51a50edb3a3ccf/drivers/mihw/Kconfig#L5-L8) · [事件入口 L60–70](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/8a58b40360496c110c198d4f8b51a50edb3a3ccf/drivers/mihw/perfmgr/perfmgr_ioctl.c#L60-L70) · [策略输入/窗口 L609–666](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/8a58b40360496c110c198d4f8b51a50edb3a3ccf/drivers/mihw/perfmgr/perfmgr_policy.c#L609-L666) · [频率路径 L537–584](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/8a58b40360496c110c198d4f8b51a50edb3a3ccf/drivers/mihw/perfmgr/perfmgr_policy.c#L537-L584)。
- [4] [fas-rs 作者 README L31–37](https://github.com/shadow3aaa/fas-rs/blob/09ba876fcdf378004305f30243e979c7cea346dc/README.md#L31-L37) · [游戏配置 L63–68](https://github.com/shadow3aaa/fas-rs/blob/09ba876fcdf378004305f30243e979c7cea346dc/README.md#L63-L68)。
- [5] [小米 Note 12 Turbo `marble-s-oss` 的 `drivers/mihw/` 固定树](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/48952ed36228217531482b39d5bef13e7fd808ec/drivers/mihw)。

**专利/论文边界。** 用「小米 / 目标帧率 / 帧渲染 / 调频 / 专利」及 FEAS 拼写查找相关公开申请；本次未核实到可把文献号和上述 FEAS 品牌或量产版本直接对应的专利正文或原作者论文。仅搜索摘要/相似标题不列作证据。即便相关专利写明实现例，它证明的是申请文件披露内容，不是特定 ROM 采用它。只查公开网页和原仓文本，不做二进制逆向、不接私有接口、不搬运源码、不写系统配置。
