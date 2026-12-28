#pragma once
// PSP threads start with the overflow, divide-by-zero and invalid-operation traps of the FPU switched on: one float
// that leaves its range stops the thread for ever (2026-12-28, PSP-1000: picking up Vengeful Spirit, the ground ray
// with length FLT_MAX in rayContours). The game relies on IEEE results (inf, nan) as on every other platform, so each
// thread that calculates switches the traps off first. Rounding and flush-to-zero stay as they are.
namespace hkpsp {
inline void disableFpuTraps(){
#ifdef __PSP__
    unsigned control;
    __asm__ volatile("cfc1 %0,$31\n":"=r"(control));
    control&=~0x0003ff80u; // cause and enable bits
    __asm__ volatile("ctc1 %0,$31\nnop\nnop\n"::"r"(control));
#endif
}
}
