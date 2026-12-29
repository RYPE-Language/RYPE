// Independent timing harness. Decode PUSH_STATUS and NOT, returning a checksum.
// -1 and -2 are sentinels for malformed input, not part of the ZVM API.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Probe.native.h"
#ifdef _WIN32
#include <windows.h>
static double now(void) {
    LARGE_INTEGER t, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}
#else
#include <time.h>
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}
#endif
typedef int32_t (*decode)(uint8_t *,size_t,int64_t *);
static int32_t view(uint8_t *s,size_t length,int64_t *out){
    return rype_native_View((const char *)s,length,out);
}
static int32_t baseline(uint8_t *bytes,size_t size,int64_t *out){
    int64_t sum=0;
    for(size_t p=0;p<size;){
        if(bytes[p]==15){
            if(p+5>size){*out=-1;return 0;}
            uint32_t w=bytes[p+1] | ((uint32_t)bytes[p+2]<<8)
                | ((uint32_t)bytes[p+3]<<16) | ((uint32_t)bytes[p+4]<<24);
            sum+=(int32_t)w;
            p+=5;
        }else if(bytes[p]==38){
            ++sum;
            ++p;
        }else{*out=-2;return 0;}
    }
    *out=sum;
    return 0;
}
enum { N=4096, K=7 };
static uint8_t buf[5*N];
static const char *names[K]={"C","buffer","view","manual","question","batch","block"};
static decode volatile funcs[K]={baseline,rype_native_Flat,view,rype_native_Manual,rype_native_Checked,rype_native_Batch,rype_native_Block};
static double check(uint8_t *bytes,size_t size,int64_t expected,int k,int reps) {
    double start=now();
    for(int i=0;i<reps;i++){
        int64_t got=0;
        int rc=funcs[k](bytes,size,&got);
        if(rc || got!=expected){
            fprintf(stderr,"FAIL %s n=%zu rc=%d got=%lld expected=%lld\n",names[k],size,rc,(long long)got,(long long)expected);
            exit(1);
        }
    }
    return now()-start;
}
int main(void){
    size_t len=0;
    int64_t expected=0;
    uint32_t rng=1234567u;
    for(int k=0;k<K;k++){
        uint8_t error[]={38,15,1,0,0,0,255};
        check(error,0,0,k,1);
        check(error,7,-2,k,1);
        for(size_t n=2;n<6;n++)check(error,n,-1,k,1);
        check(error,6,2,k,1);
        uint8_t edges[]={15,0,0,0,128,15,255,255,255,127,38};
        check(edges,sizeof(edges),0,k,1);
    }
    for(int i=0;i<N;i++){
        rng=1664525u*rng+1013904223u;
        if(rng>>31){
            buf[len++]=38;
            expected++;
        }else{
            buf[len++]=15;
            int v=(rng>>21)&1;
            buf[len++]=(uint8_t)v;
            buf[len++]=0;buf[len++]=0;buf[len++]=0;
            expected+=v;
        }
        if(i<64 || (i+1)%128==0)
            for(int k=0;k<K;k++)check(buf,len,expected,k,1);
    }
    fprintf(stderr,"104 checks per variant passed. %d instructions, %zu bytes, checksum %lld.\n",N,len,(long long)expected);
#ifdef COUNT_HEAP
    extern size_t calls,requested,peak,live;
    puts("mode,allocations,requested_bytes,peak_live_bytes,remaining_bytes");
    for(int k=0;k<K;k++){
        calls=requested=peak=live=0;
        check(buf,len,expected,k,1);
        printf("%s,%zu,%zu,%zu,%zu\n",names[k],calls,requested,peak,live);
        if(live)return 2;
    }
    return 0;
#endif
    int reps[K];
    for(int k=0;k<K;k++){
        reps[k]=1;
        while(check(buf,len,expected,k,reps[k])<0.010 && reps[k]<65536)reps[k]*=2;
    }
    puts("run,mode,passes,ns_per_opcode");
    for(int trial=0;trial<21;trial++)
        for(int q=0;q<K;q++){
            int k=(trial+q)%K;
            double dt=check(buf,len,expected,k,reps[k]);
            printf("%d,%s,%d,%.5f\n",trial+1,names[k],reps[k],dt*1e9/((double)reps[k]*N));
        }
    return 0;
}
