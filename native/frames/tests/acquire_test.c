/* Offline replay of the real waiting-stage observer using sanitized PLK110 dumps. */
#define SFAS_FRAMES_FIXTURE
#define SFAS_FRAMES_FIXTURE_CLOCK
#include "../sfas_frames.c"
#include <assert.h>

static const char *display_dump,*visible_dump,*list_dump,*latency_dump;
static const char *after_display,*after_visible;
static unsigned trace[8];
static int64_t clock_ns=1891000000LL;
static unsigned query_n,display_n;
static int64_t mono(void){return clock_ns;}
static int run(const char *service,const char *option,const char *arg,char *buf,size_t cap,int64_t deadline){
    assert(deadline>clock_ns&&query_n<sizeof trace/sizeof *trace);
    const size_t at=query_n++;
    const char *text=NULL;
    if(!strcmp(service,"window")&&!strcmp(option,"displays")){
        trace[at]=1;++display_n;text=query_n>2&&after_display?after_display:display_dump;
    }else if(!strcmp(service,"window")&&!strcmp(option,"visible")){
        trace[at]=2;text=query_n>2&&after_visible?after_visible:visible_dump;
    }else if(!strcmp(service,"SurfaceFlinger")&&!strcmp(option,"--list")){
        trace[at]=3;text=list_dump;
    }else{
        assert(!strcmp(service,"SurfaceFlinger")&&!strcmp(option,"--latency"));
        assert(arg&&!strcmp(arg,"61dbbbd SurfaceView[com.tencent.lolm/com.tencent.lolm.lgame](BLAST)#8185"));
        trace[at]=4;text=latency_dump;
    }
    if(!text)return 0;
    assert(strlen(text)<cap);strcpy(buf,text);return 1;
}
static char *fixture(const char *root,const char *name){
    char p[1024];int n=snprintf(p,sizeof p,"%s/%s.txt",root,name);assert(n>0&&(size_t)n<sizeof p);
    FILE *f=fopen(p,"r");assert(f);char *b=malloc(CAP);assert(b);
    size_t len=fread(b,1,CAP-1,f);assert(feof(f)&&len>0);b[len]=0;fclose(f);return b;
}
static int empty(const sfas_frame_batch *batch){
    sfas_frame_batch zeroed;memset(&zeroed,0,sizeof zeroed);return !memcmp(batch,&zeroed,sizeof zeroed);
}
static sfas_fstatus acquire(sfas_frames *s,sfas_frame_batch *b,sfas_foreground *fg,const char *const *defer,size_t n){
    const char *allow[]={"com.tencent.lolm"};
    query_n=display_n=0;
    memset(b,0xa5,sizeof *b);memset(fg,0xa5,sizeof *fg);
#ifdef SFAS_ACQUIRE_P6_BASELINE
    /* The clear-wait path in P6 run(): inspect, then poll (independent WMS). */
    (void)defer;(void)n;
    sfas_fstatus r=sfas_frames_inspect(allow,1,fg);
    return r==SFAS_F_OK?sfas_frames_poll(s,allow,1,b):r;
#else
    return sfas_frames_acquire(s,allow,1,defer,n,b,fg);
#endif
}
int main(int argc,char **argv){
    assert(argc==2);
    char *d=fixture(argv[1],"display"),*v=fixture(argv[1],"visible"),*l=fixture(argv[1],"layers");
    char *a=fixture(argv[1],"ring-a"),*b=fixture(argv[1],"ring-b");
    const char *w=strstr(v,"Window #7 Window{");assert(w);
    char clear[4096];int len=snprintf(clear,sizeof clear,"WINDOW MANAGER WINDOWS (dumpsys window windows)\nWindow #0 %s",w+10);
    assert(len>0&&(size_t)len<sizeof clear);
    char foreign[4096];assert(strlen(d)<sizeof foreign);strcpy(foreign,d);
    for(char *p=foreign;(p=strstr(p,"com.tencent.lolm"));p+=16)memcpy(p,"com.example.home",16);

    sfas_frames *s=sfas_frames_new();assert(s);sfas_frame_batch batch;sfas_foreground fg;
    /* Confirm the starting fixture's fully visible window as well. */
    focus start={0};char leading[4096],shown[4096];strcpy(leading,d);strcpy(shown,clear);
    const char *allow[]={"com.tencent.lolm"};
    assert(display(leading,allow,1,&start)==SFAS_F_OK&&visible(shown,&start));
    display_dump=d;visible_dump=clear;list_dump=l;latency_dump=a;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR);
