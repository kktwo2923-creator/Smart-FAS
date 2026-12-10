#pragma once
#include "common.hpp"
#include <dirent.h>
#include <limits>
namespace sf {
struct PPoint {
    int64_t ns = 0;
    double mw = NAN;
    int temp = -1, light = -1, source = 0;
};
// Some vendor drivers expose mA in a node named current_now (standard: uA).
// Use no ambiguous sub-10000 readings until two independent charge-counter
// intervals agree on scale. Gaps/charging, sign ambiguity or mismatch cannot
// turn into an apparent energy saving.
struct Cal {
    int scale = 0, vote = 0, streak = 0;
    int64_t t0 = 0, last = 0, q0 = 0;
    double prev = 0, ampNs = 0;
    void reset() {
        *this = Cal{};
    } void mark(int64_t t, int64_t q, double raw) {
        if (!(raw > 0 && raw < 10000000) || q <= 0) {
            reset();
            return;
        }
        if (!last || t <= last || t - last > 3000000000LL || q > q0) {
            reset();
            t0 = last = t;
            q0 = q;
            prev = raw;
            return;
        }
        ampNs += (prev + raw) * .5 * (t - last);
        prev = raw;
        last = t;
        auto dur = t - t0;
        if (dur < 30000000000LL)return;
        if (q0 - q < 2000) {
            if (dur > 180000000000LL)reset();
            return;
        }
        double estimated = (q0 - q) * 3.6e12 / ampNs;
        int unit = estimated > .7 && estimated < 1.3 ? 1 : estimated > 700 && estimated < 1300 ? 1000 : 0;
        if (unit && vote == unit)++streak;
        else vote = unit, streak = unit ? 1 : 0;
        scale = streak >= 2 ? unit : 0;
        t0 = t;
        q0 = q;
        ampNs = 0;
    }
};
struct Meter {
    Str bat, light;
    Cal cal;
    explicit Meter(Str b = "/sys/class/power_supply/battery", Str lamps = "/sys/class/backlight"): bat(std::move(b)) {
        DIR*d = opendir(lamps.c_str());
        if (!d)return;
        int n = 0;
        while (auto * e = readdir(d)) {
            if (e->d_name[0] == '.')continue;
            Str p = lamps + "/" + e->d_name + "/actual_brightness";
            if (integer(read(p)))light = p, ++n;
        }
        closedir(d);
        if (n != 1)light.clear();
    }
    PPoint sample() {
        PPoint p;
        auto start = mono();
        auto t = integer(read(bat + "/temp")), br = integer(read(light));
        if (t && *t >= -100 && *t <= 850)p.temp = *t;
        if (br && *br > 0 && *br <= 1000000)p.light = *br;
        auto status = read(bat + "/status");
        if (status == "Discharging") {
            auto pw = integer(read(bat + "/power_now")); // ABI: microwatts; never infer vendor units from magnitude
            if (pw && *pw >= 100000 && *pw <= 35000000)p.mw = *pw / 1000., p.source = 1;
            else {
                auto ua = integer(read(bat + "/current_now")), uv = integer(read(bat + "/voltage_now"));
                auto q = integer(read(bat + "/charge_counter"));
                double raw = ua ? std::abs((double) * ua) : 0;
                cal.mark(start, q.value_or(0), raw);
                int scale = cal.scale ? cal.scale : (raw >= 10000 ? 1 : 0);
                if (scale && raw * scale <= 10000000 && uv && *uv >= 2500000 && *uv <= 10000000) {
                    double mw = raw * scale * *uv / 1.e9;
                    if (mw >= 100 && mw <= 35000)p.mw = mw, p.source = (scale == 1 ? 2 : 3);
                }
            }
        } else cal.reset();
        auto end = mono();
        p.ns = start + (end - start) / 2;
        if (end - start > 150000000)p.source = 0, p.mw = NAN;
        return p;
    }
};
struct Reading {
    double mw = NAN, mj = NAN;
    uint64_t span_ns = 0, group = 0;
    size_t count = 0;
    int source = 0;
};
inline const char *powerSource(int source) {
    switch(source) {
    case 1: return "battery_power_now";
    case 2: return "battery_current_voltage";
    case 3: return "battery_current_voltage_calibrated_ma";
    default: return "none";
    }
}
inline Reading integrate(const std::vector<PPoint> &a, int64_t start, int64_t end, int64_t period, int thermal,
                         bool replay) {
    Reading out;
    if(!replay||thermal<0||thermal>=2||period<3000000||period>100000000||start<0||end<=start||
       a.size()<3||a.front().ns<0||a.front().ns>start||a.back().ns<end)return out;
    int src=0,bright=-1,tband=-1;
    double energy=0,lo=1.e99,hi=0;
    int64_t span=0;
    for(size_t i=1;i<a.size();++i){
        const auto &p=a[i-1],&q=a[i];
        if(q.ns<=p.ns)return {};
        if(q.ns<=start||p.ns>=end)continue;
        if(q.ns-p.ns>1250000000)return {};
        for (auto&v : {
                    p, q
                }) {
            if(v.source<1||v.source>3||!std::isfinite(v.mw)||v.mw<100.||v.mw>35000.||
               v.temp<0||v.temp>850||v.light<=0||v.light>1000000)return {};
            if (!src)src = v.source, bright = v.light, tband = v.temp / 20;
            if (src != v.source || bright != v.light || tband != v.temp / 20)return {};
            lo = std::min(lo, v.mw);
            hi = std::max(hi, v.mw);
        }
        auto a0 = std::max(start, p.ns), b = std::min(end, q.ns);
        double d = q.ns - p.ns, scale = (q.mw - p.mw) / d;
        double w0 = p.mw + (a0 - p.ns) * scale, w1 = p.mw + (b - p.ns) * scale;
        energy += (w0 + w1) * .5 * (b - a0);
        span += b - a0;
        out.count++;
    }
    if(out.count<5 || span!=end-start || hi>lo*1.8)return {};
    out.mw=energy/span;
    if(!std::isfinite(out.mw) || out.mw<=0. || out.mw>35000.)return {};
    out.mj=energy*1.e-9;
    out.span_ns=uint64_t(end-start);
    out.source=src;
    uint64_t key=src;
    key = key * 64 + tband;
    key = key * 4 + thermal;
    key = key * 1000001 + bright;
    key=key*100000001u+uint64_t(period);
    out.group = key ? key : 1;
    return out;
}
inline void retainPower(std::vector<PPoint> &p, const PPoint&n) {
    p.push_back(n);
    if (p.size() > 400)p.erase(p.begin(), p.begin() + 100);
}
} // sf
