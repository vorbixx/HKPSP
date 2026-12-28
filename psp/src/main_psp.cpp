#ifdef __PSP__
#include <memory>
#include "fpu_control.hpp"
#include "me_worker.hpp"
#include "../include/platform.hpp"
#include "animation.hpp"
#include "../include/inventory_draw.hpp"
#include "../include/test_mode.hpp"
#include "perf.hpp"
#include "page_residency.hpp"
#include "gpu_attrib.hpp"
#include "diag.hpp"
#include "../include/memory_report.hpp"
#include "text_pack.hpp"
#include <pspkernel.h>
#include <pspdebug.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include <pspctrl.h>  // its SceCtrlLatch uses an anonymous struct
#pragma GCC diagnostic pop
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <stdexcept>

#ifdef HKPSP_PERF
namespace hkpsp::perf {
unsigned runClock(int thread){
    const auto start=now();
    SceKernelThreadRunStatus status{};status.size=sizeof(status);
    const int result=thread<0?-1:sceKernelReferThreadRunStatus(thread,&status);
    current[ProbeCost]+=now()-start;++current[ProbeCalls];
    if(result<0){++current[RuntimeProbeErrors];return 0;}
    // Only the low word is needed: each difference spans at most one frame.
    return status.runClocks.low;
}
std::array<unsigned,4> runtime(){
    std::array<unsigned,4> result{{runClock(gameThread),runClock(mixerThread),runClock(ioThread),0}};
    const auto start=now();SceKernelSystemStatus status{};status.size=sizeof(status);
    if(sceKernelReferSystemStatus(&status)<0)++current[RuntimeProbeErrors];
    else result[3]=status.idleClocks.low;
    current[ProbeCost]+=now()-start;++current[ProbeCalls];return result;
}
#ifndef HKPSP_GPU_ATTRIB
void writeWorkSummary(FILE* file){
    std::fprintf(file,"Runtime counters: microseconds, low-word deltas; snapshots are sequential.\n"
        "kernel_interrupt_us - runtime_excess_us = total_us - game - mixer - audio I/O - idle.\n"
        "Residual includes untracked system threads and the diagnostic audio log thread; excess preserves negative residuals (snapshot skew).\n"
        "simulation_run_us excludes input; draw_list_run_us includes clipping; gu_run_us excludes clipping.\n"
        "cpu_scene/grade/hud_us: game run clocks between CPU submission markers, not GE completion markers.\n"
        "runtime_probe_us is the summed wall cost of runtime syscalls (subset of phase/bookkeeping times).\n"
        "perf_bookkeeping_us covers heap/counter collection and the end snapshot, not CSV output.\n"
        "no_streaming_reads=omitted;preload_pcm_bytes=%u;heap_cap_bytes=16777216\n"
        "Work percentiles exclude frame 0 per config; work_us = total_us - vblank_us.\n"
        "config,work_frames,work_median_us,work_p95_us,work_p99_us\n",preloadBytes);
    for(unsigned c=0;c<cpu::configs.size();++c){
        std::array<unsigned,frames-1> sorted{};
        for(unsigned f=1;f<frames;++f){const auto& r=cpu::records[c][f].row;sorted[f-1]=r[Total]-r[Vblank];}
        std::sort(sorted.begin(),sorted.end());
        std::fprintf(file,"%s,%u,%u,%u,%u\n",cpu::configs[c].name,frames-1,
            sorted[((frames-1)*50+99)/100-1],sorted[((frames-1)*95+99)/100-1],sorted[((frames-1)*99+99)/100-1]);
    }
}
#endif
}
#endif

