#define _GNU_SOURCE 1
#include "sfas_queue.h"
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/bpf.h>
#include <linux/perf_event.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

enum { Q_OK, Q_DENIED, Q_UNSUPPORTED, Q_LOST, Q_MISSING, Q_UNAVAILABLE, Q_INVALID, Q_READ };
const char *sfas_queue_status(int rc)
{
    static const char *const names[]={"attached","denied","unsupported","identity_lost",
        "missing_symbol","unavailable","invalid","read_error"};
    return (unsigned)rc < sizeof(names)/sizeof(*names) ? names[rc] : "invalid";
}
static int failure(int e, int fallback)
{
    switch (e) {
    case EACCES: case EPERM: return Q_DENIED;
    case ENOSYS: case EINVAL: case ENOTTY: case EOPNOTSUPP: case E2BIG: return Q_UNSUPPORTED;
    case ESRCH: return Q_LOST;
    default: return fallback;
    }
}

/* Single ANativeWindow dispatch entry. Never attach an overload in addition. */
static const char symbol[]="_ZN7android7Surface16hook_queueBufferEP13ANativeWindowP19ANativeWindowBufferi";
static int fits(size_t n, uint64_t pos, uint64_t len)
{ return pos<=n && len<=n-pos; }

/* Only ELF metadata, no dlopen, addresses, relocations or guessed offsets. */
static int resolve(const unsigned char *b, size_t n, uint64_t *offset)
{
    Elf64_Ehdr h;
    if (n<sizeof h) return Q_UNSUPPORTED;
    memcpy(&h,b,sizeof h);
    if (memcmp(h.e_ident,ELFMAG,SELFMAG) || h.e_ident[EI_CLASS]!=ELFCLASS64 ||
        h.e_ident[EI_DATA]!=ELFDATA2LSB || h.e_ident[EI_VERSION]!=EV_CURRENT ||
        h.e_type!=ET_DYN || h.e_machine!=EM_AARCH64 || h.e_version!=EV_CURRENT ||
        h.e_ehsize!=sizeof h || h.e_shentsize!=sizeof(Elf64_Shdr) ||
        h.e_phentsize!=sizeof(Elf64_Phdr) || !h.e_phnum || h.e_phnum>256 ||
        !h.e_shnum || h.e_shnum>4096 || !fits(n,h.e_phoff,h.e_phnum*sizeof(Elf64_Phdr)) ||
        !fits(n,h.e_shoff,h.e_shnum*sizeof(Elf64_Shdr))) return Q_UNSUPPORTED;
    const unsigned char *sections=b+h.e_shoff;
    int seen=0, found=0;
    uint64_t result=0;
    for (unsigned i=0;i<h.e_shnum;i++) {
        Elf64_Shdr syms, strings;
        memcpy(&syms,sections+i*sizeof syms,sizeof syms);
        if (syms.sh_type!=SHT_DYNSYM) continue;
        if (seen++ || syms.sh_link>=h.e_shnum || syms.sh_entsize!=sizeof(Elf64_Sym) ||
            syms.sh_size%sizeof(Elf64_Sym) || !fits(n,syms.sh_offset,syms.sh_size)) return Q_UNSUPPORTED;
        memcpy(&strings,sections+syms.sh_link*sizeof strings,sizeof strings);
        if (strings.sh_type!=SHT_STRTAB || !fits(n,strings.sh_offset,strings.sh_size)) return Q_UNSUPPORTED;
        for (size_t j=0;j<syms.sh_size;j+=sizeof(Elf64_Sym)) {
            Elf64_Sym s;
            memcpy(&s,b+syms.sh_offset+j,sizeof s);
            if (!fits(strings.sh_size,s.st_name,sizeof symbol) ||
                memcmp(b+strings.sh_offset+s.st_name,symbol,sizeof symbol)) continue;
            if (ELF64_ST_TYPE(s.st_info)!=STT_FUNC || ELF64_ST_BIND(s.st_info)!=STB_GLOBAL ||
                !s.st_shndx || s.st_shndx>=h.e_shnum) continue;
            if (found || (s.st_value&3) || s.st_size<4) return Q_UNSUPPORTED;
            for (unsigned k=0;k<h.e_phnum;k++) {
                Elf64_Phdr p;
                memcpy(&p,b+h.e_phoff+k*sizeof p,sizeof p);
                if (p.p_type!=PT_LOAD || !(p.p_flags&PF_X) || s.st_value<p.p_vaddr) continue;
                uint64_t delta=s.st_value-p.p_vaddr;
                if (delta>=p.p_filesz) continue;
                if (found || (p.p_flags&PF_W) || p.p_filesz>p.p_memsz ||
                    !fits(n,p.p_offset,p.p_filesz) || s.st_size>p.p_filesz-delta) return Q_UNSUPPORTED;
                result=p.p_offset+delta;
                if (!result || (result&3)) return Q_UNSUPPORTED;
                found=1;
            }
            if (!found) return Q_UNSUPPORTED;
        }
    }
    if (!found) return Q_MISSING;
    *offset=result;
    return Q_OK;
}
static int library(int fd, uint64_t *offset)
{
    struct stat st;
    if (fstat(fd,&st)<0) return failure(errno,Q_UNAVAILABLE);
    if (!S_ISREG(st.st_mode) || st.st_uid!=0 || (st.st_mode&022) ||
        st.st_size<=0 || st.st_size>64*1024*1024) return Q_UNSUPPORTED;
    size_t n=(size_t)st.st_size;
    void *b=mmap(NULL,n,PROT_READ,MAP_PRIVATE,fd,0);
    if (b==MAP_FAILED) return failure(errno,Q_UNAVAILABLE);
    int rc=resolve(b,n,offset);
    munmap(b,n);
    return rc;
}