#ifndef SFAS_ACQUIRE_P6_BASELINE
    const unsigned cold_order[]={1,2,3,4,1,2};assert(!memcmp(trace,cold_order,sizeof cold_order));
#endif
    const unsigned cold=query_n,cold_display=display_n;
    clock_ns=2150000000LL;latency_dump=b;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OK&&batch.n==43&&fg.gate==SFAS_GATE_CLEAR);
    printf("clear acquisition dumpsys: cold=%u (displays=%u), next=%u (displays=%u)\n",cold,cold_display,query_n,display_n);fflush(stdout);
    assert(cold==6&&cold_display==2&&query_n==4&&display_n==1);
    /* All checks below require the new entry point. */
#ifndef SFAS_ACQUIRE_P6_BASELINE
    const unsigned hot_order[]={3,4,1,2};assert(!memcmp(trace,hot_order,sizeof hot_order));
    /* A clear acquisition hands its proven anchor to strict Session polling. */
    const int64_t last=batch.last_present_ns;
    char next_ring[160];len=snprintf(next_ring,sizeof next_ring,"6060606\n0 %lld 0\n0 %lld 0\n",
                                    (long long)last,(long long)(last+6060606));
    assert(len>0&&(size_t)len<sizeof next_ring);
    const char *allow_game[]={"com.tencent.lolm"};
    latency_dump=next_ring;clock_ns+=6060606;query_n=0;
    assert(sfas_frames_poll(s,allow_game,1,&batch)==SFAS_F_OK&&batch.n==1&&query_n==4);
    assert(batch.last_present_ns==last+6060606);
    sfas_frames_reset(s);
    visible_dump=v;latency_dump=a;clock_ns=1891000000LL;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&fg.gate==SFAS_GATE_OVERLAY&&fg.frame_readable);
    assert(query_n==6);
    clock_ns=2150000000LL;latency_dump=b;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OVERLAY&&batch.n==43&&query_n==4);
    /* Removing the overlay with an overlapping ring discards the transition
     * read; even its last fence may have been under the old visibility. */
    visible_dump=clear;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR&&query_n==4);
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR&&query_n==6);
    latency_dump=next_ring;clock_ns+=6060606;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OK&&batch.n==1&&query_n==4);
    /* After SF, the fresh display can have lost focus; discard the entire sample. */
    after_display=foreign;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_DENIED&&empty(&batch)&&!*fg.pkg&&query_n==3);
    after_display=NULL;

    const char *defer[]={"com.tencent.lolm"};
    assert(acquire(s,&batch,&fg,defer,1)==SFAS_F_DEFERRED&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR&&query_n==2);
    display_dump=foreign;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_DENIED&&empty(&batch)&&!*fg.pkg&&query_n==1);
    display_dump=d;
    char modal[8192];assert(strlen(v)<sizeof modal);strcpy(modal,v);
    char *nonmodal=strstr(modal,"NOT_FOCUSABLE");assert(nonmodal);memset(nonmodal,' ',strlen("NOT_FOCUSABLE"));
    visible_dump=modal;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OVERLAY&&empty(&batch)&&!fg.frame_readable&&query_n==2);
    visible_dump=clear;
    /* Window changes between pre/post reads must not establish a frame anchor. */
    char other[4096];strcpy(other,d);char *act=strstr(other,"2604796");assert(act);memcpy(act,"3604796",7);
    after_display=other;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_UNKNOWN&&empty(&batch)&&!*fg.pkg&&query_n==6);
    after_display=NULL;
    after_visible=modal;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OVERLAY&&empty(&batch)&&!fg.frame_readable&&query_n==6);
    after_visible=v;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&fg.gate==SFAS_GATE_OVERLAY&&query_n==6);
    after_visible=NULL;
    list_dump="No eligible game layer\n";
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_LAYER&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR&&query_n==3);
    list_dump=l;latency_dump=NULL;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_IO&&empty(&batch)&&fg.gate==SFAS_GATE_CLEAR&&query_n==4);
    latency_dump=b;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&query_n==6);
    /* Short-circuit on a failed post-check even when --latency succeeded. */
    visible_dump=NULL;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_IO&&empty(&batch)&&!*fg.pkg&&query_n==4);
#endif
    sfas_frames_free(s);free(d);free(v);free(l);free(a);free(b);return 0;
}
