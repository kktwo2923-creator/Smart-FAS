/* Same WMS/SF replay for the unmodified strict build and the HUD candidate. */
#define main original_acquire_main
#include "acquire_test.c"
#undef main
static const char *const app[] = {"com.tencent.lolm"};
static char *edited(const char *in,const char *from,const char *to){
    const char *p=strstr(in,from);assert(p);char *out=malloc(CAP);assert(out);
    int n=snprintf(out,CAP,"%.*s%s%s",(int)(p-in),in,to,p+strlen(from));assert(n>0&&(size_t)n<CAP);return out;
}
static int gate(const char *s){
    visible_dump=s;query_n=0;char pkg[SFAS_PKG_CAP];
    return sfas_frames_guard(app,1,pkg);
}
static void isolate(const char *v){
    const char *hdr="WINDOW MANAGER WINDOWS (dumpsys window windows)\n";
    const char *game=strstr(v,"Window #7 Window{");assert(game);game+=10;
    char *x=malloc(CAP);assert(x);snprintf(x,CAP,"%sWindow #0 %s",hdr,game);assert(gate(x)==SFAS_F_OK);
    for(int i=0;i<7;i++){
        char prefix[48];snprintf(prefix,sizeof prefix,"Window #%d Window{",i);
        const char *line=strstr(v,prefix);assert(line);line+=10;
        const char *end=strstr(line,"Window #");assert(end);
        snprintf(x,CAP,"%sWindow #0 %.*sWindow #1 %s",hdr,(int)(end-line),line,game);
        int r=gate(x);printf(" single=%d strict=%s\n",i,sfas_frames_reason(r));
        assert(r==(i?SFAS_F_OVERLAY:SFAS_F_OK));
    }
    free(x);
}
#ifdef SFAS_HUD_API
static sfas_hud trusted(void){
    sfas_hud p={.enabled=1,.scene_uid=10091,.sysui_uid=10092,.games_uid=10093,.sidebar_uid=10094,
                .pkg="com.tencent.lolm",.pid=990,.birth=780};return p;
}
static void check_hud(const char *v,int stable,const char *d,const char *a,const char *b){
    sfas_frames s={0};sfas_foreground f={0};sfas_frame_batch out={0};
    sfas_hud h=trusted();h.enabled=0;sfas_frames_set_hud(&s,&h);
    display_dump=d;visible_dump=v;latency_dump=a;clock_ns=1891000000LL;
    assert(acquire(&s,&out,&f,NULL,0)==SFAS_F_WARMUP && f.gate==SFAS_GATE_OVERLAY);
    h.enabled=1;sfas_frames_set_hud(&s,&h);assert(!s.anchor);
    int warm=acquire(&s,&out,&f,NULL,0);printf("candidate stable=%d gate=%d layers=%u verdict=%s\n",stable,f.gate,f.hud_layers,f.hud_reason);
    if(!stable){assert(warm==SFAS_F_WARMUP && f.gate==SFAS_GATE_OVERLAY && !f.hud_passed);return;}
    assert(warm==SFAS_F_WARMUP&&empty(&out)&&f.hud_passed&&f.gate==SFAS_GATE_CLEAR&&s.scope==3);
    clock_ns=2150000000LL;latency_dump=b;
    assert(acquire(&s,&out,&f,NULL,0)==SFAS_F_OK&&out.n==43&&f.hud_passed);
    assert(!strcmp(f.hud_reason,"verified")&&f.hud_layers==7);
    query_n=0;assert(sfas_frames_recheck(&s,app[0])==SFAS_F_OK);
    const int64_t last=out.last_present_ns;char ring[200];
    snprintf(ring,sizeof ring,"6060606\n0 %lld 0\n0 %lld 0\n",(long long)last,(long long)(last+6060606));
    clock_ns+=6060606;query_n=0;latency_dump=ring;
    assert(sfas_frames_poll_session(&s,app[0],&out).status==SFAS_F_OK&&out.n==1);
    query_n=0;clock_ns+=251*MS;assert(sfas_frames_recheck(&s,app[0])!=SFAS_F_OK);clock_ns-=251*MS;
    const char *bad[][2]={
      {"u0 GameFloatBarView}","u0 OtherFloatBarView}"},
      {"mOwnerUid=10092 ","mOwnerUid=10992 "},{"992:u0a10092}","994:u0a10092}"},
      {"package=com.android.systemui ","package=com.android.systemui.x "},
      {"ty=NAVIGATION_BAR_PANEL ","ty=NOTIFICATION_SHADE "},
      {"ty=2314 ","ty=INPUT_METHOD "},{"NOT_FOCUSABLE NOT_TOUCH_MODAL","NOT_TOUCH_MODAL"},
      {"fl=NOT_FOCUSABLE NOT_TOUCH_MODAL","fl=NOT_FOCUSABLE NOT_TOUCH_MODAL BLUR_BEHIND"},
      {"NOT_TOUCH_MODAL LAYOUT_IN_SCREEN FLAG_SLIPPERY","NOT_TOUCH_MODAL DIM_BEHIND FLAG_SLIPPERY"},
      {"mGivenInsetsPending=false","mGivenInsetsPending=true"},
      {"SkRegion()","SkRegion((0,0,60,1200))"},{"(-284,423,109,712)","(0,0,2772,1272)"},
      {"(-284,423,109,712)","(1000,423,1109,712)"},
      {"(-284,423,109,712)","(-284,423,109,712)(0,0,1,1)"},
      {"OplusOSZoomFloatHandleView#123","OplusOSZoomFloatHandleView#abc"},
      {"alpha=0.0","alpha=0.8"},{"mShownAlpha=0.0","mShownAlpha=0.8"},
      {"mAlpha=0.0","mAlpha=1.0"},{"NOT_TOUCHABLE NOT_TOUCH_MODAL LAYOUT_IN_SCREEN","NOT_TOUCH_MODAL LAYOUT_IN_SCREEN"},
      {"w=595 h=38","w=595 h=380"},{"last=[1088,0]","last=[1088,1]"},
      {"ty=APPLICATION_OVERLAY fmt=TRANSLUCENT","ty=NOTIFICATION_SHADE fmt=TRANSLUCENT"},
      {"mOwnerUid=10090 ","mOwnerUid=10091 "},{" 990:u0a10090}"," 1980:u0a10090}"},
      {"mHasSurface=true","mHasSurface=false"},{"isOnScreen=true","isOnScreen=false"},
      {"Window #4","Window #8"},{"mDisplayId=0 mSession=Session{bc1","mDisplayId=1 mSession=Session{bc1"},
      {"mViewVisibility=0x0","mActivityRecord=ActivityRecord{beef u0 com.example.app/.Chat t96}\nmViewVisibility=0x0"},
      {"isVisible=true","isVisible=true\n isVisible=true"}
    };
    for(size_t i=0;i<sizeof bad/sizeof bad[0];i++){
        char *x=edited(v,bad[i][0],bad[i][1]);visible_dump=x;query_n=0;
        int r=sfas_frames_recheck(&s,app[0]);if(!r)printf("unexpected admission: %zu\n",i);
        assert(r!=SFAS_F_OK);free(x);
    }
    char *blocked=edited(v,"alpha=0.0","alpha=0.6");visible_dump=blocked;query_n=0;
    assert(sfas_frames_poll_session(&s,app[0],&out).status==SFAS_F_OVERLAY&&empty(&out)&&s.anchor==0);free(blocked);
    visible_dump=v;latency_dump=a;clock_ns=1891000000LL;
    assert(acquire(&s,&out,&f,app,1)==SFAS_F_DEFERRED&&empty(&out));
    h.birth++;sfas_frames_set_hud(&s,&h);
    assert(acquire(&s,&out,&f,NULL,0)==SFAS_F_WARMUP && !f.hud_passed&&f.gate==SFAS_GATE_OVERLAY);
    h=trusted();h.scene_uid=0;sfas_frames_set_hud(&s,&h);
    assert(acquire(&s,&out,&f,NULL,0)==SFAS_F_WARMUP && !f.hud_passed);
    printf("HUD: %zu negative mutations + generation/uid/defer/stale/unknown panel passed\n",sizeof bad/sizeof bad[0]);
}
#endif

