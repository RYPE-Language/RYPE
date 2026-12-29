// Count allocation requests in the generated library only, outside timed runs.
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
size_t calls,requested,peak,live;
typedef union { long double align; size_t bytes; unsigned char padding[16]; } Header;
static void *measure(size_t n) {
    if(n>SIZE_MAX-sizeof(Header))return NULL;
    Header *h=malloc(sizeof(Header)+n);
    if(!h)return NULL;
    h->bytes=n;
    ++calls; requested+=n;live+=n;
    if(peak<live)peak=live;
    return h+1;
}
static void release(void *p){
    if(p){
        Header *h=(Header *)p-1;
        live-=h->bytes;
        free(h);
    }
}
static void *zero(size_t a,size_t b){
    if(a && b>SIZE_MAX/a)return NULL;
    void *p=measure(a*b);
    return p?memset(p,0,a*b):NULL;
}
static void *resize_mem(void *p,size_t n){
    if(!p)return measure(n);
    if(!n){release(p);return NULL;}
    size_t old=((Header *)p-1)->bytes;
    void *q=measure(n);
    if(q){memcpy(q,p,old<n?old:n);release(p);}
    return q;
}
#define malloc measure
#define calloc zero
#define free release
#define realloc resize_mem
#include "Probe.c"
