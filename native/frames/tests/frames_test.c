/* Offline only: textual AOSP-shaped fixtures, no device/process is touched. */
#define SFAS_FRAMES_FIXTURE
#include "../sfas_frames.c"
#include <assert.h>
#include <math.h>
#define PKG "com.example.game"
#define WIN "Window{a12 u0 " PKG "/" PKG ".Play}"
#define ACT "ActivityRecord{b34 u0 " PKG "/.Play t123}"
#define DISPLAY "WINDOW MANAGER DISPLAY CONTENTS (dumpsys window displays)\n Display: mDisplayId=0\n  mCurrentFocus=" WIN "\n  mFocusedApp=" ACT "\n mObscuringWindow=" WIN "\n mAwake=true mScreenOnEarly=true mScreenOnFully=true\n mShowingDream=false mDreamingLockscreen=false\n isKeyguardShowing=false\n mTopFullscreenOpaqueWindowState=" WIN "\n mTopIsFullscreen=true\n"
#define WHEAD "WINDOW MANAGER WINDOWS (dumpsys window windows)\n"
#define GAMEWIN WIN ":\n mDisplayId=0 rootTaskId=12\n mOwnerUid=10123 showForAllUsers=false package=" PKG " appop=NONE\n mAttrs={(0,0)(fillxfill) ty=BASE_APPLICATION fmt=OPAQUE\n mActivityRecord=" ACT "\n mViewVisibility=0x0 mHaveFrame=true mObscured=false\n Frames: parent=[0,0][1272,2772] display=[0,0][1272,2772] frame=[0,0][1272,2772] last=[0,0][1272,2772] insetsChanged=false\n isOnScreen=true\n isVisible=true\n"
#define VISIBLE WHEAD " Window #0 " GAMEWIN " Window #1 Window{123 u0 Wallpaper}:\n"
/* Read-only device variant: real zero-sized Scene window fields; game is synthetic. */
#define ZERO_WINDOW " Window #0 Window{c58faa1 u0 com.omarea.vtools}:\n mDisplayId=0 mSession=Session{d2b3bb 17156:u0a10399}\n mOwnerUid=10399 showForAllUsers=false package=com.omarea.vtools appop=NONE\n mAttrs={(0,0)(0x0) sim={adjust=pan} layoutInDisplayCutoutMode=shortEdges ty=ACCESSIBILITY_OVERLAY fmt=TRANSLUCENT\n fl=NOT_FOCUSABLE NOT_TOUCHABLE NOT_TOUCH_MODAL HARDWARE_ACCELERATED\n Requested w=0 h=0 mLayoutSeq=6964\n mViewVisibility=0x0 mHaveFrame=true mObscured=false\n Frames: parent=[0,0][1272,2772] display=[0,0][1272,2772] frame=[636,1386][636,1386] last=[636,1386][636,1386] insetsChanged=false\n isOnScreen=true\n isVisible=true\n"
#define REALFMT WHEAD ZERO_WINDOW " Window #1 " GAMEWIN " Window #2 Window{123 u0 Wallpaper}:\n"
#define BASE "SurfaceView[" PKG "/" PKG ".Play]"
#define LAYER BASE "(BLAST)#42"
#define LIST BASE "#41\nBackground for " BASE "#43\n" LAYER "\nSurfaceView[com.example.game2/.Play](BLAST)#51\n"
static const char *games[]={PKG};
static char post[sizeof(DISPLAY)+200],view[sizeof(VISIBLE)+200],lt[16384];
static const char *layers=LIST,*before=DISPLAY;static int calls,displays,fail_at;
static int run(const char *srv,const char *opt,const char *arg,char *out,size_t cap,int64_t deadline){
    assert(deadline>0);calls++;if(fail_at==calls)return 0;const char *s;
    if(!strcmp(srv,"window")){assert(!arg);if(!strcmp(opt,"displays")){displays++;s=calls==1?before:post;}else{assert(!strcmp(opt,"visible"));s=view;}}
    else{assert(!strcmp(srv,"SurfaceFlinger"));if(!strcmp(opt,"--list")){assert(!arg);s=layers;}else{assert(!strcmp(opt,"--latency"));assert(arg&&strstr(layers,arg));s=lt;}}
    assert(strlen(s)<cap);strcpy(out,s);return 1;
}
static void sub(char *dst,const char *src,const char *old,const char *str){const char *p=strstr(src,old);assert(p);size_t n=(size_t)(p-src);memcpy(dst,src,n);strcpy(dst+n,str);strcat(dst,p+strlen(old));}
static void restore(void){before=DISPLAY;strcpy(post,DISPLAY);strcpy(view,VISIBLE);layers=LIST;calls=displays=fail_at=0;}
static focus parsed(void){char b[]=DISPLAY;focus f={0};assert(display(b,games,1,&f)==SFAS_F_OK);return f;}
static void test_guard(void){char d[sizeof(DISPLAY)+200],tmp[sizeof(DISPLAY)+200],p[SFAS_PKG_CAP];focus f;restore();
    assert(sfas_frames_guard(NULL,0,p)==SFAS_F_DENIED&&!p[0]&&!calls);
    assert(sfas_frames_guard(games,1,p)==SFAS_F_OK&&!strcmp(p,PKG));
    const char *prefix[]={"com.example",PKG"2","*"};strcpy(d,DISPLAY);assert(display(d,prefix,3,&f)==SFAS_F_DENIED);
    const char *edits[][2]={{"mCurrentFocus=" WIN,"mCurrentFocus=null"},{"mCurrentFocus=" WIN,"mCurrentFocus=Window{123 u0 NotificationShade}"},{"mCurrentFocus=" WIN,"mCurrentFocus=Window{123 u0 Splash Screen " PKG "}"},{"mCurrentFocus=" WIN,"mCurrentFocus=Window{123 u0 " PKG "/.Play EXITING}"},{"u0 " PKG "/.Play","u10 " PKG "/.Play"},{"/.Play t123","/.Login t123"},{"mScreenOnFully=true","mScreenOnFully=false"},{"isKeyguardShowing=false","isKeyguardShowing=true"},{"mAwake=true","mAwake=false"},{"mShowingDream=false","mShowingDream=true"},{"mTopIsFullscreen=true","mTopIsFullscreen=false"},{"Display: mDisplayId=0","Display: mDisplayId=0\n Display: mDisplayId=1"},{"mTopIsFullscreen=","rootPinnedTask=TaskA\n mTopIsFullscreen="},{"mObscuringWindow=" WIN,"mObscuringWindow=Window{dead u0 " PKG "/.Play}"},{"mObscuringWindow=" WIN,"mObscuringWindow=null\nmTopFullscreenOpaqueWindowState=Window{dead u0 " PKG "/.Play}"}};
    for(size_t i=0;i<sizeof(edits)/sizeof(*edits);i++){sub(tmp,DISPLAY,edits[i][0],edits[i][1]);strcpy(d,tmp);memset(&f,0,sizeof(f));assert(display(d,games,1,&f)==SFAS_F_UNKNOWN);}
    const char *bad[][2]={{"Window #0 " WIN,"Window #0 Window{b22 u0 FloatingOverlay}"},{"ty=BASE_APPLICATION","ty=INPUT_METHOD"},{"package=" PKG " ","package=" PKG "2 "},{"isOnScreen=true","isOnScreen=false"},{"mObscured=false","mObscured=true"},{"b34","b35"}};
    f=parsed();char b[sizeof(VISIBLE)+250];for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++){sub(b,VISIBLE,bad[i][0],bad[i][1]);assert(!visible(b,&f));}
}
static void test_rom(void){
    focus f=parsed(),r={0};char buf[sizeof(REALFMT)+256],d[sizeof(DISPLAY)+256];
    const char *pre="mTopFullscreenOpaqueWindowState=";const char *e=strstr(DISPLAY,pre);assert(e);
    snprintf(d,sizeof(d),"%.*smFixedRotationLaunchingApp=null\n",(int)(e-DISPLAY),DISPLAY);
    assert(display(d,games,1,&r)==SFAS_F_OK);
    sub(d,DISPLAY,"mTopIsFullscreen=true","mFixedRotationLaunchingApp=" ACT);assert(display(d,games,1,&r)==SFAS_F_UNKNOWN);
    sub(d,DISPLAY,"mCurrentFocus=" WIN,"mCurrentFocus=Window{786f636 u0 NotificationShade}");assert(display(d,games,1,&r)==SFAS_F_UNKNOWN);
    strcpy(buf,REALFMT);assert(visible(buf,&f));
    const char *bad[][2]={{"frame=[636,1386][636,1386]","frame=[636,1386][637,1387]"},{"last=[636,1386][636,1386]","last=[636,1386][1272,2772]"},{"frame=[636,1386][636,1386]","noactualframe"},{"w=0 h=0","w=0 h=10"},{"NOT_TOUCHABLE ",""},{"NOT_FOCUSABLE ",""},{"ty=ACCESSIBILITY_OVERLAY","ty=NAVIGATION_BAR_PANEL"},{"NOT_TOUCH_MODAL","DIM_BEHIND"},{"Requested w=0","mActivityRecord=" ACT "\n Requested w=0"},{"frame=[0,0][1272,2772]","frame=[0,0][1272,260]"},{"Window #1 ","Window #7 "},{"(0x0)","(fillxwrap)"}};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++){sub(buf,REALFMT,bad[i][0],bad[i][1]);assert(!visible(buf,&f));}
}
static void test_layers(void){char buf[4096],o[SFAS_LAYER_CAP];focus f=parsed();strcpy(buf,LIST);assert(layer_pick(buf,&f,o)&&!strcmp(o,LAYER));
    const char *no[]={"SurfaceView[com.example.game.evil/.Play](BLAST)#1\n","SurfaceView[" PKG "/.Other](BLAST)#1\n",LIST LAYER "\n",LIST BASE "(BLAST)#70\n",BASE "#1\n" BASE "#2\n",BASE "#1;unexpected\n","ActivityRecord " PKG "/.Play#1\n"};
    for(size_t i=0;i<sizeof(no)/sizeof(*no);i++){strcpy(buf,no[i]);assert(!layer_pick(buf,&f,o));}
    strcpy(buf,"SurfaceView - " PKG "/.Play#14\n");assert(layer_pick(buf,&f,o));}
