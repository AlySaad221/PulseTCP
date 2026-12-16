// Local HTTP fixture and client share only the endpoint configuration.
static void deadline(SOCKET s){
    DWORD ms=700;
    setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,(char*)&ms,sizeof ms);
    setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,(char*)&ms,sizeof ms);
}
static bool send_all(SOCKET s,const char *data,int len){
    while(len>0){
        int n=send(s,data,len,0);
        if(n<=0)return false;
        len-=n;data+=n;
    }
    return true;
}
#define PAGE "<!doctype html><title>Pulse TCP</title><body style='background:#111427;color:#55efcf;font:24px system-ui;padding:10%'><h1>Pulse TCP</h1>Success! Your request passed through the local TCP proxy.</body>"
#define HEADER "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
static DWORD WINAPI serve(void *arg){
    (void)arg;
    char request[16384],padding[32768];
    memset(padding,' ',sizeof padding);
    while(!stopped()){
        fd_set r;FD_ZERO(&r);FD_SET(server,&r);
        struct timeval tv={0,50000};
        if(select(0,&r,NULL,NULL,&tv)<=0)continue;
        SOCKET s=accept(server,NULL,NULL);
        if(s==INVALID_SOCKET)continue;
        deadline(s);
        int used=0;
        DWORD begin=GetTickCount();
        while(used<16383 && !stopped() && GetTickCount()-begin<2000){
            int n=recv(s,request+used,16383-used,0);
            if(n<=0)break;
            used+=n;request[used]=0;
            if(strstr(request,"\r\n\r\n")){
                if(send_all(s,HEADER PAGE,sizeof(HEADER PAGE)-1) && !strncmp(request,"GET /load ",10))
                    send_all(s,padding,2000+(used*7)%30000);
                break;
            }
        }
        shutdown(s,SD_SEND);
        closesocket(s);
    }
    return 0;
}
static DWORD WINAPI generate(void *arg){
    (void)arg;
    struct sockaddr_in a=local(local_port);
    int ok=0;
    for(int i=0;i<32&&!stopped();i++){
        SOCKET s=socket(AF_INET,SOCK_STREAM,0);
        if(s==INVALID_SOCKET)break;
        deadline(s);
        char req[13000],res[34000];
        int n=snprintf(req,sizeof req,"GET /load HTTP/1.0\r\nHost: localhost\r\nX-Test: ");
        int extra=500+((i*3173+i*i*113)%11000);
        memset(req+n,'a',extra);n+=extra;
        memcpy(req+n,"\r\n\r\n",4);n+=4;
        if(!connect(s,(SOCKADDR*)&a,sizeof a)&&send_all(s,req,n)){
            int got=0,k;
            while((k=recv(s,res+got,sizeof res-got,0))>0)got+=k;
            if(!k && got==(int)sizeof(HEADER PAGE)-1+2000+(n*7)%30000 &&
               !memcmp(res,HEADER PAGE,sizeof(HEADER PAGE)-1))ok++;
        }
        closesocket(s);
        for(int j=0;j<5&&!stopped();j++)Sleep(50);
    }
    if(!stopped())record(ok==32?"Verified":"Error","Demo returned %d of 32 complete responses",ok);
    AcquireSRWLockExclusive(&lock);stats.testing=false;ReleaseSRWLockExclusive(&lock);
    return 0;
}
