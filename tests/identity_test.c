#define _POSIX_C_SOURCE 200809L
#include "../native/frames/sfas_identity.c"
#include <assert.h>
/* All PIDs, process-generation values and verify callbacks below are synthetic. */
#define SEP "WINDOW MANAGER DISPLAY CONTENTS (dumpsys window displays)\n  Display: mDisplayId=0 (organized)\n  mCurrentFocus=Window{ff11 u0 floating-panel}\n"
#define FOCUS "  mFocusedApp=ActivityRecord{beef u0 com.tencent.lolm/.lgame t2570}\n"
#define STATE "    mAwake=true mScreenOnEarly=true mScreenOnFully=true\n    isKeyguardShowing=false\n    mShowingDream=false mDreamingLockscreen=false\n"
#define WINHEADER "WINDOW MANAGER DISPLAY CONTENTS (EXT)\nWINDOW MANAGER WINDOWS (dumpsys window windows)\n"
#define BLOCK " Window #0 Window{a12 u0 com.tencent.lolm/com.tencent.lolm.lgame}:\n mDisplayId=0 rootTaskId=12 mSession=Session{af3 7293:u0a10409}\n mOwnerUid=10409 showForAllUsers=false package=com.tencent.lolm appop=NONE\n mAttrs={(0,0)(fillxfill) ty=BASE_APPLICATION fmt=TRANSLUCENT\n mActivityRecord=ActivityRecord{beef u0 com.tencent.lolm/.lgame t2570}\n isOnScreen=true\n isVisible=true\n"
#define TOP " mTopFocusedDisplayId=0\n"
static const char good[]=SEP FOCUS STATE WINHEADER BLOCK TOP;
static int calls;
static int check(uint32_t p,uint32_t u,const char *pkg,uint64_t *t){++calls;if(p!=7293||u!=10409||strcmp(pkg,"com.tencent.lolm"))return 0;*t=4321;return 1;}
static int run_case(const char *in,const char *qualified){
 char *b=strdup(in);assert(b);const char *a[]={qualified};sfas_identity x={0};int r=parse_dump(b,a,1,check,&x);free(b);
 if(r==SFAS_IDENTITY_CLEAR)assert(x.pid==7293&&x.start_ticks==4321&&x.pid_confirmed&&!strcmp(x.package,qualified));
 else assert(!x.package[0]&&!x.pid&&!x.start_ticks);
 return r;
}
static void changed(const char *s,const char *to,int expected){char b[6000];const char*p=strstr(good,s);assert(p);int n=snprintf(b,sizeof b,"%.*s%s%s",(int)(p-good),good,to,p+strlen(s));assert(n>0&&(size_t)n<sizeof b);assert(run_case(b,"com.tencent.lolm")==expected);}
int main(void){
 assert(run_case(good,"com.tencent.lolm")==SFAS_IDENTITY_CLEAR);
 assert(run_case(SEP FOCUS STATE WINHEADER BLOCK BLOCK TOP,"com.tencent.lolm")==SFAS_IDENTITY_CLEAR);
 int c=calls;assert(run_case(good,"com.tencent.lolm2")==SFAS_IDENTITY_FOREIGN&&calls==c);
 changed("mTopFocusedDisplayId=0","mTopFocusedDisplayId=1",SFAS_IDENTITY_UNKNOWN);
 changed(FOCUS,FOCUS FOCUS,SFAS_IDENTITY_UNKNOWN);
 changed("mScreenOnFully=true","mScreenOnFully=false",SFAS_IDENTITY_UNKNOWN);
 changed("isKeyguardShowing=false","isKeyguardShowing=true",SFAS_IDENTITY_UNKNOWN);
 changed("mShowingDream=false","mShowingDream=true",SFAS_IDENTITY_UNKNOWN);
 changed("ActivityRecord{beef u0 com.tencent.lolm/.lgame t2570}","ActivityRecord{beef u10 com.tencent.lolm/.lgame t2570}",SFAS_IDENTITY_FOREIGN);
 changed("mSession=Session{af3 7293:u0a10409}","missingSession=x",SFAS_IDENTITY_STALE);
 changed("7293:u0a10409","7294:u0a10409",SFAS_IDENTITY_STALE);
 changed("mOwnerUid=10409","mOwnerUid=10408",SFAS_IDENTITY_STALE);
 changed("mActivityRecord=ActivityRecord{beef","mActivityRecord=ActivityRecord{dead",SFAS_IDENTITY_STALE);
 changed(" isOnScreen=true"," isOnScreen=false",SFAS_IDENTITY_STALE);
 changed("mDisplayId=0 rootTaskId=12","mDisplayId=1 rootTaskId=12",SFAS_IDENTITY_STALE);
 changed(TOP," Window #1 Window{c11 u0 com.other.game/com.other.game.A}:\n mDisplayId=0 mSession=Session{dd2 8000:u0a400}\n" TOP,SFAS_IDENTITY_CLEAR);
 changed(TOP," Window #1 Window{a22 u0 com.tencent.lolm/com.tencent.lolm.lgame}:\n mDisplayId=0 mSession=Session{dd2 8000:u0a10409}\n mOwnerUid=10409 package=com.tencent.lolm\n mAttrs={ty=APPLICATION fmt=TEST\n mActivityRecord=ActivityRecord{beef u0 com.tencent.lolm/.lgame t2570}\n isVisible=true\n isOnScreen=true\n" TOP,SFAS_IDENTITY_CLEAR); /* malformed type token: not a second qualified session */
 changed(TOP," Window #1 Window{a22 u0 com.tencent.lolm/com.tencent.lolm.lgame}:\n mDisplayId=0 mSession=Session{dd2 8000:u0a10409}\n mOwnerUid=10409 package=com.tencent.lolm\n mAttrs={(0,0) ty=APPLICATION fmt=TRANSPARENT\n mActivityRecord=ActivityRecord{beef u0 com.tencent.lolm/.lgame t2570}\n isVisible=true\n isOnScreen=true\n" TOP,SFAS_IDENTITY_UNKNOWN);
 assert(valid_argv0("com.tencent.lolm\0",17,"com.tencent.lolm"));
 assert(valid_argv0("com.tencent.lolm:render\0",24,"com.tencent.lolm"));
 assert(!valid_argv0("com.tencent.lolm2\0",18,"com.tencent.lolm"));
 assert(!valid_argv0("com.tencent.lolm:\0",18,"com.tencent.lolm"));
 assert(!valid_argv0("com.tencent.lolm",16,"com.tencent.lolm"));
 puts("PASS focused Activity + window session + argv0 identity; ambiguity, secondary display, screen and privacy negatives");
}
