#ifndef SFAS_TUNER_H
#define SFAS_TUNER_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SFAS_TUNER_ABI 3
#define SFAS_MAX_POLICIES 16u
#define SFAS_MAX_OPPS 256u
#define SFAS_MAX_WINDOW_FRAMES 65536u
#define SFAS_MIN_FRAMES 300u

/* All indices address the caller's strictly ascending, unique native OPPs.
 * [baseline_min,baseline_max] is the inclusive original/allowed interval;
 * the tuner never escapes it. Creation validates and copies policy data. */
typedef struct {
    const uint32_t *opp_khz;
    uint16_t opp_count, baseline_min, baseline_max;
} sfas_policy;

typedef enum { SFAS_OBJECTIVE_POWER=0, SFAS_OBJECTIVE_EFFICIENCY=1 } sfas_objective;
typedef struct {
    double target_avg_fps, target_low_fps;
    uint32_t min_frames, max_windows, max_floor_steps;
    uint64_t min_duration_ns;
    double fps_hysteresis, power_noise_frac, power_noise_mw;
    sfas_objective objective;
} sfas_config;

typedef struct {
    size_t frames, slow_frames;
    uint64_t duration_ns;
    double avg_fps, low1_fps;
} sfas_metrics;

typedef enum {
    SFAS_BASELINE, SFAS_COARSE, SFAS_FINE, SFAS_FLOOR, SFAS_VERIFY,
    SFAS_RECOVER, SFAS_COOLDOWN, SFAS_HOLD, SFAS_RESTORE,
    SFAS_RECHECK, SFAS_FLOOR_REFERENCE, SFAS_FLOOR_REPEAT
} sfas_phase;
typedef enum {
    SFAS_RUNNING, SFAS_FINISHED, SFAS_UNREACHABLE, SFAS_INCONCLUSIVE,
    SFAS_ABORTED
} sfas_state;
typedef enum {
    SFAS_NO_RESULT, SFAS_FRAME_FEASIBLE, SFAS_POWER_COMPARED, SFAS_EFFICIENCY_COMPARED
} sfas_grade;
typedef enum { SFAS_E_NONE, SFAS_E_NO_PAIR, SFAS_E_POWER_FIRST, SFAS_E_EFF_WIN, SFAS_E_POWER_GUARD,
    SFAS_E_TIE, SFAS_E_UNVERIFIED } sfas_energy_reason;
typedef struct {
    sfas_energy_reason reason;
    double energy_mj, mj_per_frame, frames_per_joule, verified_power_mw, reference_power_mw;
    uint64_t duration_ns, presented, group;
    uint16_t peers; /* distinct other qualified and verified candidates, not windows */
} sfas_energy_result;
typedef enum {
    SFAS_STOP_NONE, SFAS_STOP_COMPLETE, SFAS_STOP_BUDGET, SFAS_STOP_THERMAL,
    SFAS_STOP_BAD_WINDOWS, SFAS_STOP_BASELINE_FAIL, SFAS_STOP_EXTERNAL,
    SFAS_STOP_CADENCE, SFAS_STOP_NO_FLOOR_RESPONSE, SFAS_STOP_PACING_SHIFT
} sfas_stop;

typedef enum { SFAS_RESPONSE_NONE, SFAS_RESPONSE_TESTING, SFAS_RESPONSE_REPRODUCED,
    SFAS_RESPONSE_NOT_REPRODUCED, SFAS_RESPONSE_DRIVER_UNKNOWN, SFAS_RESPONSE_INTERRUPTED } sfas_response;
typedef struct {
    sfas_response response;
    int32_t domain_index; /* -1 when no per-policy floor trial */
    uint32_t trials, reproduced, rejected, inconclusive, transient_rechecks;
} sfas_feedback;

typedef struct {
    uint64_t ticket; /* one use per window, including repeats of a vector */
    uint16_t n_policy;
    uint16_t min_idx[SFAS_MAX_POLICIES], max_idx[SFAS_MAX_POLICIES];
    sfas_phase phase;
} sfas_candidate;

#define SFAS_WIN_STEADY 1u /* readback matched, after settling; comparable game scene */
#define SFAS_WIN_HOT    2u /* throttled, thermal ceiling changed, or thermally unsafe */
#define SFAS_WIN_ABORT  4u /* scene/app lost, write/readback failed, deadline, etc. */
typedef struct {
    const uint64_t *present_dt_ns; /* N positive intervals, not N timestamps */
    size_t n;
    uint32_t flags;
    /* Optional whole-device time-average mW over EXACTLY these intervals.
     * Nonzero group identifies a comparable source, mode, scene and thermal
     * band. Pass group=0 and/or NAN when absent/charging/incomparable. */
    double power_mw;
    uint64_t power_group;
    uint64_t display_period_ns; /* SF header, never treated as application FPS */
    /* Bit j: a validated event for this policy in the interval of this
     * window at or above its requested min (and <= max). No event != zero. */
    uint32_t floor_report_mask;
} sfas_window;

typedef struct {
    sfas_state state;
    sfas_stop stop;
    sfas_grade grade; /* POWER_COMPARED is measured among tested comparable options only */
    uint32_t windows_used, windows_left;
    int achieved; /* true only for a retested, dual-target passing recommendation */
    /* Verified recommendation; component-wise worst FPS of confirmation
     * windows. NAN when not applicable; power_mw may be known without a peer. */
    double avg_fps, low1_fps, power_mw;
    uint64_t power_group;
} sfas_status;

typedef struct sfas_tuner sfas_tuner;
enum { SFAS_OK=0, SFAS_EINVAL=-1, SFAS_ESTALE=-2, SFAS_ESTATE=-3, SFAS_ENOMEM=-4 };
void sfas_config_default(sfas_config *out, double avg_fps, double low1_fps);
sfas_tuner *sfas_tuner_create(const sfas_config *cfg, const sfas_policy *policy, size_t n);
void sfas_tuner_destroy(sfas_tuner *t);
/* Pure statistics helper, valid for 1..SFAS_MAX_WINDOW_FRAMES. Tuning also
 * enforces cfg.min_frames (>=300) and cfg.min_duration_ns (>=1 second). */
int sfas_measure_frames(const uint64_t *dt_ns, size_t n, sfas_metrics *out);
/* Idempotent until submit/abort. Always returns a vector, including terminal
 * HOLD (verified result) or RESTORE (original limits; caller restores its
 * exact sysfs snapshot). No further observations accepted in terminal states. */
int sfas_tuner_next(const sfas_tuner *t, sfas_candidate *out);
int sfas_tuner_submit(sfas_tuner *t, uint64_t ticket, const sfas_window *w);
int sfas_tuner_status(const sfas_tuner *t, sfas_status *out);
int sfas_tuner_feedback(const sfas_tuner *t, sfas_feedback *out);
int sfas_tuner_energy(const sfas_tuner *t, sfas_energy_result *out);
void sfas_tuner_abort(sfas_tuner *t);
#ifdef __cplusplus
}
#endif
#endif
