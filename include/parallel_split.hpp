#pragma once
namespace hk3ds {
// Optional coprocessor for independent batch work (PSP Media Engine, King's Pass perf 2026-12-04).
// start() hands [first,last) of fn to the coprocessor and returns false when it is unavailable; finish()
// waits and returns false if the coprocessor did not complete, in which case the caller runs that range itself.
struct ParallelSplit {
    using Fn=void(*)(void* context,unsigned first,unsigned last);
    bool (*start)(Fn,void* context,unsigned first,unsigned last)=nullptr;
    // results/resultBytes: memory the coprocessor wrote, made visible to the caller after it completes.
    bool (*finish)(const void* results,unsigned resultBytes)=nullptr;
    // Share of a batch given to the coprocessor, in 1/256ths.
    unsigned share=128;
};
inline ParallelSplit parallelSplit;
}
