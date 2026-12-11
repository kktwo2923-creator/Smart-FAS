#include "../native/app/foreground_retry.hpp"
#include <cassert>
#include <cstdio>
using namespace sf;

int main(){
    // Neither a diagnostic reason string nor a stale/failed reader may skip
    // the existing per-package safety backoff. Only a positive live exit may.
    const sfas_session_poll exited{SFAS_F_DENIED,1};
    assert(foregroundRetryNs("not_allowlisted",exited)==0);
    assert(foregroundRetryNs("not_allowlisted",{SFAS_F_DENIED,0})==6*S);
    assert(foregroundRetryNs("foreground_unproven",{SFAS_F_UNKNOWN,0})==6*S);
    assert(foregroundRetryNs("layer_unproven",{SFAS_F_LAYER,0},true)==0);
    assert(foregroundRetryNs("not_allowlisted",{SFAS_F_LAYER,0},true)==6*S);
    assert(foregroundRetryNs("system_read_failed",{SFAS_F_IO,0},true)==6*S);
    for(const auto status:{SFAS_F_IO,SFAS_F_LAYER,SFAS_F_GAP,SFAS_F_STALE,SFAS_F_OVERLAY}){
        assert(foregroundRetryNs(sfas_frames_reason(status),{status,0})==6*S);
        assert(foregroundRetryNs("not_allowlisted",{status,1})==6*S);
    }
    for(const char *reason:{"thermal_limit","external_policy_change","configuration_or_lifecycle_changed","no_driver_events"})
        assert(foregroundRetryNs(reason,exited)==6*S);
    for(const char *reason:{"regular_cadence_below_target","floor_benefit_unproven","baseline_fail","budget","target_not_confirmed"})
        assert(foregroundRetryNs(reason,exited)==60*S);
    puts("P8 verified foreground exit: 0s retry delay; ambiguous failures: 6s; unproven candidate: 60s");
}
