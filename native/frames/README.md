# Smart FAS 前台 / 呈现探针

**控制许可只认本拍 `sfas_frames_poll() == SFAS_F_OK`。** 主控退出、停用、切配置时 reset；任何严格模式的非 OK 批次都会清零并归还自持频限。`sfas_frames_guard()` 单独成功不是有帧证据；写 CPU 前仍重验。`inspect()` 可独立验证 `pkg` 及 `control_gate`；`observe()` 的 `SFAS_F_OVERLAY` 可带只读帧批次，绝不能传给控制 Session。观察和控制用不同采样对象，跨观测范围一律重新建锚。没有读取游戏内存、注入、计数器清零或改系统设置。

- `window displays` 要有单一默认显示、已经唤醒、明确未锁屏/无梦境、同一焦点和 Activity。合法 `mObscuringWindow` 若不是目标则拒绝；显式 `null` 必须另有同一顶层全屏策略窗。缺失、重复、矛盾、活动旋转/PiP 都拒绝。白名单精确匹配。
- `window visible` 最终核对同一应用、活动令牌、完整显示 frame。原控制规则不跳过正面积浮层、系统边角、IME、未知窗；仅跳过能严格确认的 0×0 非交互无 DIM/BLUR 辅助窗。另有短提示阶段的严格同窗 SystemUI Toast 校验，只用于暂停控制/统计。完整、类型可识别且不抢焦、不模态的可见覆盖，可以离线或在显式只读观察分支查看游戏本身的呈现；控频仍禁用。通知栏、IME、其他活动、未知或不完整的块不给遮挡观察帧。
- SF 旧式裸 `SurfaceView[包/类](BLAST)#id` 或 `SurfaceView - 包/类#id` 保留严格组件和唯一层匹配；对 `RequestedLayerState{... parentId=...}` 不丢原始名字的前缀，真实父链必须由唯一 BLAST 经游戏容器、VRI（可经 Bounds）、WMS 窗及 Activity 一致。重复、串父、相对 Z 或错误层名拒绝。SF 原名作单个 `exec` 参数，不用 shell 拼接。系统无法提供匹配的层或只有刷新周期头就不出帧。
- 只差分 SF trios 的第 2 列 `actualPresent`，不把提交时间或刷新周期当帧率。0/INT64_MAX 未决、中间断锚、未来、倒序、时钟偏离、层/显示模式变化等不拼接。帧间隔容许 1–250 ms，发布的最近帧最新 250 ms。较高刷新率下轮询间歇 100 ms，其余 200 ms；这不包括 WMS/SF 调用耗时，也不承诺实时抢占。实际场景事实看 `RESULTS.md`。
- `fps` 仅本批新间隔平均；`rolling_fps` / `low1_fps` 使用同一个最多 512 区间滚动窗口，`low1_fps` 至少 100 区间。主控调校仍自己的 >=6 s 和 >=300 真实间隔窗口。SF 时间不是对真实输入响应或画面内容的证明。

C11，可 `make test` 或在工程顶层跑 CTest。真实但脱敏的 PLK110 窗口和 SF 回放 `tests/coloros/` 仅离线，不硬编码进产品逻辑。实际前台快照与真正接管的测试状态分开记录。

## Preview 7: waiting-stage acquisition

`sfas_frames_acquire` is used before an active session. Cold reads do a full
leading window check; overlapping polls can reuse only the frame anchor.
Every admitted batch gets the full post-read window check. A visibility scope
change rejects the transition reply before it can seed an anchor. Only `OK`
from the clear scope may enter the existing strict session; `OVERLAY` is
diagnostics only. On cold entry, denied, unreadable overlay and deferred
clear paths do not query SurfaceFlinger; on a cold source failure the leading window proof is
only a diagnostic and no batch is returned. See `acquire_test` for the
PLK110 capture replay and exact query order.

## Preview 8: session exit evidence

`sfas_frames_poll_session()` uses the same strict collector. It reports a
separate `left_app` bit only when the current display passes the parser and
shows a different package, within the poll deadline; the other package
is not returned. If the old layer has vanished, the strict collector
returns immediately. The daemon can classify it with one bounded display
read only after ownership recovery. Transport failures do not trigger it. None of these results is a frame batch or a tuning permit. Only
after ownership recovery may the daemon omit its same-package retry delay.
See `acquire_test` and `foreground_retry_test`.
