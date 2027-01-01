#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdio.h>
int main(int argc,char **argv){
 if(argc<2)return 2;
 pid_t pid=fork();
 if(pid<0)return 2;
 if(pid==0){execv(argv[1],argv+1);_exit(127);}
 struct rusage r;
 int st;
 if(wait4(pid,&st,0,&r)!=pid||!WIFEXITED(st)||WEXITSTATUS(st)!=0)return 3;
 fprintf(stderr,"%ld %ld\n",r.ru_maxrss,
   (r.ru_utime.tv_sec+r.ru_stime.tv_sec)*1000000L+r.ru_utime.tv_usec+r.ru_stime.tv_usec);
 return 0;
}
