/* A read-only smoke test: no sysfs write, no forcing CPU frequency, no pin. */
#include "../native/probe/sfas_probe.h"
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>
int main(void){sfas_probe_freq_monitor*m=NULL;sfas_probe_error e={0};sfas_probe_rc rc=sfas_freq_open(&m,&e);printf("attach=%d errno=%d %s\n",rc,e.sys_errno,e.detail);if(rc)return 1;usleep(1200000);int any=0,bad=0;for(unsigned c=0;c<8;c++){sfas_probe_freq_sample x={0};rc=sfas_freq_read(m,c,&x,&e);bad|=rc!=SFAS_PROBE_OK&&rc!=SFAS_PROBE_NO_EVENT;any|=x.count!=0;printf("cpu=%u rc=%d errno=%d detail=%s count=%"PRIu64" khz=%u\n",c,rc,e.sys_errno,e.detail,x.count,x.khz);}sfas_freq_close(m);return bad?2:any?0:3;}
