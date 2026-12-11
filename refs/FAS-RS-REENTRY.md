# fas-rs v4.9.1：前台退出与重进

参考作者 [v4.9.1](https://github.com/shadow3aaa/fas-rs/releases/tag/v4.9.1)，Git 标签解引用到 `eb883c534e92107f536ae8ebc343c99243f5ee4d`。

- [`retain_topapp()`](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L235-L257)：活跃 PID 不再属于前台集合时，解除该 PID 的采样并删除旧缓冲；没有缓冲就回到禁用状态。
- [`disable_fas()` / `enable_fas()`](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L259-L294)：工作态退出会回到默认控制；新进入先走 Waiting，不沿用上一局的控制状态。
- [`buffer_update()`](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L296-L325) 拒绝没有前台 PID 资格或零间隔的事件，首次合格事件建立新缓冲。其[前台读取有缓存](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/topapp.rs#L120-L166)，不是硬实时进程切换通知。

Smart FAS 只采用「退出即丢旧帧、新进入重新预热」的会话设计。P7 在原有账本恢复成功后仍给同一包名统一退避 6 秒；P8 只对本次有效窗口快照确认切到另一应用的退出取消这段等待。没有正证据、系统读失败、锁屏或遮挡不是正常切出。一个已失效的呈现层只允许在账本恢复成功后补一次有硬超时的窗口诊断，不推迟频限归还，不以读取失败推断切换。退出判定不输出另一应用的包名，不当作游戏进程身份或控制许可。

不会复用旧帧或旧频点、缩短正式基线或改变触发阈值。帧源仍为同层 `actualPresent`，没有移植上游 `queueBuffer` 探针、控制器、频表、清理器或前台缓存策略。
