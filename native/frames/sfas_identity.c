#define _POSIX_C_SOURCE 200809L
#include "sfas_identity.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define MS INT64_C(1000000)
#define LIMIT (512u*1024u)
static int64_t mono(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return (int64_t)t.tv_sec*1000000000+t.tv_nsec;}
#include "sfas_dump.inc"
static int begins(const char *p,const char *v){return !strncmp(p,v,strlen(v));}
static char *clean(char *s){while(*s==' '||*s=='\t')s++;size_t n=strlen(s);while(n&&isspace((unsigned char)s[n-1]))s[--n]=0;return s;}
static int alpha_(char c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static int digit_(char c){return c>='0'&&c<='9';}
static int pkg_ok(const char*s){if(!s||!*s||strlen(s)>200)return 0;int dot=0,first=1;for(;*s;s++){
 if(*s=='.'&&!first){first=1;dot=1;continue;}
 if(!alpha_(*s)&&(first||(!digit_(*s)&&*s!='_')))return 0;
 first=0;}return dot&&!first;}
static int args_ok(const char*const*a,size_t n){if(!a||!n||n>32)return 0;for(size_t i=0;i<n;i++)if(!pkg_ok(a[i]))return 0;return 1;}
static int uint_(const char **p,uint32_t *v){const char *s=*p;if(!digit_(*s))return 0;uint32_t x=0;while(digit_(*s)){unsigned d=(unsigned)(*s++-'0');if(x>(INT_MAX-d)/10)return 0;x=x*10+d;}*v=x;*p=s;return 1;}
static int token(const char *p,const char *w){size_t n=strlen(w);const char *q=p;while((q=strstr(q,w))!=NULL){if((q==p||isspace((unsigned char)q[-1]))&&(!q[n]||isspace((unsigned char)q[n])))return 1;q++;}return 0;}
struct rec {char handle[17],pkg[SFAS_ID_PKG_CAP],cls[SFAS_ID_COMPONENT_CAP];uint32_t user,task;};
static int record_(const char *p,int act,struct rec *r){
 const char *prefix=act?"ActivityRecord{":"Window{";if(!begins(p,prefix))return 0;p+=strlen(prefix);
 const char *a=p;while(isxdigit((unsigned char)*p))p++;size_t n=(size_t)(p-a);if(!n||n>=sizeof r->handle||!begins(p," u"))return 0;
 memcpy(r->handle,a,n);r->handle[n]=0;p+=2;if(!uint_(&p,&r->user)||*p++!=' ')return 0;
 a=p;while(*p&&*p!='/'&&!isspace((unsigned char)*p)&&*p!='}')p++;n=(size_t)(p-a);if(*p!='/'||!n||n>=sizeof r->pkg)return 0;
 memcpy(r->pkg,a,n);r->pkg[n]=0;if(!pkg_ok(r->pkg))return 0;p++;a=p;
 while(alpha_(*p)||digit_(*p)||*p=='.'||*p=='_'||*p=='$')p++;
 n=(size_t)(p-a);size_t pre=*a=='.'?strlen(r->pkg):0;if(!n||n+pre>=sizeof r->cls)return 0;
 memcpy(r->cls,r->pkg,pre);memcpy(r->cls+pre,a,n);r->cls[n+pre]=0;
 if(act){if(!begins(p," t"))return 0;p+=2;if(!uint_(&p,&r->task))return 0;}
 return !strcmp(p,act?"}":"}:");
}
static int same(const struct rec *a,const struct rec *b){return a->user==b->user&&!strcmp(a->pkg,b->pkg)&&!strcmp(a->cls,b->cls);}
static int session_pid(const char *p,uint32_t *pid){const char *s=strstr(p," mSession=Session{");if(!s||strstr(s+1," mSession=Session{"))return 0;
 s+=strlen(" mSession=Session{");const char *a=s;while(isxdigit((unsigned char)*s))s++;if(s==a||*s++!=' '||!uint_(&s,pid)||!*pid||!begins(s,":u0a"))return 0;
 s+=4;uint32_t app=0;if(!uint_(&s,&app)||*s++!='}')return 0;return !*s||isspace((unsigned char)*s);}
struct process {uint32_t pid,uid;uint64_t start;};
typedef int (*proc_check)(uint32_t,uint32_t,const char*,uint64_t*);
struct block {int candidate,bad;unsigned seen;uint32_t pid,uid;};
static int finish_block(const struct block *b,struct process *p){
 if(!b->candidate||b->bad||b->seen!=63)return 1;
 if(p->pid&&(p->pid!=b->pid||p->uid!=b->uid))return 0;
 p->pid=b->pid;p->uid=b->uid;return 1;
}
static int parse_dump(char *buf,const char *const *allow,size_t n,proc_check check,sfas_identity *out){
 int section=0,def=0,top=-1,displays=0,focused=0,heads=0,windows=0,awake=0,unlocked=0,dream=0;
 struct rec app={0};struct process pid={0};struct block b={0};char *save=NULL;
 for(char *line=strtok_r(buf,"\n",&save);line;line=strtok_r(NULL,"\n",&save)){
  char *s=clean(line);
  if(begins(s,"mTopFocusedDisplayId=")){const char *q=s+strlen("mTopFocusedDisplayId=");uint32_t id;
   if(top!=-1||!uint_(&q,&id)||*q||id!=0)return SFAS_IDENTITY_UNKNOWN;
   top=(int)id;continue;}
  if(!strcmp(s,"WINDOW MANAGER DISPLAY CONTENTS (dumpsys window displays)")){if(++heads!=1)return SFAS_IDENTITY_UNKNOWN;section=1;continue;}
  if(!strcmp(s,"WINDOW MANAGER WINDOWS (dumpsys window windows)")){if(++windows!=1||heads!=1)return SFAS_IDENTITY_UNKNOWN;section=2;continue;}
  if(begins(s,"WINDOW MANAGER ")){if(section==2&&!finish_block(&b,&pid))return SFAS_IDENTITY_UNKNOWN;memset(&b,0,sizeof b);section=0;def=0;continue;}
  if(section==1){
   if(begins(s,"Display: mDisplayId=")){const char*q=s+strlen("Display: mDisplayId=");uint32_t id;
    if(!uint_(&q,&id)||(*q&&!isspace((unsigned char)*q)))return SFAS_IDENTITY_UNKNOWN;
    def=id==0;if(def&&++displays!=1)return SFAS_IDENTITY_UNKNOWN;continue;}
   if(!def)continue;
   if(begins(s,"mFocusedApp=")){if(++focused!=1||!record_(s+strlen("mFocusedApp="),1,&app))return SFAS_IDENTITY_UNKNOWN;}
   if(begins(s,"mAwake=")){if(++awake!=1||!token(s,"mAwake=true")||!token(s,"mScreenOnFully=true"))return SFAS_IDENTITY_UNKNOWN;}
   if(begins(s,"isKeyguardShowing=")){if(++unlocked!=1||strcmp(s,"isKeyguardShowing=false"))return SFAS_IDENTITY_UNKNOWN;}
   if(begins(s,"mShowingDream=")){if(++dream!=1||!token(s,"mShowingDream=false")||!token(s,"mDreamingLockscreen=false"))return SFAS_IDENTITY_UNKNOWN;}
   if((begins(s,"mFixedRotationLaunchingApp=")&&strcmp(s,"mFixedRotationLaunchingApp=null"))||begins(s,"mScreenRotationAnimation:"))return SFAS_IDENTITY_UNKNOWN;
   continue;
  }
  if(section!=2)continue;
  if(begins(s,"Window #")){
   if(!finish_block(&b,&pid))return SFAS_IDENTITY_UNKNOWN;
   memset(&b,0,sizeof b);
   const char *q=s+strlen("Window #");uint32_t idx=0;struct rec w={0};
   if(!uint_(&q,&idx)||*q++!=' ')return SFAS_IDENTITY_UNKNOWN;
   b.candidate=focused==1&&record_(q,0,&w)&&same(&app,&w);continue;
  }
  if(!b.candidate)continue;
  unsigned bit=0;int ok=1;
  if(begins(s,"mDisplayId=")){bit=1;ok=token(s,"mDisplayId=0")&&session_pid(s,&b.pid);}
  else if(begins(s,"mOwnerUid=")){const char*q=s+strlen("mOwnerUid=");char p[SFAS_ID_PKG_CAP+12];snprintf(p,sizeof p,"package=%s",app.pkg);bit=2;
   ok=uint_(&q,&b.uid)&&b.uid>=10000&&b.uid<100000&&isspace((unsigned char)*q)&&token(s,p);}
  else if(begins(s,"mActivityRecord=")){struct rec q={0};bit=4;ok=record_(s+strlen("mActivityRecord="),1,&q)&&same(&app,&q)&&!strcmp(app.handle,q.handle)&&app.task==q.task;}
  else if(begins(s,"mAttrs=")){bit=8;ok=token(s,"ty=BASE_APPLICATION")||token(s,"ty=APPLICATION");}
  else if(begins(s,"isOnScreen=")){bit=16;ok=!strcmp(s,"isOnScreen=true");}
  else if(begins(s,"isVisible=")){bit=32;ok=!strcmp(s,"isVisible=true");}
  if((b.seen&bit)||!ok)b.bad=1;
  b.seen|=bit;
 }
 if(!finish_block(&b,&pid)||heads!=1||windows!=1||displays!=1||focused!=1||top!=0||awake!=1||unlocked!=1||dream!=1)return SFAS_IDENTITY_UNKNOWN;
 int listed=0;for(size_t i=0;i<n;i++)if(!strcmp(allow[i],app.pkg))listed=1;
 if(!listed||app.user)return SFAS_IDENTITY_FOREIGN;
 if(!pid.pid||!check||!check(pid.pid,pid.uid,app.pkg,&pid.start)||!pid.start)return SFAS_IDENTITY_STALE;
 out->pid=pid.pid;out->start_ticks=pid.start;out->pid_confirmed=1;out->user_id=app.user;
 strcpy(out->package,app.pkg);strcpy(out->component,app.cls);return SFAS_IDENTITY_CLEAR;
}
static ssize_t get_file(int dir,const char *name,char *out,size_t cap){
 int fd=openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;
 size_t used=0;while(used<cap-1){ssize_t n=read(fd,out+used,cap-1-used);if(n<0&&errno==EINTR)continue;
  if(n<0){close(fd);return -1;}if(!n)break;used+=(size_t)n;}
 close(fd);out[used]=0;return used==cap-1?-1:(ssize_t)used;
}
static uint64_t ticks(int dir){
 char b[4096];if(get_file(dir,"stat",b,sizeof b)<=0)return 0;
 char *p=strrchr(b,')');if(!p||p[1]!=' ')return 0;p+=2;
 for(int i=3;i<22;i++){p=strchr(p,' ');if(!p)return 0;while(*p==' ')++p;}
 if(!digit_(*p))return 0;
 char *e=NULL;errno=0;unsigned long long n=strtoull(p,&e,10);return !errno&&*e==' '?(uint64_t)n:0;
}
static int valid_argv0(const char *buf,size_t n,const char *pkg){
 const char *end=memchr(buf,0,n);if(!end)return 0;const size_t len=strlen(pkg);
 if((size_t)(end-buf)<len||memcmp(buf,pkg,len))return 0;
 if(buf+len==end)return 1;
 if(buf[len]!=':'||buf+len+1==end)return 0;
 for(const char*p=buf+len+1;p<end;++p)if(!alpha_(*p)&&!digit_(*p)&&*p!='_'&&*p!='.')return 0;
 return 1;
}
static int owned_process(uint32_t pid,uint32_t uid,const char*pkg,uint64_t *start){
 char path[64],cmd[2048];snprintf(path,sizeof path,"/proc/%u",pid);
 int d=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(d<0)return 0;
 struct stat before,after;uint64_t a=ticks(d);ssize_t n=get_file(d,"cmdline",cmd,sizeof cmd);
 int good=a&&n>0&&valid_argv0(cmd,(size_t)n,pkg)&&!fstat(d,&before)&&before.st_uid==uid&&
   ticks(d)==a&&!stat(path,&after)&&after.st_dev==before.st_dev&&after.st_ino==before.st_ino&&after.st_uid==uid;
 close(d);if(good)*start=a;return good;
}
const char *sfas_identity_reason(unsigned s){switch(s){
 case SFAS_IDENTITY_CLEAR:return "confirmed";case SFAS_IDENTITY_FOREIGN:return "not_target";
 case SFAS_IDENTITY_STALE:return "process_unconfirmed";default:return "unknown";}}
int sfas_identity_inspect(const char *const *allow,size_t n,sfas_identity *out){
 if(!out)return SFAS_IDENTITY_BAD;
 memset(out,0,sizeof *out);
 if(!args_ok(allow,n)){out->status=SFAS_IDENTITY_BAD;return (int)out->status;}
 char *buf=malloc(LIMIT);if(!buf){out->status=SFAS_IDENTITY_UNKNOWN;return (int)out->status;}
 int rc=SFAS_IDENTITY_UNKNOWN;int64_t t=mono();
 if(t&&run("window","visible-apps",NULL,buf,LIMIT,t+350*MS))rc=parse_dump(buf,allow,n,owned_process,out);
 free(buf);out->status=(unsigned)rc;return rc;
}
