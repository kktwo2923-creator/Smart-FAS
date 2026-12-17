#pragma once
#include "common.hpp"
#include "bounds.hpp"
#include "../probe/sfas_probe.h"
#include "../tuner/sfas_tuner.h"
#include "../em/model.hpp"
namespace sf {
using sfas_topology = sfas_probe_topology;
using sfas_freq_monitor = sfas_probe_freq_monitor;
using sfas_error = sfas_probe_error;
using sfas_number = sfas_probe_number;
using sfas_list = sfas_probe_list;
using sfas_freq_sample = sfas_probe_freq_sample;
inline auto sfas_status_name(sfas_probe_rc r) {
    return sfas_probe_status_name(r);
}
struct Device {
    sfas_topology *t = nullptr;
    sfas_freq_monitor *m = nullptr;
    sfas_error err{};
    ~Device() {
        sfas_freq_close(m);
        sfas_topology_free(t);
    } bool topo() {
        return sfas_topology_read(nullptr, &t, &err) == 0 && t && t->policy_count;
    } bool start() {
        return sfas_freq_open(&m, &err) == 0 && m;
    }
};
inline Str number(const sfas_number& x) {
    return int(x.status) == 0 ? std::to_string(x.value) : "null";
}
inline Str list(const sfas_list&x) {
    if (int(x.status) != 0)return "null";
    Str a = "[";
    for (size_t i = 0; i < x.values.n; i++) {
        if (i)a += ',';
        a += std::to_string(x.values.v[i]);
    }
    return a + "]";
}
inline Str emReference(const sfas_probe_policy &p) {
    if(p.related_cpus.status!=SFAS_PROBE_OK||!p.related_cpus.values.n||p.opp_khz.status!=SFAS_PROBE_OK||!p.opp_khz.values.n)
        return "{\"status\":\"no_policy_table\"}";
    const auto &c=p.related_cpus.values,&f=p.opp_khz.values;
    const std::vector<unsigned> cpus(c.v,c.v+c.n);
    const std::vector<uint32_t> opp(f.v,f.v+f.n);
    auto r=sfasem::inspect("/sys/kernel/debug/energy_model",cpus,opp);
    Str s="{\"status\":"+json(r.status)+",\"used_for_tuning\":false";
    if(r.best.khz) s+=",\"state_count\":"+std::to_string(r.states)+",\"best_khz\":"+std::to_string(r.best.khz)+
        ",\"model_power_uw_per_cpu\":"+std::to_string(r.best.powerUw)+",\"model_capacity\":"+std::to_string(r.best.performance);
    return s+"}";
}
inline Str inventory(Device&d) {
    if (!d.t)return "null";
    Str s = "{\"policies\":[";
    for (size_t i = 0; i < d.t->policy_count; i++) {
        const auto&p = d.t->policies[i];
        if (i)s += ',';
        s += "{\"id\":" + std::to_string(p.id) + ",\"related_cpus\":" + list(p.related_cpus) + ",\"online\":" + list(
            p.affected_cpus) + ",\"opp_khz\":" + list(p.opp_khz) + ",\"boost_opp_khz\":" + list(
                p.boost_khz) + ",\"min_khz\":" + number(p.min_khz) + ",\"max_khz\":" + number(p.max_khz) + ",\"hw_min_khz\":" + number(
                    p.hw_min_khz) + ",\"hw_max_khz\":" + number(p.hw_max_khz) + ",\"energy_model\":" + emReference(p) + "}";
    }
    s += "],\"cpus\":[";
    for (size_t i = 0; i < d.t->cpu_count; i++) {
        const auto&c = d.t->cpus[i];
        if (i)s += ',';
        s += "{\"cpu\":" + std::to_string(c.cpu) + ",\"cluster_id\":" + number(c.cluster_id) + ",\"package_id\":" + number(
            c.package_id) + ",\"capacity\":" + number(c.capacity) + "}";
    }
    return s + "]}";
}
inline int diag() {
    Device d;
    bool top = d.topo();
    Str terr = d.err.detail;
    bool attach = d.start();
    Str why = d.err.detail;
    Str freq = "[";
    if (attach) {
        usleep(1200000);
        if (top)for (size_t i = 0; i < d.t->cpu_count; i++) {
                sfas_freq_sample f{};
                auto cpu = d.t->cpus[i].cpu;
                auto rc = sfas_freq_read(d.m, cpu, &f, &d.err);
                if (i)freq += ',';
                freq += "{\"cpu\":" + std::to_string(cpu) + ",\"status\":" + json(sfas_status_name(rc)) + ",\"events\":" +
                std::to_string(f.count) + ",\"khz\":" + (f.count ? std::to_string(f.khz) : "null") + ",\"monotonic_ns\":" +
                std::to_string(f.timestamp_ns) + "}";
            }
    }
    freq += ']';
    puts(("{\"topology\":" + inventory(d) + ",\"topology_detail\":" + json(terr) + ",\"ebpf_attached\":" +
          (attach ? "true" : "false") + ",\"ebpf_detail\":" + json(why) + ",\"sample_ms\":1200,\"reports\":" + freq +
          ",\"wrote_cpufreq\":false}").c_str());
    return top ? 0 : 1;
}
struct Domain {
    unsigned id;
    std::vector<uint32_t> opp, cpu, online;
    Pair base;
};
inline bool getDomains(Device&d, std::vector<Domain> &out) {
    if (!d.t || !d.t->policy_count || d.t->policy_count > SFAS_MAX_POLICIES)return false;
    for (size_t i = 0; i < d.t->policy_count; i++) {
        auto&p = d.t->policies[i];
        if (int(p.opp_khz.status) || int(p.related_cpus.status) || int(p.affected_cpus.status) || int(p.min_khz.status) ||
                int(p.max_khz.status) || !p.related_cpus.values.n || !p.affected_cpus.values.n)return false;
        Domain v{p.id, {}, {}, {}, {p.min_khz.value, p.max_khz.value}};
        v.cpu.assign(p.related_cpus.values.v, p.related_cpus.values.v + p.related_cpus.values.n);
        v.online.assign(p.affected_cpus.values.v, p.affected_cpus.values.v + p.affected_cpus.values.n);
        for (size_t j = 0; j < p.opp_khz.values.n; j++) {
            auto k = p.opp_khz.values.v[j];
            if(k<v.base.lo || k>v.base.hi)continue;
            const auto &boost=p.boost_khz;
            if(boost.status==SFAS_PROBE_OK && boost.values.n &&
               std::binary_search(boost.values.v,boost.values.v+boost.values.n,k))continue;
            v.opp.push_back(k);
        }
        if (v.opp.empty() || v.opp.size() > SFAS_MAX_OPPS)return false;
        out.push_back(std::move(v));
    }
    return true;
}
// The cumulative health check below says the attachment worked. It does not prove
// that this candidate ran at the new floor. For a trial we instead require at
// least one actual target-CPU driver report in the present window for this domain.
inline uint32_t witnessed(Device&d,const std::vector<Domain>&v,const sfas_candidate &c,int64_t first,int64_t last,int targetId) {
    if(!d.m||first<0||last<=first||v.size()!=c.n_policy)return 0;
    uint32_t mask=0;
    for(size_t i=0;i<v.size();i++) {
        const auto &p=v[i];
        if(int(p.id)!=targetId)continue;
        if(c.min_idx[i]>=p.opp.size()||c.max_idx[i]>=p.opp.size())return 0;
        for(auto cpu:p.online) {
            sfas_freq_sample x{};auto rc=sfas_freq_read(d.m,cpu,&x,&d.err);
            if(rc==SFAS_PROBE_NO_EVENT)continue;
            if(rc!=SFAS_PROBE_OK)return 0;
            if(x.count && x.timestamp_ns>=uint64_t(first) && x.timestamp_ns<=uint64_t(last)
               && x.khz>=p.opp[c.min_idx[i]] && x.khz<=p.opp[c.max_idx[i]]) {mask|=1u<<i;break;}
        }
    }
    return mask;
}
inline bool eventsHealthy(Device&d, const std::vector<Domain> &v, int64_t since, std::vector<uint64_t> &counts) {
    counts.clear();
    for (auto&p : v) {
        uint64_t n = 0;
        bool seen = false;
        for (auto cpu : p.cpu) {
            sfas_freq_sample x{};
            auto rc = sfas_freq_read(d.m, cpu, &x, &d.err);
            if (int(rc) == 0 && x.count && x.khz) {
                n += x.count;
                if (x.timestamp_ns >= uint64_t(since))seen = true;
            } else if (int(rc) != 0 && rc != SFAS_PROBE_NO_EVENT)return false;
        }
        counts.push_back(n);
        if (!seen)return false;
    }
    return true;
}
} // sf
