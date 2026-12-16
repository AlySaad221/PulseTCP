#include "proxy.h"
#include <stdarg.h>

#define LIMIT 96
#define BLOCK 16384
typedef struct {
    char buf[BLOCK];
    int offset, length;
    bool eof;
} Pipe;
typedef struct {
    SOCKET fd[2];
    Pipe pipe[2];
    bool connecting;
    DWORD last;
    unsigned id;
} Session;

static Session sessions[LIMIT];
static SRWLOCK lock=SRWLOCK_INIT;
static Stats stats;
static SOCKET listener,server;
static HANDLE worker,http,test;
static volatile LONG stopping;
static struct sockaddr_in target;
static int local_port;
int upstream_port;

static bool stopped(void){return InterlockedCompareExchange(&stopping,0,0)!=0;}
Stats snapshot(void){
    AcquireSRWLockShared(&lock);
    Stats copy=stats;
    ReleaseSRWLockShared(&lock);
    return copy;
}
static void record(const char *kind,const char *fmt,...){
    SYSTEMTIME t;
    GetLocalTime(&t);
    Event e={0};
    snprintf(e.time,sizeof e.time,"%02u:%02u:%02u",t.wHour,t.wMinute,t.wSecond);
    snprintf(e.type,sizeof e.type,"%s",kind);
    va_list args;
    va_start(args,fmt);
    vsnprintf(e.message,sizeof e.message,fmt,args);
    va_end(args);
    AcquireSRWLockExclusive(&lock);
    if(!strcmp(kind,"Error")) stats.errors++;
    if(stats.count<64) stats.count++;
    memmove(stats.events+1,stats.events,(stats.count-1)*sizeof e);
    stats.events[0]=e;
    ReleaseSRWLockExclusive(&lock);
}
static struct sockaddr_in local(int port){
    struct sockaddr_in a={0};
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    a.sin_port=htons(port);
    return a;
}
static SOCKET bind_local(int port){
    SOCKET s=socket(AF_INET,SOCK_STREAM,0);
    if(s==INVALID_SOCKET)return s;
    BOOL yes=TRUE;
    setsockopt(s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(char*)&yes,sizeof yes);
    struct sockaddr_in a=local(port);
    if(bind(s,(SOCKADDR*)&a,sizeof a)||listen(s,SOMAXCONN)){
        int err=WSAGetLastError();
        closesocket(s);
        WSASetLastError(err);
        return INVALID_SOCKET;
    }
    return s;
}
static void finish(Session *s,const char *reason,int error){
    closesocket(s->fd[0]);
    if(s->fd[1]!=INVALID_SOCKET)closesocket(s->fd[1]);
    AcquireSRWLockExclusive(&lock);
    stats.active--;
    ReleaseSRWLockExclusive(&lock);
    if(error)record("Error","#%u   %s (WSA %d)",s->id,reason,error);
    else record("Closed","#%u   %s",s->id,reason);
    s->id=0;
}
static void admit(void){
    struct sockaddr_in peer;
    int n=sizeof peer;
    SOCKET client=accept(listener,(SOCKADDR*)&peer,&n);
    if(client==INVALID_SOCKET)return;
    int i=0;
    while(i<LIMIT && sessions[i].id)i++;
    if(i==LIMIT){
        closesocket(client);
        record("Error","Connection limit reached");
        return;
    }
    Session *s=&sessions[i];
    memset(s,0,sizeof *s);
    AcquireSRWLockExclusive(&lock);
    stats.active++;
    s->id=++stats.total;
    ReleaseSRWLockExclusive(&lock);
    s->fd[0]=client;
    s->fd[1]=socket(AF_INET,SOCK_STREAM,0);
    s->last=GetTickCount();
    u_long yes=1;
    if(s->fd[1]==INVALID_SOCKET || ioctlsocket(client,FIONBIO,&yes) ||
       ioctlsocket(s->fd[1],FIONBIO,&yes)){
        finish(s,"Socket setup failed",WSAGetLastError());
        return;
    }
    if(connect(s->fd[1],(SOCKADDR*)&target,sizeof target)){
        int err=WSAGetLastError();
        if(err!=WSAEWOULDBLOCK){finish(s,"Connect failed",err);return;}
        s->connecting=true;
    }
    record("Accepted","#%u   Client 127.0.0.1:%u",s->id,ntohs(peer.sin_port));
}
// One bounded buffer per direction. Pause reads until all pending bytes drain.
static void pump(Session *s,int d,fd_set *reads,fd_set *writes){
    Pipe *p=&s->pipe[d];
    SOCKET in=s->fd[d],out=s->fd[1-d];
    if(p->eof)return;
    if(p->length && FD_ISSET(out,writes)){
        int n=send(out,p->buf+p->offset,p->length,0);
        if(n<=0){
            int err=n?WSAGetLastError():WSAECONNRESET;
            if(err!=WSAEWOULDBLOCK)finish(s,"Send failed",err);
            return;
        }
        p->offset+=n;
        p->length-=n;
        s->last=GetTickCount();
        AcquireSRWLockExclusive(&lock);
        stats.bytes[d]+=n;
        ReleaseSRWLockExclusive(&lock);
    }else if(!p->length && FD_ISSET(in,reads)){
        int n=recv(in,p->buf,BLOCK,0);
        if(n<0){
            int err=WSAGetLastError();
            if(err!=WSAEWOULDBLOCK)finish(s,"Read failed",err);
            return;
        }
        if(!n){
            p->eof=true;
            shutdown(out,SD_SEND);
            if(s->pipe[1-d].eof)finish(s,"Transfer complete",0);
            return;
        }
        p->length=n;
        p->offset=0;
        s->last=GetTickCount();
    }
}
static DWORD WINAPI relay(void *unused){
    (void)unused;
    while(!stopped()){
        fd_set r,w,x;
        FD_ZERO(&r);FD_ZERO(&w);FD_ZERO(&x);
        FD_SET(listener,&r);
        for(Session *s=sessions;s<sessions+LIMIT;s++)if(s->id){
            if(s->connecting){
                FD_SET(s->fd[1],&w);FD_SET(s->fd[1],&x);
            }else for(int d=0;d<2;d++)if(!s->pipe[d].eof){
                if(s->pipe[d].length){FD_SET(s->fd[1-d],&w);}
                else {FD_SET(s->fd[d],&r);}
            }
        }
        struct timeval timeout={0,50000};
        if(select(0,&r,&w,&x,&timeout)<0){
            record("Error","select failed (%d)",WSAGetLastError());
            Sleep(100);continue;
        }
        for(Session *s=sessions;s<sessions+LIMIT;s++)if(s->id){
            if(GetTickCount()-s->last>(s->connecting?8000u:300000u)){
                finish(s,"Timeout",WSAETIMEDOUT);continue;
            }
            if(s->connecting){
                if(FD_ISSET(s->fd[1],&x)||FD_ISSET(s->fd[1],&w)){
                    int err=0,n=sizeof err;
                    if(getsockopt(s->fd[1],SOL_SOCKET,SO_ERROR,(char*)&err,&n))err=WSAGetLastError();
                    if(err)finish(s,"Upstream unavailable",err);
                    else s->connecting=false;
                }
            }else{
                pump(s,0,&r,&w);
                if(s->id)pump(s,1,&r,&w);
            }
        }
        if(FD_ISSET(listener,&r))admit();
    }
    for(Session *s=sessions;s<sessions+LIMIT;s++)if(s->id)finish(s,"Proxy stopped",0);
    return 0;
}

