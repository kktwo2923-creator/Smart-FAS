#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace sfas_energy {
// Units: one mW * one second = one mJ. N intervals close N new presentations
// against the previously observed anchor, not N+1 new frames.
struct Totals {
    double mj = 0.;
    uint64_t ns = 0, frames = 0;
    bool good() const {return ns && frames && std::isfinite(mj) && mj>0.;}
    double mw() const {return good()?mj*(1.e9/double(ns)):NAN;}
    double perFrame() const {return good()?mj/double(frames):NAN;}
    double framesPerJoule() const {return good()?1000.*double(frames)/mj:NAN;}
    bool add(double amount,uint64_t span,uint64_t n) {
        if(!(std::isfinite(amount)&&amount>0.)||!span||!n||span>UINT64_MAX-ns||n>UINT64_MAX-frames||!std::isfinite(mj+amount))return false;
        mj+=amount;ns+=span;frames+=n;return true;
    }
    bool addMean(double meanMw,uint64_t durationNs,uint64_t n) {
        return std::isfinite(meanMw)&&meanMw>0.&&meanMw<=35000.&&add(meanMw*(double(durationNs)*1.e-9),durationNs,n);
    }
    bool merge(const Totals &o){return o.good()&&add(o.mj,o.ns,o.frames);}
};
inline double deltaMw(double mw){return std::min(150.,.05*mw);}
inline double deltaCost(double cost){return std::max(.5,.05*cost);}
// Noise and budget must be satisfied on the paired verification passes
// individually. Equality at the power limit is allowed; ties at the noise
// limit do not earn a win. No score represents an entire game or an SoC.
inline bool allowed(double candidate,double reference){return candidate<=reference+deltaMw(reference)+1.e-8;}
inline bool costWin(double candidate,double reference){return reference-candidate>deltaCost(reference)+1.e-9;}
} // namespace sfas_energy
