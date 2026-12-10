#pragma once
#include "session.hpp"

namespace sf {
// The toast is optional output, never a source of foreground or CPU proof.
// No tuning step, candidate change, or validation sample runs in this interval.
inline bool duringCue(Session &s,unsigned uid){
    if(!s.enabled())return s.fail("configuration_or_lifecycle_changed");
    if(!s.ledger.validNow()||!s.platform())return s.fail(s.ledger.error.empty()?"platform_changed":s.ledger.error);
    if(sfas_frames_cue_guard(s.frames,s.g.pkg.c_str(),uid)!=SFAS_F_OK)return s.fail("foreground_unproven");
    if(!s.thermal(false))return false;
    // Only a hold/no-write check; do not renew the strict presentation lease.
    s.r.put(s.s);
    return true;
}
inline bool sendCue(Session &s,unsigned uid,sfas_frame_batch &batch,bool &resumed){
    resumed=false;
    if(!uid||!s.frames||!protectedDex(toastDex)){
        s.s.cue="unavailable";s.r.event("cue",s.s,"cue_backend_unavailable");s.r.put(s.s,true);return true;
    }
    // Full ordinary foreground verification occurs immediately before dispatch.
    if(!s.enabled()||!s.guard()||!s.ledger.validNow())return s.fail("foreground_or_driver_lost");
    CueJob job;
    if(!job.launch()){
        s.s.cue="unavailable";s.r.event("cue",s.s,"cue_launch_failed");return true;
    }
    const auto end=bootNs()+cueLimitNs;
    bool posted=false;
    for(unsigned loops=0;loops<60&&bootNs()<end;++loops){
        const bool done=job.pollExit();
        if(!duringCue(s,uid)) {
            s.s.cue=posted?"posted":"unavailable";
            s.r.event("cue",s.s,"cue_interrupted");return false;
        }
        if(!posted&&job.shown()){
            posted=true;s.s.cue="posted";s.r.event("cue",s.s,"shown_callback");s.r.put(s.s,true);
        }
        if(done)break;
        usleep(80000);
    }
    if(!job.completed()){
        s.s.cue=posted?"posted":"unavailable";
        s.r.event("cue",s.s,job.detail());
    }
    job.cancel();
    if(!s.enabled())return s.fail("configuration_or_lifecycle_changed");
    // Never count presents while the toast was visible or stitch them with the
    // old ring. The two successful proof stages still target the same Activity,
    // layer and refresh period. An unrelated window never receives a grace.
    sfas_frames_rearm(s.frames);
    const char *allow=s.g.pkg.c_str();
    const auto resumeBy=bootNs()+1700000000LL;
    bool seeded=false,clear=false;
    for(unsigned attempt=0;attempt<6&&bootNs()<resumeBy;++attempt){
        if(!s.enabled()||!s.ledger.validNow())return s.fail("foreground_unproven");
        if(!clear&&!s.guard()){
            if(!duringCue(s,uid))return false;
            usleep(65000);continue; // allow SystemUI's short fade, still no writes/samples
        }
        clear=true;
        auto code=sfas_frames_poll(s.frames,&allow,1,&batch);
        if(code==SFAS_F_OK&&seeded){
            if(!s.thermal(true))return false;
            s.clearWindow(mono());s.confirmApplied();s.r.put(s.s,true);resumed=true;return true;
        }
        if(code!=SFAS_F_WARMUP||seeded)return s.fail(sfas_frames_reason(code));
        seeded=true;usleep(220000);
    }
    return s.fail("no_fresh_frames");
}
} // sf