/* One preallocated slot per possible CPU, updated only on that CPU. */
struct row { uint64_t count, ns; };
_Static_assert(sizeof(struct row)==16,"percpu stride");
struct sfas_queue {
    int pidfd, perf, map, error;
    uint32_t pid;
    uint64_t ticks;
    unsigned cpus;
};
static int text(const char *path, char *s, size_t cap, int missing)
{
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if (fd<0) return failure(errno,missing);
    size_t used=0;
    int rc=Q_OK;
    while (used<cap) {
        ssize_t len=read(fd,s+used,cap-used);
        if (len<0 && errno==EINTR) continue;
        if (len<0) { rc=failure(errno,missing); break; }
        if (!len) break;
        used+=(size_t)len;
    }
    close(fd);
    if (rc) return rc;
    if (!used || used==cap || memchr(s,0,used)) return missing;
    s[used]=0;
    return Q_OK;
}
static int number(const char **p, uint64_t *out)
{
    if (**p<'0' || **p>'9') return 0;
    char *end;
    errno=0;
    *out=strtoull(*p,&end,10);
    *p=end;
    return !errno;
}
static int same_process(const char *s, uint32_t pid, uint64_t ticks)
{
    uint64_t v;
    if (!number(&s,&v) || v!=pid || strncmp(s," (",2)) return 0;
    s=strrchr(s,')'); /* comm may itself contain ')' or a newline */
    if (!s || s[1]!=' ' || !s[2] || strchr("ZXx",s[2]) || s[3]!=' ') return 0;
    s+=4;
    for (unsigned field=4;field<22;field++) {
        if (*s=='-') s++;
        if (!number(&s,&v) || *s++!=' ') return 0;
    }
    return number(&s,&v) && v==ticks && (*s==' ' || *s=='\n' || !*s);
}
static int alive(int pidfd)
{
    struct pollfd p={.fd=pidfd,.events=POLLIN};
    int rc;
    do { rc=poll(&p,1,0); } while (rc<0 && errno==EINTR);
    return rc==0 ? Q_OK : Q_LOST;
}
static int identity(const sfas_queue *q)
{
    char path[48], buf[4096];
    snprintf(path,sizeof path,"/proc/%u/stat",q->pid);
    int rc=text(path,buf,sizeof buf,Q_LOST);
    if (rc) return rc;
    return same_process(buf,q->pid,q->ticks) ? alive(q->pidfd) : Q_LOST;
}

