#define _GNU_SOURCE 1
#include "sfas_probe.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/bpf.h>
#include <linux/perf_event.h>
#include <sched.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define CPU_ROOT "/sys/devices/system/cpu"
#define ITEM_CAP 16384u
#define TEXT_CAP (128u * 1024u)
typedef struct { uint32_t a, b; } offsets;
static sfas_probe_rc report(sfas_probe_error *e, sfas_probe_rc s, int n, const char *fmt, ...)
{
    if (e) {
        e->sys_errno = n;
        va_list ap; va_start(ap, fmt);
        vsnprintf(e->detail, sizeof(e->detail), fmt, ap); va_end(ap);
    }
    return s;
}
static sfas_probe_rc system_status(int n)
{
    switch (n) {
    case EPERM: case EACCES: return SFAS_PROBE_DENIED;
    case ENOENT: case ENOTDIR: case ENODEV: case ENXIO: return SFAS_PROBE_UNAVAILABLE;
    case ENOSYS: case EOPNOTSUPP: case ENOTTY: return SFAS_PROBE_UNSUPPORTED;
    case E2BIG: case EOVERFLOW: case ENAMETOOLONG: return SFAS_PROBE_LIMIT;
    default: return SFAS_PROBE_IO;
    }
}
static sfas_probe_rc failure(sfas_probe_error *e, const char *what, int n)
{ return report(e, system_status(n), n, "%s: %s", what, strerror(n)); }
const char *sfas_probe_status_name(sfas_probe_rc s)
{
    static const char *const names[] = {"ok", "no_event", "denied", "unsupported",
        "unavailable", "bad_data", "bad_arg", "limit", "io"};
    return (unsigned)s < sizeof(names)/sizeof(*names) ? names[s] : "unknown";
}
/* User supplied root is opened once. openat follows normal sysfs links. */
static sfas_probe_rc text_at(int d, const char *path, char **out, sfas_probe_error *e)
{
    *out = NULL;
    int fd = openat(d, path, O_RDONLY|O_CLOEXEC);
    if (fd < 0) return failure(e, path, errno);
    size_t n = 0, cap = 512;
    char *v = NULL;
    sfas_probe_rc s;
    for (;;) {
        char *q = realloc(v, cap + 1);
        if (!q) { s = failure(e, "realloc", ENOMEM); break; }
        v = q;
        while (n < cap) {
            ssize_t r = read(fd, v+n, cap-n);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0) { s = failure(e, path, errno); goto end; }
            if (!r) {
                if (memchr(v, 0, n)) { s=report(e,SFAS_PROBE_BAD_DATA,0,"NUL in %s",path); goto end; }
                v[n]=0; *out=v; v=NULL; s=SFAS_PROBE_OK; goto end;
            }
            n += (size_t)r;
        }
        if (cap == TEXT_CAP) { s=report(e,SFAS_PROBE_LIMIT,0,"%s is too long",path); break; }
        cap *= 2;
    }
end:
    free(v); close(fd); return s;
}
static bool decimal(const char **p, uint32_t *out)
{
    const char *s=*p; uint32_t n=0;
    if (*s<'0'||*s>'9') return false;
    do { unsigned k=(unsigned)(*s-'0'); if (n>(UINT32_MAX-k)/10) return false;
         n=n*10+k; ++s; } while (*s>='0'&&*s<='9');
    *out=n; *p=s; return true;
}
static void ws(const char **p) { while (isspace((unsigned char)**p)) ++*p; }
static int cmp_u32(const void *a,const void *b)
{ uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b; return (x>y)-(x<y); }
static sfas_probe_rc push(sfas_probe_u32s *v, size_t *cap, uint32_t k)
{
    if (v->n == ITEM_CAP) return SFAS_PROBE_LIMIT;
    if (v->n == *cap) {
        size_t n=*cap ? *cap*2:8;
        uint32_t *p=realloc(v->v,n*sizeof(*p)); if (!p) return SFAS_PROBE_IO;
        v->v=p; *cap=n;
    }
    v->v[v->n++]=k; return SFAS_PROBE_OK;
}
static void unique(sfas_probe_u32s *v)
{
    if (v->n < 2) return;
    qsort(v->v,v->n,sizeof(*v->v),cmp_u32); size_t j=1;
    for (size_t i=1;i<v->n;i++) if (v->v[i]!=v->v[j-1]) v->v[j++]=v->v[i];
    v->n=j;
}
/* CPU attributes: kernel cpulist (0-3,6) or cpufreq's space-separated ids.
 * Frequency tables: whitespace-separated positive integers, never synthesized. */
