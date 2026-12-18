#define _POSIX_C_SOURCE 200809L
#include "sfas_frames.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define COMPONENT 512
#define MS INT64_C(1000000)
#define HISTORY 512
#define MAX_AGE (250*MS)
#define CAP (512u*1024u)

typedef struct { char pkg[SFAS_PKG_CAP], cls[COMPONENT], win[17], act[17], user[12]; } focus;
struct sfas_frames { focus f; char layer[SFAS_LAYER_CAP]; int64_t anchor, period, hist[HISTORY]; size_t nh, head; int rearm, scope; sfas_hud permit; sfas_foreground proof; };
static int alpha(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
static int digit(char c){return c>='0'&&c<='9';}
static int hexch(char c){return digit(c)||(c>='a'&&c<='f')||(c>='A'&&c<='F');}
static int white(char c){return c==' '||c=='\t'||c=='\r';}
static char *trim(char *p){while(white(*p))p++;size_t n=strlen(p);while(n&&white(p[n-1]))p[--n]=0;return p;}
static int starts(const char *s,const char *p){return !strncmp(s,p,strlen(p));}
static int copy(char *out,size_t cap,const char *s,size_t n){if(!n||n>=cap)return 0;memcpy(out,s,n);out[n]=0;return 1;}
static int word(const char *s,const char *w){size_t n=strlen(w);const char *p=s;while((p=strstr(p,w))){if((p==s||white(p[-1]))&&(!p[n]||white(p[n])||p[n]=='}'))return 1;p++;}return 0;}
static int component(const char *s,size_t n,focus *f){
    const char *slash=memchr(s,'/',n);if(!slash||!copy(f->pkg,sizeof(f->pkg),s,(size_t)(slash-s)))return 0;
    int dot=0,first=1;for(const char *p=f->pkg;*p;p++){
        if(*p=='.'&&!first){dot=first=1;continue;}if(!alpha(*p)&&(first||(!digit(*p)&&*p!='_')))return 0;first=0;
    }
    if(!dot||first)return 0;
    const char *a=slash+1;size_t k=n-(size_t)(a-s);if(!k)return 0;
    for(size_t i=0;i<k;i++)if(!alpha(a[i])&&!digit(a[i])&&a[i]!='.'&&a[i]!='_'&&a[i]!='$')return 0;
    size_t pre=*a=='.'?strlen(f->pkg):0;if(pre+k>=sizeof(f->cls))return 0;
    memcpy(f->cls,f->pkg,pre);memcpy(f->cls+pre,a,k);f->cls[pre+k]=0;return 1;
}
static int same_app(const focus *a,const focus *b){return !strcmp(a->pkg,b->pkg)&&!strcmp(a->cls,b->cls)&&!strcmp(a->user,b->user);}
static int same_win(const focus *a,const focus *b){return same_app(a,b)&&!strcmp(a->win,b->win);}
/* Parse strict Window{...} / ActivityRecord{...}; window title and activity must agree. */
static int record(const char *p,int activity,focus *f){
    const char *prefix=activity?"ActivityRecord{":"Window{";if(!starts(p,prefix))return 0;p+=strlen(prefix);
    const char *b=p;while(hexch(*p))p++;if(!copy(activity?f->act:f->win,17,b,(size_t)(p-b))||!starts(p," u"))return 0;
    p+=2;b=p;while(digit(*p))p++;if(!copy(f->user,sizeof(f->user),b,(size_t)(p-b))||*p++!=' ')return 0;
    b=p;while(*p&&*p!='}'&&!white(*p))p++;if(!component(b,(size_t)(p-b),f))return 0;
    if(activity){if(!starts(p," t"))return 0;p+=2;if(!digit(*p))return 0;while(digit(*p))p++;}
    return !strcmp(p,"}");
}
static int allowed(const char *p,const char *const *a,size_t n){if(a)for(size_t i=0;i<n;i++)if(a[i]&&!strcmp(p,a[i]))return 1;return 0;}
static sfas_fstatus display(char *buf,const char *const *allow,size_t n,focus *f){
    focus app={0},top={0},opaque={0};unsigned seen=0;int no_opaque=0;char *save=NULL;
    for(char *l=strtok_r(buf,"\n",&save);l;l=strtok_r(NULL,"\n",&save)){
        l=trim(l);unsigned bit=0;int ok=1;
        if(starts(l,"Display: mDisplayId=")){bit=1;ok=!strcmp(l,"Display: mDisplayId=0")||!strcmp(l,"Display: mDisplayId=0 (organized)");}
        else if(starts(l,"mCurrentFocus=")){bit=2;ok=record(l+14,0,f);}
        else if(starts(l,"mFocusedApp=")){bit=4;ok=record(l+12,1,&app);}
        else if(starts(l,"mTopFullscreenOpaqueWindowState=")){bit=8;ok=record(strchr(l,'=')+1,0,&top);}
        else if(starts(l,"mObscuringWindow=")){
            bit=16;const char *value=strchr(l,'=')+1;
            no_opaque=!strcmp(value,"null");ok=no_opaque||record(value,0,&opaque);
        }
        else if(starts(l,"mAwake=")){bit=32;ok=word(l,"mAwake=true")&&word(l,"mScreenOnFully=true")&&word(l,"mScreenOnEarly=true");}
        else if(starts(l,"isKeyguardShowing=")){bit=64;ok=!strcmp(l,"isKeyguardShowing=false");}
        else if(starts(l,"mShowingDream=")){bit=128;ok=word(l,"mShowingDream=false")&&word(l,"mDreamingLockscreen=false");}
        else if(starts(l,"mTopIsFullscreen=")){bit=256;ok=!strcmp(l,"mTopIsFullscreen=true");}
        else if(starts(l,"mFixedRotationLaunchingApp=")){bit=512;ok=!strcmp(l,"mFixedRotationLaunchingApp=null");}
        else if(starts(l,"rootPinnedTask=")){bit=1024;ok=!strcmp(l,"rootPinnedTask=null");}
        else if(starts(l,"mScreenRotationAnimation:"))return SFAS_F_UNKNOWN;
        if(!ok||(seen&bit))return SFAS_F_UNKNOWN;
        seen|=bit;
    }
    const unsigned required=1|2|4|16|32|64|128;
    /* null means no opaque WMS occluder was selected, not zero overlay.
     * In that case require an explicit matching fullscreen policy window. */
    if((seen&required)!=required||!same_app(f,&app)||(!no_opaque&&!same_win(f,&opaque))||
       (no_opaque&&!(seen&8))||((seen&8)&&!same_win(f,&top)))return SFAS_F_UNKNOWN;
    strcpy(f->act,app.act);return allowed(f->pkg,allow,n)?SFAS_F_OK:SFAS_F_DENIED;
}
/* Read Rect.toShortString exactly; requested size alone says nothing about
 * the frame WMS actually placed. Reject out-of-range/duplicate fields. */
static int rect(const char *line,const char *key,long v[4]){
    const char *s=strstr(line,key);if(!s||strstr(s+1,key))return 0;s+=strlen(key);
    const char *punct[]={"[",",","][",","};for(int i=0;i<4;i++){
        size_t n=strlen(punct[i]);if(strncmp(s,punct[i],n))return 0;s+=n;
        if(!digit(*s)&&!(*s=='-'&&digit(s[1])))return 0;
        char *end=NULL;errno=0;v[i]=strtol(s,&end,10);if(errno||v[i]<-1000000||v[i]>1000000)return 0;s=end;
    }
    return *s==']'&&(!s[1]||white(s[1]));
}
static int is_point(const long r[4]){return r[0]==r[2]&&r[1]==r[3];}
#include "sfas_hud.inc"
/* Strict baseline for all modes. Z-ordered visible blocks. The sole exception above the app: an inactive
 * ACCESSIBILITY_OVERLAY with BOTH input-blocking flags and a proven 0x0
 * layout, 0x0 request and 0x0 current+previous WMS frame. Never skip bars,
 * panels, an IME, or any positive-area overlay, even a trusted system one. */
enum visibility {VIS_INVALID,VIS_CLEAR,VIS_OVERLAY,VIS_PANEL};
static enum visibility visible_grade(char *buf,const focus *f,unsigned toast_uid){
    char *save=NULL;unsigned flags=0;int blocks=0,game=0,header=0,cue=0,cues=0;
    int overlay=0,panel=0,dubious=0,kind_ok=0,no_focus=0,nonmodal=0,other_activity=0;
    for(char *l=strtok_r(buf,"\n",&save);l;l=strtok_r(NULL,"\n",&save)){
        l=trim(l);
        if(!strcmp(l,"WINDOW MANAGER WINDOWS (dumpsys window windows)")){if(++header!=1)return 0;continue;}
        if(starts(l,"Window #")){
            if(blocks){
                if(game)return flags!=255?VIS_INVALID:panel?VIS_PANEL:overlay?VIS_OVERLAY:VIS_CLEAR;
                if(cue){if(flags!=63)return VIS_INVALID;}
                else if(flags!=127||dubious||other_activity){
                    overlay=1;
                    if(flags!=127||!kind_ok||!no_focus||!nonmodal||other_activity)panel=1;
                }
            }
            if(!header||blocks>=32)return VIS_INVALID;
            char prefix[32];snprintf(prefix,sizeof(prefix),"Window #%d ",blocks++);if(!starts(l,prefix)||l[strlen(l)-1]!=':')return 0;
            l[strlen(l)-1]=0;const char *w=l+strlen(prefix);if(!starts(w,"Window{")||w[strlen(w)-1]!='}')return 0;
            focus top={0};game=record(w,0,&top)&&same_win(f,&top);flags=0;cue=0;
            dubious=kind_ok=no_focus=nonmodal=other_activity=0;
            const char *space=strchr(w,' ');
            if(!game&&toast_uid&&space&&!strncmp(w,"Window{",7)&&!strcmp(space," u0 Toast}")){
                if(++cues>1)return 0;
                cue=1;
            }
            continue;
        }
        if(!blocks)continue;
        unsigned bit=0;int ok=1;
        if(starts(l,"mDisplayId=")){bit=1;ok=word(l,"mDisplayId=0");}
        else if(game){
            if(starts(l,"mOwnerUid=")){bit=2;char pkg[SFAS_PKG_CAP+10];snprintf(pkg,sizeof(pkg),"package=%s",f->pkg);ok=word(l,pkg);}
            else if(starts(l,"mAttrs=")){bit=4;ok=word(l,"ty=BASE_APPLICATION")||word(l,"ty=APPLICATION");}
            else if(starts(l,"mActivityRecord=")){bit=8;focus a={0};ok=record(l+16,1,&a)&&same_app(f,&a)&&!strcmp(f->act,a.act);}
            else if(starts(l,"mViewVisibility=")){bit=16;ok=word(l,"mViewVisibility=0x0")&&word(l,"mObscured=false")&&word(l,"mHaveFrame=true");}
            else if(starts(l,"isOnScreen=")){bit=32;ok=!strcmp(l,"isOnScreen=true");}
            else if(starts(l,"isVisible=")){bit=64;ok=!strcmp(l,"isVisible=true");}
            else if(starts(l,"Frames:")){long a[4],d[4];bit=128;ok=rect(l," frame=",a)&&rect(l," display=",d)&&d[0]<d[2]&&d[1]<d[3]&&!memcmp(a,d,sizeof(a));}
        }else if(cue){
            if(starts(l,"mOwnerUid=")){char uid[32];snprintf(uid,sizeof(uid),"mOwnerUid=%u",toast_uid);bit=2;ok=word(l,uid)&&word(l,"package=com.android.systemui");}
            else if(starts(l,"mAttrs=")){bit=4;ok=word(l,"ty=TOAST")&&word(l,"fmt=TRANSLUCENT");}
            else if(starts(l,"fl=")){bit=8;ok=word(l+3,"NOT_FOCUSABLE")&&word(l+3,"NOT_TOUCHABLE")&&!word(l+3,"DIM_BEHIND")&&!word(l+3,"BLUR_BEHIND");}
            else if(starts(l,"Frames:")){long a[4],d[4];bit=16;ok=rect(l," frame=",a)&&rect(l," display=",d)&&
                a[2]>a[0]&&a[3]>a[1]&&d[2]>d[0]&&d[3]>d[1]&&a[0]>=d[0]&&a[1]>=d[1]&&a[2]<=d[2]&&a[3]<=d[3]&&
                a[3]-a[1]<=(d[3]-d[1])/3;}
            else if(starts(l,"mViewVisibility=")){bit=32;ok=word(l,"mHaveFrame=true");}
            else if(starts(l,"mActivityRecord=")&&strcmp(l,"mActivityRecord=null"))return 0;
        }else{
            if(starts(l,"mAttrs=")){
                bit=2;ok=starts(l,"mAttrs={(0,0)(0x0) ")&&word(l,"ty=ACCESSIBILITY_OVERLAY");
                kind_ok=word(l,"ty=ACCESSIBILITY_OVERLAY")||word(l,"ty=APPLICATION_OVERLAY")||
                   word(l,"ty=NAVIGATION_BAR_PANEL")||word(l,"ty=2314");
            }else if(starts(l,"fl=")){
                bit=4;no_focus=word(l+3,"NOT_FOCUSABLE");
                const int can_touch=!word(l+3,"NOT_TOUCHABLE");
                nonmodal=(!can_touch||word(l+3,"NOT_TOUCH_MODAL"))&&!word(l+3,"DIM_BEHIND")&&!word(l+3,"BLUR_BEHIND");
                ok=no_focus&&!can_touch&&nonmodal;
            }else if(starts(l,"Requested w=")){bit=8;ok=word(l,"w=0")&&word(l,"h=0");}
            else if(starts(l,"Frames:")){long a[4],b[4];bit=16;ok=rect(l," frame=",a)&&is_point(a)&&rect(l," last=",b)&&is_point(b);}
            else if(starts(l,"mViewVisibility=")){bit=32;ok=word(l,"mHaveFrame=true");}
            else if(starts(l,"mOwnerUid=")){bit=64;ok=strstr(l," package=")!=NULL;}
            else if(starts(l,"mActivityRecord=")&&strcmp(l,"mActivityRecord=null"))other_activity=1;
        }
        if(bit&flags)return VIS_INVALID;
        if(!ok){
            if(game||cue||bit==1)return VIS_INVALID;
            dubious=1;
        }
        flags|=bit;
    }
    return header!=1||!game||flags!=255?VIS_INVALID:panel?VIS_PANEL:overlay?VIS_OVERLAY:VIS_CLEAR;
}
static int visible_mode(char *buf,const focus *f,unsigned toast_uid){return visible_grade(buf,f,toast_uid)==VIS_CLEAR;}
/* Kept in the fixture API for the legacy strict decision. */
#ifdef SFAS_FRAMES_FIXTURE
static int visible(char *buf,const focus *f){return visible_mode(buf,f,0);}
#endif
#include "sfas_layers.inc"
static int number(const char **in,int64_t *v){
    const char *s=*in;while(white(*s))s++;if(!digit(*s))return 0;
    int64_t n=0;do{int d=*s++-'0';if(n>(INT64_MAX-d)/10)return 0;n=n*10+d;}while(digit(*s));
    if(*s&&!white(*s))return 0;
    *in=s;*v=n;return 1;
}
static void seed(sfas_frames *s,const focus *f,const char *layer,int64_t period,int64_t t){
    sfas_frames_reset(s);s->f=*f;strcpy(s->layer,layer);s->period=period;s->anchor=t;
}
static int cmp_ns(const void *a,const void *b){int64_t x=*(const int64_t *)a,y=*(const int64_t *)b;return (x>y)-(x<y);}
/* Chronological AOSP FrameTracker order. Never sort an out-of-order dump into
 * plausible-looking data. Missing middle fences are barriers, not intervals. */
static sfas_fstatus collect(sfas_frames *s,const focus *f,const char *layer,char *buf,int64_t now,sfas_frame_batch *out){
    int64_t t[SFAS_BATCH_CAP],period=0;size_t nt=0,rows=0;char *save=NULL;int hole=0;
    for(char *l=strtok_r(buf,"\n",&save);l;l=strtok_r(NULL,"\n",&save)){
        const char *p=trim(l);if(!*p)continue;int64_t a,b,c;
        if(!number(&p,&a))return SFAS_F_GAP;
        if(!period){if(*p||a<MS||a>100*MS)return SFAS_F_GAP;period=a;continue;}
        if(++rows>SFAS_BATCH_CAP||!number(&p,&b)||!number(&p,&c)||*p)return SFAS_F_GAP;
        /* Only column 2 is the presentation fence. Unavailable desired/ready
         * times do not invalidate an actual fence (e.g. auto timestamp = 0). */
        if(b==0||b==INT64_MAX){if(nt)hole=1;continue;}
        if(b>now)return SFAS_F_GAP;
        if(hole){nt=0;hole=0;} /* do not join frames across an unknown row */
        if(nt&&b<t[nt-1])return SFAS_F_GAP;
        if(!nt||b!=t[nt-1])t[nt++]=b;
    }
    if(!nt||now-t[nt-1]>MAX_AGE)return SFAS_F_STALE;
    int64_t last=t[nt-1];
    if(s->rearm){
        if(!same_win(f,&s->f)||strcmp(f->act,s->f.act)||strcmp(layer,s->layer)||s->period!=period)return SFAS_F_UNKNOWN;
        seed(s,f,layer,period,last);return SFAS_F_WARMUP;
    }
    if(!same_win(f,&s->f)||strcmp(f->act,s->f.act)||strcmp(layer,s->layer)||s->period!=period){seed(s,f,layer,period,last);return SFAS_F_WARMUP;}
    if(last<=s->anchor)return SFAS_F_STALE;
    size_t i=0;while(i<nt&&t[i]!=s->anchor)i++;
    if(i==nt){seed(s,f,layer,period,last);return SFAS_F_GAP;}
    size_t n=0;int64_t total=0;for(++i;i<nt;i++){
        int64_t d=t[i]-t[i-1];if(d<MS||d>MAX_AGE){seed(s,f,layer,period,last);return SFAS_F_GAP;}
        out->dt_ns[n++]=d;total+=d;
    }
    if(!n)return SFAS_F_STALE;
    for(i=0;i<n;i++){s->hist[s->head++%HISTORY]=out->dt_ns[i];if(s->nh<HISTORY)s->nh++;}
    s->anchor=last;strcpy(out->pkg,f->pkg);strcpy(out->layer,layer);out->n=n;
    out->last_present_ns=last;out->refresh_period_ns=period;out->fps=n*1e9/(double)total;out->window_n=s->nh;
    int64_t span=0;for(i=0;i<s->nh;++i)span+=s->hist[i];
    out->rolling_fps=s->nh*1e9/(double)span;
    if(s->nh>=100){int64_t sorted[HISTORY],sum=0;memcpy(sorted,s->hist,s->nh*sizeof(int64_t));qsort(sorted,s->nh,sizeof(int64_t),cmp_ns);
        size_t k=(s->nh+99)/100;for(i=0;i<k;i++)sum+=sorted[s->nh-1-i];out->low1_fps=k*1e9/(double)sum;}
    return SFAS_F_OK;
}
#ifdef SFAS_FRAMES_FIXTURE_CLOCK
static int64_t mono(void);
#else
static int64_t mono(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return (int64_t)t.tv_sec*1000000000+t.tv_nsec;}
#endif
/* Test substitution is compile-time only. Production has no command/path/env
 * override. Never invoke a shell, even for layer names controlled by apps. */
#ifdef SFAS_FRAMES_FIXTURE
static int run(const char *service,const char *option,const char *arg,char *buf,size_t cap,int64_t deadline);
#else
#include "sfas_dump.inc"
#endif
static sfas_fstatus read_display(char *buf,const char *const *allow,size_t n,focus *f,int64_t end){
    if(!allow||!n)return SFAS_F_DENIED;
    if(!run("window","displays",NULL,buf,CAP,end))return SFAS_F_IO;
    return display(buf,allow,n,f);
}
static sfas_fstatus guard(char *buf,const char *const *allow,size_t n,focus *f,int64_t end,sfas_foreground *out,const sfas_hud *h){
    if(out){out->hud_enabled=h&&h->enabled;strcpy(out->hud_reason,"none");}
    sfas_fstatus r=read_display(buf,allow,n,f,end);if(r!=SFAS_F_OK)return r;
    if(out)strcpy(out->pkg,f->pkg);
    if(!run("window","visible",NULL,buf,CAP,end))return SFAS_F_IO;
    // Always evaluate the strict parser first. A secondary pass may ONLY
    // promote its readable, non-modal result, never a malformed/panel window.
    char *raw=h&&h->pid?strdup(buf):NULL;
    enum visibility vis=visible_grade(buf,f,0);
    if(vis==VIS_OVERLAY && out){
        const char *why=raw?hud_decide(raw,f,h,&out->hud_layers):h&&h->enabled?"identity":"strict";
        if(!why && h && h->enabled==1){vis=VIS_CLEAR;out->hud_passed=1;why="verified";}
        strcpy(out->hud_reason,why?why:"eligible");
    }else if(out&&vis==VIS_PANEL)strcpy(out->hud_reason,"modal");
    else if(out&&vis==VIS_INVALID)strcpy(out->hud_reason,"incomplete");
    free(raw);
    if(vis==VIS_INVALID)return SFAS_F_UNKNOWN;
    if(out){
        out->gate=vis==VIS_CLEAR?SFAS_GATE_CLEAR:SFAS_GATE_OVERLAY;
        out->frame_readable=vis==VIS_CLEAR||vis==VIS_OVERLAY;
    }
    return vis==VIS_CLEAR?SFAS_F_OK:SFAS_F_OVERLAY;
}
sfas_frames *sfas_frames_new(void){return calloc(1,sizeof(sfas_frames));}
void sfas_frames_reset(sfas_frames *s){
    if(s){sfas_hud h=s->permit;memset(s,0,sizeof(*s));s->permit=h;}
}
void sfas_frames_set_hud(sfas_frames *s,const sfas_hud *policy){
    if(!s)return;
    sfas_hud next={0};if(policy&&memchr(policy->pkg,0,sizeof policy->pkg))next=*policy;
    const sfas_hud *p=&s->permit;
    if(p->enabled!=next.enabled||p->pid!=next.pid||p->birth!=next.birth||strcmp(p->pkg,next.pkg)||
       p->scene_uid!=next.scene_uid||p->games_uid!=next.games_uid||p->sysui_uid!=next.sysui_uid||p->sidebar_uid!=next.sidebar_uid)
        sfas_frames_reset(s);
    s->permit=next;
}
void sfas_frames_last_guard(const sfas_frames *s,sfas_foreground *out){
    if(out){if(s)*out=s->proof;else memset(out,0,sizeof(*out));}
}
sfas_fstatus sfas_frames_recheck(sfas_frames *s,const char *pkg){
    if(!s||!pkg||!s->anchor||(s->scope!=0&&s->scope!=3)||strcmp(s->f.pkg,pkg))return SFAS_F_UNKNOWN;
    const char *allow[]={pkg};focus f={0};sfas_foreground result={0};
    int64_t start=mono();char *buf=malloc(CAP);if(!buf)return SFAS_F_IO;
    sfas_fstatus r=guard(buf,allow,1,&f,start+300*MS,&result,&s->permit);free(buf);
    int64_t now=mono();if(r!=SFAS_F_OK)return r;
    if(start<=0||now<start||now>start+300*MS||!same_win(&f,&s->f)||strcmp(f.act,s->f.act)||
       (s->scope==3)!=result.hud_passed || (result.hud_passed && (now<s->anchor || now-s->anchor>MAX_AGE)))return SFAS_F_UNKNOWN;
    return SFAS_F_OK;
}
void sfas_frames_rearm(sfas_frames *s){if(s&&s->anchor)s->rearm=1;}
void sfas_frames_free(sfas_frames *s){free(s);}
sfas_fstatus sfas_frames_guard(const char *const *allow,size_t n,char pkg[SFAS_PKG_CAP]){
    if(!pkg)return SFAS_F_UNKNOWN;
    *pkg=0;if(!n||!allow)return SFAS_F_DENIED;char *buf=malloc(CAP);if(!buf)return SFAS_F_IO;
    focus f={0};sfas_fstatus r=guard(buf,allow,n,&f,mono()+300*MS,NULL,NULL);free(buf);if(r==SFAS_F_OK)strcpy(pkg,f.pkg);return r;
}
sfas_fstatus sfas_frames_inspect(const char *const *allow,size_t n,sfas_foreground *out){
    if(!out)return SFAS_F_UNKNOWN;
    memset(out,0,sizeof(*out));
    if(!allow||!n)return SFAS_F_DENIED;
    char *buf=malloc(CAP);if(!buf)return SFAS_F_IO;
    focus f={0};const sfas_fstatus r=guard(buf,allow,n,&f,mono()+300*MS,out,NULL);
    free(buf);return r;
}
unsigned sfas_frames_delay_ms(const sfas_frames *s){return s&&s->period>0&&s->period<=10*MS?100u:200u;}
sfas_fstatus sfas_frames_cue_guard(sfas_frames *s,const char *pkg,unsigned systemui_uid){
    if(!s||!pkg||!*pkg||!s->anchor||s->scope!=0||strcmp(s->f.pkg,pkg)||strcmp(s->f.user,"0")||systemui_uid<1000)
        return SFAS_F_UNKNOWN;
    char *buf=malloc(CAP);if(!buf)return SFAS_F_IO;
    const char *allow[]={pkg};focus f={0};int64_t end=mono()+300*MS;sfas_fstatus r=SFAS_F_IO;
    if(run("window","displays",NULL,buf,CAP,end)){
        r=display(buf,allow,1,&f);
        if(r==SFAS_F_OK){
            if(!same_win(&s->f,&f)||strcmp(s->f.act,f.act))r=SFAS_F_UNKNOWN;
            else if(!run("window","visible",NULL,buf,CAP,end))r=SFAS_F_IO;
            else if(!visible_mode(buf,&f,systemui_uid))r=SFAS_F_UNKNOWN;
        }
    }
    free(buf);return r;
}
enum frame_mode { FRAME_STRICT, FRAME_OBSERVE, FRAME_ACQUIRE };
static sfas_fstatus poll_frames(sfas_frames *s,const char *const *allow,size_t n,sfas_frame_batch *out,
                                sfas_foreground *fg,enum frame_mode mode,const char *const *defer,size_t ndefer,
                                int *left_app){
    if(left_app)*left_app=0;
    if(fg)memset(fg,0,sizeof(*fg));
    if(!out){sfas_frames_reset(s);return SFAS_F_UNKNOWN;}memset(out,0,sizeof(*out));if(!s)return SFAS_F_UNKNOWN;
    sfas_foreground proof={0};int keep=0,leading_scope=-1;
    const int acquire=mode==FRAME_ACQUIRE;
    sfas_fstatus r=SFAS_F_DENIED;char *buf=NULL;focus a={0},b={0};char layer[SFAS_LAYER_CAP]={0};int64_t now=mono(),end=now+420*MS;
    if(!allow||!n)goto done;
    if(!now||!(buf=malloc(CAP))){r=SFAS_F_IO;goto done;}
    /* In steady state the previous successful guard is the leading bookend.
     * The uncached, full guard below is mandatory on EVERY poll. Never bridge
     * the ring across a different window/activity token, PID-like layer id,
     * display period, or a failed guard. This saves a WMS dump per hot poll. */
    if(s->anchor&&allowed(s->f.pkg,allow,n)){a=s->f;leading_scope=s->scope;}
    else if(acquire){
        r=guard(buf,allow,n,&a,now+300*MS,&proof,&s->permit);
        if(r==SFAS_F_OK&&allowed(a.pkg,defer,ndefer))r=SFAS_F_DEFERRED;
        if(r!=SFAS_F_OK&&!(r==SFAS_F_OVERLAY&&proof.frame_readable)){
            if(fg&&(r==SFAS_F_OVERLAY||r==SFAS_F_DEFERRED))*fg=proof;
            goto done;
        }
        /* Use the leading WMS read to select the layer. Keep its old budget
         * separate from the frame-read/post-check budget on cold entry. */
        now=mono();if(now<=0){r=SFAS_F_IO;goto done;}end=now+420*MS;
        leading_scope=proof.gate==SFAS_GATE_OVERLAY?2:proof.hud_passed?3:0;
    }else{
        if(!run("window","displays",NULL,buf,CAP,end)){r=SFAS_F_IO;goto done;}
        r=display(buf,allow,n,&a);if(r!=SFAS_F_OK)goto done;
    }
    char latency[24*1024];sfas_fstatus source=SFAS_F_OK;
    if(!run("SurfaceFlinger","--list",NULL,buf,CAP,end))source=SFAS_F_IO;
    else if(!layer_pick(buf,&a,layer))source=SFAS_F_LAYER;
    else if(!run("SurfaceFlinger","--latency",layer,latency,sizeof(latency),end))source=SFAS_F_IO;
    if(source!=SFAS_F_OK&&(!acquire||proof.frame_readable)){
        /* No frames to admit. Report the current attempt's leading check
         * as a diagnostic on cold reads; it cannot start a Session. */
        if(fg&&acquire)*fg=proof;
        r=source;goto done;
    }
    /* With only an old anchor, still obtain current WMS evidence on an SF
     * failure for diagnostics. There is no fallback to the old snapshot. */
    memset(&proof,0,sizeof(proof));
    r=guard(buf,allow,n,&b,end,&proof,&s->permit);
    if(r==SFAS_F_DENIED&&left_app){
        now=mono();
        if(now>0&&now<=end&&*b.pkg)*left_app=1;
        else r=SFAS_F_IO;
    }
    if(*proof.pkg&&(!same_win(&a,&b)||strcmp(a.act,b.act))){r=SFAS_F_UNKNOWN;goto done;}
    if(fg&&(!acquire||r==SFAS_F_OK||r==SFAS_F_OVERLAY))*fg=proof;
    if(r!=SFAS_F_OK&&!(mode!=FRAME_STRICT&&r==SFAS_F_OVERLAY&&proof.frame_readable))goto done;
    now=mono();if(now<=0||now>end){if(acquire&&fg)memset(fg,0,sizeof(*fg));r=SFAS_F_IO;goto done;}
    if(acquire&&proof.gate==SFAS_GATE_CLEAR&&allowed(b.pkg,defer,ndefer)){r=SFAS_F_DEFERRED;goto done;}
    if(source!=SFAS_F_OK){r=source;goto done;}
    const int scope=proof.gate==SFAS_GATE_OVERLAY?2:mode==FRAME_OBSERVE?1:proof.hud_passed?3:0;
    /* When the post-check finds a different visibility scope, even the
     * last fence in this reply may predate the transition. A cold read must
     * prove the new scope on both sides before it can seed a new anchor. */
    if(acquire&&leading_scope!=scope){r=SFAS_F_WARMUP;goto done;}
    if(s->anchor&&s->scope!=scope)sfas_frames_reset(s);
    r=collect(s,&a,layer,latency,now,out);
    if(r==SFAS_F_WARMUP||r==SFAS_F_OK){s->scope=scope;keep=1;}
    if(r==SFAS_F_OK&&scope==2)r=SFAS_F_OVERLAY;
 done:
    free(buf);
    if(!keep){memset(out,0,sizeof(*out));sfas_frames_reset(s);}
    s->proof=proof;
    return r;
}
sfas_fstatus sfas_frames_poll(sfas_frames *s,const char *const *allow,size_t n,sfas_frame_batch *out){
    return poll_frames(s,allow,n,out,NULL,FRAME_STRICT,NULL,0,NULL);
}
sfas_session_poll sfas_frames_poll_session(sfas_frames *s,const char *pkg,sfas_frame_batch *out){
    sfas_session_poll result={0};
    const char *allow[]={pkg};
    result.status=poll_frames(s,allow,pkg&&*pkg?1:0,out,NULL,FRAME_STRICT,NULL,0,&result.left_app);
    return result;
}
int sfas_frames_confirm_exit(const char *pkg){
    if(!pkg||!*pkg)return 0;
    char *buf=malloc(CAP);if(!buf)return 0;
    const char *allow[]={pkg};focus f={0};int64_t now=mono(),until=now+160*MS;
    const int different=now>0&&read_display(buf,allow,1,&f,until)==SFAS_F_DENIED&&*f.pkg;
    now=mono();free(buf);
    return different&&now>0&&now<=until;
}
sfas_fstatus sfas_frames_observe(sfas_frames *s,const char *const *allow,size_t n,sfas_frame_batch *out,sfas_foreground *fg){
    return poll_frames(s,allow,n,out,fg,FRAME_OBSERVE,NULL,0,NULL);
}
sfas_fstatus sfas_frames_acquire(sfas_frames *s,const char *const *allow,size_t n,
                                const char *const *defer,size_t ndefer,sfas_frame_batch *out,sfas_foreground *fg){
    return poll_frames(s,allow,n,out,fg,FRAME_ACQUIRE,defer,ndefer,NULL);
}
const char *sfas_frames_reason(sfas_fstatus r){
    static const char *const v[]={"ok","not_allowlisted","foreground_unproven","layer_unproven","warmup","no_fresh_frames","ring_discontinuity","system_read_failed","foreground_overlay","retry_backoff"};
    return (unsigned)r<sizeof(v)/sizeof(v[0])?v[r]:"invalid";
}
