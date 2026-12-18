/* Included only by sfas_frames.c. Additional admission after the standard
 * non-modal, game-visible verdict. No shell, no packet/stack data, no titles
 * supplied by users or vendor wildcard rules. */
#include <sys/stat.h>
struct hud_block {
    char *title,*display,*owner,*attrs,*fl,*req,*view,*frames,*shown,*onscreen,*surface;
    char *insets,*region,*opacity; int activity;
};
struct hud_list { struct hud_block layers[16],game; unsigned n; long width,height; };
static int hud_once(const char *line,const char *key){
    const char *at=strstr(line,key);return at && !strstr(at+strlen(key),key);
}
static int hud_num(const char **p,long *v,int sign){
    const char *s=*p;if(sign && *s=='-')++s;
    if(!digit(*s))return 0;
    char *end=NULL;errno=0;long x=strtol(*p,&end,10);
    if(errno||end-s>8||x< -1000000||x>4194304)return 0;
    *p=end;*v=x;return 1;
}
static int hud_ids(const struct hud_block *w,unsigned *pid,unsigned *uid){
    if(!w->owner||!w->display||!hud_once(w->owner,"mOwnerUid=")||!hud_once(w->owner," package=")||
       !hud_once(w->display,"mDisplayId=")||!word(w->display,"mDisplayId=0")||!hud_once(w->display," mSession=Session{"))return 0;
    const char *u=w->owner+strlen("mOwnerUid="), *s=strstr(w->display," mSession=Session{")+strlen(" mSession=Session{");
    long owner,id,who;if(!hud_num(&u,&owner,0)||!white(*u)||owner<1000||owner>=100000)return 0;
    const char *b=s;while(hexch(*s))s++;
    if(s==b||s-b>16||*s++!=' '||!hud_num(&s,&id,0)||id<2||*s++!=':')return 0;
    int app=starts(s,"u0a");if(app)s+=3;
    if(!hud_num(&s,&who,0)||*s++!='}'||(*s&&!white(*s))||
       (app?(owner<10000||(who!=owner&&who!=owner-10000)):who!=owner))return 0;
    *pid=(unsigned)id;*uid=(unsigned)owner;return 1;
}
#ifdef SFAS_FRAMES_FIXTURE
/* Controlled only by the deterministic fixture process. No runtime override. */
static int hud_proc(unsigned pid,unsigned uid,const char *name,uint64_t birth){
    return (pid==990&&uid==10090&&birth==780&&!strcmp(name,"com.tencent.lolm"))||
        (!birth&&((pid==991&&uid==10091&&!strcmp(name,"com.omarea.vtools"))||
        (pid==992&&uid==10092&&!strcmp(name,"com.android.systemui"))||
        (pid==993&&uid==10093&&!strcmp(name,"com.oplus.games"))||
        (pid==994&&uid==10094&&!strcmp(name,"com.coloros.smartsidebar"))||
        (pid==500&&uid==1000&&!strcmp(name,"system_server"))));
}
#else
static int hud_proc(unsigned pid,unsigned uid,const char *name,uint64_t birth){
    char path[64],arg[256];struct stat st;
    snprintf(path,sizeof path,"/proc/%u",pid);
    int d=open(path,O_RDONLY|O_CLOEXEC|O_DIRECTORY|O_NOFOLLOW);if(d<0)return 0;
    int ok=!fstat(d,&st)&&st.st_uid==uid;
    int fd=openat(d,"cmdline",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    ssize_t len=fd<0?-1:read(fd,arg,sizeof arg);if(fd>=0)close(fd);
    ok=ok&&len>0&&memchr(arg,0,(size_t)len)&&!strcmp(name,arg);
    if(ok&&birth){
        char raw[4096];fd=openat(d,"stat",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
        len=fd<0?-1:read(fd,raw,sizeof raw-1);if(fd>=0)close(fd);
        if(len<=0)ok=0;
        else{
            raw[len]=0;char *q=strrchr(raw,')');
            if(!q||q[1]!=' ')ok=0;
            else{
                q+=2;
                for(int i=3;i<22&&q;i++){q=strchr(q,' ');if(q)++q;}
                char *end=NULL;errno=0;
                ok=q&&digit(*q)&&strtoull(q,&end,10)==birth&&!errno&&end&&*end==' ';
            }
        }
    }
    struct stat live;ok=ok&&!stat(path,&live)&&live.st_dev==st.st_dev&&live.st_ino==st.st_ino&&live.st_uid==uid;
    close(d);return ok;
}
#endif
static const char *hud_scan(char *copybuf,const focus *f,struct hud_list *v){
    char *save=NULL;struct hud_block *w=NULL;int game=0;
    for(char *l=strtok_r(copybuf,"\n",&save);l;l=strtok_r(NULL,"\n",&save)){
        l=trim(l);
        if(starts(l,"Window #")){
            if(game)break;
            char *p=strstr(l," Window{");if(!p||strlen(p)<14||strcmp(p+strlen(p)-2,"}:"))return "incomplete";
            p++;p[strlen(p)-1]=0;focus win={0};game=record(p,0,&win)&&same_win(f,&win);
            if(!game && v->n>=16)return "unknown_layer";
            w=game?&v->game:&v->layers[v->n++];char *q=p+7,*b=q;
            while(hexch(*q))q++;
            if(q==b||q-b>16||!starts(q," u0 "))return "identity";
            p[strlen(p)-1]=0;w->title=q+4;continue;
        }
        if(!w)continue;
        #define HUD_PARSE(key,field) if(starts(l,key)){if(w->field)return "incomplete";w->field=l;continue;}
        HUD_PARSE("mDisplayId=",display) HUD_PARSE("mOwnerUid=",owner) HUD_PARSE("mAttrs=",attrs)
        HUD_PARSE("fl=",fl) HUD_PARSE("Requested w=",req) HUD_PARSE("mViewVisibility=",view)
        HUD_PARSE("Frames:",frames) HUD_PARSE("isVisible=",shown) HUD_PARSE("isOnScreen=",onscreen)
        HUD_PARSE("mHasSurface=",surface) HUD_PARSE("mTouchableInsets=",insets)
        HUD_PARSE("touchable region=",region) HUD_PARSE("mShownAlpha=",opacity)
        #undef HUD_PARSE
        if(starts(l,"mActivityRecord=")&&strcmp(l,"mActivityRecord=null"))w->activity=1;
        if(starts(l,"mInMultiWindowMode=")&&!word(l,"mInMultiWindowMode=false"))return "modal";
    }
    return game&&v->n?NULL:"incomplete";
}
static int hud_extent(const long a[4],long w,long h,long *dx,long *dy){
    long x1=a[0]<0?0:a[0],y1=a[1]<0?0:a[1],x2=a[2]>w?w:a[2],y2=a[3]>h?h:a[3];
    *dx=x2-x1;*dy=y2-y1;return *dx>0&&*dy>0;
}
static int hud_touch(const struct hud_block *b,long a[4]){
    if(!b->insets || !b->region || strcmp(b->insets,"mTouchableInsets=3 mGivenInsetsPending=false"))return 0;
    const char *p=b->region;
    if(!strcmp(p,"touchable region=SkRegion()"))return 1;
    const char prefix[]="touchable region=SkRegion((";
    if(!starts(p,prefix))return 0;
    p+=sizeof(prefix)-1;
    for(unsigned i=0;i<4;i++)if(!hud_num(&p,&a[i],1)||(i!=3&&*p++!=','))return 0;
    return !strcmp(p,"))")?2:0;
}
static int hud_named(const struct hud_block *b,const char *name){
    const char *p=strstr(b->owner," package=");if(!p)return 0;
    p+=9;size_t n=strlen(name);return !strncmp(p,name,n)&&(!p[n]||white(p[n]));
}
static int hud_complete(const struct hud_block *b){
    return b->title&&b->attrs&&b->fl&&b->req&&b->view&&b->frames&&b->owner&&b->display&&b->surface&&b->onscreen&&b->shown&&
        !strcmp(b->onscreen,"isOnScreen=true")&&!strcmp(b->shown,"isVisible=true")&&
        word(b->view,"mViewVisibility=0x0")&&word(b->view,"mHaveFrame=true")&&word(b->view,"mObscured=false")&&
        word(b->surface,"mHasSurface=true")&&word(b->surface,"isReadyForDisplay()=true")&&hud_once(b->attrs," ty=")&&
        hud_once(b->attrs," fmt=")&&hud_once(b->view,"mObscured=")&&hud_once(b->view,"mHaveFrame=");
}
static const char *hud_decide(char *buf,const focus *f,const sfas_hud *h,unsigned *n){
    struct hud_list v={0};const char *reason=hud_scan(buf,f,&v);*n=v.n;
    if(reason)return reason;
    const struct hud_block *g=&v.game;long game[4],parent[4];unsigned pid,uid;
    if(!hud_complete(g)||!g->activity||!rect(g->frames," frame=",game)||!rect(g->frames," parent=",parent)||
       game[0]||game[1]||memcmp(game,parent,sizeof game)||game[2]<320||game[3]<320||game[2]>16384||game[3]>16384)return "geometry";
    if(!h->birth||!h->pid||strcmp(h->pkg,f->pkg)||!hud_ids(g,&pid,&uid)||pid!=h->pid||uid<10000||
       !hud_proc(pid,uid,h->pkg,h->birth))return "identity";
    const long w=game[2],ht=game[3];const int64_t area=(int64_t)w*ht;
    int64_t budget=0;unsigned accepted=0;
    for(unsigned i=0;i<v.n;i++){
        const struct hud_block *b=&v.layers[i];long a[4],prior[4],touch[4]={0};
        if(!hud_complete(b))return "incomplete";
        const int inert=word(b->fl+3,"NOT_TOUCHABLE");
        if(b->activity||!word(b->fl+3,"NOT_FOCUSABLE")||(!inert&&!word(b->fl+3,"NOT_TOUCH_MODAL"))||
            word(b->fl+3,"DIM_BEHIND")||word(b->fl+3,"BLUR_BEHIND"))return "modal";
        if(!rect(b->frames," frame=",a)||!rect(b->frames," last=",prior)||!rect(b->frames," parent=",parent)||
           memcmp(parent,game,sizeof game))return "geometry";
        if(memcmp(a,prior,sizeof a))return "unstable";
        if(!hud_ids(b,&pid,&uid))return "identity";
        const char *q=b->req+strlen("Requested w=");long rw,rh;
        if(!hud_num(&q,&rw,0)||!starts(q," h="))return "incomplete";
        q+=3;if(!hud_num(&q,&rh,0)||(*q&&!white(*q))||rw!=a[2]-a[0]||rh!=a[3]-a[1])return "geometry";
        const char *title=b->title,*attrs=b->attrs,*process=NULL;unsigned kind=0,expected=0;
        const int app=word(attrs,"ty=APPLICATION_OVERLAY"),access=word(attrs,"ty=ACCESSIBILITY_OVERLAY");
        const int touch_kind=hud_touch(b,touch);
        long dx,dy;
        if(is_point(a)&&inert&&access&&!rw&&!rh&&starts(attrs,"mAttrs={(0,0)(0x0) "))continue;
        if(!hud_extent(a,w,ht,&dx,&dy))return "geometry";
        const int edge=a[0]<=0||a[2]>=w;
        int64_t used=(int64_t)dx*dy;
        if(!strcmp(title,"com.omarea.vtools")&&hud_named(b,title)&&(app||access)&&word(attrs,"fmt=TRANSLUCENT")){
            expected=h->scene_uid;process="com.omarea.vtools";
            if(a[0]<0||a[1]<0||a[2]>w||a[3]>ht||b->insets||b->region||
               !hud_once(b->owner," appop="))return "geometry";
            // One narrow top bar and one compact movable statistics card.
            // Two bars or two cards remain ambiguous even under one UID.
            if(!a[1]&&dy*100<=ht*6&&dx*2<=w&&used*100<=area*2&&
               ((app&&word(b->owner,"appop=SYSTEM_ALERT_WINDOW"))||
                (access&&word(b->owner,"appop=CREATE_ACCESSIBILITY_OVERLAY"))))kind=1;
            else if(access && word(b->owner,"appop=CREATE_ACCESSIBILITY_OVERLAY")&&
                    word(attrs,"gr=TOP")&&word(attrs,"START")&&a[1]>0&&
                    dx*8<=w&&dy*8<=ht&&used*100<=area)kind=128;
            else return "geometry";
        }else if((!strcmp(title,"ScreenDecorOverlay")||!strcmp(title,"ScreenDecorOverlayBottom"))&&
                 hud_named(b,"com.android.systemui")&&word(attrs,"ty=NAVIGATION_BAR_PANEL")&&word(attrs,"fmt=TRANSLUCENT")){
            expected=h->sysui_uid;process="com.android.systemui";kind=!strcmp(title,"ScreenDecorOverlay")?2:4;
            if(!word(b->fl+3,"FLAG_SLIPPERY")||touch_kind!=1||a[0]<0||a[1]<0||a[2]>w||a[3]>ht||
               !((edge&&dx*10<=w&&dy==ht)||((a[1]==0||a[3]==ht)&&dy*10<=ht&&dx==w)))return "geometry";
            used=0;
        }else if(starts(title,"OplusOSZoomFloatHandleView#")&&hud_named(b,"android")&&uid==1000&&word(attrs,"ty=2314")){
            expected=1000;process="system_server";kind=8;
            const char *id=strchr(title,'#')+1;if(!digit(*id)||strlen(id)>10||strspn(id,"0123456789")!=strlen(id))return "unknown_layer";
            if(memcmp(game,a,sizeof game)||touch_kind!=2||!hud_extent(touch,w,ht,&dx,&dy)||
               (touch[0]>0&&touch[2]<w)||dx*20>w||dy*3>ht||touch[2]-touch[0]>w/3||touch[3]-touch[1]>ht/2)return "geometry";
            used=(int64_t)dx*dy;
        }else if(!strcmp(title,"GameFloatBarView")&&hud_named(b,"com.oplus.games")&&app){
            expected=h->games_uid;process="com.oplus.games";kind=16;
            if(!edge||dx*20>w||dy*3>ht||rw*5>w||rh*3>ht||used*100>area*2||b->insets||b->region)return "geometry";
        }else if(!strcmp(title,"PanelContainerHandler|/main/perf")&&hud_named(b,"com.oplus.games")&&app){
            expected=h->games_uid;process="com.oplus.games";kind=32;
            if(!inert||!hud_once(attrs," alpha=")||!word(attrs,"alpha=0.0")||!b->opacity||
               strcmp(b->opacity,"mShownAlpha=0.0 mAlpha=0.0 mLastAlpha=0.0")||memcmp(game,a,sizeof game))return "modal";
            used=0;
        }else if(!strcmp(title,"OplusOSEdgeFloatBar")&&hud_named(b,"com.coloros.smartsidebar")&&word(attrs,"ty=2314")){
            expected=h->sidebar_uid;process="com.coloros.smartsidebar";kind=64;
            if(!inert||!edge||rw*40>w||rh*3>ht||used*100>area)return "geometry";
        }else return "unknown_layer";
        if(!expected||uid!=expected||!hud_proc(pid,uid,process,0))return "identity";
        if(accepted&kind)return "unknown_layer";
        accepted|=kind;budget+=used;
        if(budget*100>area*4)return "geometry";
    }
    return accepted?NULL:"incomplete";
}