#ifdef HKPSP_GPU_ATTRIB
PSP_MODULE_INFO("HKPSPGPU",0,1,0);
#elif defined(HKPSP_PERF)
PSP_MODULE_INFO("HKPSP perf",0,1,0);
#else
PSP_MODULE_INFO("HKPSP",0,1,0);
#endif
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER|THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(1024);
#ifdef HKPSP_HEAP_KB
PSP_HEAP_SIZE_KB(HKPSP_HEAP_KB);
#elif defined(HKPSP_DIAG) || defined(HKPSP_ROOM_GE_HEAP_TEST)
PSP_HEAP_SIZE_KB(16384);
#else
// 2026-11-28 PSP-1000 with ARK-4 VSH overclock: some starts powered off before main() (no boot-steps line).
// With -2048 only ~764 KB stayed free after start-up; peak heap is 15.9 of 18.6 MB, so leave the system 4 MB.
PSP_HEAP_SIZE_KB(-4096);
#endif
namespace hkpsp {std::unique_ptr<Platform> makePsp(unsigned frames,unsigned every,bool menus=false);}
#ifdef HKPSP_GPU_ATTRIB
namespace hkpsp {void captureGpu(Platform& platform);}
#endif
namespace {
#ifdef HKPSP_DIAG
constexpr const char* out="ms0:/PSP/GAME/HKPSPDIAG/out";
#elif defined(HKPSP_GPU_ATTRIB)
constexpr const char* out="ms0:/PSP/GAME/HKPSPGPU/out";
#elif defined(HKPSP_PERF) && !defined(HKPSP_ROUTE_PERF)
constexpr const char* out="ms0:/PSP/GAME/HKPSPPERF/out";
#else
constexpr const char* out="ms0:/PSP/GAME/HKPSP/out";
#endif
int exitCallback(int,int,void*){hkpsp::stopMediaEngine();hkpsp::spare_memory::release();sceKernelExitGame();return 0;}
int powerCallback(int,int flags,void*){hkpsp::spare_memory::powerEvent(flags);return 0;}
int callbackThread(SceSize,void*){
    const int callback=sceKernelCreateCallback("HKPSP Exit",exitCallback,nullptr);
    if(callback>=0)sceKernelRegisterExitCallback(callback);
    const int power=sceKernelCreateCallback("HKPSP Power",powerCallback,nullptr);
    if(power>=0)scePowerRegisterCallback(-1,power);
    sceKernelSleepThreadCB();return 0;
}
#ifndef HKPSP_PERF
unsigned count(const char* value,bool allowZero=false){
    char* end=nullptr;errno=0;const auto n=std::strtoul(value,&end,10);
    if(!*value||*end||errno||(!allowZero&&n<1)||n>1000000)throw std::runtime_error("Invalid test count");
    return static_cast<unsigned>(n);
}
#endif
}
#include "boot_steps.hpp"
// Error screen for testers (user 2026-12-06): the message used to vanish after 10 s and the details were only in
// out/error.txt on the card. In play runs the screen now stays until Cross, shows a short error code, and the
// text is kept in last-error.txt so the next start shows it again if the screen was missed. Test runs (emulator
// checks, forced failures) keep the old timed exit and write nothing outside out/.
namespace {
bool playRun=false;
std::string lastErrorPath(){const std::string folder(out);return folder.substr(0,folder.rfind('/'))+"/last-error.txt";}
// Same failure, same code: digits (addresses, sizes, offsets) are left out of the hash.
void errorCode(const char* text,char (&code)[12]){
    std::uint32_t h=2166136261u;
    for(const char* c=text;*c;++c)if(*c<'0'||*c>'9'){h^=static_cast<unsigned char>(*c);h*=16777619u;}
    std::snprintf(code,sizeof code,"E-%04X",unsigned((h^(h>>16))&0xFFFFu));
}
void waitForCross(){
    sceCtrlSetSamplingCycle(0);sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
    SceCtrlData pad{};
    do{sceCtrlReadBufferPositive(&pad,1);}while(pad.Buttons&PSP_CTRL_CROSS);
    do{sceCtrlReadBufferPositive(&pad,1);}while(!(pad.Buttons&PSP_CTRL_CROSS));
}
void showError(const char* title,const char* code,const char* text,const char* action){
    pspDebugScreenInit();
    pspDebugScreenPrintf("HKPSP: %s\n\nError code: %s\n\n",title,code);
    pspDebugScreenPrintf("%s\n\n%s",text,action);
}
// A missed error screen from the previous start: show it once, then delete the file and boot normally.
void showLastError(){
    const auto path=lastErrorPath();
    const int fd=sceIoOpen(path.c_str(),PSP_O_RDONLY,0);
    if(fd<0)return;
    char text[1536]{};const int n=sceIoRead(fd,text,sizeof text-1);sceIoClose(fd);
    sceIoRemove(path.c_str());
    if(n<=0)return;
    text[n]=0;
    char code[12];const char* body=text;
    if(!std::strncmp(text,"code=",5)){
        std::snprintf(code,sizeof code,"%.*s",int(std::strcspn(text+5,"\n")),text+5);
        body=std::strchr(text,'\n');body=body?body+1:text+std::strlen(text);
    }else errorCode(text,code);
    showError("the previous start ended with an error",code,body,"Press Cross to start the game.");
    waitForCross();
}
}
// Runs after libc heap set-up and before every other static constructor: a log that stops here means start-up
// failed in static initialisation; no log at all means the loader or heap/stack allocation failed.
__attribute__((constructor(101))) static void bootPreMain(){sceIoMkdir(out,0777);hkpsp::bootStep("pre-main",true);}
int main(int argc,char** argv){
    hkpsp::disableFpuTraps();
    hkpsp::spare_memory::acquire();
    // 333/333/166 is the highest clock the power API accepts. A player's overclock plugin may already run the
    // console faster (user request 2026-11-28: play with OC): keep that clock instead of pulling it back to 333.
    const int startCpu=scePowerGetCpuClockFrequencyInt(),startBus=scePowerGetBusClockFrequencyInt();
    // 2026-11-29 PSP-1000 + ARK-4 VSH overclock (overclockvalues:auto): the CPU ran faster (loop 91 ms instead of
    // 121 ms) only in builds that called scePowerSetClockFrequency(333,333,166); ARK applies its overclock on that
    // request. Skipping the call (3699dfff8) left the console at plain 333 MHz, so always make it.
    const bool userOverclock=startCpu>333;
    const int clockResult=userOverclock?0:scePowerSetClockFrequency(333,333,166);
    sceIoMkdir(out,0777);
    hkpsp::bootStep(userOverclock?"clock kept":"clock set 333");
#ifndef HKPSP_NO_ME
    // Decor terrain moves share the Media Engine when a CFW allows it (user 2026-12-04).
    // PPSSPP does not emulate the Media Engine: starting it there hangs boot right after the clock step
    // (2026-12-05 merge boot check). PPSSPP answers devctl 3 (IS_EMULATOR) on "kemulator:"; consoles do not.
    {int emulator=0;
     if(sceIoDevctl("kemulator:",3,nullptr,0,&emulator,sizeof emulator)<0)emulator=0;
     if(emulator)hkpsp::bootStep("media engine skipped: emulator");
     else{const int me=hkpsp::startMediaEngine();char line[32];std::snprintf(line,sizeof line,"media engine %d",me);hkpsp::bootStep(line);}}
#endif
    // Run 3a (2026-11-16): every CPU phase was ~1.75x slower than run 2 while summary.txt printed a
    // constant 333 MHz. Record the clocks the PSP actually runs at (a CFW clock setting can override).
    if(const int fd=sceIoOpen((std::string(out)+"/clock.txt").c_str(),PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);fd>=0){
        // 2026-11-28: PSP-1000 ran every CPU and GE column ~1.4x slower than PSP-3000 at the same reported
        // clock. Time fixed work so the real speed is measured, not the reported one: an integer loop
        // (CPU clock) and a 1 MiB strided memory walk (bus), plus the power source.
        volatile unsigned sink=0;unsigned x=1;
        const auto t0=sceKernelGetSystemTimeLow();
        for(unsigned i=0;i<4000000;++i){x=x*1664525u+1013904223u;}
        const auto t1=sceKernelGetSystemTimeLow();sink=x;
        // Heap, freed after the walk: a static array kept 1 MiB for the whole game (2026-12-15: 6 texture slots).
        std::unique_ptr<unsigned[]> memory(new unsigned[262144]());unsigned acc=0;
        const auto t2=sceKernelGetSystemTimeLow();
        for(unsigned pass=0;pass<4;++pass)for(unsigned i=0;i<262144;i+=8){memory[i]+=pass;acc+=memory[i];}
        const auto t3=sceKernelGetSystemTimeLow();sink=acc;(void)sink;
        char text[256];
        const int n=std::snprintf(text,sizeof text,"set_result=%d\nstart_cpu_mhz=%d\nstart_bus_mhz=%d\nuser_overclock=%d\ncpu_mhz=%d\nbus_mhz=%d\n"
            "cpu_loop_us=%u\nmemory_walk_us=%u\npower_online=%d\nbattery_percent=%d\n",clockResult,startCpu,startBus,int(userOverclock),
            scePowerGetCpuClockFrequencyInt(),scePowerGetBusClockFrequencyInt(),unsigned(t1-t0),unsigned(t3-t2),
            scePowerIsPowerOnline(),scePowerGetBatteryLifePercent());
        sceIoWrite(fd,text,unsigned(n));
        // 2026-11-28 clock sweep: the loop time must scale with the requested clock. If it stops scaling on a
        // console, its real clock is capped below what scePowerGet*ClockFrequencyInt reports.
#ifdef HKPSP_PERF
        // Perf build only (the sweep costs about a second at boot), and never over a player's overclock,
        // which the power API could not restore afterwards.
        if(!userOverclock){
        const auto loop=[]{unsigned y=1;const auto a=sceKernelGetSystemTimeLow();
            for(unsigned i=0;i<4000000;++i){y=y*1664525u+1013904223u;}
            const auto b=sceKernelGetSystemTimeLow();volatile unsigned keep=y;(void)keep;return unsigned(b-a);};
        static const int steps[][3]={{222,222,111},{266,266,133},{300,300,150},{333,333,166}};
        for(const auto& step:steps){
            const int r=scePowerSetClockFrequency(step[0],step[1],step[2]);sceKernelDelayThread(100000);
            const unsigned us=loop();
            const int m=std::snprintf(text,sizeof text,"sweep_%d: set=%d cpu=%d bus=%d loop_us=%u\n",step[1],r,
                scePowerGetCpuClockFrequencyInt(),scePowerGetBusClockFrequencyInt(),us);
            sceIoWrite(fd,text,unsigned(m));
        }
        {
            const int a=scePowerSetCpuClockFrequency(333),b=scePowerSetBusClockFrequency(166);sceKernelDelayThread(100000);
            const unsigned us=loop();
            const int m=std::snprintf(text,sizeof text,"separate_333: cpu_set=%d bus_set=%d cpu=%d bus=%d loop_us=%u\n",a,b,
                scePowerGetCpuClockFrequencyInt(),scePowerGetBusClockFrequencyInt(),us);
            sceIoWrite(fd,text,unsigned(m));
        }
        scePowerSetClockFrequency(333,333,166);
        }
#endif
        sceIoClose(fd);
    }
#ifdef HKPSP_PERF
    (void)argc;(void)argv;
    hkpsp::perf::gameThread=sceKernelGetThreadId();
    for(const auto* name:{"done.txt","error.txt","perf.csv","summary.txt"})
        sceIoRemove((std::string(out)+"/"+name).c_str());
#endif
#ifdef HKPSP_GPU_ATTRIB
    for(const auto* name:{"gpu.csv","summary.csv","vram.csv"})
        sceIoRemove((std::string(out)+"/"+name).c_str());
    for(const auto& c:hkpsp::gpu::configs)
        sceIoRemove((std::string(out)+"/"+c.name+".ppm").c_str());
#endif
    try{
        const int thread=sceKernelCreateThread("HKPSP callbacks",callbackThread,0x11,0x1000,0,nullptr);
        if(thread<0||sceKernelStartThread(thread,0,nullptr)<0)throw std::runtime_error("Cannot start exit callback");
        hkpsp::bootStep("callbacks");
#ifdef HKPSP_PERF
        const unsigned frames=hkpsp::perf::frames,every=1;const bool test=true;
#ifdef HKPSP_ROUTE_PERF
        hkpsp::testStartSave=true;
#endif
#else
        unsigned frames=300,every=30;bool test=false;
        const char* config="ms0:/PSP/GAME/HKPSP/data/test-mode.cfg";
        SceIoStat stat{};
        // 2026-11-28: a card whose FAT needs repair kept a 0-byte test-mode.cfg that Windows could not delete.
        // An empty file is not a test request: play normally instead of failing with Invalid test-mode.cfg.
        if(sceIoGetstat(config,&stat)>=0&&stat.st_size>0){
            test=true;
            auto* f=std::fopen(config,"rb");
            if(!f)throw std::runtime_error("Cannot open test-mode.cfg");
            char frameText[32]{},intervalText[32]{},token[80]{};
            bool ok=std::fscanf(f,"frames=%31s capture_interval=%31s",frameText,intervalText)==2;
            // Optional tokens, any order: inventory=items|charms, restore=save, music_cue=<asset>:<path>,
            // pcm_dump=<seconds>, capture_event=break|damage|cast.
            while(ok&&std::fscanf(f,"%79s",token)==1){
                unsigned path=0,seconds=0;char asset[48]{};
                if(std::strcmp(token,"inventory=items")==0)hkpsp::inventoryPreview=hkpsp::InventoryPreview::Items;
                else if(std::strcmp(token,"inventory=charms")==0)hkpsp::inventoryPreview=hkpsp::InventoryPreview::Charms;
                else if(std::strcmp(token,"restore=save")==0)hkpsp::captureRestoresSave=true;
                else if(std::strcmp(token,"capture_event=break")==0)hkpsp::captureEvent=hkpsp::CaptureEvent::Break;
                else if(std::strcmp(token,"capture_event=damage")==0)hkpsp::captureEvent=hkpsp::CaptureEvent::Damage;
                else if(std::strcmp(token,"capture_event=cast")==0)hkpsp::captureEvent=hkpsp::CaptureEvent::Cast;
                else if(std::strcmp(token,"start=save")==0)hkpsp::testStartSave=true;
                else if(std::strcmp(token,"cue_alloc_fail")==0)hkpsp::testCueAllocFail=true;
                else if(std::sscanf(token,"music_cue=%47[^:]:%u",asset,&path)==2){
                    std::memcpy(hkpsp::testMusicCueAsset,asset,sizeof asset);hkpsp::testMusicCuePath=path;
                }else if(std::sscanf(token,"pcm_dump=%u",&seconds)==1&&seconds>0&&seconds<=hkpsp::pcmDumpMaxSeconds)
                    hkpsp::pcmDumpSeconds=seconds;
                else ok=false;
            }
            std::fclose(f);
            if(!ok)throw std::runtime_error("Invalid test-mode.cfg");
            frames=count(frameText);every=count(intervalText,true);
        }
        for(int i=1;i<argc;++i){
            const std::string arg=argv[i];test=true;
            if(arg=="--test")continue;
            if((arg!="--frames"&&arg!="--capture-interval")||i+1>=argc)
                throw std::runtime_error("Usage: --test [--frames N] [--capture-interval N]");
            const auto n=count(argv[++i],arg=="--capture-interval");
            if(arg=="--frames")frames=n;else every=n;
        }
#endif
        playRun=!test&&!hkpsp::memory_report::forcedFailureRequested();
        if(playRun)showLastError();
        HKPSP_DIAG_ONLY(hkpsp::diag::initialize(frames,every,test);)
        // Test runs only: play mode must leave out/ empty (test_backend_ppsspp play check).
        hkpsp::memory_report::install(out,test||hkpsp::memory_report::forcedFailureRequested());
        if(test||hkpsp::memory_report::forcedFailureRequested()){
            hkpsp::memory_report::writeBootReport(out);
            if(hkpsp::memory_report::forcedFailureRequested())
                throw hkpsp::memory_report::AllocationFailure("test-forced",1048576);
        }
        hkpsp::GameRunResult result;
#ifdef HKPSP_GPU_ATTRIB
        // Attribute GPU variants on the same CPU path as the shipped game.
        hkpsp::cpu::configIndex=hkpsp::cpu::shippedIndex;
        for(unsigned c=0;c<hkpsp::gpu::configs.size();++c){
            hkpsp::gpu::configIndex=c;
            {auto platform=hkpsp::makePsp(frames,every);
                auto reported=hkpsp::memory_report::instrument(*platform,out,true);
                const auto run=hkpsp::runGame(*reported,frames);
                result.frames+=run.frames;result.controlSteps+=run.controlSteps;
                hkpsp::captureGpu(*platform);}
            hkpsp::gpu::finishConfig();
        }
        hkpsp::gpu::write();
#else
        // capture_interval=0: bounded ordinary-input replay on the shipped
        // backend, with M1 reports but no readback buffer or audio log queues.
        hkpsp::bootStep(test?"test mode":"play mode");
        {auto platform=hkpsp::makePsp(test&&(every||hkpsp::captureEvent!=hkpsp::CaptureEvent::None)?frames:0,every,!test);
            hkpsp::bootStep("platform");
            auto reported=hkpsp::memory_report::instrument(*platform,out,test);
            result=hkpsp::runGame(*reported,test?frames:0);}
        HKPSP_PROFILE(hkpsp::perf::write();)
#endif
        HKPSP_DIAG_ONLY(hkpsp::diag::shutdown();)
        if(test){
            auto* done=std::fopen((std::string(out)+"/done.txt").c_str(),"wb");
            if(!done)throw std::runtime_error("Cannot write done marker");
#ifdef HKPSP_GPU_ATTRIB
            std::fprintf(done,"configs=%u\nframes_per_config=%u\nframes=%u\ncontrol_steps=%u\n",
                unsigned(hkpsp::gpu::configs.size()),frames,result.frames,result.controlSteps);
#else
            std::fprintf(done,"frames=%u\ncontrol_steps=%u\n",result.frames,result.controlSteps);
#endif
            std::fprintf(done,"animation_missing_plays=%u\n",unsigned(hk3ds::animationMissingPlayCount()));
            // Unresolved "@sheet/key" texts: room FSM conversations missing from text.bin showed their bare key.
            std::fprintf(done,"text_missing=%u\n",unsigned(hk3ds::text::missing()));
            hkpsp::writePageDone(done);
            if(std::fclose(done))throw std::runtime_error("Cannot close done marker");
        }
    }catch(const std::exception& error){
        // IoFailure already owns its pre-unwind snapshot. Do not allocate FILE
        // storage or a second string when libc may be the failing resource.
        std::string formatted;
        const auto* io=dynamic_cast<const hkpsp::memory_report::IoFailure*>(&error);
        if(!io)formatted=hkpsp::memory_report::failureText(error);
        const char* text=io?io->what():formatted.c_str();
        char path[320];std::snprintf(path,sizeof path,"%s/error.txt",out);
        const int fd=sceIoOpen(path,PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
        if(fd>=0){
            const char* next=text;unsigned left=std::strlen(text);
            while(left){const int n=sceIoWrite(fd,next,left);if(n<=0)break;next+=n;left-=unsigned(n);}
            sceIoClose(fd);
        }
        char code[12];errorCode(text,code);
        if(playRun){
            const auto last=lastErrorPath();
            const int lfd=sceIoOpen(last.c_str(),PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
            if(lfd>=0){
                char head[24];const int h=std::snprintf(head,sizeof head,"code=%s\n",code);
                sceIoWrite(lfd,head,unsigned(h));sceIoWrite(lfd,text,std::strlen(text));sceIoClose(lfd);
            }
            showError("the game stopped with an error",code,text,"Press Cross to exit.");
            waitForCross();
            // Seen on screen: the next start need not show it again.
            sceIoRemove(last.c_str());
        }else{
            pspDebugScreenInit();pspDebugScreenPrintf("Error code: %s\n\n%s",code,text);
            sceKernelDelayThread(10000000);
        }
    }
    hkpsp::stopMediaEngine();
    hkpsp::spare_memory::release();sceKernelExitGame();return 0;
}
#endif