#define INS(c,d,s,o,i) { .code=(c),.dst_reg=(d),.src_reg=(s),.off=(o),.imm=(i) }
#define HELPER(f) INS(BPF_JMP|BPF_CALL,0,0,0,BPF_FUNC_##f)
static size_t program(struct bpf_insn *dst, int map, uint32_t pid)
{
    const struct bpf_insn insns[]={
        HELPER(get_current_pid_tgid),
        INS(BPF_ALU64|BPF_RSH|BPF_K,0,0,0,32),
        INS(BPF_JMP|BPF_JNE|BPF_K,0,0,12,(int32_t)pid), /* -> 15 */
        INS(BPF_ST|BPF_MEM|BPF_W,10,0,-4,0),
        INS(BPF_LD|BPF_DW|BPF_IMM,1,BPF_PSEUDO_MAP_FD,0,map), INS(0,0,0,0,0),
        INS(BPF_ALU64|BPF_MOV|BPF_X,2,10,0,0),
        INS(BPF_ALU64|BPF_ADD|BPF_K,2,0,0,-4),
        HELPER(map_lookup_elem),
        INS(BPF_JMP|BPF_JEQ|BPF_K,0,0,5,0), /* -> 15 */
        INS(BPF_ALU64|BPF_MOV|BPF_X,6,0,0,0),
        HELPER(ktime_get_ns),
        INS(BPF_STX|BPF_MEM|BPF_DW,6,0,8,0),
        INS(BPF_ALU64|BPF_MOV|BPF_K,1,0,0,1),
        INS(BPF_STX|BPF_XADD|BPF_DW,6,1,0,0),
        INS(BPF_ALU64|BPF_MOV|BPF_K,0,0,0,1),
        INS(BPF_JMP|BPF_EXIT,0,0,0,0)
    };
    _Static_assert(sizeof insns/sizeof *insns<=32,"program size");
    memcpy(dst,insns,sizeof insns);
    return sizeof insns/sizeof *insns;
}
#undef HELPER
#undef INS

/* Tests replace only the syscall boundary; no live BPF/perf/pidfd calls. */
#ifdef SFAS_QUEUE_MOCK
static int q_bpf(enum bpf_cmd cmd, union bpf_attr *a);
static int q_perf(struct perf_event_attr *a, uint32_t pid);
static int q_pidfd(uint32_t pid);
#else
static int q_bpf(enum bpf_cmd cmd, union bpf_attr *a)
{
#ifdef __NR_bpf
    return (int)syscall(__NR_bpf,cmd,a,sizeof *a);
#else
    (void)cmd; (void)a; errno=ENOSYS; return -1;
#endif
}
static int q_perf(struct perf_event_attr *a, uint32_t pid)
{
#ifdef __NR_perf_event_open
    return (int)syscall(__NR_perf_event_open,a,(int)pid,-1,-1,PERF_FLAG_FD_CLOEXEC);
#else
    (void)a; (void)pid; errno=ENOSYS; return -1;
#endif
}
static int q_pidfd(uint32_t pid)
{
#ifdef __NR_pidfd_open
    return (int)syscall(__NR_pidfd_open,(int)pid,0);
#else
    (void)pid; errno=ENOSYS; return -1;
#endif
}
#endif

