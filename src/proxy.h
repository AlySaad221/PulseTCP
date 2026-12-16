#pragma once
#define FD_SETSIZE 256
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

typedef struct {
    char time[20], type[16], message[120];
} Event;
typedef struct {
    uint64_t bytes[2];
    unsigned active,total,errors;
    Event events[64];
    int count;
    bool testing;
} Stats;
int start_proxy(int port, const char *ip, int dest, bool demo);
void stop_proxy(void);
Stats snapshot(void);
void run_demo(void);
extern int upstream_port;
