#pragma once
// 2026-11-28: a PSP-1000 with ARK-4 CPU overclock went to a black screen and powered off with no error.txt.
// Each boot step is appended to out/boot-steps.txt and the file is closed at once, so the last line survives a
// hang or power-off and shows where start-up stopped. The first frame ends the log.
#ifdef __PSP__
#include <pspiofilemgr.h>
#include <pspkerneltypes.h>
#include <psputils.h>
#include <pspthreadman.h>
#include <cstdio>
#include <cstring>
namespace hkpsp {
inline bool bootStepsDone=false;
inline void bootStep(const char* step,bool reset=false){
    if(bootStepsDone)return;
    const int fd=sceIoOpen("ms0:/PSP/GAME/HKPSP/out/boot-steps.txt",
        PSP_O_WRONLY|PSP_O_CREAT|(reset?PSP_O_TRUNC:PSP_O_APPEND),0777);
    if(fd<0)return;
    char line[96];const int n=std::snprintf(line,sizeof line,"%u %s\n",unsigned(sceKernelGetSystemTimeLow()/1000),step);
    if(n>0)sceIoWrite(fd,line,unsigned(n));
    sceIoClose(fd);
}
inline void bootFirstFrame(){if(!bootStepsDone){bootStep("first frame");bootStepsDone=true;}}
}
#else
namespace hkpsp {inline void bootStep(const char*,bool=false){}inline void bootFirstFrame(){}}
#endif
