#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Descriptive feedback about presentation intervals. Never returns CPU/GPU
// attribution, never changes the configured target, never removes a slow frame.
namespace pacing {
enum Kind : unsigned { UNKNOWN, STABLE, ISOLATED_TAIL, MIXED_TAIL, PERSISTENT, UNDER_TARGET_CADENCE, SCENE_SHIFT };
struct Report {
    Kind kind = UNKNOWN;
    unsigned tail_quarters = 0;
    double median_ns = 0, late_pct = 0;
};
inline const char *name(Kind x) {
    const char *const names[] = {"unknown", "stable", "isolated_tail", "mixed_tail", "persistent_late", "regular_below_target", "pacing_shift"};
    return unsigned(x) < sizeof(names)/sizeof(*names) ? names[x] : "unknown";
}
inline double median(const uint64_t *v, size_t n) {
    std::vector<uint64_t> copy(v, v+n);
    const size_t i=n/2;
    std::nth_element(copy.begin(),copy.begin()+i,copy.end());
    double a=double(copy[i]);
    return n%2?a:(a+*std::max_element(copy.begin(),copy.begin()+i))/2.;
}
inline bool targetsMet(double avg,double low,double wantAvg,double wantLow) {
    return std::isfinite(avg)&&std::isfinite(low)&&avg>=wantAvg&&low>=wantLow;
}
inline Report assess(const uint64_t *v,size_t n,double avg_target,double low_target,
                     double avg, double low, uint64_t period) {
    Report r{};
    if(!v || n<300 || n>65536 || !(avg_target>0) || !(low_target>0) || !(avg>0) || !(low>0)) return r;
    double med[4]{}; size_t late=0;
    const double low_ns=1e9/low_target;
    for (unsigned q=0;q<4;q++) {
        size_t begin=n*q/4, end=n*(q+1)/4, hits=0;
        for(size_t i=begin;i<end;i++) { if(!v[i]) return {}; if(double(v[i])>low_ns*1.003) hits++; }
        late+=hits;
        r.tail_quarters+=hits!=0;
        med[q]=median(v+begin,end-begin);
    }
    r.median_ns=median(v,n); r.late_pct=100.*late/n;
    const auto bounds=std::minmax_element(med,med+4);
    if (*bounds.second>*bounds.first*1.27 && *bounds.second-*bounds.first>=2500000.) {r.kind=SCENE_SHIFT;return r;}
    // A regular cadence can also be an engine limitation. Only label the pattern:
    // 96% at one display-period multiple, low approximately median, target well above it.
    const bool nearBelow=avg<avg_target && avg_target-avg<=std::max(.18,.0015*avg_target);
    if(period>=3000000 && period<=100000000 && (avg<avg_target*.90 || nearBelow) && low>=.94*(1e9/r.median_ns)) {
        long k=std::lround(r.median_ns/period);
        if(k>=1 && k<=8) {
            const double fixed=double(k)*period, jitter=std::max(550000.,fixed*.035);
            size_t near=0;for(size_t i=0;i<n;i++) if(std::abs(double(v[i])-fixed)<=jitter)near++;
            if(near>=n*.96){r.kind=UNDER_TARGET_CADENCE;return r;}
        }
    }
    if(targetsMet(avg,low,avg_target,low_target))r.kind=STABLE;
    else if(avg>=avg_target && r.tail_quarters==1)r.kind=ISOLATED_TAIL;
    else if(avg<avg_target || r.tail_quarters>=3)r.kind=PERSISTENT;
    else r.kind=MIXED_TAIL;
    return r;
}
// Two separate, non-overlapping recent suffixes; each spans at least 0.5s and
// contains >=12 intervals. One hitch alone cannot vote twice. This branch only
// releases an existing constraint; it never authorizes a boost or a pass.
inline bool sustainedLoss(const uint64_t *v,size_t n,double target) {
    if(!v||!(target>0))return false;
    const double budget=1.e9/target;
    for(unsigned w=0;w<2;++w){size_t frames=0,late=0;uint64_t ns=0;
        while(n && (ns<500000000 || frames<12)) {
            auto d=v[--n]; if(!d||d>250000000)return false;
            ns+=d;++frames;late+=(d>1.12*budget);
        }
        if(frames<12 || ns<500000000 || frames*1.e9/ns>=target*.80 || late*2<frames)return false;
    }
    return true;
}
} // namespace pacing
