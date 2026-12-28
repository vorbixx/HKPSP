#pragma once
#include "camera_color.hpp"
#include "room_visual.hpp"
#include "lighting_math.hpp"
#include "gpu_attrib.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <memory>
#include <stdexcept>
#include <vector>

namespace hkpsp {
inline constexpr unsigned screenWidth=480,screenHeight=272;
struct Point {float x=0,y=0;};
// ClampedAdd realizes the exported shader557; Room retains the raw material API.
enum class Blend : std::uint8_t { Room, Multiply2, MaskAlpha, MaskedLiquid, ScreenPremult, ClampedAdd, GradeGreen, GradeRed, GradeBlue, FadeBlack };
inline bool samplesTexture(Blend blend){
    return blend!=Blend::MaskAlpha&&blend!=Blend::GradeGreen&&blend!=Blend::GradeRed&&
           blend!=Blend::GradeBlue&&blend!=Blend::FadeBlack;
}
struct Quad {
    unsigned page=0;
    float u0=0,v0=0,u1=0,v1=0;
    // TL, TR, BR, BL; inverse depth preserves perspective-correct sampling.
    std::array<Point,4> positions{};
    std::array<float,4> inverseDepth{{1,1,1,1}};
    std::array<float,4> rgba{{1,1,1,1}};
    float whiteFlash=0;
    hk3ds::RoomMaterial material=hk3ds::RoomMaterial::Normal;
    Blend blend=Blend::Room;
    // SpriteFlash _FlashColor (bytes, in the padding after blend: RoomQuadCache keeps its size): the colour whiteFlash
    // mixes toward (white, or orange for InfectedEnemyEffects).
    std::array<std::uint8_t,3> flashRgb{{255,255,255}};
    unsigned order=0;
    unsigned clut=0;
};
// Eligible sprite batches must retain both the texture and its palette.
inline bool sameBatchState(const Quad& a,const Quad& b){
    return a.page==b.page&&a.clut==b.clut&&a.material==b.material&&
        a.blend==b.blend&&a.rgba==b.rgba;
}
using Palette=std::array<std::array<unsigned char,4>,256>;
struct alignas(16) Clut {
    Palette raw{},premultiplied{},light{};
};
using ClutBank=std::vector<Clut>;
struct Texture {
    unsigned width=0,height=0;
    unsigned bits=8; // HPT1 T8 or T4; host indices always unpacked.
    std::array<std::array<unsigned char,4>,256> palette{};
    std::vector<unsigned char> indices; // Linear rows after HPT1 unswizzle.
    // HPT2 pages in one directory share the immutable palettes.pcl bank.
    std::shared_ptr<const ClutBank> cluts;
    bool transient=false;
    unsigned char roomFill=0; // Rebuilt from bound artwork at each room entry.
    const Palette& paletteFor(unsigned id)const {
        if(cluts)return cluts->at(id).raw;
        if(id)throw std::out_of_range("Legacy texture CLUT index");
        return palette;
    }
};
struct Glyph {
    unsigned code=0,font=0,page=0,x=0,y=0,width=0,height=0;
    float advance=0,bearingX=0,bearingY=0;
};
struct FontMetrics {
    unsigned id=0,size=0,first=0,count=0;
    float ascent=0,descent=0,capitals=0,lineHeight=0;
};
struct Kern { unsigned font=0,left=0,right=0;float adjustment=0; };
struct FontBank {
    unsigned pageCount=0;
    std::vector<FontMetrics> fonts;
    std::vector<Glyph> glyphs;
    std::vector<Kern> kerning;
    const Glyph& glyph(unsigned font,unsigned code)const;
    float kern(unsigned font,unsigned left,unsigned right)const;
};
struct FrameInfo {
    unsigned frame=0,controlSteps=0;
    float heroX=0,heroY=0,cameraX=0,cameraY=0;
    float velocityX=0,velocityY=0;
    unsigned actor=0,phase=0,health=0,soul=0,geo=0;
    const char* scene="Tutorial_01";
    float simulationX=0,simulationY=0;
    unsigned abilityPhase=0;
    float transitionFade=0;
};
struct RoomGeScene;
struct HudSpan {std::uint16_t x0,x1,y;std::uint8_t alpha;};
// The quads of one frame in blocks of 256 (26 KiB). A std::vector doubled itself inside a busy room and then needed
// one free 416 KiB piece, which a PSP-1000 does not have (Fungus2_23, 2026-12-26). Blocks stay for the next frame.
class QuadList {
public:
    static constexpr std::size_t Shift=8,Block=std::size_t(1)<<Shift,Mask=Block-1;
private:
    std::vector<std::unique_ptr<Quad[]>> blocks_;
    std::size_t size_=0;
    template<class List,class Item> struct Walker {
        List* list;std::size_t index;
        Item& operator*()const{return (*list)[index];}
        Walker& operator++(){++index;return *this;}
        bool operator!=(const Walker& other)const{return index!=other.index;}
    };
public:
    QuadList()=default;
    QuadList(const std::vector<Quad>& quads){for(const auto& q:quads)push_back(q);}
    QuadList(std::initializer_list<Quad> quads){for(const auto& q:quads)push_back(q);}
    QuadList(QuadList&&)=default;
    QuadList& operator=(QuadList&&)=default;
    QuadList(const QuadList& other){*this=other;}
    QuadList& operator=(const QuadList& other){
        if(this!=&other){clear();for(const auto& q:other)push_back(q);}
        return *this;
    }
    std::size_t size()const{return size_;}
    bool empty()const{return !size_;}
    Quad& operator[](std::size_t i){return blocks_[i>>Shift][i&Mask];}
    const Quad& operator[](std::size_t i)const{return blocks_[i>>Shift][i&Mask];}
    Quad& back(){return (*this)[size_-1];}
    const Quad& back()const{return (*this)[size_-1];}
    Walker<QuadList,Quad> begin(){return {this,0};}
    Walker<QuadList,Quad> end(){return {this,size_};}
    Walker<const QuadList,const Quad> begin()const{return {this,0};}
    Walker<const QuadList,const Quad> end()const{return {this,size_};}
    void reserve(std::size_t count){while(blocks_.size()<<Shift<count)blocks_.push_back(std::make_unique<Quad[]>(Block));}
    void clear(){size_=0;}
    // Takes a copy: the argument may be a quad of this list.
    void push_back(Quad q){emplace_back()=q;}
    Quad& emplace_back(){if(size_==(blocks_.size()<<Shift))reserve(size_+1);auto& q=(*this)[size_++];q=Quad{};return q;}
    void pop_back(){--size_;}
    // Quads kept outside (HUD cache, GE scene) to the end, and the quads from an index on into such a store.
    template<class Source> void append(const Source& source){for(const auto& q:source)push_back(q);}
    void copyFrom(std::size_t first,std::vector<Quad>& out)const{
        out.clear();out.reserve(size_-first);
        for(std::size_t i=first;i<size_;++i)out.push_back((*this)[i]);
    }
    const Quad& at(std::size_t i)const{if(i>=size_)throw std::out_of_range("Invalid quad index");return (*this)[i];}
    std::size_t capacity()const{return blocks_.size()<<Shift;}
    // The last quad moves to this place, the ones after it move up by one.
    void moveLastTo(std::size_t index){
        const Quad q=back();
        for(std::size_t i=size_-1;i>index;--i)(*this)[i]=(*this)[i-1];
        (*this)[index]=q;
    }
    // Checks only: byte equality, and the index of a quad that is in the list.
    bool same(const QuadList& other)const{
        if(size_!=other.size_)return false;
        for(std::size_t i=0;i<size_;++i)if(std::memcmp(&(*this)[i],&other[i],sizeof(Quad)))return false;
        return true;
    }
    std::size_t indexOf(const Quad& q)const{
        for(std::size_t b=0;b<<Shift<size_;++b){
            const auto at=reinterpret_cast<std::uintptr_t>(&q),first=reinterpret_cast<std::uintptr_t>(blocks_[b].get());
            if(at>=first&&at<first+Block*sizeof(Quad))return (b<<Shift)+(at-first)/sizeof(Quad);
        }
        return size_;
    }
};
struct DrawList {
    const std::vector<HudSpan>* hudSpans=nullptr;
    unsigned hudMarker=~0u;
#ifdef HKPSP_GPU_ATTRIB
    std::vector<gpu::Pass> gpuPasses;
#endif
    const std::vector<Texture>* textures=nullptr;
    // PSR1 v2 keeps logical sprite/draw IDs stable for shared room controllers.
    const std::vector<std::vector<hk3ds::SpriteFrame>>* roomTiles=nullptr;
    // Sampled once per frame; only source-authored lit owners receive ambient.
    const std::vector<std::uint32_t>* roomLitOwners=nullptr;
    std::array<float,3> roomAmbient{{1,1,1}};
    hk3ds::cameraColor::Config cameraColor;
    QuadList quads;
    // One game-thread scene binds its cumulative list for a frame. Static
    // sidecar storage keeps the exact DrawList ABI used by baseline oracles.
    inline static const DrawList* geTarget=nullptr;
    inline static const RoomGeScene* geScene=nullptr;
    inline static unsigned geQuads=0;
    const RoomGeScene* roomGe()const{return geTarget==this?geScene:nullptr;}
    unsigned nextOrder()const{return static_cast<unsigned>(quads.size())+(roomGe()?geQuads:0)+(hudSpans?unsigned(hudSpans->size()-1):0);}
    FrameInfo info;
#ifdef HKPSP_PERF
    // Profiling metadata only: indices survive the room's within-pass reorder.
    struct RoomRange {std::size_t first,last;};
    std::vector<RoomRange> roomRanges;
    bool isRoomQuad(std::size_t index)const{
        for(const auto& range:roomRanges)if(index>=range.first&&index<range.last)return true;
        return false;
    }
#endif
};
// Join the appended room quad to a preceding state run within 32 quads. The
// caller's first index fences one append/pass and identical authored layer/depth.
// Crossed screen rectangles must be disjoint; all other pairs stay stable.
inline constexpr unsigned worldParticleBit=0x80000000u;
void reorderRoomTail(DrawList&,std::size_t first,hk3ds::Vec2 camera={});
using RoomTiles=std::vector<std::vector<hk3ds::SpriteFrame>>;
hk3ds::RoomVisualBank readRoom(const std::string& path,RoomTiles* tiles=nullptr);
hk3ds::RoomVisualBank readLightAtlas(const std::string& path);
hk3ds::AnimationBank readAnimation(const std::string& path,std::string* pool=nullptr);
// The PSP needs GE-ready bytes only when a page is submitted. CPU light
// validation and HUD sampling request unpacked indices; the host keeps them.
#ifdef __PSP__
inline constexpr bool cpuTextureIndices=false;
#else
inline constexpr bool cpuTextureIndices=true;
#endif
Texture readTexture(const std::string& path,bool unpack=cpuTextureIndices);
class Platform;
struct AnimationAtlas {hk3ds::AnimationBank bank;unsigned page=0;};
// One registry per texture vector; pooled owners retain local sprite page IDs.
class AnimationPages {
    struct Pool {std::string name;unsigned first,count;std::vector<std::string> paths;};
    std::vector<Pool> pools;
public:
    AnimationAtlas load(Platform&,std::vector<Texture>&,const std::string& table,
                        const std::string& prefix,bool unpack=cpuTextureIndices,
                        std::initializer_list<const char*> cpuClips={});
};
FontBank readFonts(const std::string& path);
bool roomQuad(const hk3ds::SpriteFrame& sprite,const hk3ds::RoomDraw& draw,
              hk3ds::Vec2 camera,float seconds,Quad& result);
// Immutable draw/pass data. Positions are world corners until projection; the
// clipped UV fractions and all other Quad fields are baked at room load.
struct RoomQuadCache {
    Quad world;
    std::array<float,4> clip{{0,0,1,1}};
    bool depthVisible=false,homogeneousClip=false;
};
// roomEffectClipSprite without the 3DS diagonal split-plane clip (homogeneous W clip, room_visual.cpp:108):
// such a sprite is drawn whole on the side of the split holding its centre (Fungus2_23 threw; other-rooms 2026-11-21).
inline bool pspRoomClip(const hk3ds::SpriteFrame& sprite,const hk3ds::RoomDraw& draw,bool background,
                 hk3ds::RoomSpriteClip& clip,float splitDepth){
    if(!hk3ds::roomEffectClipSprite(sprite,draw,background,clip,splitDepth))return false;
    if(!clip.homogeneousClip)return true;
    const auto& v=draw.values;
    const float centre=v[6]+v[13]*.5f*(sprite.left+sprite.right)+v[14]*.5f*(sprite.bottom+sprite.top);
    clip=hk3ds::RoomSpriteClip{sprite};
    return (centre>=splitDepth)==background;
}
bool cacheRoomQuad(const hk3ds::SpriteFrame&,const hk3ds::RoomDraw&,bool background,
                   float splitDepth,RoomQuadCache&);
bool projectRoomQuad(const RoomQuadCache&,hk3ds::Vec2 camera,float focal,Quad&);
// owner is the room-load dense alpha index, not the exported raw owner ID.
struct RoomDrawRef {
    unsigned index=0;const RoomQuadCache* cached=nullptr;unsigned owner=0;
    // Precomputed plan entry; ~0u also serves legacy callers without a mapping.
    unsigned geEntry=~0u;
};
// A contiguous split of the ordered candidates. Mutable keys that no longer
// form an ordered stream retain the original per-record split/ambient merge.
struct RoomSelection {
    std::size_t first=0,last=0;
    const std::vector<float>* alpha=nullptr;
    bool splitSelected=false;
    // Dense owner tint (0x00BBGGRR, white 0xFFFFFF), beside alpha; null: every owner white.
    const std::vector<std::uint32_t>* tint=nullptr;
};
// Room-FSM colour tint on a room quad's vertex colour; white leaves the quad bit-identical.
inline void applyRoomTint(Quad& q,std::uint32_t tint){
    if(tint==0xffffffu)return;
    q.rgba[0]*=float(tint&0xff)/255.f;q.rgba[1]*=float(tint>>8&0xff)/255.f;q.rgba[2]*=float(tint>>16&0xff)/255.f;
}
bool roomOwnerLit(const DrawList& list,std::uint32_t owner);
void applyRoomAmbient(const DrawList& list,Quad& q,std::uint32_t owner);
void appendRoom(DrawList& list,const hk3ds::RoomVisualBank& bank,hk3ds::Vec2 camera,
                float seconds,bool behindHero,bool background,
                float (*visibility)(unsigned,void*)=nullptr,void* context=nullptr,
                const hk3ds::RoomSortBoundary* split=nullptr,bool afterSplit=false,
                const hk3ds::RoomVisualBank* particles=nullptr,unsigned particleSprite=0,
                const std::vector<RoomDrawRef>* selected=nullptr,const RoomSelection* selection=nullptr,
                const hk3ds::RoomDrawRange* particleRange=nullptr,
                // Sorted particle indices this pass may admit; others are skipped without a test.
                const std::vector<unsigned>* particleKeep=nullptr,
                // Owner tint for the scan path (without a selection); null: white.
                std::uint32_t (*tintOf)(unsigned,void*)=nullptr);
void appendHero(DrawList& list,const hk3ds::AnimationBank& bank,
                const hk3ds::AnimationPlayer& player,hk3ds::Vec2 position,
                hk3ds::Vec2 camera,bool facingRight,unsigned firstPage,bool presentation,float flash=0);
// All moving sprites share transform, UV reflection, tint and culling.
// HK art faces left: logical facing +1 (right) supplies scale.x=-1.
struct ActorPose {
    hk3ds::Vec2 position{},scale{1,1};
    float depth=.004f,rotation=0,alpha=1,flash=0;
    std::array<float,3> flashRgb{{1,1,1}};  // the flash colour (Quad::flashRgb)
    std::array<float,4> sub{{0,0,1,1}};  // texture sub-rect (u0, v0, u1, v1 of the sprite): a particle sheet cell
    std::array<float,3> tint{{1,1,1}};
    hk3ds::RoomMaterial material=hk3ds::RoomMaterial::Normal;
    Blend blend=Blend::Room;
};
void appendActor(DrawList&,const hk3ds::AnimationBank&,const hk3ds::AnimationPlayer&,
                 const ActorPose&,hk3ds::Vec2 camera,unsigned firstPage);
void appendLight(DrawList& list,const hk3ds::RoomVisualBank& atlas,const hk3ds::LightingConfig& config,
                 hk3ds::Vec2 hero,hk3ds::Vec2 camera,bool facingRight,unsigned firstPage,
                 unsigned kind,float scale,std::array<float,3> rgb={1,1,1},float alpha=1);
void appendCameraGrade(DrawList& list);
}