#ifndef HUD_TEST_ENTRY
#define HUD_TEST_ENTRY main
#endif
int HUD_TEST_ENTRY(int argc,char **argv){
    assert(argc==2);setbuf(stdout,NULL);
    char *d=fixture(argv[1],"display"),*intro=fixture(argv[1],"hud-intro"),*match=fixture(argv[1],"hud-match");
    char *l=fixture(argv[1],"layers"),*a=fixture(argv[1],"ring-a"),*b=fixture(argv[1],"ring-b");
    display_dump=d;list_dump=l;isolate(match);
    for(int i=0;i<2;i++){
        const char *v=i?match:intro;int before=gate(v);
        printf("layout=%s strict=%s\n",i?"stable":"entry",sfas_frames_reason(before));assert(before==SFAS_F_OVERLAY);
        sfas_frames s={0};sfas_frame_batch batch;sfas_foreground fg;
        clock_ns=1891000000LL;latency_dump=a;
        assert(acquire(&s,&batch,&fg,NULL,0)==SFAS_F_WARMUP);
        clock_ns=2150000000LL;latency_dump=b;
        assert(acquire(&s,&batch,&fg,NULL,0)==SFAS_F_OVERLAY&&batch.n==43);
        printf("P10 presentation-only: %zu intervals, %.3f fps; session blocked\n",batch.n,batch.fps);
#ifdef SFAS_HUD_API
        check_hud(v,i,d,a,b);
#else
        puts("RED expected: cannot enter control with verified, non-modal HUDs");
#endif
    }
    free(d);free(intro);free(match);free(l);free(a);free(b);
#ifndef SFAS_HUD_API
    return 12;
#else
    puts("PASS HUD/R1: strict isolation, two real layouts, JIT checks, hostile overlays and re-anchoring");return 0;
#endif
}
