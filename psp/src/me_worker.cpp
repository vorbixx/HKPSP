// Media Engine worker (King's Pass perf, user 2026-12-04 option 1). libme-core: MIT, (c) m-c/d,
// github.com/mcidclan/psp-media-engine-custom-core. me-core.h defines the ME entry; include it only here.
#ifdef __PSP__
#include "fpu_control.hpp"
#include "me_worker.hpp"
#include "parallel_split.hpp"
#include <pspkernel.h>
#include <cstdint>
#include <me-core-mapper/me-core.h>

namespace {
// 0 request (1 run, 3 halt), 1 done, 2 function, 3 context, 4 first, 5 last, 6 alive.
meLibSetSharedUncached32(8);
bool ready=false;
bool startBatch(hk3ds::ParallelSplit::Fn fn,void* context,unsigned first,unsigned last){
    if(!ready)return false;
    // The ME reads jobs and terrain from memory: publish every dirty main CPU line first.
    sceKernelDcacheWritebackAll();
    meLibSharedMemory[1]=0;meLibSharedMemory[2]=(u32Me)fn;meLibSharedMemory[3]=(u32Me)context;
    meLibSharedMemory[4]=first;meLibSharedMemory[5]=last;
    asm volatile("sync");
    meLibSharedMemory[0]=1;
    return true;
}
bool finishBatch(const void* results,unsigned bytes){
    const unsigned start=sceKernelGetSystemTimeLow();
    while(!meLibSharedMemory[1]){
        if(sceKernelGetSystemTimeLow()-start>50000){ready=false;return false;}
    }
    // Results were written by the ME into lines the main CPU does not write: drop only those lines.
    const auto first=reinterpret_cast<std::uintptr_t>(results)&~std::uintptr_t(63);
    const auto last=(reinterpret_cast<std::uintptr_t>(results)+bytes+63)&~std::uintptr_t(63);
    sceKernelDcacheInvalidateRange(reinterpret_cast<const void*>(first),unsigned(last-first));
    return true;
}
}

__attribute__((noinline,aligned(4)))
void meLibOnProcess(void){
    hkpsp::disableFpuTraps();
    meLibSharedMemory[6]=1;
    while(true){
        // Poll rarely: each uncached read is a bus transaction that slows the main CPU's memory access.
        while(!meLibSharedMemory[0])for(unsigned k=0;k<64;++k)meLibDelayPipeline();
        if(meLibSharedMemory[0]==3){meLibSharedMemory[0]=0;meLibSharedMemory[1]=1;meLibHalt();}
        meLibDcacheWritebackInvalidateAll();
        const auto fn=reinterpret_cast<hk3ds::ParallelSplit::Fn>(meLibSharedMemory[2]);
        fn(reinterpret_cast<void*>(meLibSharedMemory[3]),meLibSharedMemory[4],meLibSharedMemory[5]);
        meLibDcacheWritebackInvalidateAll();
        meLibSharedMemory[0]=0;
        asm volatile("sync");
        meLibSharedMemory[1]=1;
    }
}

namespace hkpsp {
int startMediaEngine(){
    const int table=meLibDefaultInit();
    if(table!=ME_CORE_T2_IMG_TABLE&&table!=ME_CORE_IMG_TABLE)return table<0?table:-1000-table;
    for(unsigned wait=0;wait<50&&!meLibSharedMemory[6];++wait)sceKernelDelayThread(2000);
    if(!meLibSharedMemory[6])return -2000;
    ready=true;
    hk3ds::parallelSplit.start=startBatch;hk3ds::parallelSplit.finish=finishBatch;
    return table;
}
void stopMediaEngine(){
    if(!meLibSharedMemory[6])return;
    hk3ds::parallelSplit.start=nullptr;hk3ds::parallelSplit.finish=nullptr;ready=false;
    meLibSharedMemory[1]=0;meLibSharedMemory[0]=3;
    const unsigned start=sceKernelGetSystemTimeLow();
    while(!meLibSharedMemory[1]&&sceKernelGetSystemTimeLow()-start<100000){}
    meLibSharedMemory[6]=0;
}
}
#endif
