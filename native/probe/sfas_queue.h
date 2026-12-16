#ifndef SFAS_QUEUE_H
#define SFAS_QUEUE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct sfas_queue sfas_queue;
typedef struct {
    uint64_t count, last_ns, by_cpu[128];
} sfas_queue_sample;

/* Single owner. Caller validates the foreground allowlist and closes on loss.
 * start_ticks = /proc/<pid>/stat field 22. On error *out is NULL/zero.
 * Samples are cumulative submission attempts, NOT displayed frames.
 * last_ns uses CLOCK_MONOTONIC; all zero before the first observation. */
int sfas_queue_open(uint32_t pid, uint64_t start_ticks, sfas_queue **out);
int sfas_queue_read(sfas_queue *q, sfas_queue_sample *out);
void sfas_queue_close(sfas_queue *q);
const char *sfas_queue_status(int rc);

#ifdef __cplusplus
}
#endif
#endif