#include "demo.inc"

static void join(HANDLE *h){
    if(*h){WaitForSingleObject(*h,INFINITE);CloseHandle(*h);*h=NULL;}
}
void stop_proxy(void){
    InterlockedExchange(&stopping,1);
    join(&test);join(&worker);join(&http);
    if(listener!=INVALID_SOCKET)closesocket(listener);
    if(server!=INVALID_SOCKET)closesocket(server);
    listener=server=INVALID_SOCKET;
    record("System","Listener stopped");
}
int start_proxy(int port,const char *ip,int dest,bool demo){
    target=local(dest);
    if(port<1||port>65535)return WSAEINVAL;
    if(!demo && (dest<1||dest>65535||inet_pton(AF_INET,ip,&target.sin_addr)!=1 ||
        !target.sin_addr.s_addr || (port==dest && (ntohl(target.sin_addr.s_addr)>>24)==127)))return WSAEINVAL;
    local_port=port;
    server=INVALID_SOCKET;
    listener=bind_local(port);
    if(listener==INVALID_SOCKET)return WSAGetLastError();
    memset(&stats,0,sizeof stats);
    InterlockedExchange(&stopping,0);
    if(demo){
        server=bind_local(0);
        int len=sizeof target;
        if(server==INVALID_SOCKET || getsockname(server,(SOCKADDR*)&target,&len)){
            int err=WSAGetLastError();stop_proxy();return err;
        }
        http=CreateThread(NULL,0,serve,NULL,0,NULL);
    }
    upstream_port=ntohs(target.sin_port);
    worker=CreateThread(NULL,0,relay,NULL,0,NULL);
    if(!worker||(demo&&!http)){stop_proxy();return WSAENOBUFS;}
    record("System","Listening on 127.0.0.1:%d",port);
    return 0;
}
void run_demo(void){
    if(server==INVALID_SOCKET||snapshot().testing)return;
    join(&test);
    AcquireSRWLockExclusive(&lock);stats.testing=true;ReleaseSRWLockExclusive(&lock);
    test=CreateThread(NULL,0,generate,NULL,0,NULL);
    if(!test){
        AcquireSRWLockExclusive(&lock);stats.testing=false;ReleaseSRWLockExclusive(&lock);
        record("Error","Test thread unavailable");
    }
}
