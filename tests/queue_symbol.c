// Read the same system library as the optional counter, never open a probe.
#include "../native/probe/sfas_queue.c"
int queue_symbol_present(void){
    int fd=open("/system/lib64/libgui.so",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return 1;
    uint64_t pos=0;int rc=library(fd,&pos);close(fd);return rc||!pos;
}