static int configuration(sfas_queue *q, uint32_t *type)
{
    char buf[128];
    int rc=text("/sys/bus/event_source/devices/uprobe/type",buf,sizeof buf,Q_UNAVAILABLE);
    if (rc) return rc;
    const char *p=buf;
    uint64_t v;
    if (!number(&p,&v) || v<PERF_TYPE_MAX || v>INT_MAX || (*p && strcmp(p,"\n"))) return Q_UNSUPPORTED;
    *type=(uint32_t)v;
    /* The kernel expands one percpu lookup to all *possible* CPUs, not online. */
    rc=text("/sys/devices/system/cpu/possible",buf,sizeof buf,Q_UNAVAILABLE);
    if (rc) return rc;
    p=buf;
    if (*p++!='0') return Q_UNSUPPORTED;
    v=0;
    if (*p=='-') {
        p++;
        if (!number(&p,&v)) return Q_UNSUPPORTED;
    }
    if (v>=128 || (*p && strcmp(p,"\n"))) return Q_UNSUPPORTED;
    q->cpus=(unsigned)v+1;
    return Q_OK;
}
static int attach(sfas_queue *q, uint32_t type, int lib, uint64_t offset)
{
    char path[48];
    snprintf(path,sizeof path,"/proc/self/fd/%d",lib); /* same inode as parsed */
    struct perf_event_attr ev={0};
    ev.type=type;
    ev.size=PERF_ATTR_SIZE_VER1;
    ev.config1=(uintptr_t)path;
    ev.config2=offset;
    ev.disabled=1; /* counting mode, no perf samples or ring buffer */
    int rc=identity(q);
    if (rc) return rc;
    q->perf=q_perf(&ev,q->pid);
    if (q->perf<0) return failure(errno,Q_UNAVAILABLE);
    if ((rc=identity(q))) return rc;
    union bpf_attr map={0};
    map.map_type=BPF_MAP_TYPE_PERCPU_ARRAY;
    map.key_size=4; map.value_size=sizeof(struct row); map.max_entries=1;
    q->map=q_bpf(BPF_MAP_CREATE,&map);
    if (q->map<0) return failure(errno,Q_UNAVAILABLE);
    struct bpf_insn insns[32];
    union bpf_attr load={0};
    load.prog_type=BPF_PROG_TYPE_KPROBE; /* kernel ABI also for uprobes */
    load.insn_cnt=(uint32_t)program(insns,q->map,q->pid);
    load.insns=(uintptr_t)insns;
    load.license=(uintptr_t)"GPL";
    int prog=q_bpf(BPF_PROG_LOAD,&load);
    if (prog<0) return failure(errno,Q_UNAVAILABLE);
    rc=identity(q);
    if (!rc && ioctl(q->perf,PERF_EVENT_IOC_SET_BPF,prog)<0) rc=failure(errno,Q_UNAVAILABLE);
    close(prog);
    if (rc) return rc;
    if ((rc=identity(q))) return rc;
    if (ioctl(q->perf,PERF_EVENT_IOC_ENABLE,0)<0) return failure(errno,Q_UNAVAILABLE);
    return identity(q);
}
static int stop(sfas_queue *q, int rc)
{
    if (q->perf>=0) close(q->perf);
    if (q->map>=0) close(q->map);
    if (q->pidfd>=0) close(q->pidfd);
    q->perf=q->map=q->pidfd=-1;
    q->error=rc;
    return rc;
}
void sfas_queue_close(sfas_queue *q)
{
    if (q) { stop(q,Q_OK); free(q); }
}
int sfas_queue_open(uint32_t pid, uint64_t start_ticks, sfas_queue **out)
{
    if (!out) return Q_INVALID;
    *out=NULL;
    if (pid<=1 || pid>INT_MAX || !start_ticks) return Q_INVALID;
#if !defined(__aarch64__) && !defined(SFAS_QUEUE_MOCK)
    return Q_UNSUPPORTED;
#endif
    sfas_queue *q=calloc(1,sizeof *q);
    if (!q) return Q_UNAVAILABLE;
    q->pid=pid; q->ticks=start_ticks;
    q->perf=q->map=-1;
    q->pidfd=q_pidfd(pid);
    int rc=q->pidfd<0 ? failure(errno,Q_UNAVAILABLE) : identity(q);
    uint32_t type=0;
    if (!rc) rc=configuration(q,&type);
    if (!rc) {
        int lib=open("/system/lib64/libgui.so",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
        if (lib<0) rc=failure(errno,Q_UNAVAILABLE);
        else {
            uint64_t offset=0;
            rc=library(lib,&offset);
            if (!rc) rc=attach(q,type,lib,offset);
            close(lib);
        }
    }
    if (rc) sfas_queue_close(q);
    else *out=q;
    return rc;
}
static int snapshot(const sfas_queue *q, sfas_queue_sample *out)
{
    struct row rows[2][128]={0};
    uint32_t key=0;
    union bpf_attr a={0};
    a.map_fd=(uint32_t)q->map; a.key=(uintptr_t)&key;
    for (unsigned j=0;j<4;j++) {
        struct row *r=rows[j%2];
        a.value=(uintptr_t)r;
        if (q_bpf(BPF_MAP_LOOKUP_ELEM,&a)<0) return failure(errno,Q_READ);
        if (!j || memcmp(rows[0],rows[1],q->cpus*sizeof *r)) continue;
        sfas_queue_sample result={0};
        for (unsigned i=0;i<q->cpus;i++) {
            if ((!r[i].count)!=(!r[i].ns) || UINT64_MAX-result.count<r[i].count) return Q_READ;
            result.count+=r[i].count;
            result.by_cpu[i]=r[i].count;
            if (r[i].ns>result.last_ns) result.last_ns=r[i].ns;
        }
        *out=result;
        return Q_OK;
    }
    return Q_READ;
}
int sfas_queue_read(sfas_queue *q, sfas_queue_sample *out)
{
    if (!out) return Q_INVALID;
    *out=(sfas_queue_sample){0};
    if (!q) return Q_INVALID;
    if (q->error) return q->error;
    int rc=alive(q->pidfd);
    sfas_queue_sample tmp;
    if (!rc) rc=snapshot(q,&tmp);
    if (!rc) rc=identity(q);
    if (rc) return stop(q,rc);
    *out=tmp;
    return Q_OK;
}
