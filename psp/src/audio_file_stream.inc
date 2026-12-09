// Included after AudioFile inside audio_device.cpp's private namespace.
// One producer (I/O), one consumer (mixer). Restart publishes a request only
// after the consumer has left the ring; a retained prefix covers the rewind.
//
// Ring pool (2026-12-04, Deepnest_Spider_Town on room FSMs ran out of PSP-1000 heap by ~0.54 MB): the 15 ambience
// and music streams no longer keep a 64 KB ring each. Crossroads_01 plays 8 at once (measured 2026-12-04:
// clips 240, 241, 245-250), so streamRings rings are shared. A stream takes a free ring when it (re)starts; a ring whose
// stream has not been read for idleMicros is handed back by the I/O worker after its last write (releasing_), then
// taken. The retained prefix (audioHeadFrames) plays while the ring fills, as on every restart before.
// 14 slots: the 8 an area plays at most, plus the 6 channels of a music cue (ApplyMusicCue) over the area's atmosphere;
// only the rings resizeStreamRings asks for hold memory.
constexpr unsigned streamRings=14,idleMicros=50000;
// Rings live on the heap only while the room's area plays streams (resizeStreamRings, main thread): a silent area
// such as Deepnest_Spider_Town holds none. A null entry has no memory; an owner of retiredRing is being resized.
std::array<std::atomic<std::int16_t*>,streamRings> streamRingPool{};
class FileStream;
std::array<std::atomic<FileStream*>,streamRings> streamRingOwner{};
FileStream* const retiredRing=reinterpret_cast<FileStream*>(std::uintptr_t(1));
class FileStream final:public AudioStream {
    const AudioClip& clip_;AudioFile& file_;unsigned position_=0,remaining_=ringFrames;
    // Clip head (125 or 250 ms by model). A lazy stream (music cue slot) holds none until rebind and drops it again
    // when its cue ends: no idle memory while no cue plays (bug 28).
    std::unique_ptr<std::int16_t[]> prefix_;
    const unsigned prefixFrames_;
    unsigned prefixRead_,serviced_=0;
    std::atomic<unsigned> stamp_{0};  // micros() of the last read or restart (mixer); read by resizeStreamRings
    bool pending_=false;  // mixer: a restart waits for a pool ring
    std::atomic<int> slot_{-1};  // pool ring; set by the mixer on take, cleared by the I/O worker on hand-back
    std::atomic<bool> releasing_{false};  // mixer asks the I/O worker to hand the ring back
    std::atomic<unsigned> read_{0},write_{0},requested_{0},ready_{0};
    // Mixer thread: take a free pool ring and request a fill, or ask an idle holder to hand its ring back.
    bool take(){
        if(releasing_.load(std::memory_order_acquire)||slot_.load(std::memory_order_acquire)>=0)return false;
        for(unsigned s=0;s<streamRings;++s){
            FileStream* none=nullptr;
            if(!streamRingOwner[s].compare_exchange_strong(none,this,std::memory_order_acq_rel))continue;
            if(!streamRingPool[s].load(std::memory_order_acquire)){streamRingOwner[s].store(nullptr,std::memory_order_release);continue;}
            slot_.store(int(s),std::memory_order_release);stamp_.store(micros(),std::memory_order_relaxed);
            requested_.fetch_add(1,std::memory_order_release);file_.wake();
            return true;
        }
        const unsigned now=micros();
        for(auto& owner:streamRingOwner){
            auto* h=owner.load(std::memory_order_acquire);
            if(!h||h==this||h==retiredRing||!h->idle(now))continue;
            h->askRelease();
            break;
        }
        return false;
    }
public:
    bool idle(unsigned now)const{return !releasing_.load(std::memory_order_relaxed)&&now-stamp_.load(std::memory_order_relaxed)>=idleMicros;}
    bool releasing()const{return releasing_.load(std::memory_order_acquire);}
    // The I/O worker hands the ring back after its last write into it.
    void askRelease(){
        releasing_.store(true,std::memory_order_release);file_.wake();
#ifndef __PSP__
        pump();
#endif
    }
    std::atomic<bool> failed{false};unsigned underruns=0,reopens=0;
    unsigned prefixFrames()const{return prefixFrames_;}
    FileStream(const AudioClip& clip,AudioFile& file,bool lazy=false):clip_(clip),file_(file),
        prefixFrames_(std::min(clip.head,clip.frames)),prefixRead_(prefixFrames_){
        if(lazy)return;
        prefix_.reset(new std::int16_t[std::size_t(prefixFrames_)*2]);
        bool ok=false;
        for(unsigned attempt=0;attempt<3&&!ok;++attempt)
            ok=file_.read(clip_,0,prefix_.get(),prefixFrames_,prefixFrames_,prefix_.get());
        if(!ok)throw std::runtime_error("Audio stream prime");
    }
    // Main thread, with no voice on the stream, the mixer drained and the ring handed back: the clip object was
    // reloaded in place on another clip of the same bank (same retained head). Read its prefix; the next restart
    // requests a fresh fill from frame prefixFrames_.
    // 1 ready, 0 failed (state or read), -1 no memory for the prefix (never thrown mid-room: bug 28).
    int rebind(){
        if(slot_.load(std::memory_order_acquire)>=0||releasing_.load(std::memory_order_acquire)||
           std::min(clip_.head,clip_.frames)!=prefixFrames_)return 0;
        if(!prefix_){prefix_.reset(new(std::nothrow) std::int16_t[std::size_t(prefixFrames_)*2]);if(!prefix_)return -1;}
        bool ok=false;
        for(unsigned attempt=0;attempt<3&&!ok;++attempt)
            ok=file_.read(clip_,0,prefix_.get(),prefixFrames_,prefixFrames_,prefix_.get());
        if(!ok)return 0;
        prefixRead_=prefixFrames_;pending_=false;failed=false;
        return 1;
    }
    // Main thread, no voice on the stream and the mixer drained: free the prefix (a lazy stream's cue ended).
    void dropPrefix(){prefix_.reset();prefixRead_=prefixFrames_;}
    bool hasPrefix()const{return prefix_!=nullptr;}
    bool holdsRing()const{return slot_.load(std::memory_order_acquire)>=0||releasing_.load(std::memory_order_acquire);}
    void restart()override{
        prefixRead_=0;
        if(prefixFrames_==clip_.frames)return; // Entire short loop is retained.
        stamp_.store(micros(),std::memory_order_relaxed);
        if(!releasing_.load(std::memory_order_acquire)&&slot_.load(std::memory_order_relaxed)>=0){
            // Still holds its ring. The I/O worker owns both counters only during this handoff. read()
            // cannot touch the ring again until ready_ acknowledges this request.
            pending_=false;requested_.fetch_add(1,std::memory_order_release);file_.wake();return;
        }
        pending_=!take();
    }
    bool pump(){
        if(failed)return false;
        if(releasing_.load(std::memory_order_acquire)){
            const int s=slot_.load(std::memory_order_relaxed);
            if(s>=0){slot_.store(-1,std::memory_order_relaxed);streamRingOwner[unsigned(s)].store(nullptr,std::memory_order_release);}
            releasing_.store(false,std::memory_order_release);
            return false;
        }
        const unsigned request=requested_.load(std::memory_order_acquire);
        const int slot=slot_.load(std::memory_order_acquire);
        if(slot<0)return false;
        std::int16_t* const ring=streamRingPool[unsigned(slot)].load(std::memory_order_acquire);
        if(request!=serviced_){
            read_.store(0,std::memory_order_relaxed);write_.store(0,std::memory_order_relaxed);
            position_=prefixFrames_%clip_.frames;remaining_=ringFrames;serviced_=request;
        }
        const unsigned w=write_.load(std::memory_order_relaxed),r=read_.load(std::memory_order_acquire);
        // Freeze the burst target. Mixer progress during a read must not make
        // this worker chase a full ring with another tiny read on every pass.
        if(!remaining_){
            if(w-r>ringFrames-ioBlock)return false;
            remaining_=(ringFrames-(w-r))/ioBlock*ioBlock;
        }
        const unsigned n=std::min({ioBlock,remaining_,clip_.frames-position_});
        bool ok=false;
        for(unsigned attempt=0;attempt<3;++attempt){
            if(file_.read(clip_,position_,ring+(w%ringFrames)*2,n,ringFrames-w%ringFrames,ring)){ok=true;break;}
            ++reopens;
        }
        if(!ok){failed=true;return false;}
        position_+=n;
        if(position_==clip_.frames)position_=0;
        write_.store(w+n,std::memory_order_release);
        remaining_-=n;
        ready_.store(serviced_,std::memory_order_release);
        return true;
    }
    unsigned read(std::int16_t* pcm,unsigned frames)override{
        stamp_.store(micros(),std::memory_order_relaxed);
        if(prefixFrames_==clip_.frames){
            unsigned copied=0;
            while(copied<frames){
                if(prefixRead_==prefixFrames_)prefixRead_=0;
                const unsigned n=std::min(frames-copied,prefixFrames_-prefixRead_);
                std::memcpy(pcm+copied*2,prefix_.get()+prefixRead_*2,n*4);
                prefixRead_+=n;copied+=n;
            }
            return copied;
        }
        if(!prefix_)return 0;  // a lazy stream that was never bound (no voice should play it)
        unsigned copied=std::min(frames,prefixFrames_-prefixRead_);
        std::memcpy(pcm,prefix_.get()+prefixRead_*2,copied*4);prefixRead_+=copied;
        if(copied==frames)return copied;
        if(pending_)pending_=!take();
        if(pending_||releasing_.load(std::memory_order_acquire)||slot_.load(std::memory_order_relaxed)<0){
            ++underruns;HKPSP_PROFILE(perf::audioUnderrun(false);)return copied;
        }
#ifndef __PSP__
        while((ready_.load()!=requested_.load()||write_.load()-read_.load()<frames-copied)&&!failed)pump();
#endif
        if(ready_.load(std::memory_order_acquire)!=requested_.load(std::memory_order_relaxed)){
            ++underruns;HKPSP_PROFILE(perf::audioUnderrun(false);)return copied;
        }
        const std::int16_t* const ring=streamRingPool[unsigned(slot_.load(std::memory_order_relaxed))].load(std::memory_order_acquire);
        const unsigned r=read_.load(std::memory_order_relaxed),w=write_.load(std::memory_order_acquire);
        const unsigned n=std::min(frames-copied,w-r);
        if(n<frames-copied){++underruns;HKPSP_PROFILE(perf::audioUnderrun(false);)}
        const unsigned first=std::min(n,ringFrames-r%ringFrames);
        std::memcpy(pcm+copied*2,ring+(r%ringFrames)*2,first*4);
        if(first<n)std::memcpy(pcm+(copied+first)*2,ring,(n-first)*4);
        read_.store(r+n,std::memory_order_release);
        HKPSP_PROFILE(perf::audioLow(perf::AudioRingLow,w-r-n);)
        if(w-r>ringFrames-ioBlock&&w-r-n<=ringFrames-ioBlock)file_.wake();
        return copied+n;
    }
};
// Main thread: idle holders (no read for idleMicros) hand their rings back on the I/O worker's next pass.
void releaseIdleStreamRings(){
    const unsigned now=micros();
    for(auto& owner:streamRingOwner){
        auto* h=owner.load(std::memory_order_acquire);
        if(h&&h!=retiredRing&&h->idle(now))h->askRelease();
    }
}
// Main thread, once per frame: keep `want` rings allocated. Growing allocates free slots; shrinking asks idle holders
// to hand their rings back (done by the I/O worker on a later pass) and frees only unowned rings, so a stream still
// playing (music kept across an area change) keeps its ring.
bool streamRingsShort=false;  // the last resizeStreamRings could not allocate all it was asked for
void resizeStreamRings(unsigned want){
    unsigned have=0;
    for(const auto& r:streamRingPool)have+=r.load(std::memory_order_acquire)!=nullptr;
    if(have>want){
        const unsigned now=micros();
        for(auto& owner:streamRingOwner){
            auto* h=owner.load(std::memory_order_acquire);
            if(h&&h!=retiredRing&&h->idle(now))h->askRelease();
        }
    }
    for(unsigned s=0;s<streamRings&&have!=want;++s){
        const bool allocated=streamRingPool[s].load(std::memory_order_acquire)!=nullptr;
        if(allocated!=(have>want))continue;
        FileStream* none=nullptr;
        if(!streamRingOwner[s].compare_exchange_strong(none,retiredRing,std::memory_order_acq_rel))continue;
        if(allocated){delete[] streamRingPool[s].exchange(nullptr,std::memory_order_acq_rel);--have;}
        else{
            // No throw mid-room (bug 28: PSP-1000 heap): a ring that does not fit is not added; streams wait for one.
            auto* ring=new(std::nothrow) std::int16_t[ringFrames*2]();
            if(!ring){streamRingOwner[s].store(nullptr,std::memory_order_release);break;}
            streamRingPool[s].store(ring,std::memory_order_release);++have;
        }
        streamRingOwner[s].store(nullptr,std::memory_order_release);
    }
    streamRingsShort=have<want;
}
