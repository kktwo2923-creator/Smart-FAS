#define HUD_TEST_ENTRY p10_hud_suite
#include "hud_test.c"
static void playback(const char *v,const char *a,const char *b,int wanted,int count){
    const char *tag=count==7?"two-scene":count==8?"launch-panel":"six";
    for(int enabled=0;enabled<=1;enabled++){
        sfas_frames s={0};sfas_foreground f={0};sfas_frame_batch out={0};sfas_hud h=trusted();
        h.enabled=enabled;sfas_frames_set_hud(&s,&h);visible_dump=v;
        latency_dump=a;clock_ns=1891000000LL;int rc=acquire(&s,&out,&f,NULL,0);
        assert(rc==SFAS_F_WARMUP && empty(&out));latency_dump=b;clock_ns=2150000000LL;
        rc=acquire(&s,&out,&f,NULL,0);
        printf("layout=%s enabled=%d result=%s gate=%d why=%s layers=%u n=%zu\n",tag,enabled,sfas_frames_reason(rc),f.gate,f.hud_reason,f.hud_layers,out.n);
        assert(f.hud_layers==(unsigned)count&&out.n==43);
        if(enabled&&wanted){
#ifdef RED_REPLAY
            if(count==7){assert(rc==SFAS_F_OVERLAY);puts("RED dual Scene incorrectly blocked");continue;}
#endif
            assert(rc==SFAS_F_OK&&f.hud_passed&&f.gate==SFAS_GATE_CLEAR);
            query_n=0;assert(sfas_frames_recheck(&s,app[0])==SFAS_F_OK);
            if(count==7){
                const char *mut[][2]={{"w=147 h=95","w=147 h=96"},{"last=[1856,390]","last=[1856,391]"},
                {"mOwnerUid=10091","mOwnerUid=10093"},{"u0 com.omarea.vtools}","u0 com.example.other}"},
                {"ty=ACCESSIBILITY_OVERLAY","ty=APPLICATION_OVERLAY"},{"ty=ACCESSIBILITY_OVERLAY","ty=INPUT_METHOD"},
                {"NOT_FOCUSABLE NOT_TOUCH_MODAL FULLSCREEN","NOT_FOCUSABLE NOT_TOUCH_MODAL DIM_BEHIND FULLSCREEN"},
                {"fl=NOT_FOCUSABLE NOT_TOUCH_MODAL FULLSCREEN","fl=NOT_TOUCH_MODAL FULLSCREEN"},
                {"fl=NOT_FOCUSABLE NOT_TOUCH_MODAL FULLSCREEN","fl=NOT_FOCUSABLE FULLSCREEN"},
                {"Requested w=147","mActivityRecord=ActivityRecord{dead u0 com.test/.Chat t12}\n Requested w=147"},
                {"mViewVisibility=0x0","mInMultiWindowMode=true\n mViewVisibility=0x0"},
                {"mSession=Session{fa1 991","mSession=Session{fa1 999"}};
                for(size_t j=0;j<sizeof(mut)/sizeof(mut[0]);++j){char *x=edited(v,mut[j][0],mut[j][1]);visible_dump=x;query_n=0;
                    assert(sfas_frames_recheck(&s,app[0])!=SFAS_F_OK);free(x);}
                visible_dump=v;query_n=0;clock_ns+=251*MS;assert(sfas_frames_recheck(&s,app[0])!=SFAS_F_OK);
            }
        }else assert(!f.hud_passed&&f.gate==SFAS_GATE_OVERLAY&&rc==SFAS_F_OVERLAY);
    }
}
int main(int argc,char **argv){
    assert(argc==2);setbuf(stdout,NULL);
    char *d=fixture(argv[1],"display"),*l=fixture(argv[1],"layers"),*a=fixture(argv[1],"ring-a"),*b=fixture(argv[1],"ring-b");
    display_dump=d;list_dump=l;
    const char *names[]={"p11-six","p11-dual","p11-panel"};
    for(unsigned i=0;i<3;i++){char *v=fixture(argv[1],names[i]);playback(v,a,b,i<2,6+i);free(v);}
    free(d);free(l);free(a);free(b);
#ifdef RED_REPLAY
    return 12;
#else
    puts("PASS 6/7/8 HUD matrix + 12 JIT refusals + stale");return 0;
#endif
}
