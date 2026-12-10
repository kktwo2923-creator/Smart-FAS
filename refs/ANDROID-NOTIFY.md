# Smart FAS：Android 原生短提示

**设计背景：查看运行状态与发送屏上提示是两个可独立失败的功能。** 静默通知不会覆盖画面，但不满足本版的屏上提醒需求。P4 使用系统文本 Toast，取得首笔自持差异频限的有效回读后才尝试。短时间冻结调频决策和帧窗，防止提示窗口污染原门控。下文的静默通知方案用于比较，不是本版后备行为；接口或权限不符时只显示日志。

## Android 17 与兼容路径

- **文本 Toast 仍是窗口。** `Toast.makeText(context, "FAS 已生效", Toast.LENGTH_SHORT).show()` 在 Android 11 且 `targetSdk >= 30` 起通常走 `INotificationManager.enqueueTextToast` → `TextToastRecord` → SystemUI `ToastUI` → `ToastPresenter` → `WindowManager.addView`。Android 11 与 17 的内部 Binder 签名已有差异；旧版/旧 target 可能走 app 自绘 Toast，不能当作无窗口回退。Android 12+ 且 target 31+ 的标准文本 Toast 最多两行，正常安装包显示应用图标。`LENGTH_SHORT` 是系统队列/可访问性策略，不保证精确时长或已显示。[Toast 17][toast] · [Toast 11][toast11] · [ToastUI][ui] · [ToastPresenter][presenter] · [官方指南][guide]
- **身份有明文支持，但不等于可移植 app_process。** Android 17 `NotificationManagerService` 对 Toast 先查包与 Binder UID，再决定系统/背景策略；`UID 0 + "root"` 是源码明文接受的身份，不要求伪造包；真实 `UID 2000` 只以自己的已登记 `com.android.shell` 身份通过同包检查。`app_process` 启动 ART，不给任意 DEX 注册应用身份或提供自己的应用 `Context`；`Toast.show()` 用的是 `Context.getOpPackageName()`，也要有 Looper。独立 root Java 通过内部接口在 AOSP 有身份路径，但接口、SELinux、ROM 行为与用户/显示、队列等不能用 `--help` 验证，且就算显示成功仍干扰 gate。APP 自有包也不能免除后台限流、可见用户、通知被关等条件。[NMS Toast][nms-toast] · [身份检查][nms-id] · [app_process][app-process]
- **`cmd notification post [--title TITLE] [--user USER] TAG TEXT` 是 ROM 上可探测的 shell 接口，不是 Toast。** AOSP `NotificationShellCmd` 正式允许 UID 0/2000，服务自己将 root 映射为 `root`、shell 从 PackageManager 取本 UID 的包。创建/复用 `shell_cmd`（创建时固定 `IMPORTANCE_DEFAULT`，非静默承诺），用固定 ID `2020` 和给定 tag 投递。Android 11/14/16 亦有 `post`，参数不完全相同；核对本机帮助。Android 17 无频道重要性、静默、TTL 或独立 cancel 选项；`post` 不因调用进程退出而消失。服务捕获异常后可仍返回 `0`，也可能异步拒发，不能用退出码/`posting` 证明展示。[Shell 命令][shell] · [投递实现][post]

## 门控与交付条件

