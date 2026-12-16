#include "../src/proxy.h"
#include <assert.h>
static char input[2][70001],output[2][70001];
static int pos[2],written[2],closed[2],calls;
static int fake_recv(SOCKET s,char *buf,int len,int flags){
    (void)flags;
    int count=min(len,70001-pos[s]);
    memcpy(buf,input[s]+pos[s],count);
    pos[s]+=count;
    return count;
}
static int fake_send(SOCKET s,const char *buf,int len,int flags){
    (void)flags;
    if(++calls%7==0){WSASetLastError(WSAEWOULDBLOCK);return -1;}
    int count=min(len,137);
    int d=1-(int)s;
    assert(written[d]+count<=70001);
    memcpy(output[d]+written[d],buf,count);
    written[d]+=count;
    return count;
}
static int fake_shutdown(SOCKET s,int how){assert(how==SD_SEND);closed[s]++;return 0;}
static int fake_close(SOCKET s){(void)s;return 0;}
#define recv fake_recv
#define send fake_send
#define shutdown fake_shutdown
#define closesocket fake_close
#include "../src/proxy.c"
int main(void){
    WSADATA w;assert(!WSAStartup(MAKEWORD(2,2),&w));
    Session s={.fd={0,1},.id=1};
    stats.active=1;
    for(int d=0;d<2;d++)for(int i=0;i<70001;i++)input[d][i]=(char)(i*37+d);
    fd_set ready;FD_ZERO(&ready);FD_SET(0,&ready);FD_SET(1,&ready);
    for(int d=0;d<2;d++){
        for(int i=0;i<2000 && !s.pipe[d].eof;i++)pump(&s,d,&ready,&ready);
        assert(closed[1-d]==1 && written[d]==70001 && snapshot().bytes[d]==70001);
        assert(!memcmp(input[d],output[d],70001));
        assert(snapshot().active==1u-d);
    }
    assert(!s.id && !snapshot().errors);
    for(int i=0;i<80;i++)record("System","Event %d",i);
    assert(stats.count==64 && !strcmp(stats.events[63].message,"Event 16"));
    puts("PASS: 140002 binary bytes, partial writes, retries, half-close, counters and log rollover");
    WSACleanup();
}
