/* Fixed-argv, bounded dumpsys transport. Included per read-only observer. */
static int remain(int64_t until){int64_t now=mono();return now>0&&now<until?(int)((until-now+MS-1)/MS):0;}
static int run(const char *service,const char *option,const char *arg,char *buf,size_t cap,int64_t deadline){
    int64_t now=mono(),until=now+160*MS;if(deadline<until)until=deadline;
    if(!now||!remain(until))return 0;
    int fd[2];if(pipe(fd))return 0;
    if(fcntl(fd[0],F_SETFD,FD_CLOEXEC)<0||fcntl(fd[1],F_SETFD,FD_CLOEXEC)<0||fcntl(fd[0],F_SETFL,O_NONBLOCK)<0){close(fd[0]);close(fd[1]);return 0;}
    pid_t pid=fork();if(!pid){
        close(fd[0]);if(dup2(fd[1],STDOUT_FILENO)<0)_exit(127);if(fd[1]!=STDOUT_FILENO)close(fd[1]);
        /* Route diagnostic text into the same checked stream, not inherited logs. */
        if(dup2(STDOUT_FILENO,STDERR_FILENO)<0)_exit(127);
        execl("/system/bin/dumpsys","dumpsys","-T","140",service,option,arg,(char *)NULL);_exit(127);
    }
    close(fd[1]);if(pid<0){close(fd[0]);return 0;}
    size_t n=0;int ok=0,status=0;for(;;){
        int ms=remain(until);if(ms<=0)break;struct pollfd p={fd[0],POLLIN,0};int r=poll(&p,1,ms);
        if(r<0&&errno==EINTR)continue;
        if(r<=0||(p.revents&(POLLERR|POLLNVAL)))break;
        ssize_t k=read(fd[0],buf+n,cap-1-n);
        if(k<0&&(errno==EINTR||errno==EAGAIN))continue;
        if(k==0){ok=1;break;}
        if(k<0||memchr(buf+n,0,(size_t)k))break;
        n+=(size_t)k;if(n>=cap-1)break;
    }
    close(fd[0]);buf[n]=0;
    /* EOF does not itself prove child exit. WNOHANG keeps a stalled client
     * from postponing the safety decision beyond the per-command deadline. */
    while(ok&&remain(until)){pid_t w=waitpid(pid,&status,WNOHANG);if(w==pid){return WIFEXITED(status)&&WEXITSTATUS(status)==0&&n&&buf[n-1]=='\n'&&!strstr(buf,"DUMP TIMEOUT")&&!strstr(buf,"Permission Denial");}
        if(w<0&&errno!=EINTR)return 0;
        (void)poll(NULL,0,1);
    }
    (void)kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}return 0;
}
