/* Compile as its own test executable, not as part of the static library. */
#include "sfas_probe.c"
#include <ftw.h>
#define T(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(2);}} while(0)
static void put(const char *p,const char *v)
{FILE *f=fopen(p,"wb");T(f);T(fputs(v,f)>=0);T(!fclose(f));}
static void md(const char *p){T(!mkdir(p,0700));}
static int rm_one(const char *p,const struct stat *st,int flag,struct FTW *ft)
{(void)st;(void)flag;(void)ft;return remove(p);}
static void topology_test(void)
{
    sfas_probe_topology *t=(void *)1;sfas_probe_error e;
    T(sfas_topology_read(".",&t,&e)==SFAS_PROBE_UNAVAILABLE&&!t);
    md("cpufreq");T(sfas_topology_read(".",&t,&e)==SFAS_PROBE_UNAVAILABLE&&!t);
    md("cpufreq/policy7");md("cpufreq/policy2");md("cpufreq/policyX");md("cpu0");md("cpu4");md("cpu4/topology");
    put("cpufreq/policy7/related_cpus","4,7-9 8\n");put("cpufreq/policy7/affected_cpus","4 7 9\n");
    put("cpufreq/policy7/scaling_available_frequencies","1700000 800000 1700000\n");
    put("cpufreq/policy7/scaling_min_freq","750000\n");put("cpufreq/policy7/scaling_max_freq","1600000\n");
    put("cpufreq/policy7/cpuinfo_min_freq","600000");put("cpufreq/policy7/cpuinfo_max_freq","2000000");
    put("cpu4/topology/cluster_id","13\n");put("cpu4/topology/physical_package_id","-1\n");put("cpu4/cpu_capacity","768");
    put("cpufreq/policy2/affected_cpus","\n");put("cpufreq/policy2/related_cpus","3-1");
    put("cpufreq/policy2/scaling_max_freq","4294967296");
    T(sfas_topology_read(".",&t,&e)==SFAS_PROBE_OK&&t&&t->policy_count==2&&t->cpu_count==2);
    sfas_probe_policy *p=t->policies,*q=p+1;
    T(p->id==2&&p->affected_cpus.status==SFAS_PROBE_OK&&!p->affected_cpus.values.n);
    T(p->related_cpus.status==SFAS_PROBE_BAD_DATA&&p->max_khz.status==SFAS_PROBE_BAD_DATA);
    T(p->opp_khz.status==SFAS_PROBE_UNAVAILABLE);
    T(q->id==7&&q->related_cpus.values.n==4&&q->related_cpus.values.v[1]==7);
    T(q->affected_cpus.values.n==3&&q->affected_cpus.values.v[2]==9);
    T(q->opp_khz.values.n==2&&q->opp_khz.values.v[0]==800000&&q->boost_khz.status==SFAS_PROBE_UNAVAILABLE);
    T(q->min_khz.value==750000&&q->max_khz.value==1600000&&q->hw_min_khz.value==600000&&q->hw_max_khz.value==2000000);
    T(t->cpus[0].cpu==0&&t->cpus[0].cluster_id.status==SFAS_PROBE_UNAVAILABLE);
    T(t->cpus[1].cpu==4&&t->cpus[1].cluster_id.value==13&&t->cpus[1].capacity.value==768&&t->cpus[1].package_id.status==SFAS_PROBE_UNAVAILABLE);
    sfas_topology_free(t);sfas_topology_free(NULL);
    sfas_probe_u32s x={0};T(parse_list("1-4294967295",true,&x)==SFAS_PROBE_LIMIT);
    T(parse_list("1,",true,&x)==SFAS_PROBE_BAD_DATA);T(parse_list("5,7",false,&x)==SFAS_PROBE_BAD_DATA);
}
#define TP "trace/events/power/cpu_frequency/"
#define NAME "name: cpu_frequency\nID: 234\nformat:\n"
#define CPU "\tfield:unsigned int cpu_id; offset:16; size:4; signed:0;\n"
#define STATE "\tfield:unsigned int state; offset:24; size:4; signed:0;\n"
static void trace_test(void)
{
    uint32_t id=0;offsets of={0};sfas_probe_error e;
    T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNAVAILABLE);md("trace");md("trace/events");
    T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNSUPPORTED);md("trace/events/power");md("trace/events/power/cpu_frequency");
    put(TP "format",NAME CPU STATE);put(TP "id","234\n");
    T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_OK&&of.a==24&&of.b==16&&id==234);
    put(TP "id","234x");T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_BAD_DATA);
    T(!unlink(TP "id"));T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNAVAILABLE&&e.sys_errno==ENOENT);
    put(TP "format",NAME CPU STATE STATE);T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNSUPPORTED);
    put(TP "format",NAME CPU "field:unsigned int state; offset:9; size:4; signed:0;\n");
    T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNSUPPORTED);
    put(TP "format",NAME CPU "field:long state; offset:8; size:8; signed:1;\n");
    T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNSUPPORTED);
    put(TP "format",NAME CPU);T(trace_desc("trace",&of,&id,&e)==SFAS_PROBE_UNSUPPORTED);
    T(failure(&e,"perf",EACCES)==SFAS_PROBE_DENIED&&e.sys_errno==EACCES);
    T(kernel_error(&e,"BPF",ENOSYS)==SFAS_PROBE_UNSUPPORTED&&e.sys_errno==ENOSYS);
    T(kernel_error(&e,"BPF",EINVAL)==SFAS_PROBE_UNSUPPORTED);
}
/* Exercise the exact instructions passed to BPF_PROG_LOAD, without kernel
 * privileges. Small interpreter for this test's fixed opcode subset ONLY. */
