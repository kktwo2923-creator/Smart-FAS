#ifndef SFAS_FRAMES_H
#define SFAS_FRAMES_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SFAS_PKG_CAP 256
#define SFAS_LAYER_CAP 512
#define SFAS_BATCH_CAP 128

typedef struct sfas_frames sfas_frames;
typedef enum {
    SFAS_F_OK = 0, SFAS_F_DENIED, SFAS_F_UNKNOWN, SFAS_F_LAYER,
    SFAS_F_WARMUP, SFAS_F_STALE, SFAS_F_GAP, SFAS_F_IO, SFAS_F_OVERLAY,
    SFAS_F_DEFERRED
} sfas_fstatus;
typedef enum { SFAS_GATE_UNCONFIRMED=0, SFAS_GATE_CLEAR, SFAS_GATE_OVERLAY } sfas_gate;
#define SFAS_HUD_API 1
/* Optional, scoped to one collector. Never infer permission from a package name. */
typedef struct {
    int enabled;
    unsigned scene_uid, sysui_uid, games_uid, sidebar_uid;
    char pkg[SFAS_PKG_CAP]; uint32_t pid; uint64_t birth;
} sfas_hud;
typedef struct {
    char pkg[SFAS_PKG_CAP];
    sfas_gate gate;
    unsigned hud_layers; int hud_enabled, hud_passed;
    char hud_reason[24];
    int frame_readable; /* true only with a verified full game window; not a write permit */
} sfas_foreground;
sfas_fstatus sfas_frames_inspect(const char *const *allow,size_t count,sfas_foreground *out);

typedef struct {
    char pkg[SFAS_PKG_CAP], layer[SFAS_LAYER_CAP];
    size_t n;                       /* ONLY newly observed adjacent presentations */
    int64_t dt_ns[SFAS_BATCH_CAP];  /* oldest first; unique across OK polls */
    int64_t last_present_ns;        /* CLOCK_MONOTONIC */
    int64_t refresh_period_ns;      /* validated --latency header; not measured FPS */
    double fps;                     /* n * 1e9 / sum(dt_ns) for this batch */
    size_t window_n;                /* contiguous rolling window, at most 512 intervals */
    double low1_fps;                /* 1e9 / mean(slowest ceil(N/100) dt); 0 if N<100 */
    double rolling_fps;             /* mean FPS over the identical window_n indices */
} sfas_frame_batch;

/* Single owner, sequential calls only. No background tasks, writes or shell. */
sfas_frames *sfas_frames_new(void);
void sfas_frames_free(sfas_frames *s);
void sfas_frames_reset(sfas_frames *s);
void sfas_frames_set_hud(sfas_frames *s,const sfas_hud *policy);
sfas_fstatus sfas_frames_recheck(sfas_frames *s,const char *pkg);
void sfas_frames_last_guard(const sfas_frames *s,sfas_foreground *out);
/* Read-only just-in-time foreground check. Exact, non-wildcard allowlist. On
 * failure pkg is empty. This check alone is NEVER proof of live presentations. */
sfas_fstatus sfas_frames_guard(const char *const *allow, size_t count,
                               char pkg[SFAS_PKG_CAP]);
/* During our bounded system cue only: validate the same window/activity and
 * a small noninteractive SystemUI text Toast above it. Never authorizes a
 * CPU write or a frame sample, and refuses all other new visible overlays. */
sfas_fstatus sfas_frames_cue_guard(sfas_frames *s,const char *pkg,unsigned systemui_uid);
void sfas_frames_rearm(sfas_frames *s); /* strict poll resets history after the cue */
/* Rechecks foreground after every SF read, bracketed by this or the previous
 * poll's proven identity/overlapping ring; any non-OK result => do NOT act;
 * batch is all zero. Changes/loss of evidence discard history. Never treats
 * refresh rate, per-second FPS, or a stale sample as a frame interval. */
sfas_fstatus sfas_frames_poll(sfas_frames *s, const char *const *allow,
                              size_t count, sfas_frame_batch *batch);
/* Same strict sampling as poll(), but distinguish a fresh, structurally
 * verified change to another app during the post-SF foreground check.
 * A timeout, missing layer or stale frame is not exit proof. */
typedef struct {
    sfas_fstatus status;
    int left_app; /* fresh, valid other-package display; no package disclosed */
} sfas_session_poll;
sfas_session_poll sfas_frames_poll_session(sfas_frames *s,const char *pkg,sfas_frame_batch *batch);
/* A single bounded display-only read after ownership recovery, for a
 * missing-layer exit. Reports no package, and never authorizes sampling. */
int sfas_frames_confirm_exit(const char *pkg);
/* Separate collector for read-only diagnostics. OVERLAY with a nonempty
 * batch is observation evidence ONLY. Never pass it to an active Session.
 * Delay is 100ms for >=100Hz serving short history, else 200ms. */
sfas_fstatus sfas_frames_observe(sfas_frames *s,const char *const *allow,size_t count,
                                sfas_frame_batch *batch,sfas_foreground *out);
/* Acquire frames before a Session. A cold read checks WMS before touching SF;
 * subsequent reads can use the previous proven ring anchor as the first check.
 * Only OK (clear, with new presentations) can be handed to strict poll in
 * a Session. OVERLAY intervals are read-only; changing scope discards
 * the transition batch before acquiring a new anchor. A cold SF source
 * failure can return the leading window check for diagnosis only.
 * Deferred packages may be observed under a readable overlay, but never
 * return OK and a clear deferred package is not sampled on a cold read. */
sfas_fstatus sfas_frames_acquire(sfas_frames *s,const char *const *allow,size_t count,
                                const char *const *defer,size_t defer_count,
                                sfas_frame_batch *batch,sfas_foreground *out);
unsigned sfas_frames_delay_ms(const sfas_frames *s);
const char *sfas_frames_reason(sfas_fstatus status);
#ifdef __cplusplus
}
#endif
#endif
