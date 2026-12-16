/* Android ARM64 only. A self-contained PRIVATE ImageReader; no display, no game,
   no reader of other windows. Build for Android, not a normal Linux host.
   Requires the platform ANativeWindow exports on the test build. */
#include "../native/probe/sfas_queue.h"
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <dirent.h>
#include <poll.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>

typedef struct AImageReader Reader;
typedef struct ANativeWindow Win;
typedef struct ANativeWindowBuffer Buf;
typedef struct AImage Image;
struct Pixels{int32_t width,height,stride,format;void* bits;uint32_t reserved[6];};
extern int AImageReader_new(int,int,int,int,Reader**);
extern int AImageReader_getWindow(Reader*,Win**);
extern int AImageReader_acquireLatestImage(Reader*,Image**);
extern void AImageReader_delete(Reader*);
extern void AImage_delete(Image*);
extern int ANativeWindow_lock(Win*,struct Pixels*,void*);
extern int ANativeWindow_unlockAndPost(Win*);
extern int ANativeWindow_dequeueBuffer(Win*,Buf**,int*);
extern int ANativeWindow_queueBuffer(Win*,Buf*,int);
static unsigned fds(void){
    DIR *d=opendir("/proc/self/fd"); if(!d)return 0;
    unsigned n=0;while(readdir(d))++n;
    closedir(d);return n;
}
static uint64_t generation(void){
    FILE *s=fopen("/proc/self/stat","r");char line[4096];
    if(!s||!fgets(line,sizeof line,s))return 0;
    fclose(s);char *p=strrchr(line,')');if(!p)return 0;
    for(unsigned i=3;i<=22;++i){p=strchr(p,' ');if(!p)return 0;++p;}
    return strtoull(p,NULL,10);
}
static int consume(Reader*r){
    for(int i=0;i<25;i++){
        Image *im=NULL;
        if(!AImageReader_acquireLatestImage(r,&im)&&im){AImage_delete(im);return 0;}
        usleep(2000);
    }
    return 1;
}
struct Run {Reader *r;Win *w;unsigned total;};
static void *submit(void *ctx){
    struct Run *run=ctx;
    for(int i=0;i<24;i++){
        Buf *b=NULL;int fence=-1;
        if(ANativeWindow_dequeueBuffer(run->w,&b,&fence)||!b)break;
        if(ANativeWindow_queueBuffer(run->w,b,fence)||consume(run->r))break;
        run->total++;usleep(2000);
    }
    return NULL;
}
int main(void){
    Reader *r=NULL;Win *w=NULL;struct Pixels p={0};
    alarm(8);
    int e=AImageReader_new(32,32,1,3,&r);
    if(e||!r){printf("reader failed %d\n",e);return 1;}
    if((e=AImageReader_getWindow(r,&w))||!w){printf("window failed %d\n",e);return 2;}
    if((e=ANativeWindow_lock(w,&p,NULL))){printf("lock failed %d\n",e);return 3;}
    if(p.bits&&p.stride>=32&&p.height>=32&&p.format==1)memset(p.bits,0,32*32*4);
    if((e=ANativeWindow_unlockAndPost(w))||consume(r)){printf("warmup failed %d\n",e);return 4;}
    struct Run s={r,w,0};const uint64_t t=generation();sfas_queue *q=NULL;
    unsigned before=fds();int rc=sfas_queue_open((uint32_t)getpid(),t,&q);
    if(rc){printf("self_open=%s\n",sfas_queue_status(rc));return 5;}
    sfas_queue_sample a={0},b={0},c={0};
    if(sfas_queue_read(q,&a))return 6;
    submit(&s);unsigned first=s.total;
    if(sfas_queue_read(q,&b))return 7;
    pthread_t tid;if(pthread_create(&tid,NULL,submit,&s)||pthread_join(tid,NULL))return 8;
    if(sfas_queue_read(q,&c))return 9;
    sfas_queue_close(q);unsigned after=fds();
    printf("self_offscreen=32x32 main_post=%u main_seen=%llu worker_post=%u worker_seen=%llu before=%u after=%u cpufreq_writes=0\n",first,(unsigned long long)(b.count-a.count),s.total-first,(unsigned long long)(c.count-b.count),before,after);
    AImageReader_delete(r);alarm(0);
    return before && before==after && s.total==48 && first==24 && b.count-a.count==24 && c.count-b.count==24 && c.last_ns>b.last_ns?0:10;
}
