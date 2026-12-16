#include "../src/proxy.c"
#include <assert.h>
#define SIZE 262144
static DWORD WINAPI echo(void *arg){
    SOCKET s=*(SOCKET*)arg;
    free(arg);
    DWORD timeout=5000; setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof timeout);
    char *p=malloc(SIZE);
    int used=0,n;
    while((n=recv(s,p+used,min(1024,SIZE-used),0))>0){
        used+=n;
        if(used==SIZE)break;
    }
    char last;
    assert(used==SIZE && recv(s,&last,1,0)==0);
    assert(send_all(s,p,SIZE));
    shutdown(s,SD_SEND);closesocket(s);free(p);return 0;
}
static DWORD WINAPI client(void *arg){
    SOCKET s=socket(AF_INET,SOCK_STREAM,0);
    struct sockaddr_in a=local(local_port);
    assert(connect(s,(SOCKADDR*)&a,sizeof a)==0);
    char *p=malloc(SIZE),buf[4096];
    for(int i=0;i<SIZE;i++)p[i]=(char)(i+(uintptr_t)arg);
    assert(send_all(s,p,SIZE));
    shutdown(s,SD_SEND);
    int n,used=0;
    while((n=recv(s,buf,sizeof buf,0))>0){
        assert(used+n<=SIZE && !memcmp(p+used,buf,n));used+=n;
    }
    assert(n==0 && used==SIZE);
    free(p);closesocket(s);return 0;
}
int main(void){
    setbuf(stdout,NULL);_set_abort_behavior(0,_WRITE_ABORT_MSG | _CALL_REPORTFAULT); WSADATA data;assert(!WSAStartup(MAKEWORD(2,2),&data));
    SOCKET fixture=bind_local(0);
    struct sockaddr_in a;int len=sizeof a;
    assert(!getsockname(fixture,(SOCKADDR*)&a,&len));
    int dest=ntohs(a.sin_port);
    assert(start_proxy(dest,"127.0.0.1",dest,false)==WSAEINVAL);
    assert(start_proxy(dest,"",0,true)!=0);
    assert(!start_proxy(19080,"",0,true));
    run_demo();
    for(int i=0;i<150 && snapshot().testing;i++)Sleep(100);
    Stats st=snapshot();
    printf("%s, %llu bytes up / %llu down\n",st.events[0].message,
        (unsigned long long)st.bytes[0],(unsigned long long)st.bytes[1]);
    printf("total %u active %u errors %u testing %d\n",st.total,st.active,st.errors,st.testing); if(st.total==0){puts("No local connections. Check loopback permissions.");stop_proxy();WSACleanup();return 1;}
    assert(st.total==32 && !st.errors && !st.active && !st.testing && st.bytes[1]>0);
    stop_proxy();
    assert(!start_proxy(19080,"127.0.0.1",dest,false));
    HANDLE clients[8],servers[8];
    for(uintptr_t i=0;i<8;i++)clients[i]=CreateThread(NULL,0,client,(void*)i,0,NULL);
    for(int i=0;i<8;i++){
        SOCKET *s=malloc(sizeof *s);
        *s=accept(fixture,NULL,NULL);
        servers[i]=CreateThread(NULL,0,echo,s,0,NULL);
    }
    for(int i=0;i<8;i++){join(&clients[i]);join(&servers[i]);}
    st=snapshot();
    assert(!st.active&&!st.errors&&st.total==8&&st.bytes[0]==8*SIZE&&st.bytes[1]==8*SIZE);
    puts("8 concurrent clients, binary payloads, half-close and counters passed");
    closesocket(fixture);
    SOCKET s=socket(AF_INET,SOCK_STREAM,0);
    a=local(19080);assert(!connect(s,(SOCKADDR*)&a,sizeof a));
    for(int i=0;i<100&&!snapshot().errors;i++)Sleep(100);
    assert(snapshot().errors==1);closesocket(s);
    stop_proxy();WSACleanup();
    puts("Unavailable upstream, invalid route, port conflict and restart passed");
}