struct vm { struct point values[4][4]; uint32_t emitter, fail; uint64_t now,loss; };
static void run(struct vm *vm,uint32_t target,uint32_t khz)
{
    struct bpf_insn p[64];uint32_t ctx[8]={0};ctx[4]=target;ctx[6]=khz;
    size_t n=make_prog(p,(offsets){24,16},11,12);uint64_t stack[64]={0},r[11]={0};
    r[1]=(uintptr_t)ctx;r[10]=(uintptr_t)(stack+64);
    for(size_t j=0;j<n;j++) {
        struct bpf_insn i=p[j];unsigned d=i.dst_reg,s=i.src_reg;
        T(d<11&&s<11);
        if(i.code==(BPF_LD|BPF_DW|BPF_IMM)){T(i.src_reg==BPF_PSEUDO_MAP_FD&&j+1<n&&!p[j+1].code);r[d]=(unsigned)i.imm;j++;continue;}
        if(i.code==(BPF_JMP|BPF_CALL)){
            uint64_t ret=0;struct pair k={0};
            if(i.imm==BPF_FUNC_get_smp_processor_id)ret=vm->emitter;
            else if(i.imm==BPF_FUNC_ktime_get_ns)ret=vm->now;
            else if(i.imm==BPF_FUNC_map_lookup_elem&&r[1]==12){T(!*(uint32_t *)(uintptr_t)r[2]);ret=(uintptr_t)&vm->loss;}
            else { T(r[1]==11);memcpy(&k,(void *)(uintptr_t)r[2],sizeof(k));T(k.target<4&&k.emitter<4);
                struct point *v=&vm->values[k.target][k.emitter];
                if(i.imm==BPF_FUNC_map_lookup_elem)ret=v->count?(uintptr_t)v:0;
                else {T(i.imm==BPF_FUNC_map_update_elem&&r[4]==BPF_ANY);
                    if(vm->fail)ret=(uint64_t)-ENOMEM;else memcpy(v,(void *)(uintptr_t)r[3],sizeof(*v));}}
            for(unsigned k1=1;k1<=5;k1++)r[k1]=UINT64_MAX;
            r[0]=ret;continue;
        }
        if(i.code==(BPF_JMP|BPF_EXIT)){T(r[0]==1);return;}
        if(i.code==(BPF_JMP|BPF_JEQ|BPF_K)){if(r[d]==(uint32_t)i.imm){T(i.off>=0&&j+1+i.off<n);j+=(size_t)i.off;}continue;}
        if(i.code==(BPF_ALU64|BPF_MOV|BPF_K)){r[d]=(uint64_t)(int64_t)i.imm;continue;}
        if(i.code==(BPF_ALU64|BPF_MOV|BPF_X)){r[d]=r[s];continue;}
        if(i.code==(BPF_ALU64|BPF_ADD|BPF_K)){r[d]+=(uint64_t)(int64_t)i.imm;continue;}
        if(i.code==(BPF_STX|BPF_XADD|BPF_DW)){T(r[d]==(uintptr_t)&vm->loss);vm->loss+=r[s];continue;}
        size_t sz=BPF_SIZE(i.code)==BPF_W?4:8;uint64_t tmp;
        if(BPF_CLASS(i.code)==BPF_LDX){tmp=0;memcpy(&tmp,(void *)(uintptr_t)(r[s]+i.off),sz);r[d]=tmp;}
        else {T(BPF_CLASS(i.code)==BPF_ST||BPF_CLASS(i.code)==BPF_STX);tmp=BPF_CLASS(i.code)==BPF_ST?(uint32_t)i.imm:r[s];
            memcpy((void *)(uintptr_t)(r[d]+i.off),&tmp,sz);}
    }
    T(0);
}
static void freq_test(void)
{
    struct vm v={0};sfas_probe_freq_sample x={0};
    T(aggregate(v.values[2],4,&x)==SFAS_PROBE_NO_EVENT&&!x.count);
    v.emitter=1;v.now=10;run(&v,2,1100);v.now=20;run(&v,2,1100);
    v.emitter=3;v.now=25;run(&v,2,777);v.now=30;run(&v,0,999);
    T(aggregate(v.values[2],4,&x)==SFAS_PROBE_OK&&x.count==3&&x.timestamp_ns==25&&x.khz==777);
    T(aggregate(v.values[0],4,&x)==SFAS_PROBE_OK&&x.count==1&&x.timestamp_ns==30&&x.khz==999);
    T(aggregate(v.values[3],4,&x)==SFAS_PROBE_NO_EVENT);
    v.fail=1;run(&v,2,888);T(v.loss==1&&v.values[2][3].khz==777);
    T(sfas_freq_read(NULL,0,&x,NULL)==SFAS_PROBE_BAD_ARG&&!x.count);
    sfas_freq_close(NULL);
}
int main(void)
{
    char root[]="/tmp/sfas-probe-fixture-XXXXXX";T(mkdtemp(root));T(!chdir(root));
    topology_test();trace_test();freq_test();T(!chdir("/"));T(!nftw(root,rm_one,8,FTW_DEPTH|FTW_PHYS));
    puts("PASS topology, format/status, generated eBPF, report aggregation and loss fixtures");return 0;
}