- `dumpsys window visible` 从上到下取所有可见窗口。`sfas_frames.c:89–129, 239–274` 只允许游戏上面有已证实 0×0 的特定 `ACCESSIBILITY_OVERLAY`。标准 `TYPE_TOAST` 非零、层级在游戏上方；`NOT_FOCUSABLE`、`NOT_TOUCHABLE` 和 trusted overlay 只说明输入，不豁免门控。采到即 `foreground_unproven`，不是暂停写入后续跑：`native/app/main.cpp:91–122` 会退出会话、恢复限制并冷却。Heads-up 或展开通知面板也可能增加/显示非零 SystemUI 窗或改变焦点，不能保证通过。仅增加后台通知记录、不让上方窗口可见/变化，才不会因通知本身触发此 gate；全屏隐藏栏时就不会有即时屏上文字。[WMS 可见窗][wms] · [窗口排序][wm-layer]
- 可选 APK 只用自有包名与图标，API 26+ 用自己的专用 `NotificationChannel`（`IMPORTANCE_MIN`；不作为前台服务通知），`Notification.Builder(context, channelId).setSmallIcon(...).setContentText("FAS 已生效").setTimeoutAfter(5_000)`，`NotificationManager.notify(tag, id, ...)` 用固定 tag/id；无声音/振动、无全屏 intent、无 bubbles、无 Activity/悬浮窗。系统或用户可更改频道、屏蔽和延迟投递；检测频道被关闭/提高到默认或更高时不发送，不替用户改配置。Android 13+ 由用户事先在 APK 设置页授予 `POST_NOTIFICATIONS`；游戏中不弹权限提示。只在已确认的 control 生效边沿发一次，不从 `observe`、单次写入或试探读回推断，不阻塞调频；若未实现可信的 daemon→自有 APK 事件桥接或通知不可用，则只保留 WebUI 状态。[NotificationManager][nm] · [TTL][ttl] · [系统过期处理][ttl-helper] · [通知权限][permission]
- **本次仅只读验证**：OnePlus PLK110 Android 17/API 37/REL，`CP2A.260605.016`，与 AOSP `android-17.0.0_r1` 构建号对应；OEM 框架不等于 AOSP。`android-shizuku-cli` 报 UID 0、`u:r:ksu:s0`、SELinux Enforcing、当前用户 0；`cmd notification help`、`cmd notification post --help` 成功且无 TTL/cancel；`cmd statusbar help` 无通用文本 Toast。`com.android.shell` 是 UID 2000，系统包权限转储显示已授 `POST_NOTIFICATIONS`；这不是对 Shell UID 真投递的测试。未发通知或 Toast、未启动 App、未改手机。主机跑现有 frames tests，再用合成窗口增加 `TYPE_TOAST`/`NotificationShade` 对照；合成 fixtures 不代表 OnePlus 上通知已验证。[构建号][build]
- **后续实机验收（需另行授权，未执行）**：先保持同一白名单全屏游戏场景，在 observe/已有只读 `smartfas watch PKG SECONDS` 取得连续 `ok` 基线；若基线原本不通，该轮不能裁定。单发一条可选 APK 的静默 TTL 通知，按时间戳同时对照 `dumpsys window displays`、`dumpsys window visible`、通知记录出现/过期、可见横幅/声音、`watch` 或已有控制会话 status；检测同焦点、无新增非零上层窗、无 `foreground_unproven`/非预期释放。通知栏只在独立验收步骤下拉查看（下拉本身能中断 gate）；多次复测并覆盖目标 OEM、普通/沉浸栏、允许或拒绝权限、频道设置，先做帧基线、再验 gate，不能把轮询未捕获当成绝对证明。

[build]: https://source.android.com/docs/setup/reference/build-numbers
[guide]: https://developer.android.com/guide/topics/ui/notifiers/toasts
[permission]: https://developer.android.com/develop/ui/views/notifications/notification-permission
[toast]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/core/java/android/widget/Toast.java#195
[toast11]: https://android.googlesource.com/platform/frameworks/base/+/refs/tags/android-11.0.0_r1/core/java/android/widget/Toast.java#181
[ui]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/packages/SystemUI/src/com/android/systemui/toast/ToastUI.java#115
[presenter]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/core/java/android/widget/ToastPresenter.java#143
[nms-toast]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/notification/NotificationManagerService.java#4352
[nms-id]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/notification/NotificationManagerService.java#13146
[app-process]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/cmds/app_process/app_main.cpp#79
[shell]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/notification/NotificationShellCmd.java#118
[post]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/notification/NotificationShellCmd.java#668
[wms]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/wm/WindowManagerService.java#7457
[wm-layer]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/policy/WindowManagerPolicy.java#529
[nm]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/core/java/android/app/NotificationManager.java#711
[ttl]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/core/java/android/app/Notification.java#5401
[ttl-helper]: https://android.googlesource.com/platform/frameworks/base/+/94b4c163b7dfe5ce3607f7bb8456f9573f7de57d/services/core/java/com/android/server/notification/TimeToLiveHelper.java#100
