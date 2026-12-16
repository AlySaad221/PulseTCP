#include "proxy.h"
#include <stdarg.h>
#include <math.h>

enum { WIDTH=1020, HEIGHT=652, HISTORY=61 };
enum { BG=0x0b0e1b, PANEL=0x14192c, EDGE=0x252d46, TEXT=0xf5f7ff,
    MUTED=0xa1acc8, MINT=0x42e6be, SKY=0x57caff, PURPLE=0xae90ff,
    PINK=0xff7999, GOLD=0xffc369, INK=0x101529 };
static HWND window,port,host,dest,mode,start,load;
static HFONT fonts[6];
static HBRUSH field;
static HDC dc;
static bool demo=true,running;
static double rate[2][HISTORY];
static uint64_t previous[2];
static DWORD tick;
static int scroll;
static char status[80]="Ready for local traffic";
static COLORREF color(int hex){return RGB(hex>>16,hex>>8,hex);}
static void box(int x,int y,int w,int h,int r,int fill,int outline){
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,color(fill));SetDCPenColor(dc,color(outline));
    RoundRect(dc,x,y,x+w,y+h,r,r);
}
static void line(int x,int y,int a,int b,int c,int width){
    HPEN p=CreatePen(PS_SOLID,width,color(c));
    HGDIOBJ old=SelectObject(dc,p);
    MoveToEx(dc,x,y,NULL);LineTo(dc,a,b);
    SelectObject(dc,old);DeleteObject(p);
}
static void label(int x,int y,int font,int c,const char *fmt,...){
    char str[220];
    va_list args;va_start(args,fmt);
    vsnprintf(str,sizeof str,fmt,args);va_end(args);
    SelectObject(dc,fonts[font]);SetTextColor(dc,color(c));
    SetBkMode(dc,TRANSPARENT);
    TextOutA(dc,x,y,str,(int)strlen(str));
}
static void amount(char *out,double n){
    const char *units[]={"B","KiB","MiB","GiB","TiB"};
    int i=0;
    while(n>=1024 && i<4){n/=1024;i++;}
    snprintf(out,32,i?"%.1f %s":"%.0f %s",n,units[i]);
}
static void card(int index,const char *name,const char *value,int c,int shade){
    int x=24+246*index;
    box(x,82,234,96,22,PANEL,EDGE);
    label(x+17,96,1,MUTED,"%s",name);
    label(x+16,119,4,TEXT,"%s",value);
    int a=x+195,b=130;
    box(a-20,b-20,40,40,16,shade,shade);
    if(index==0){
        line(a-11,b,a-5,b,c,2);line(a-5,b,a-2,b-9,c,2);
        line(a-2,b-9,a+3,b+9,c,2);line(a+3,b+9,a+6,b,c,2);line(a+6,b,a+12,b,c,2);
    }else if(index==3){
        line(a,b-10,a,b+3,c,3);box(a-2,b+6,5,5,5,c,c);
    }else{
        int d=index==1?-1:1;
        line(a,b-d*9,a,b+d*9,c,2);
        line(a-7,b+d*2,a,b+d*9,c,2);line(a,b+d*9,a+7,b+d*2,c,2);
    }
}
static void chart(void){
    box(24,194,626,242,24,PANEL,EDGE);
    label(44,209,2,TEXT,"Throughput");
    label(44,238,0,MUTED,"Last 30 seconds");
    double peak=1024;
    for(int d=0;d<2;d++)for(int i=0;i<HISTORY;i++)if(rate[d][i]>peak)peak=rate[d][i];
    peak=ceil(peak/1024)*1024;
    for(int i=0;i<=4;i++){
        int y=274+31*i;
        line(122,y,627,y,EDGE,1);
        char s[32];amount(s,peak*(4-i)/4);
        label(44,y-8,0,MUTED,"%s",s);
    }
    for(int i=0;i<6;i++)label(120+i*97,406,0,MUTED,"-%ds",30-i*5);
    label(599,406,0,MUTED,"Now");
    for(int d=1;d>=0;d--){
        int c=d?PURPLE:MINT;
        int x=d?480:320;
        box(x,220,9,9,9,c,c);
        label(x+16,214,1,c,d?"Download":"Upload");
        char s[32];amount(s,rate[d][60]);
        label(x+16,236,0,TEXT,"%s/s",s);
        POINT pts[61];
        for(int i=0;i<=60;i++){
            pts[i]=(POINT){122+504*i/60,398-(int)(124*rate[d][i]/peak)};
            if(i && (rate[d][i]>0||rate[d][i-1]>0)){
                POINT p=pts[i-1],q=pts[i];
                for(int j=p.x;j<q.x;j+=3)
                    line(j,p.y+(j-p.x)*(q.y-p.y)/(q.x-p.x),j,398,d?0x392f5c:0x184044,1);
                line(p.x,p.y,q.x,q.y,c,3);
            }
        }
        if(running)box(622,pts[60].y-4,9,9,9,c,c);
    }
    if(peak==1024&&!running&&snapshot().total==0){
        const char *hint="Start the proxy to see live traffic";
        SelectObject(dc,fonts[1]);
        SetTextColor(dc,color(MUTED));
        SetBkMode(dc,TRANSPARENT);
        RECT bounds={0};
        DrawTextA(dc,hint,-1,&bounds,DT_SINGLELINE|DT_CALCRECT);
        int width=bounds.right+44, height=max(42,bounds.bottom+16);
        int left=374-width/2, top=336-height/2;
        box(left,top,width,height,18,INK,EDGE);
        RECT inner={left+8,top,left+width-8,top+height};
        DrawTextA(dc,hint,-1,&inner,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
}
static void paint(void){
    Stats s=snapshot();
    box(0,0,WIDTH,HEIGHT,0,BG,BG);
    box(24,19,44,44,16,0x7852ed,0x967bff);
    int wave[]={6,16,28,14,8};
    for(int i=0;i<5;i++)line(34+i*6,41-wave[i]/2,34+i*6,41+wave[i]/2,i==2?MINT:TEXT,3);
    label(80,15,3,TEXT,"Pulse");
    label(81,45,0,MUTED,"TCP PROXY   /   OBSERVABILITY");
    box(731,25,105,32,28,running?0x143632:PANEL,EDGE);
    int c=running?MINT:MUTED;
    box(745,37,8,8,8,c,c);label(761,31,1,c,running?"Running":"Stopped");
    char buf[32];
    snprintf(buf,sizeof buf,"%u",s.active);card(0,"Active connections",buf,SKY,0x193450);
    amount(buf,s.bytes[0]);card(1,"Uploaded",buf,MINT,0x143938);
    amount(buf,s.bytes[1]);card(2,"Downloaded",buf,PURPLE,0x30264f);
    snprintf(buf,sizeof buf,"%u",s.errors);card(3,"Errors",buf,PINK,0x402438);
    chart();
    box(666,194,330,242,24,PANEL,EDGE);
    label(686,209,2,TEXT,"Routing");
    label(686,253,0,MUTED,"Local port");label(778,253,0,MUTED,"Target IPv4");label(904,253,0,MUTED,"Port");
    int xx[]={686,778,904},ww[]={82,116,72};
    for(int i=0;i<3;i++)box(xx[i],276,ww[i],37,12,INK,0x37405d);
    label(686,327,0,(!running&&strstr(status,"Error"))?PINK:MUTED,"%s",status);
    box(24,452,972,178,24,PANEL,EDGE);
    label(44,466,2,TEXT,"Event log");
    label(766,470,1,MUTED,"%u connections   /   %d events",s.total,s.count);
    line(44,501,976,501,EDGE,1);
    if(!s.count)label(44,530,1,MUTED,"No events yet. Start the proxy, then run a traffic test.");
    for(int i=0;i<4 && i+scroll<s.count;i++){
        Event *e=&s.events[i+scroll];
        int y=510+i*28;
        label(44,y,5,MUTED,"%s",e->time);
        int tint=!strcmp(e->type,"Error")?PINK:!strcmp(e->type,"Accepted")?SKY:
           !strcmp(e->type,"Closed")?PURPLE:!strcmp(e->type,"System")?GOLD:MINT;
        label(164,y,1,tint,"%s",e->type);
        label(285,y,1,TEXT,"%s",e->message);
    }
    if(s.count>4){
        box(975,510,4,106,4,EDGE,EDGE);
        box(975,510+scroll*88/(s.count-4),4,18,4,PURPLE,PURPLE);
    }
}
static void button(DRAWITEMSTRUCT *b){
    dc=b->hDC;
    int w=b->rcItem.right,h=b->rcItem.bottom;
    bool disabled=b->itemState&ODS_DISABLED;
    int id=b->CtlID;
    int bg=id==1?(running?PINK:MINT):id==2?0x312952:disabled?EDGE:0x7650ed;
    int fg=disabled?MUTED:id==1?BG:id==2?0xcebaff:TEXT;
    const char *title=id==1?(running?"Stop proxy":"Start proxy"):id==2?(demo?"Demo   /   Switch":"Custom   /   Switch"):
        !demo?"Test available in demo":snapshot().testing?"Testing traffic...":"Run traffic test";
    box(0,0,w,h,0,id==1?BG:PANEL,id==1?BG:PANEL);
    box(0,0,w,h,15,bg,(b->itemState&ODS_FOCUS)?TEXT:bg);
    SelectObject(dc,fonts[1]);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color(fg));
    DrawTextA(dc,title,-1,&b->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
}
static void refresh(void){
    EnableWindow(mode,!running);
    EnableWindow(port,!running);
    EnableWindow(host,!running&&!demo);
    EnableWindow(dest,!running&&!demo);
    EnableWindow(load,running&&demo&&!snapshot().testing);
    InvalidateRect(window,NULL,FALSE);
    InvalidateRect(start,NULL,FALSE);
    InvalidateRect(mode,NULL,FALSE);
    InvalidateRect(load,NULL,FALSE);
}
static int number(HWND h){
    char s[16];GetWindowTextA(h,s,sizeof s);
    return atoi(s);
}
static char customIP[32]="127.0.0.1",customPort[8]="8080";
static void action(int id){
    if(id==1){
        if(running){
            stop_proxy();running=false;
            strcpy(status,"Stopped. Start again for a new session.");
            if(demo)SetWindowTextA(dest,"Auto");
        }else{
            char ip[32];GetWindowTextA(host,ip,sizeof ip);
            int n=number(port);
            int err=start_proxy(n,ip,number(dest),demo);
            if(err==WSAEINVAL)strcpy(status,"Error: check IPv4, ports or routing loop.");
            else if(err)snprintf(status,sizeof status,"Error %d: cannot start. Check local port.",err);
            else{
                running=true;scroll=0;tick=GetTickCount();
                memset(rate,0,sizeof rate);memset(previous,0,sizeof previous);
                snprintf(status,sizeof status,demo?"Open http://127.0.0.1:%d or run a test.":"Listening on 127.0.0.1:%d",n);
                char p[12];snprintf(p,sizeof p,"%d",upstream_port);SetWindowTextA(dest,p);
            }
        }
    }else if(id==2&&!running){
        if(!demo){
            GetWindowTextA(host,customIP,sizeof customIP);GetWindowTextA(dest,customPort,sizeof customPort);
        }
        demo=!demo;
        SetWindowTextA(host,demo?"127.0.0.1":customIP);SetWindowTextA(dest,demo?"Auto":customPort);
        strcpy(status,demo?"Built-in local HTTP server":"Forward to a TCP service you control.");
    }else if(id==3&&running&&demo){scroll=0;run_demo();}
    refresh();
}

static HWND control(int id,int x,int y,int w,int h,const char *title){
    HWND child=CreateWindowA(id<=3?"BUTTON":"EDIT",title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|
        (id<=3?BS_OWNERDRAW:ES_AUTOHSCROLL|(id==5?0:ES_NUMBER)),x,y,w,h,window,(HMENU)(INT_PTR)id,NULL,NULL);
    SendMessage(child,WM_SETFONT,(WPARAM)fonts[1],TRUE);
    if(id>3)SendMessage(child,EM_SETLIMITTEXT,id==5?15:5,0);
    return child;
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:
        window=h;
        start=control(1,850,19,146,44,"Start proxy");
        mode=control(2,836,208,140,33,"Switch mode");
        load=control(3,686,366,290,48,"Run traffic test");
        port=control(4,693,285,68,21,"9080");
        host=control(5,784,285,105,21,"127.0.0.1");
        dest=control(6,911,285,58,21,"Auto");
        refresh();SetTimer(h,1,500,NULL);return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,color(TEXT));SetBkColor((HDC)wp,color(INK));return (LRESULT)field;
    case WM_DRAWITEM:button((DRAWITEMSTRUCT*)lp);return TRUE;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED && LOWORD(wp)<=3)action(LOWORD(wp));
        return 0;
    case WM_MOUSEWHEEL:{
        int maxScroll=max(0,snapshot().count-4);
        scroll-=GET_WHEEL_DELTA_WPARAM(wp)/120;
        scroll=min(maxScroll,max(0,scroll));InvalidateRect(h,NULL,FALSE);return 0;
    }
    case WM_TIMER:
        if(running){
            Stats s=snapshot();DWORD now=GetTickCount(),elapsed=now-tick;
            if(elapsed<200)return 0;
            tick=now;
            for(int i=0;i<2;i++){
                memmove(rate[i],rate[i]+1,60*sizeof(double));
                rate[i][60]=(s.bytes[i]-previous[i])*1000.0/elapsed;
                previous[i]=s.bytes[i];
            }
            if(demo && IsWindowEnabled(load)==s.testing){
                EnableWindow(load,!s.testing);InvalidateRect(load,NULL,FALSE);
            }
            InvalidateRect(h,NULL,FALSE);
        }
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC out=BeginPaint(h,&ps);
        dc=CreateCompatibleDC(out);
        HBITMAP bmp=CreateCompatibleBitmap(out,WIDTH,HEIGHT);
        HGDIOBJ old=SelectObject(dc,bmp);
        paint();BitBlt(out,0,0,WIDTH,HEIGHT,dc,0,0,SRCCOPY);
        SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);EndPaint(h,&ps);return 0;
    }
    case WM_DESTROY:
        if(running)stop_proxy();
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcA(h,msg,wp,lp);
}
int WINAPI WinMain(HINSTANCE inst,HINSTANCE prev,LPSTR cmd,int show){
    (void)prev;(void)cmd;
    WSADATA data;
    if(WSAStartup(MAKEWORD(2,2),&data))return 1;
    int sizes[]={14,16,21,27,31,16};
    for(int i=0;i<6;i++)fonts[i]=CreateFontA(-sizes[i],0,0,0,i==0||i==5?400:600,
        0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,i==5?"Consolas":"Segoe UI");
    field=CreateSolidBrush(color(INK));
    WNDCLASSEXA cls={0};
    cls.cbSize=sizeof cls;
    cls.hInstance=inst;cls.lpfnWndProc=proc;cls.lpszClassName="PulseTCP";
    cls.hCursor=LoadCursor(NULL,IDC_ARROW);
    cls.hIcon=LoadIconA(inst,MAKEINTRESOURCEA(101));
    cls.hIconSm=(HICON)LoadImageA(inst,MAKEINTRESOURCEA(101),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
    RegisterClassExA(&cls);
    DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    RECT bounds={0,0,WIDTH,HEIGHT},area;
    AdjustWindowRect(&bounds,style,FALSE);
    SystemParametersInfo(SPI_GETWORKAREA,0,&area,0);
    int w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
    window=CreateWindowA(cls.lpszClassName,"Pulse | TCP Proxy with Observability",style,
        max(0,(area.right-w)/2),max(0,(area.bottom-h)/2),w,h,NULL,NULL,inst,NULL);
    if(!window)return 2;
    ShowWindow(window,show);
    MSG m;
    while(GetMessage(&m,NULL,0,0)>0){
        if(m.message==WM_KEYDOWN&&m.wParam==VK_TAB){
            SetFocus(GetNextDlgTabItem(window,GetFocus(),GetKeyState(VK_SHIFT)<0));continue;
        }
        TranslateMessage(&m);DispatchMessage(&m);
    }
    for(int i=0;i<6;i++)DeleteObject(fonts[i]);
    DeleteObject(field);WSACleanup();return 0;
}
