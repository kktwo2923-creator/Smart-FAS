/* Optional Android smoke test. No CLI target, no frame generation, no game.
   A successful attach/read/close is not evidence of real frame delivery. */
#define _GNU_SOURCE 1
#include "../native/probe/sfas_queue.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <dirent.h>
static unsigned fdcount(void){
    DIR *d=opendir("/proc/self/fd"); if(!d)return 0;
    unsigned n=0;while(readdir(d))++n;
    closedir(d);return n;
}
int main(void){
    FILE *s=fopen("/proc/self/stat","r");char line[4096];
    if(!s||!fgets(line,sizeof line,s))return 2;
    fclose(s);
    char *p=strrchr(line,')');if(!p)return 2;
    for(unsigned i=3;i<=22;++i){p=strchr(p,' ');if(!p)return 2;++p;}
    const uint64_t ticks=strtoull(p,NULL,10);if(!ticks)return 2;
    const unsigned before=fdcount();
    sfas_queue *q=NULL;
    int rc=sfas_queue_open((uint32_t)getpid(),ticks,&q);
    printf("self_only open=%s; ",sfas_queue_status(rc));
    if(!rc){
        sfas_queue_sample out={0};rc=sfas_queue_read(q,&out);
        printf("read=%d events=%llu; ",rc,(unsigned long long)out.count);
    }
    sfas_queue_close(q);
    const unsigned after=fdcount();printf("fd_before=%u fd_after=%u cpufreq_writes=0\n",before,after);
    return before==after&&before?rc:99;
}
