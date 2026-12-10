#ifndef SFAS_PROBE_H
#define SFAS_PROBE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SFAS_PROBE_OK = 0, SFAS_PROBE_NO_EVENT, SFAS_PROBE_DENIED, SFAS_PROBE_UNSUPPORTED,
    SFAS_PROBE_UNAVAILABLE, SFAS_PROBE_BAD_DATA, SFAS_PROBE_BAD_ARG, SFAS_PROBE_LIMIT, SFAS_PROBE_IO
} sfas_probe_rc;
typedef struct { int sys_errno; char detail[256]; } sfas_probe_error;
const char *sfas_probe_status_name(sfas_probe_rc status);

typedef struct { size_t n; uint32_t *v; } sfas_probe_u32s;
/* status == SFAS_PROBE_OK includes a readable empty list. Missing != empty.
 * All frequencies are kHz. Lists are sorted, unique, owned by topology. */
typedef struct { sfas_probe_rc status; sfas_probe_u32s values; } sfas_probe_list;
typedef struct { sfas_probe_rc status; uint32_t value; } sfas_probe_number;
typedef struct {
    uint32_t id; /* suffix of policyN, NOT a physical cluster id */
    sfas_probe_list related_cpus, affected_cpus, opp_khz, boost_khz;
    sfas_probe_number min_khz, max_khz; /* snapshot of scaling_{min,max}_freq */
    sfas_probe_number hw_min_khz, hw_max_khz; /* cpuinfo_{min,max}_freq */
} sfas_probe_policy;
typedef struct {
    uint32_t cpu;
    sfas_probe_number cluster_id, package_id, capacity; /* per-CPU sysfs only */
} sfas_probe_cpu_info;
typedef struct {
    size_t policy_count, cpu_count;
    sfas_probe_policy *policies; /* sorted by id */
    sfas_probe_cpu_info *cpus; /* sorted cpuN directories; not inferred from policy */
} sfas_probe_topology;
/* root=NULL: /sys/devices/system/cpu. A different CPU tree is for fixtures.
 * On failure *out=NULL. On success inspect individual field statuses. */
sfas_probe_rc sfas_topology_read(const char *root, sfas_probe_topology **out, sfas_probe_error *err);
void sfas_topology_free(sfas_probe_topology *topology);

typedef struct sfas_probe_freq_monitor sfas_probe_freq_monitor;
typedef struct {
    uint64_t count;        /* driver notifications since attach, not transitions inferred */
    uint64_t timestamp_ns; /* bpf_ktime_get_ns(): CLOCK_MONOTONIC domain */
    uint32_t khz;          /* last driver-reported state for target cpu_id */
} sfas_probe_freq_sample;
/* Local host only. Read-only tracefs + perf_event_open + eBPF. No global
 * tracing settings. Open OK means attached; read NO_EVENT means no report
 * yet for this target. Reads are cumulative/non-destructive. Serialize calls
 * on one handle, and close before freeing it; close(NULL) is OK. err optional. */
sfas_probe_rc sfas_freq_open(sfas_probe_freq_monitor **out, sfas_probe_error *err);
sfas_probe_rc sfas_freq_read(sfas_probe_freq_monitor *mon, uint32_t cpu,
                             sfas_probe_freq_sample *out, sfas_probe_error *err);
void sfas_freq_close(sfas_probe_freq_monitor *mon);
#ifdef __cplusplus
}
#endif
#endif
