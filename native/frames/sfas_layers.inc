/* Included only by sfas_frames.c, with its bounded parser primitives. */
struct layer_ref { unsigned id, parent; };
struct surface_ref { struct layer_ref link; int wrapped; char name[SFAS_LAYER_CAP], base[SFAS_LAYER_CAP]; };
static int layer_id(const char **cur,unsigned *out){
    const char *p=*cur;unsigned v=0;
    if(*p<'1'||*p>'9')return 0;
    do{unsigned x=(unsigned)(*p++-'0');if(v>((unsigned)INT_MAX-x)/10)return 0;v=v*10+x;}while(digit(*p));
    *out=v;*cur=p;return 1;
}
static int layer_suffix(const char *p,int wrapped,struct layer_ref *r){
    if(*p!='#')return 0;
    ++p;if(!layer_id(&p,&r->id))return 0;
    if(!wrapped)return !*p;
    if(!starts(p," parentId="))return 0;
    p+=10;if(!layer_id(&p,&r->parent))return 0;
    /* Only fields after the real parent are metadata, not part of getName(). */
    unsigned seen=0;
    while(*p==' '){
        ++p;unsigned bit=0;
        if(starts(p,"relativeParentId=")){p+=sizeof("relativeParentId=")-1;bit=1;}
        else if(starts(p,"z=")){p+=2;bit=2;}
        else return 0;
        if(seen&bit)return 0;
        seen|=bit;
        if(*p=='-'&&bit==2)++p;
        const char *first=p;while(digit(*p))++p;
        if(p==first||p-first>10)return 0;
    }
    return *p=='}'&&!p[1];
}
static int matches_component(const char *p,size_t n,const focus *f){
    focus name={0};return component(p,n,&name)&&!strcmp(name.pkg,f->pkg)&&!strcmp(name.cls,f->cls);
}
static int add_link(struct layer_ref *out,const char *suffix){
    struct layer_ref r={0};if(!layer_suffix(suffix,1,&r)||out->id)return 0;
    *out=r;return 1;
}
/* Old ROMs expose names only; new SF lists RequestedLayerState{getName()
 * parentId=...}. For wrapped output require the sole BLAST child of its
 * matching container, and anchor through game Bounds/VRI -> focused WMS
 * window -> the same ActivityRecord. Never use relative Z as a parent. */
static int layer_pick(char *buf,const focus *f,char out[SFAS_LAYER_CAP]){
    struct surface_ref surf[2]={0};
    struct layer_ref act={0},win={0},vri={0},bounds={0};
    char *save=NULL;
    for(char *l=strtok_r(buf,"\n",&save);l;l=strtok_r(NULL,"\n",&save)){
        l=trim(l);int wrap=starts(l,"RequestedLayerState{");
        const char *raw=l+(wrap?sizeof("RequestedLayerState{")-1:0),*p=raw;
        const char *hex=p;while(hexch(*hex))++hex;
        if(hex>p&&hex-p<=16&&*hex==' ')p=hex+1;
        int bracket=starts(p,"SurfaceView[");
        if(bracket||starts(p,"SurfaceView - ")){
            p+=bracket?12:14;
            const char *e=p;while(*e&&*e!=']'&&*e!='('&&*e!='#'&&!white(*e))++e;
            if(!matches_component(p,(size_t)(e-p),f))continue;
            if(bracket&&*e++!=']')return 0;
            const char *base=e;const int is_blast=starts(e,"(BLAST)");if(is_blast)e+=7;
            struct surface_ref *r=&surf[is_blast];
            if(r->link.id||!layer_suffix(e,wrap,&r->link)||!copy(r->base,sizeof(r->base),raw,(size_t)(base-raw)))return 0;
            const char *last=e+1;while(digit(*last))++last;
            if(!copy(r->name,sizeof(r->name),raw,(size_t)(last-raw)))return 0;
            r->wrapped=wrap;continue;
        }
        if(!wrap)continue;
        const char *label=NULL;struct layer_ref *link=NULL;
        if(starts(raw,"VRI-")){label=raw+4;link=&vri;}
        else if(starts(raw,"Bounds for - ")){label=raw+13;link=&bounds;}
        else if(p!=raw&&(size_t)(p-raw)==strlen(f->win)+1&&!memcmp(raw,f->win,strlen(f->win))){label=p;link=&win;}
        if(link){
            const char *end=strchr(label,'#');
            if(end&&matches_component(label,(size_t)(end-label),f)&&!add_link(link,end))return 0;
        }else if(starts(raw,"ActivityRecord{")){
            const char *close=strchr(raw,'}');char record_text[SFAS_LAYER_CAP];focus q={0};
            if(close&&copy(record_text,sizeof(record_text),raw,(size_t)(close-raw+1))&&record(record_text,1,&q)&&
               same_app(&q,f)&&!strcmp(q.act,f->act)&&!add_link(&act,close+1))return 0;
        }
    }
    const struct surface_ref *a=&surf[0],*b=&surf[1];
    if(a->link.id&&b->link.id&&(a->link.id==b->link.id||a->wrapped!=b->wrapped||strcmp(a->base,b->base)))return 0;
    if(a->wrapped||b->wrapped){
        if(!a->link.id||!b->link.id||b->link.parent!=a->link.id||!act.id||!win.id||!vri.id||win.parent!=act.id||vri.parent!=win.id)return 0;
        if(a->link.parent!=vri.id&&(!bounds.id||a->link.parent!=bounds.id||bounds.parent!=vri.id))return 0;
        const unsigned ids[]={act.id,win.id,vri.id,bounds.id,a->link.id,b->link.id};
        for(unsigned i=0;i<sizeof ids/sizeof *ids;++i)for(unsigned j=0;j<i;++j)if(ids[i]&&ids[i]==ids[j])return 0;
    }
    const struct surface_ref *r=b->link.id?b:a;
    if(!r->link.id)return 0;
    strcpy(out,r->name);return 1;
}
