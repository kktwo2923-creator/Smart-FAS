# FAS-RS 前台识别对照

## fas-rs 原版（核对固定 Git 提交）

官方 v4.9.1 [发布](https://github.com/shadow3aaa/fas-rs/releases/tag/v4.9.1)，对应 [commit `eb883c534e92107f536ae8ebc343c99243f5ee4d`](https://github.com/shadow3aaa/fas-rs/tree/eb883c534e92107f536ae8ebc343c99243f5ee4d)。源码经 Git blob hash 全项核对，而不是用 README 猜：

1. [topapp.rs](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/topapp.rs#L22-L117)：`window` 服务的 `visible-apps` dump → **首个** `mFocusedApp=` 得到包名 → 在该包的 `Window #` 块读 `mSession` 进程 PID；Android 15 旧格式才退回 `WINDOW MANAGER SESSIONS`。不是用 `mObscuringWindow` 或顶层所有非零浮窗判断包是否游戏。
2. [topapp.rs 的缓存](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/topapp.rs#L120-L167) 超过 1 秒才更新；[pid_utils.rs](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/pid_utils.rs#L22-L27) 读 `/proc/PID/cmdline` 并去 `:进程后缀`；[looper::update_analyzer](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L181-L188) 用规范化包名对配置做精确匹配，才附着该 PID。
3. [游戏配置](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/module/games.toml#L1-L17) 默认没有 LOLM；启用 `scene_game_list=true` 时可从 Scene 的 `games.xml` 导入 `is_game=true` 项，[read.rs](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/config/read.rs#L77-L92)。本模块已有用户自选精确 `com.tencent.lolm` 白名单，不需依赖 Scene 数据库。
4. [looper](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L123-L155) 禁止 `freeform` 和 `FlexibleTaskCaptionView`/`FlexibleTaskIndicatorView`；普通 Scene/ColorOS 帧率浮窗不是这个检测条件。其帧事件源 `frame-analyzer` 0.3.4 对 `libgui.so` 的 `Surface::queueBuffer` **入口**挂 uprobe，拿的是送帧间隔，不是屏幕 actual present，[源码](https://github.com/shadow3aaa/frame-analyzer-ebpf/blob/d10f1fa6c1d2cc646cf5dbabf38d156e762f49d4/frame-analyzer/src/uprobe.rs#L39-L58)。
5. 识别后帧 buffer 有 1 秒可用门槛、Working 又等 3 秒，[buffer](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/buffer/mod.rs#L88-L97)、[looper](https://github.com/shadow3aaa/fas-rs/blob/eb883c534e92107f536ae8ebc343c99243f5ee4d/src/framework/scheduler/looper/mod.rs#L235-L325)。切前台 PID 立即 detach/清档。

主分支 `09ba876fcdf378004305f30243e979c7cea346dc` 已有多显示收集所有 `mFocusedApp` 的改动，[diff 所在源码](https://github.com/shadow3aaa/fas-rs/blob/09ba876fcdf378004305f30243e979c7cea346dc/src/framework/scheduler/topapp.rs#L43-L70)，但尚不是 v4.9.1 发布件行为。

## Smart FAS 的区别

只将窗口会话 PID 用于独立身份提示。游戏帧时间仍按 SurfaceFlinger 的连续实际呈现记录计算，CPU 频限生效须经过独立的前台、热状态和节点回读验证。
