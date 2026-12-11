#pragma once
#include "session.hpp"

namespace sf {
// Called only after ownership recovery succeeds. Positive live exit evidence
// is not a frame/frequency permit; it merely omits the same-app retry delay.
inline int64_t foregroundRetryNs(const Str &reason,const sfas_session_poll &poll,bool leftAfterMissingLayer=false){
    if(isOne(reason,{"regular_cadence_below_target","floor_benefit_unproven","baseline_fail","budget","target_not_confirmed"}))
        return 60*S;
    const bool left=(poll.status==SFAS_F_DENIED&&poll.left_app)||
                    (poll.status==SFAS_F_LAYER&&leftAfterMissingLayer);
    return left&&reason==sfas_frames_reason(poll.status)?0:6*S;
}
} // namespace sf