static sfas_probe_rc parse_list(const char *p, bool cpus, sfas_probe_u32s *out)
{
    size_t cap=0; sfas_probe_u32s v={0}; sfas_probe_rc s=SFAS_PROBE_BAD_DATA;
    ws(&p);
    while (*p) {
        uint32_t a,b; if (!decimal(&p,&a) || (!cpus&&!a)) goto bad;
        b=a;
        if (cpus && *p=='-') { ++p; if (!decimal(&p,&b) || b<a) goto bad; }
        if ((uint64_t)b-a+1 > ITEM_CAP-v.n) { s=SFAS_PROBE_LIMIT; goto bad; }
        for (uint32_t i=a;;i++) { sfas_probe_rc t=push(&v,&cap,i); if (t) {s=t;goto bad;} if(i==b)break; }
        const char *old=p; ws(&p);
        if (cpus && *p==',') { ++p; ws(&p); if (!*p) goto bad; }
        else if (*p && p==old) goto bad;
    }
    unique(&v); *out=v; return SFAS_PROBE_OK;
bad: free(v.v); return s;
}
static sfas_probe_list list_at(int d,const char *path,bool cpus)
{
    char *p; sfas_probe_list l={0}; l.status=text_at(d,path,&p,NULL);
    if (!l.status) { l.status=parse_list(p,cpus,&l.values); free(p); }
    return l;
}
static sfas_probe_number number_at(int d,const char *path,bool id,bool positive)
{
    char *buf; sfas_probe_number r={0}; r.status=text_at(d,path,&buf,NULL);
    if (r.status) return r;
    const char *p=buf; ws(&p);
    if (id && !strncmp(p,"-1",2)) { p+=2; ws(&p); r.status=*p ? SFAS_PROBE_BAD_DATA:SFAS_PROBE_UNAVAILABLE; }
    else if (!decimal(&p,&r.value) || (positive && !r.value)) r.status=SFAS_PROBE_BAD_DATA;
    else { ws(&p); if (*p) r.status=SFAS_PROBE_BAD_DATA; }
    if (r.status) r.value=0;
    free(buf); return r;
}
static sfas_probe_rc scan_dirs(int fd, const char *prefix,sfas_probe_u32s *out,sfas_probe_error *e)
{
    int cp=openat(fd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(cp<0) return failure(e,"open directory",errno);
    DIR *d=fdopendir(cp); if(!d){int n=errno;close(cp);return failure(e,"fdopendir",n);}
    size_t len=strlen(prefix),cap=0; sfas_probe_rc s=SFAS_PROBE_OK;
    for (;;) {
        errno=0; struct dirent *f=readdir(d);
        if(!f){ if(errno)s=failure(e,"readdir",errno);break; }
        if(strncmp(f->d_name,prefix,len))continue;
        const char *p=f->d_name+len; uint32_t id;
        if(!decimal(&p,&id)||*p)continue;
        struct stat st; if (fstatat(fd,f->d_name,&st,0)<0) {s=failure(e,f->d_name,errno);break;}
        if(!S_ISDIR(st.st_mode))continue;
        s=push(out,&cap,id); if(s){report(e,s,s==SFAS_PROBE_IO?ENOMEM:0,"enumerating %s",prefix);break;}
    }
    closedir(d); if(!s)unique(out); return s;
}

void sfas_topology_free(sfas_probe_topology *t)
{
    if(!t)return;
    for(size_t i=0;i<t->policy_count;i++) {
        sfas_probe_policy *p=t->policies+i;
        free(p->related_cpus.values.v); free(p->affected_cpus.values.v);
        free(p->opp_khz.values.v); free(p->boost_khz.values.v);
    }
    free(t->policies); free(t->cpus); free(t);
}
sfas_probe_rc sfas_topology_read(const char *root,sfas_probe_topology **out,sfas_probe_error *e)
{
    if(!out)return report(e,SFAS_PROBE_BAD_ARG,0,"null output");
    *out=NULL; if(!root)root=CPU_ROOT;
    int d=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(d<0)return failure(e,root,errno);
    int f=openat(d,"cpufreq",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(f<0){int n=errno;close(d);return failure(e,"cpufreq",n);}
    sfas_probe_u32s pids={0},cids={0}; sfas_probe_topology *t=NULL;
    sfas_probe_rc s=scan_dirs(f,"policy",&pids,e);
    if(s)goto end;
    if(!pids.n){s=report(e,SFAS_PROBE_UNAVAILABLE,0,"no policyN in cpufreq");goto end;}
    if((s=scan_dirs(d,"cpu",&cids,e)))goto end;
    t=calloc(1,sizeof(*t)); if(!t)goto nomem;
    t->policies=calloc(pids.n,sizeof(*t->policies)); if(!t->policies)goto nomem;
    t->policy_count=pids.n;
    if(cids.n){t->cpus=calloc(cids.n,sizeof(*t->cpus));if(!t->cpus)goto nomem;}
    t->cpu_count=cids.n;
    for(size_t i=0;i<pids.n;i++) {
        char name[40]; sfas_probe_policy *p=t->policies+i; p->id=pids.v[i];
        snprintf(name,sizeof(name),"policy%u",p->id);
        int pd=openat(f,name,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
        if(pd<0){s=failure(e,name,errno);goto end;}
        p->related_cpus=list_at(pd,"related_cpus",true);
        p->affected_cpus=list_at(pd,"affected_cpus",true);
        p->opp_khz=list_at(pd,"scaling_available_frequencies",false);
        p->boost_khz=list_at(pd,"scaling_boost_frequencies",false);
        p->min_khz=number_at(pd,"scaling_min_freq",false,true);
        p->max_khz=number_at(pd,"scaling_max_freq",false,true);
        p->hw_min_khz=number_at(pd,"cpuinfo_min_freq",false,true);
        p->hw_max_khz=number_at(pd,"cpuinfo_max_freq",false,true);
        close(pd);
    }
    for(size_t i=0;i<cids.n;i++) {
        char path[64]; sfas_probe_cpu_info *c=t->cpus+i; c->cpu=cids.v[i];
        snprintf(path,sizeof(path),"cpu%u/topology/cluster_id",c->cpu);
        c->cluster_id=number_at(d,path,true,false);
        snprintf(path,sizeof(path),"cpu%u/topology/physical_package_id",c->cpu);
        c->package_id=number_at(d,path,true,false);
        snprintf(path,sizeof(path),"cpu%u/cpu_capacity",c->cpu);
        c->capacity=number_at(d,path,false,true);
    }
    *out=t;t=NULL;s=report(e,SFAS_PROBE_OK,0,"cpufreq snapshot");goto end;
nomem: s=failure(e,"calloc",ENOMEM);
end: sfas_topology_free(t);free(pids.v);free(cids.v);close(f);close(d);return s;
}

/* Validate exactly the two fields read by our generated LDXW instructions;
 * never assume the common_* header size or a vmlinux BTF layout. */
static bool part(char **p,const char *tag,uint32_t *x)
{
    char *s=*p; while(isspace((unsigned char)*s))s++;
    size_t n=strlen(tag); if(strncmp(s,tag,n))return false;
    const char *v=s+n;ws(&v);if(!decimal(&v,x))return false;ws(&v);
    if(*v!=';')return false;
    *p=(char *)v+1;return true;
}
static sfas_probe_rc format_offsets(char *text,offsets *off,sfas_probe_error *e)
{
    bool named=false,state=false,cpu=false; char *save=NULL;
    for(char *s=strtok_r(text,"\n",&save);s;s=strtok_r(NULL,"\n",&save)) {
        while(isspace((unsigned char)*s))s++;
        if(!strncmp(s,"name:",5)) { const char *v=s+5;ws(&v);
            if(strncmp(v,"cpu_frequency",13))goto unsupported;
            v+=13;ws(&v);if(*v||named)goto unsupported;named=true;continue; }
        if(strncmp(s,"field:",6))continue;
        char *decl=s+6,*semi=strchr(decl,';');if(!semi)goto unsupported;
        *semi=0; char *last=semi;while(last>decl&&isspace((unsigned char)last[-1]))--last;
        *last=0; char *field=last;while(field>decl&&!isspace((unsigned char)field[-1]))--field;
        bool a=!strcmp(field,"state"); if(!a&&strcmp(field,"cpu_id"))continue;
        char *type=decl;while(isspace((unsigned char)*type))++type;
        char *stop=field;while(stop>type&&isspace((unsigned char)stop[-1]))--stop;*stop=0;
        if(strcmp(type,"unsigned int")&&strcmp(type,"u32")&&strcmp(type,"__u32")&&strcmp(type,"uint32_t"))goto unsupported;
        uint32_t pos,size,sign;char *rest=semi+1;
        if(!part(&rest,"offset:",&pos)||!part(&rest,"size:",&size)||!part(&rest,"signed:",&sign)||
           size!=4||sign!=0||pos<8||pos>32764||(pos%4))goto unsupported;
        if(a){if(state)goto unsupported;state=true;off->a=pos;}
        else {if(cpu)goto unsupported;cpu=true;off->b=pos;}
    }
    if(named&&state&&cpu&&off->a!=off->b)return SFAS_PROBE_OK;
unsupported: return report(e,SFAS_PROBE_UNSUPPORTED,0,"unsupported power:cpu_frequency format (need aligned unsigned u32 state, cpu_id)");
}
static sfas_probe_rc trace_desc(const char *root,offsets *off,uint32_t *id,sfas_probe_error *e)
{
    char path[256];snprintf(path,sizeof(path),"%s/events/power/cpu_frequency",root);
    int d=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(d<0) {
        int n=errno;
        if(n==ENOENT||n==ENOTDIR) {
            snprintf(path,sizeof(path),"%s/events",root);
            int q=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
            if(q>=0){close(q);return report(e,SFAS_PROBE_UNSUPPORTED,n,"%s has no power:cpu_frequency",path);}
            return failure(e,path,errno);
        }
        return failure(e,path,n);
    }
    char *buf=NULL;sfas_probe_rc s=text_at(d,"format",&buf,e);
    if(!s){s=format_offsets(buf,off,e);free(buf);}
    if(!s){s=text_at(d,"id",&buf,e);if(!s){const char *p=buf;ws(&p);
        bool valid=decimal(&p,id)&&*id;ws(&p);
        if(!valid||*p)s=report(e,SFAS_PROBE_BAD_DATA,0,"invalid cpu_frequency/id");
        free(buf);}}
    close(d);return s;
}

/* One immutable hash value per (event target, emitting CPU). The ordinary
 * non-percpu htab replaces a value under RCU instead of overwriting it.
 * Each pair has one non-recursive trace-BPF writer on its emitting CPU. */
struct pair { uint32_t target, emitter; };
struct point { uint64_t count, ns; uint32_t khz, pad; };
_Static_assert(sizeof(struct point)==24 && sizeof(struct pair)==8,"map ABI");
struct sfas_probe_freq_monitor { int map,loss,prog,perf; sfas_probe_u32s possible; };
#define I(c,d,s,o,i) ((struct bpf_insn){.code=(c),.dst_reg=(d),.src_reg=(s),.off=(o),.imm=(i)})
#define MOV(d,s) I(BPF_ALU64|BPF_MOV|BPF_X,d,s,0,0)
#define NUM(d,v) I(BPF_ALU64|BPF_MOV|BPF_K,d,0,0,v)
#define ADD(d,v) I(BPF_ALU64|BPF_ADD|BPF_K,d,0,0,v)
#define LD(w,d,s,o) I(BPF_LDX|BPF_MEM|(w),d,s,o,0)
#define ST(w,d,o,v) I(BPF_ST|BPF_MEM|(w),d,0,o,v)
#define STX(w,d,o,r) I(BPF_STX|BPF_MEM|(w),d,r,o,0)
#define CALL(f) I(BPF_JMP|BPF_CALL,0,0,0,BPF_FUNC_##f)
#define MAP(d,fd) I(BPF_LD|BPF_DW|BPF_IMM,d,BPF_PSEUDO_MAP_FD,0,fd),I(0,0,0,0,0)
#define JEQ(r,k,o) I(BPF_JMP|BPF_JEQ|BPF_K,r,0,o,k)
/* Stack: [-8,-1] key, [-32,-9] value, [-36,-33] loss array key. */
static size_t make_prog(struct bpf_insn *dst,offsets off,int map,int loss)
{
    const struct bpf_insn v[]={
        LD(BPF_W,6,1,(int16_t)off.a), LD(BPF_W,7,1,(int16_t)off.b),
        STX(BPF_W,10,-8,7), CALL(get_smp_processor_id), STX(BPF_W,10,-4,0),
        CALL(ktime_get_ns), STX(BPF_DW,10,-24,0), STX(BPF_W,10,-16,6),ST(BPF_W,10,-12,0),
        MAP(1,map), MOV(2,10),ADD(2,-8), CALL(map_lookup_elem),
        NUM(6,0), JEQ(0,0,1),LD(BPF_DW,6,0,0),ADD(6,1),STX(BPF_DW,10,-32,6),
        MAP(1,map),MOV(2,10),ADD(2,-8),MOV(3,10),ADD(3,-32),NUM(4,BPF_ANY),CALL(map_update_elem),
        JEQ(0,0,9), ST(BPF_W,10,-36,0),MAP(1,loss),MOV(2,10),ADD(2,-36),CALL(map_lookup_elem),
        JEQ(0,0,2),NUM(1,1),I(BPF_STX|BPF_XADD|BPF_DW,0,1,0,0),
        NUM(0,1),I(BPF_JMP|BPF_EXIT,0,0,0,0) /* preserve other perf consumers */
    };
    _Static_assert(sizeof(v)/sizeof(*v)<=64,"increase instruction storage");
    memcpy(dst,v,sizeof(v));return sizeof(v)/sizeof(*v);
}
static int bpf_call(enum bpf_cmd cmd, union bpf_attr *a)
{
#ifdef __NR_bpf
    return (int)syscall(__NR_bpf,cmd,a,sizeof(*a));
#else
    (void)cmd;(void)a;errno=ENOSYS;return -1;
#endif
}
static sfas_probe_rc kernel_error(sfas_probe_error *e,const char *where,int n)
{
    return n==EINVAL ? report(e,SFAS_PROBE_UNSUPPORTED,n,"%s rejected by kernel (EINVAL)",where):failure(e,where,n);
}
static int new_map(enum bpf_map_type type,uint32_t key,uint32_t value,uint32_t entries)
{
    union bpf_attr a={0};a.map_type=type;a.key_size=key;a.value_size=value;a.max_entries=entries;
    /* Preallocate the bounded Npossible² hash. Driver tracepoints can run in
     * atomic contexts: allocating on each hot-path update lost events on
     * PLK110 GKI 6.12.69. Leave failure accounting enabled for both modes. */
    return bpf_call(BPF_MAP_CREATE,&a);
}
static int lookup(int map,const void *k,void *v)
{
    union bpf_attr a={0};a.map_fd=(uint32_t)map;a.key=(uintptr_t)k;a.value=(uintptr_t)v;
    return bpf_call(BPF_MAP_LOOKUP_ELEM,&a);
}
static int perf_open(uint32_t id,uint32_t cpu)
{
#ifdef __NR_perf_event_open
    struct perf_event_attr a={0};a.size=PERF_ATTR_SIZE_VER0;a.type=PERF_TYPE_TRACEPOINT;
    a.config=id;a.disabled=1;
    return (int)syscall(__NR_perf_event_open,&a,-1,(int)cpu,-1,PERF_FLAG_FD_CLOEXEC);
#else
    (void)id;(void)cpu;errno=ENOSYS;return -1;
#endif
}
void sfas_freq_close(sfas_probe_freq_monitor *m)
{
    if(!m)return;
    if(m->perf>=0)close(m->perf);
    if(m->prog>=0)close(m->prog);
    if(m->loss>=0)close(m->loss);
    if(m->map>=0)close(m->map);
    free(m->possible.v);free(m);
}
sfas_probe_rc sfas_freq_open(sfas_probe_freq_monitor **out,sfas_probe_error *e)
{
    if(!out)return report(e,SFAS_PROBE_BAD_ARG,0,"null monitor output");
    *out=NULL;offsets off={0};uint32_t id=0;sfas_probe_error a={0},b={0};
    sfas_probe_rc s=trace_desc("/sys/kernel/tracing",&off,&id,&a);
    if(s){sfas_probe_rc t=trace_desc("/sys/kernel/debug/tracing",&off,&id,&b);
        if(t){if(s==SFAS_PROBE_UNAVAILABLE || (s==SFAS_PROBE_DENIED && t!=SFAS_PROBE_UNAVAILABLE)){s=t;a=b;}
            if(e)*e=a;
            return s;}}
    sfas_probe_freq_monitor *m=calloc(1,sizeof(*m));if(!m)return failure(e,"calloc",ENOMEM);
    m->map=m->loss=m->prog=m->perf=-1;
    sfas_probe_list cp=list_at(AT_FDCWD,CPU_ROOT "/possible",true);m->possible=cp.values;
    if(cp.status || !cp.values.n || cp.values.n>128){s=report(e,cp.status ? cp.status : cp.values.n?SFAS_PROBE_LIMIT:SFAS_PROBE_BAD_DATA,
            0,"need a readable possible CPU list with 1..128 entries");goto bad;}
    sfas_probe_list on=list_at(AT_FDCWD,CPU_ROOT "/online",true);
    if(on.status || !on.values.n || on.values.v[0]>INT_MAX){free(on.values.v);
        s=report(e,on.status?on.status:SFAS_PROBE_UNAVAILABLE,0,"no attachable online CPU");goto bad;}
    uint32_t anchor=on.values.v[0];free(on.values.v);
    /* As in libbpf perf_event_open_tracepoint(): one system-wide attachment,
     * not one SET_BPF per CPU (the latter can duplicate every report). */
    m->perf=perf_open(id,anchor);
    if(m->perf<0){s=kernel_error(e,"perf_event_open(power:cpu_frequency)",errno);goto bad;}
    m->map=new_map(BPF_MAP_TYPE_HASH,sizeof(struct pair),sizeof(struct point),(uint32_t)(cp.values.n*cp.values.n));
    if(m->map<0){s=kernel_error(e,"BPF_MAP_CREATE(hash)",errno);goto bad;}
    m->loss=new_map(BPF_MAP_TYPE_ARRAY,4,8,1);
    if(m->loss<0){s=kernel_error(e,"BPF_MAP_CREATE(loss)",errno);goto bad;}
    struct bpf_insn prog[64];union bpf_attr attr={0};char log[4096]={0};
    attr.prog_type=BPF_PROG_TYPE_TRACEPOINT;attr.insn_cnt=(uint32_t)make_prog(prog,off,m->map,m->loss);
    attr.insns=(uintptr_t)prog;attr.license=(uintptr_t)"GPL";
    m->prog=bpf_call(BPF_PROG_LOAD,&attr);
    if(m->prog<0){int original=errno;
        if(original==EACCES || original==EINVAL){attr.log_level=1;attr.log_buf=(uintptr_t)log;attr.log_size=sizeof(log);
            m->prog=bpf_call(BPF_PROG_LOAD,&attr);}
        if(m->prog<0){if(*log){size_t n=strnlen(log,sizeof(log));size_t start=n>160?n-160:0;
            s=report(e,SFAS_PROBE_UNSUPPORTED,original,"trace BPF verifier: %.160s",log+start);}
            else s=kernel_error(e,"BPF_PROG_LOAD(tracepoint)",original);
            goto bad;}}
    if(ioctl(m->perf,PERF_EVENT_IOC_SET_BPF,m->prog)<0){s=kernel_error(e,"PERF_EVENT_IOC_SET_BPF",errno);goto bad;}
    if(ioctl(m->perf,PERF_EVENT_IOC_ENABLE,0)<0){s=kernel_error(e,"PERF_EVENT_IOC_ENABLE",errno);goto bad;}
    *out=m;return report(e,SFAS_PROBE_OK,0,"attached power:cpu_frequency");
bad: sfas_freq_close(m);return s;
}
static sfas_probe_rc aggregate(struct point *p,size_t n,sfas_probe_freq_sample *out)
{
    sfas_probe_freq_sample r={0};
    for(size_t i=0;i<n;i++) if(p[i].count) {
        if(UINT64_MAX-r.count<p[i].count)return SFAS_PROBE_LIMIT;
        r.count+=p[i].count;if(p[i].ns>=r.timestamp_ns){r.timestamp_ns=p[i].ns;r.khz=p[i].khz;}
    }
    *out=r;return r.count?SFAS_PROBE_OK:SFAS_PROBE_NO_EVENT;
}
sfas_probe_rc sfas_freq_read(sfas_probe_freq_monitor *m,uint32_t cpu,sfas_probe_freq_sample *out,sfas_probe_error *e)
{
    if(!out)return report(e,SFAS_PROBE_BAD_ARG,0,"null sample");
    *out=(sfas_probe_freq_sample){0};
    if(!m||!bsearch(&cpu,m->possible.v,m->possible.n,sizeof(cpu),cmp_u32))
        return report(e,SFAS_PROBE_BAD_ARG,0,"invalid monitor or not a possible CPU");
    struct point rows[128]={0};
    for(size_t i=0;i<m->possible.n;i++){ struct pair k={cpu,m->possible.v[i]};
        if(lookup(m->map,&k,rows+i)<0 && errno!=ENOENT)return failure(e,"BPF_MAP_LOOKUP_ELEM(pair)",errno);
    }
    uint32_t zero=0;uint64_t lost=0;
    if(lookup(m->loss,&zero,&lost)<0)return failure(e,"BPF_MAP_LOOKUP_ELEM(loss)",errno);
    if(lost)return report(e,SFAS_PROBE_IO,0,"BPF map update losses: %llu",(unsigned long long)lost);
    sfas_probe_rc s=aggregate(rows,m->possible.n,out);
    return report(e,s,0,"%s",sfas_probe_status_name(s));
}