static int pos;
static void start(int64_t period){pos=snprintf(lt,sizeof(lt),"%lld\n",(long long)period);}
static void row(int64_t b){pos+=snprintf(lt+pos,sizeof(lt)-(size_t)pos,"0\t%lld\t0\n",(long long)b);assert((size_t)pos<sizeof(lt));}
static int zero(const sfas_frame_batch *b){sfas_frame_batch z;memset(&z,0,sizeof(z));return !memcmp(&z,b,sizeof(z));}
static sfas_fstatus sample(sfas_frames *s,sfas_frame_batch *b){displays=calls=0;memset(b,0xa5,sizeof(*b));sfas_fstatus r=sfas_frames_poll(s,games,1,b);if(r!=SFAS_F_OK)assert(zero(b));return r;}
static void test_poll(void){sfas_frames *s=sfas_frames_new();sfas_frame_batch b;restore();int64_t p=10*MS,now=mono()-10*MS;
    start(p);row(now-20*MS);assert(sample(s,&b)==SFAS_F_WARMUP);
    start(p);row(0);row(now-20*MS);row(now-20*MS);row(now-10*MS);row(now);row(INT64_MAX);
    assert(sample(s,&b)==SFAS_F_OK&&b.n==2&&b.dt_ns[0]==10*MS&&b.dt_ns[1]==10*MS&&b.refresh_period_ns==p&&b.low1_fps==0&&calls==4);
    assert(sample(s,&b)==SFAS_F_STALE&&s->anchor==0);assert(sample(s,&b)==SFAS_F_WARMUP);
    start(p);row(now+1*MS);assert(sample(s,&b)==SFAS_F_GAP);
    start(p);row(now);assert(sample(s,&b)==SFAS_F_WARMUP);
    start(p);row(now);row(INT64_MAX);row(now+2*MS);assert(sample(s,&b)==SFAS_F_GAP);
    start(p);row(now+2*MS);row(now);assert(sample(s,&b)==SFAS_F_GAP);
    start(p);row(mono()+1000*MS);assert(sample(s,&b)==SFAS_F_GAP);
    start(p);row(now-500*MS);assert(sample(s,&b)==SFAS_F_STALE);
    start(p);row(now);assert(sample(s,&b)==SFAS_F_WARMUP);start(16*MS);row(now);assert(sample(s,&b)==SFAS_F_WARMUP);
    start(16*MS);row(now);layers=BASE "(BLAST)#43\n";assert(sample(s,&b)==SFAS_F_WARMUP);
    layers=LIST BASE "(BLAST)#500\n";assert(sample(s,&b)==SFAS_F_LAYER);restore();
    sub(post,DISPLAY,"mCurrentFocus=" WIN,"mCurrentFocus=null");assert(sample(s,&b)==SFAS_F_UNKNOWN);restore();
    sub(view,VISIBLE,"Window #0 " WIN,"Window #0 Window{b22 u0 Overlay}");assert(sample(s,&b)==SFAS_F_UNKNOWN);restore();
    for(int k=1;k<=5;k++){fail_at=k;assert(sample(s,&b)==SFAS_F_IO);}restore();sfas_frames_free(s);
}
static void test_distribution(void){
    /* 101 intervals: slowest 2 are 50 and 30ms -> 1% low 25 FPS, not
     * a percentile of per-second FPS nor the arithmetic mean of 20 and 33. */
    sfas_frames s={0};sfas_frame_batch b={0};focus f=parsed();int64_t t=5000*MS;
    start(10*MS);row(t);assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_WARMUP);
    start(10*MS);row(t);for(int i=0;i<101;i++){t+=(i==4?50:i==6?30:10)*MS;row(t);}
    assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_OK&&b.n==101&&b.window_n==101&&fabs(b.low1_fps-25)<1e-9);
    for(int j=0;j<6;j++){start(10*MS);row(t);for(int i=0;i<100;i++){t+=10*MS;row(t);}assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_OK&&b.n==100);}
    assert(b.window_n==512&&fabs(b.low1_fps-100)<1e-9&&fabs(b.fps-100)<1e-9);
    start(10*MS);row(t);t+=251*MS;row(t);assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_GAP);
    const char *bad[]={"0\n","16666667\n0 123 0 junk\n","8000000\n0 9223372036854775808 0\n","16666667\n0 -1 0\n","16666667\n1 42\n","1000\n0 10000 0\n"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++){strcpy(lt,bad[i]);assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_GAP);}
    start(10*MS);for(int i=0;i<129;i++)row(0);assert(collect(&s,&f,LAYER,lt,t,&b)==SFAS_F_GAP);
}
int main(void){test_guard();test_rom();test_layers();test_poll();test_distribution();puts("PASS: foreground/overlay, layer identity, fence continuity, mode and real-frame 1% low");return 0;}
