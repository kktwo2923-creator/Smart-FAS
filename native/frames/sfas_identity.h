#ifndef SFAS_IDENTITY_H
#define SFAS_IDENTITY_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SFAS_ID_PKG_CAP 256
#define SFAS_ID_COMPONENT_CAP 512
enum { SFAS_IDENTITY_CLEAR=1, SFAS_IDENTITY_FOREIGN, SFAS_IDENTITY_UNKNOWN, SFAS_IDENTITY_STALE, SFAS_IDENTITY_BAD };
typedef struct {
 unsigned status; char package[SFAS_ID_PKG_CAP],component[SFAS_ID_COMPONENT_CAP];
 uint32_t user_id,pid; int pid_confirmed; uint64_t start_ticks;
} sfas_identity;
/* Diagnostic identity only: a CLEAR result cannot authorize scanning the game,
 * frame samples, a CPU write or a notification. Only CLEAR exports a package/PID. */
int sfas_identity_inspect(const char *const *allow,size_t n,sfas_identity *out);
const char *sfas_identity_reason(unsigned status);
#ifdef __cplusplus
}
#endif
#endif
