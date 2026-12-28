#pragma once
#ifdef __PSP__
#include "draw_list.hpp"
#include "memory_report.hpp"
#include <cstdio>
#include <stdexcept>

namespace hkpsp {
// Shipped counters: IDs reuse reserved storage; timers bracket native I/O and
// validation only. No clock is read on a frame without a load.
struct PageCounters {
    unsigned loads=0,openUs=0,readUs=0,verifyUs=0,evictions=0,residentBytes=0,blockingMiss=0;
    unsigned overflowFrames=0,geWaits=0,geWaitUs=0;
    unsigned vramBytes=0,vramFreeBytes=0,poolSlots=0,fixedPages=0,passEvictions=0;
    std::vector<unsigned> loadedIds;
    void writeCsv(FILE* file,unsigned frame)const;
};
extern PageCounters pageFrame,pageTotals;
void writePageDone(FILE* file);
struct Free {bool pooled=false;void operator()(unsigned char* p)const{if(!pooled)memory_report::releaseAligned(p);}};
using Buffer=std::unique_ptr<unsigned char,Free>;
inline Buffer aligned(unsigned size,memory_report::Category category=memory_report::Category::Other){
    Buffer b(static_cast<unsigned char*>(memory_report::allocateAligned(size,category)));
    return b;
}
class PageFile;
struct Page {
    Buffer indices,palettes;
    // HPT1 dimensions are u16; keeping its bounded metadata compact leaves
    // room for pass history without growing each page's heap allocation.
    unsigned short width=0,height=0;
    unsigned char bits=8;
    bool required=false,directVram=false;
    unsigned lastUse=0,loads=0,evictions=0,reportedEvictions=0;
    // Saturated ordering hints: beyond 65535 passes eviction falls back to LRU.
    unsigned short lastPass=0,previousPass=0;
    unsigned bytes()const{return width*height*bits/8+(bits==4?64:3072);}
    void evict(){indices.reset();palettes.reset();++evictions;}
    explicit Page(const Texture& t):width(t.width),height(t.height),bits(t.bits){
        if(t.width>65535||t.height>65535||(t.bits!=4&&t.bits!=8))
            throw std::runtime_error("Invalid page dimensions or format");
    }
#ifdef HKPSP_GPU_ATTRIB
    const void* vram=nullptr;
    bool visited=false;
    const void* texels()const{return vram?vram:indices.get();}
#endif
    Page(const Texture& t,const char* path);
    void load(const Texture& t,PageFile& file,const char* path);
};
// The 4 MiB the system keeps outside the program's heap (every model, PSP-1000 included). Pages may live there
// while no system dialog or sleep needs it. PSP-1000 arena route 2026-12-28: 22 slots for 31 pages, 148 loads of
// 40-60 ms during play. Not available (locked by someone else): the pool works from the heap alone, as before.
namespace spare_memory {
    void acquire();            // main thread, once at the start
    void release();            // before the program ends
    void powerEvent(int flags); // callback thread: gives the memory back for sleep, takes it again after
}
// One owner per backend: fixed storage and one persistent native descriptor.
// Declare before the page table so storage outlives every borrowed page view.
class PageResidency {
    struct State;
    std::unique_ptr<State> state;
    Buffer pool;
    unsigned poolCapacity=0;
    // What the storage still holds, by address: a room change drops every page, but the next room draws many of the
    // same files (hero, HUD, shared scenery, enemies of the area). A page whose file is still there is bound without
    // a read, 45-60 ms each on a PSP-1000 (2026-12-28).
    struct Kept {const unsigned char* data;unsigned bytes;std::uint64_t file;bool wanted;};
    std::vector<Kept> kept;
    void keepOnlyStorage();  // forget what lay in storage given back
    void forget(const unsigned char* data,unsigned bytes);
public:
    unsigned reused=0;       // pages bound without a read
    PageResidency();
    ~PageResidency();
    // Drop room bindings after all borrowed Pages die. Keep storage across gameplay rooms.
    void reset(bool retainPool);
    // After reset(true): give up to releaseBytes of the retained pool's tail back to the heap,
    // in place, so the next room loads with headroom. initialize regrows it where the heap allows.
    void trimPool(unsigned releaseBytes);
    unsigned retainedPoolBytes()const{return poolCapacity;}
    // In a room: give the heap the pool's last slots (at least releaseBytes, never below
    // pagePoolMinimumSlots heap slots), evicting the pages they hold. The GE must be idle.
    // Returns the bytes released (0: nothing to give).
    unsigned shrinkSlots(std::vector<Page>& pages,unsigned releaseBytes);
    // The backend lends an uncached, 16-byte-aligned region disjoint from all
    // display/composition targets. T4 pages are fixed; one T8 slot follows them.
    void initialize(const std::vector<Texture>& textures,unsigned slotLimit=~0u,
                    void* vram=nullptr,unsigned vramBytes=0,unsigned heapBytes=~0u);
    unsigned slots()const;
    unsigned poolBytes()const;
    // After a sleep the spare memory's pages are gone: drop them (they load again when drawn).
    void refreshSpare(std::vector<Page>& pages);
    bool fixed(const Page& page)const;
    void beginPass(std::vector<Page>& pages,unsigned frame,bool advance=true);
    void used(Page& page)const;
    bool later(const Page& page)const;
    void describe(PageCounters& counters)const;
    void closeFiles();
    void describePages(std::vector<Page>&,const std::vector<Texture>&);
    void load(Page& page,const Texture& texture,unsigned id,const std::vector<Page>& pages);
};
// 2026-12-03: 21 -> 31 slots, so a scene's whole page set can stay resident (King's Pass uses 29);
// the free heap (initialize's heapBytes) is the real limit on a PSP-1000.
inline constexpr unsigned pagePoolBudget=31*(512*512+3072);
// Heap left free after the page pool for room loads (2026-12-03: a PSP-1000 under PSPLINK grants 15.27 MB
// and 10.07 MB is used at the first frame, so the fixed 21-slot pool did not fit).
// 2026-12-05 PSP-2000/3000 King's Pass route [M]: with 1.5 MB the pool got 26 slots and the lowest free heap on the
// six-room route was ~1.0 MB (arena 16.31 of 17.30 MB), while King's Pass needs 27 pooled pages (page-0 and
// shared-page-5 reloaded each other at frames 1544/1779/3012). 1.25 MB gives one more slot; PSP-1000 333 MHz route
// 2026-12-05 [M]: 27 slots, ~0.96 MB still free at the tightest point, six rooms passed.
// 2026-12-05 PSP-1000 main a12cdc311: the temple door route (Tutorial_01 -> Crossroads_06 -> ShamanTemple) ran out
// of heap loading the temple with 1.25 MB; the retained pool does not shrink at a room change. Back to 1.5 MB: the
// 27th King's Pass slot measured no frame-rate change (2793 vs 2795-2890 of 3303 at 30 fps, PSP-1000 333 MHz).
inline constexpr unsigned pagePoolHeapReserve=1536u*1024u;
// Pool bytes a failed room-load request takes back at least (one 512x512 T8 slot).
inline constexpr unsigned pagePoolTrimStep=512u*512u+3072u;
inline constexpr unsigned pagePoolMinimumSlots=8;
// Borrowed page lookup for mixed CPU/world streams; ~0u denotes no bank page.
struct PageSequence {
    const void* context;
    unsigned count;
    unsigned (*page)(const void*,unsigned);
};
unsigned preparePages(PageResidency&,std::vector<Page>&,const std::vector<Texture>&,
                      PageSequence,unsigned frame,unsigned target=pagePoolBudget,unsigned firstQuad=0);
// Returns the exclusive end of the fitting quad range. A short range requires
// a GE finish/sync before clearing required flags and preparing the remainder.
unsigned preparePages(PageResidency& residency,std::vector<Page>& pages,const std::vector<Texture>& textures,
                  const QuadList& quads,unsigned frame,unsigned target=pagePoolBudget,
                  unsigned firstQuad=0);
}
#endif
