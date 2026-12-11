/* Offline replay of the real waiting-stage observer using sanitized PLK110 dumps. */
#define SFAS_FRAMES_FIXTURE
#define SFAS_FRAMES_FIXTURE_CLOCK
#include "../sfas_frames.c"
#include <assert.h>

static const char *display_dump,*visible_dump,*list_dump,*latency_dump;
static const char *after_display,*after_visible;
static int64_t display_completion_delay;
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
        clock_ns+=display_completion_delay;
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

    /* Fast reentry uses live exit evidence from the strict polling path.
     * Reset the clock and reestablish the same captured clear anchor per case. */
    const char *variants[]={foreign,foreign,d,d,NULL,foreign};
    const char *layer_cases[]={l,"No eligible game layer\n","No eligible game layer\n",NULL,l,l};
    const sfas_fstatus wanted[]={SFAS_F_DENIED,SFAS_F_LAYER,SFAS_F_LAYER,SFAS_F_IO,SFAS_F_IO,SFAS_F_IO};
    const unsigned commands[]={3,1,1,1,3,3};
    for(size_t i=0;i<sizeof(wanted)/sizeof(*wanted);++i){
        sfas_frames_reset(s);clock_ns=1891000000LL;
        list_dump=l;visible_dump=clear;display_dump=d;latency_dump=a;
        assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch));
        list_dump=layer_cases[i];display_dump=variants[i];latency_dump=b;
        clock_ns=2150000000LL;query_n=0;
        display_completion_delay=i==5?421*MS:0;
        const sfas_session_poll result=sfas_frames_poll_session(s,allow_game[0],&batch);
        assert(result.status==wanted[i]&&result.left_app==(i==0)&&empty(&batch)&&query_n==commands[i]);
        display_completion_delay=0;
        if(result.status==SFAS_F_LAYER){
            /* Main calls this only after restoring the ledger. No WMS read
             * was issued while the old limits could still be held. */
            query_n=0;
            assert(sfas_frames_confirm_exit(allow_game[0])==(i==1)&&query_n==1);
        }
        /* After a foreign foreground the game's old ring is not reusable. */
        if(i<2){
            display_dump=d;list_dump=l;
            assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP&&empty(&batch)&&query_n==6);
            latency_dump=next_ring;clock_ns+=6060606;
            assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_OK&&batch.n==1&&query_n==4);
        }
    }
    /* Locked display and a still-visible game never prove an app change. */
    char locked[4096];strcpy(locked,d);char *keyguard=strstr(locked,"isKeyguardShowing=false");assert(keyguard);
    memcpy(keyguard+strlen("isKeyguardShowing="),"true ",5);
    sfas_frames_reset(s);clock_ns=1891000000LL;
    list_dump=l;display_dump=d;latency_dump=a;
    assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP);
    display_dump=locked;query_n=0;
    sfas_session_poll locked_result=sfas_frames_poll_session(s,allow_game[0],&batch);
    assert(locked_result.status==SFAS_F_UNKNOWN&&!locked_result.left_app&&empty(&batch));
    query_n=0;assert(!sfas_frames_confirm_exit(allow_game[0])&&query_n==1);
    display_dump=foreign;display_completion_delay=161*MS;
    query_n=0;assert(!sfas_frames_confirm_exit(allow_game[0])&&query_n==1);
    display_completion_delay=0;
    for(size_t i=0;i<2;++i){
        sfas_frames_reset(s);clock_ns=1891000000LL;
        display_dump=d;visible_dump=clear;latency_dump=a;
        assert(acquire(s,&batch,&fg,NULL,0)==SFAS_F_WARMUP);
        visible_dump=i?v:clear;query_n=0; /* same ring, or a real overlay */
        const sfas_session_poll result=sfas_frames_poll_session(s,allow_game[0],&batch);
        assert(result.status==(i?SFAS_F_OVERLAY:SFAS_F_STALE)&&!result.left_app&&empty(&batch)&&query_n==4);
    }
    puts("PASS confirmed foreign foreground (with and without old layer), deadlines, lock, and fresh reentry");

#endif
    sfas_frames_free(s);free(d);free(v);free(l);free(a);free(b);return 0;
}
