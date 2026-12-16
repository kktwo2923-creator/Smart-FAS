/* Standalone TU. Every kernel-facing operation is mocked, even on arm64. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/bpf.h>
#include <linux/perf_event.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int m_open(const char *,int);
static int m_close(int);
static ssize_t m_read(int,void *,size_t);
static int m_stat(int,struct stat *);
static void *m_map(void *,size_t,int,int,int,off_t);
static int m_unmap(void *,size_t);
static int m_poll(struct pollfd *,nfds_t,int);
static int m_ioctl(int,unsigned long,int);
#define SFAS_QUEUE_MOCK 1
#define open m_open
#define close m_close
#define read m_read
#define fstat m_stat
#define mmap m_map
#define munmap m_unmap
#define poll m_poll
#define ioctl m_ioctl
#include "../native/probe/sfas_queue.c"
#undef open
#undef close
#undef read
#undef fstat
#undef mmap
#undef munmap
#undef poll
#undef ioctl

struct image {
    Elf64_Ehdr h;
    Elf64_Phdr ph;
    Elf64_Shdr sh[4];
    Elf64_Sym sym[3];
    char names[128];
    unsigned char code[64];
};
static struct image img;
#define POS(field) offsetof(struct image,field)
static void fixture(void)
{
    img=(struct image){0};
    img.h=(Elf64_Ehdr){.e_type=ET_DYN,.e_machine=EM_AARCH64,.e_version=EV_CURRENT,
        .e_ehsize=sizeof img.h,.e_phoff=POS(ph),.e_phnum=1,.e_phentsize=sizeof img.ph,
        .e_shoff=POS(sh),.e_shnum=4,.e_shentsize=sizeof img.sh[0]};
    memcpy(img.h.e_ident,"\177ELF\2\1\1",7);
    img.ph=(Elf64_Phdr){.p_type=PT_LOAD,.p_flags=PF_R|PF_X,.p_offset=POS(code),
        .p_vaddr=0x5000,.p_filesz=64,.p_memsz=64};
    img.sh[1]=(Elf64_Shdr){.sh_type=SHT_DYNSYM,.sh_entsize=sizeof img.sym[0],
        .sh_link=2,.sh_offset=POS(sym),.sh_size=sizeof img.sym};
    img.sh[2]=(Elf64_Shdr){.sh_type=SHT_STRTAB,.sh_offset=POS(names),.sh_size=sizeof img.names};
    img.sh[3]=(Elf64_Shdr){.sh_type=SHT_PROGBITS,.sh_flags=SHF_ALLOC|SHF_EXECINSTR,
        .sh_offset=POS(code),.sh_addr=0x5000,.sh_size=64};
    img.sym[1]=(Elf64_Sym){.st_info=ELF64_ST_INFO(STB_GLOBAL,STT_FUNC),.st_name=1,
        .st_shndx=3,.st_value=0x500c,.st_size=16};
    strcpy(img.names+1,"_ZN7android7Surface16hook_queueBufferEP13ANativeWindowP19ANativeWindowBufferi");
}
static int parse(void)
{
    uint64_t offset=0;
    int rc=resolve((const unsigned char *)&img,sizeof img,&offset);
    if (!rc) assert(offset==POS(code)+12);
    return rc;
}
static void elf_test(void)
{
    fixture(); assert(parse()==Q_OK);
    uint64_t off=0;
    for (size_t n=0;n<sizeof img;n++) assert(resolve((const unsigned char *)&img,n,&off)!=Q_OK);
    img.h.e_machine=EM_X86_64; assert(parse()==Q_UNSUPPORTED);
    fixture(); img.h.e_phoff=UINT64_MAX; assert(parse()==Q_UNSUPPORTED);
    fixture(); img.sh[1].sh_link=4; assert(parse()==Q_UNSUPPORTED);
    fixture(); img.sym[1].st_name=UINT32_MAX; assert(parse()==Q_MISSING);
    fixture(); img.sym[1].st_shndx=SHN_UNDEF; assert(parse()==Q_MISSING);
    fixture(); img.names[sizeof symbol]='X'; assert(parse()==Q_MISSING);
    fixture(); img.ph.p_flags=PF_R; assert(parse()==Q_UNSUPPORTED);
    fixture(); img.sym[2]=img.sym[1]; assert(parse()==Q_UNSUPPORTED);
    fixture(); img.ph.p_filesz=13; assert(parse()==Q_UNSUPPORTED);
}
#define FIELDS " 1 2 3 4 -5 6 7 8 9 10 11 12 13 14 15 16 17 18 "
static const char statline[]="4321 (name ) )\n) S" FIELDS "123 24\n";
static const char *file_text, *possible="0-7\n";
static unsigned active, enabled, lookups, gone, reject, stale, changing;
static struct row samples[8];
static int take(int fd)
{
    assert(!(active&(1u<<fd)));
    active|=1u<<fd;
    return fd;
}
static int m_close(int fd)
{
    assert(fd>=0 && fd<32 && (active&(1u<<fd)));
    active&=~(1u<<fd);
    return 0;
}
static int m_open(const char *p,int flags)
{
    assert(flags==(O_RDONLY|O_CLOEXEC|O_NOFOLLOW));
    if (!strcmp(p,"/system/lib64/libgui.so")) return take(5);
    if (!strcmp(p,"/proc/4321/stat")) file_text=stale ? "4321 (x) S" FIELDS "124\n" : statline;
    else if (!strcmp(p,"/sys/bus/event_source/devices/uprobe/type")) file_text="17\n";
    else { assert(!strcmp(p,"/sys/devices/system/cpu/possible")); file_text=possible; }
    return take(6);
}
static ssize_t m_read(int fd,void *buf,size_t n)
{
    assert(fd==6 && strlen(file_text)<n);
    size_t len=strlen(file_text);
    memcpy(buf,file_text,len); file_text="";
    return (ssize_t)len;
}
static int m_stat(int fd, struct stat *s)
{
    assert(fd==5);
    *s=(struct stat){.st_mode=S_IFREG|0644,.st_size=sizeof img}; return 0;
}
static void *m_map(void *p,size_t n,int prot,int flags,int fd,off_t off)
{
    assert(!p && n==sizeof img && prot==PROT_READ && flags==MAP_PRIVATE && fd==5 && !off);
    return &img;
}
static int m_unmap(void *p,size_t n){ assert(p==&img && n==sizeof img); return 0; }
static int m_poll(struct pollfd *p,nfds_t n,int ms)
{ assert(n==1 && !ms && p->fd==7 && p->events==POLLIN); return (int)gone; }
static int q_pidfd(uint32_t pid){ assert(pid==4321); return take(7); }
static int q_perf(struct perf_event_attr *a,uint32_t pid)
{
    assert(pid==4321 && a->type==17 && a->disabled && !a->inherit && !a->config);
    assert(!strcmp((const char *)(uintptr_t)a->config1,"/proc/self/fd/5"));
    assert(a->config2==POS(code)+12);
    if (reject==1) { errno=EPERM; return -1; }
    if (reject==2) gone=1;
    return take(8);
}
static int q_bpf(enum bpf_cmd cmd, union bpf_attr *a)
{
    if (cmd==BPF_MAP_CREATE) {
        assert(a->map_type==BPF_MAP_TYPE_PERCPU_ARRAY && a->max_entries==1 &&
               a->key_size==4 && a->value_size==16);
        return take(9);
    }
    if (cmd==BPF_PROG_LOAD) {
        const struct bpf_insn *v=(const struct bpf_insn *)(uintptr_t)a->insns;
        assert(a->prog_type==BPF_PROG_TYPE_KPROBE && a->insn_cnt==17);
        assert(v[0].imm==BPF_FUNC_get_current_pid_tgid && v[1].imm==32);
        assert(v[2].code==(BPF_JMP|BPF_JNE|BPF_K) && v[2].imm==4321 && 3+v[2].off==15);
        assert(v[4].src_reg==BPF_PSEUDO_MAP_FD && v[4].imm==9);
        assert(v[8].imm==BPF_FUNC_map_lookup_elem && 10+v[9].off==15);
        assert(v[11].imm==BPF_FUNC_ktime_get_ns && v[12].off==8);
        assert(v[14].code==(BPF_STX|BPF_XADD|BPF_DW) && v[16].code==(BPF_JMP|BPF_EXIT));
        if (reject==3) { errno=EINVAL; return -1; }
        return take(10);
    }
    assert(cmd==BPF_MAP_LOOKUP_ELEM && a->map_fd==9 && !*(uint32_t *)(uintptr_t)a->key);
    lookups++;
    if (reject==6) { errno=EIO; return -1; }
    if (changing) { samples[0].count++; samples[0].ns++; changing--; }
    memcpy((void *)(uintptr_t)a->value,samples,sizeof samples);
    return 0;
}
static int m_ioctl(int fd,unsigned long op,int arg)
{
    assert(fd==8);
    if (op==PERF_EVENT_IOC_SET_BPF) {
        assert(arg==10);
        if (reject==4) { errno=EACCES; return -1; }
    } else {
        assert(op==PERF_EVENT_IOC_ENABLE && !arg);
        enabled++;
        if (reject==5) stale=1;
    }
    return 0;
}
static void api_test(void)
{
    fixture();
    sfas_queue *q=NULL;
    sfas_queue_sample s={.count=11};
    assert(sfas_queue_open(0,123,&q)==Q_INVALID && !q);
    assert(sfas_queue_open(UINT32_MAX,123,&q)==Q_INVALID && !q);
    assert(sfas_queue_open(4321,0,&q)==Q_INVALID && !q);
    assert(sfas_queue_read(NULL,&s)==Q_INVALID && !s.count);
    assert(sfas_queue_open(4321,124,&q)==Q_LOST && !q && !active);
    possible="0-128\n";
    assert(sfas_queue_open(4321,123,&q)==Q_UNSUPPORTED && !q && !active);
    possible="0-7\n";
    int expect[]={0,Q_DENIED,Q_LOST,Q_UNSUPPORTED,Q_DENIED,Q_LOST};
    for (reject=1;reject<=5;reject++) {
        assert(sfas_queue_open(4321,123,&q)==expect[reject] && !q && !active);
        assert(enabled==(reject==5));
        stale=gone=0;
    }
    reject=0;
    assert(!sfas_queue_open(4321,123,&q) && q);
    assert(!sfas_queue_read(q,&s) && !s.count && !s.last_ns);
    samples[3]=(struct row){9,310}; samples[7]=(struct row){12,309};
    assert(!sfas_queue_read(q,&s) && s.count==21 && s.last_ns==310);
    assert(s.by_cpu[3]==9 && s.by_cpu[7]==12 && !s.by_cpu[127]);
    changing=2;
    assert(!sfas_queue_read(q,&s) && s.count==23 && s.by_cpu[0]==2);
    unsigned before=lookups;
    gone=1;
    assert(sfas_queue_read(q,&s)==Q_LOST && !s.count && !s.last_ns && !s.by_cpu[7] && !active);
    gone=0;
    assert(sfas_queue_read(q,&s)==Q_LOST && before==lookups);
    sfas_queue_close(q);
    assert(!sfas_queue_open(4321,123,&q));
    reject=6;
    assert(sfas_queue_read(q,&s)==Q_READ && !active);
    sfas_queue_close(q); sfas_queue_close(NULL);
}
int main(void)
{
    elf_test();
    assert(same_process(statline,4321,123));
    assert(!same_process("4321 (x) Z" FIELDS "123",4321,123));
    assert(!same_process("4321 (x) R" FIELDS "123oops",4321,123));
    assert(!strcmp(sfas_queue_status(0),"attached"));
    assert(!strcmp(sfas_queue_status(-1),"invalid"));
    api_test();
    puts("queue: offline ELF + mock OK");
    return 0;
}
