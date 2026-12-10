/* Sanitized live fixture captured on PLK110 Android 17 / LOLM. */
#define SFAS_FRAMES_FIXTURE
#define SFAS_FRAMES_FIXTURE_CLOCK
#include "../sfas_frames.c"
#include <assert.h>
static int64_t now=1891000000LL;
static int64_t mono(void){return now;}
static const char *display_data,*visible_data,*layers_data,*latency_data;
static const char *exact_layer="61dbbbd SurfaceView[com.tencent.lolm/com.tencent.lolm.lgame](BLAST)#8185";
static int run(const char *service,const char *option,const char *arg,char *buf,size_t cap,int64_t deadline){
    assert(deadline>0);
    const char *source=NULL;
    if(!strcmp(service,"window")&&!strcmp(option,"displays"))source=display_data;
    if(!strcmp(service,"window")&&!strcmp(option,"visible"))source=visible_data;
    if(!strcmp(service,"SurfaceFlinger")&&!strcmp(option,"--list"))source=layers_data;
    if(!strcmp(service,"SurfaceFlinger")&&!strcmp(option,"--latency")){
        assert(arg&&!strcmp(arg,exact_layer));source=latency_data;
    }
    if(!source||strlen(source)>=cap)return 0;
    strcpy(buf,source);return 1;
}
static char *read_file(const char *root,const char *name){
    char p[1024];int n=snprintf(p,sizeof p,"%s/%s.txt",root,name);assert(n>0&&(size_t)n<sizeof p);
    FILE *f=fopen(p,"r");assert(f);char *b=malloc(CAP);assert(b);
    size_t len=fread(b,1,CAP-1,f);assert(feof(f)&&len>0);b[len]=0;fclose(f);return b;
}
int main(int argc,char **argv){
    assert(argc==2);const char *allow[]={"com.tencent.lolm"};
    char *d=read_file(argv[1],"display"),*v=read_file(argv[1],"visible"),*l=read_file(argv[1],"layers");
    display_data=d;visible_data=v;layers_data=l;latency_data="6060606\n";
    sfas_foreground inspected={0};
    assert(sfas_frames_inspect(allow,1,&inspected)==SFAS_F_OVERLAY);
    assert(!strcmp(inspected.pkg,allow[0])&&inspected.gate==SFAS_GATE_OVERLAY&&inspected.frame_readable);
    char pkg[SFAS_PKG_CAP];assert(sfas_frames_guard(allow,1,pkg)==SFAS_F_OVERLAY&&!*pkg);
    sfas_frames *strict=sfas_frames_new();sfas_frame_batch rejected={0};
    assert(sfas_frames_poll(strict,allow,1,&rejected)==SFAS_F_OVERLAY&&!rejected.n);
    /* A stats reply containing only the display period never becomes FPS. */
    assert(sfas_frames_observe(strict,allow,1,&rejected,&inspected)==SFAS_F_STALE&&!rejected.n);
    sfas_frames_free(strict);
    char *d1=strdup(d),*v1=strdup(v),*l1=strdup(l);assert(d1&&v1&&l1);
    focus f={0},known={0};
    assert(record("Window{3824afc u0 com.tencent.lolm/com.tencent.lolm.lgame}",0,&known));strcpy(known.act,"2604796");
    const int fg=display(d1,allow,1,&f), full=visible(v1,&known);
    char layer[SFAS_LAYER_CAP]={0};const int picked=layer_pick(l1,&known,layer);
    fprintf(stderr,"game display=%d strict_visual=%d layer=%d name=%s\n",fg,full,picked,layer);
    /* A live game Activity with mObscuringWindow=null can still be identified;
     * absence of an opaque WindowState does not prove foreground exposure. */
    assert(fg==SFAS_F_OK);
    /* Keeping this separate is essential: P4 used a single reason for both. */
    assert(!full);
    assert(picked&&!strcmp(layer,exact_layer));
    const char *bad[]={"(BLAST)#8185 parentId=8184","parentId=8179","parentId=8147","#8185 parentId=","3824afc com.tencent.lolm/","(BLAST)#8185 parentId=8184}"};
    const char *values[]={"(BLAST)#8185 parentId=8180 relativeParentId=8184","parentId=8185","parentId=8179","#8184 parentId=","deadbee com.tencent.lolm/","(BLAST)#8185 parentId=8184}\nRequestedLayerState{61dbbbd SurfaceView[com.tencent.lolm/com.tencent.lolm.lgame](BLAST)#9967 parentId=8184}"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;++i){
        const char *at=strstr(l,bad[i]);assert(at);char a[8192];
        int x=snprintf(a,sizeof a,"%.*s%s%s",(int)(at-l),l,values[i],at+strlen(bad[i]));assert(x>0&&(size_t)x<sizeof a);
        char unused[SFAS_LAYER_CAP];assert(!layer_pick(a,&known,unused));
    }
    char *a=read_file(argv[1],"ring-a"),*b=read_file(argv[1],"ring-b");
    sfas_frames observe={0};sfas_frame_batch probe={0};
    latency_data=a;assert(sfas_frames_observe(&observe,allow,1,&probe,&inspected)==SFAS_F_WARMUP&&!probe.n);
    now=2150000000LL;latency_data=b;
    assert(sfas_frames_observe(&observe,allow,1,&probe,&inspected)==SFAS_F_OVERLAY&&probe.n==43&&observe.scope==2);
    assert(sfas_frames_cue_guard(&observe,allow[0],10166)==SFAS_F_UNKNOWN);
    char clean[4096];const char *w=strstr(v,"Window #7 Window{");assert(w);
    int len=snprintf(clean,sizeof clean,"WINDOW MANAGER WINDOWS (dumpsys window windows)\nWindow #0 %s",w+10);
    assert(len>0&&(size_t)len<sizeof clean);visible_data=clean;
    assert(sfas_frames_poll(&observe,allow,1,&probe)==SFAS_F_WARMUP&&observe.scope==0&&!probe.n);
    sfas_frames s={0};sfas_frame_batch batch={0};
    assert(collect(&s,&known,layer,a,1891000000LL,&batch)==SFAS_F_WARMUP);
    assert(collect(&s,&known,layer,b,2150000000LL,&batch)==SFAS_F_OK);
    assert(batch.refresh_period_ns==6060606 && batch.n>30 && batch.fps>140 && batch.fps<170);
    printf("present intervals=%zu avg=%.3f refresh_ns=%lld\n",batch.n,batch.fps,(long long)batch.refresh_period_ns);
    free(a);free(b);free(d);free(v);free(l);free(d1);free(v1);free(l1);
    return 0;
}
