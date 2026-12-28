#include "terrain.hpp"
#include "../include/platform.hpp"
#include "../include/test_mode.hpp"
#include "draw_list.hpp"
#include "hud_draw.hpp"
#include "room_pack.hpp"
#include "text_draw.hpp"
#include "text_pack_io.hpp"
#include "credits_draw.hpp"
#include "ability_draw.hpp"
#include "../include/inventory_draw.hpp"
#include "map_draw.hpp"
#include "actors.hpp"
#include "audio_scene.hpp"
#include "tutorial.hpp"
#include "tutorial_save.hpp"
#include "input_replay.hpp"
#include "tutorial_replay.hpp"
#include "perf.hpp"
#include "room_ge.hpp"
#include "../include/memory_report.hpp"
#include "world_town_lift.hpp"
#include "world_switch_room.hpp"
#include "world_obstacles.hpp"
#include "room_lighting.hpp"
#include "room_fade.hpp"
#include "monomon_mask_data.hpp"
#include "world_actor_art.hpp"
#include "cornifer_art.hpp"
#include "world_quest_art.hpp"
#include "route_toll_art.hpp"
#include "shop_draw.hpp"
#include "boss_art.hpp"
#include "psp_uumuu_art.hpp"
#include "psp_monomon_art.hpp"
#include "diag.hpp"
#include "performance_sections.hpp"
#include "simulation_state_hash.hpp"
#include "menu_runtime.hpp"
#include <cmath>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <iostream>
#include <fstream>  // room survey state (PSP and host)
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <set>
#include <iomanip>
#include <new>
#include <optional>
#include <stdexcept>
#ifdef __PSP__
#include <zlib.h>
#endif
#include "boot_steps.hpp"

namespace hkpsp {
namespace {
// Survey-only compression bounds temporary disk use without discarding frames.
#ifdef __PSP__
class SurveyStateBuffer : public std::streambuf {
    gzFile file_=nullptr;
    char buffer_[8192];
    int flushBuffer(){
        const auto count=unsigned(pptr()-pbase());
        if(count&&gzwrite(file_,pbase(),count)!=int(count))return -1;
        setp(buffer_,buffer_+sizeof(buffer_));
        return 0;
    }
    int sync() override {return file_?flushBuffer():-1;}
    int_type overflow(int_type ch) override {
        if(sync()<0)return traits_type::eof();
        if(!traits_type::eq_int_type(ch,traits_type::eof())){*pptr()=traits_type::to_char_type(ch);pbump(1);}
        return traits_type::not_eof(ch);
    }
public:
    SurveyStateBuffer(){setp(buffer_,buffer_+sizeof(buffer_));}
    bool open(const std::string& path){file_=gzopen(path.c_str(),"wb6");return file_!=nullptr;}
    bool atLimit(){return sync()<0||gzoffset(file_)>=32*1024*1024;}
    bool close(){
        if(!file_)return true;
        const bool ok=sync()==0;
        const int result=gzclose(file_);file_=nullptr;
        return ok&&result==Z_OK;
    }
    ~SurveyStateBuffer() override {close();}
};
#else
// The host toolchain has no zlib; its bounded survey uses the supported plain JSONL format.
class SurveyStateBuffer : public std::filebuf {
public:
    bool open(const std::string& path){
        return std::filebuf::open(path.substr(0,path.size()-3),std::ios::out|std::ios::binary)!=nullptr;
    }
    bool atLimit(){
        const auto position=pubseekoff(0,std::ios::cur,std::ios::out);
        return position==pos_type(off_type(-1))||position>=pos_type(32*1024*1024);
    }
    bool close(){return !is_open()||std::filebuf::close()!=nullptr;}
};
#endif
// Room-alpha cache entries found stale by the renderer (test dump; see updateAlphaInputs).
unsigned staleAlphaCount=0,staleAlphaOwner=0;
template<class T> void load(T& bank,Platform& platform,const std::string& name){
    const auto path=platform.path(name);
    if(!bank.load(path.c_str()))throw std::runtime_error("Failed asset: "+path);
}
float randomUnit(void* context){
    auto& seed=*static_cast<std::uint32_t*>(context);
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    return float(seed>>8)/16777215.f;
}
float visibility(unsigned owner,void* context){
    const auto alpha=static_cast<hk3ds::TutorialSession*>(context)->visualAlpha(owner);
    HKPSP_PROFILE(++perf::current[perf::OwnerChecks];if(alpha<=0)++perf::current[perf::OwnerRejects];)
    return alpha;
}
template<class T> void releaseRoomBinding(T& controller){
    // These controllers borrow draw indices and bank storage. Reconstruct in
    // place so the PSP stack never holds a second RoomAmbient particle pool.
    controller.~T();new(&controller) T();
}
// The bounds describe CAMERA positions, including depth/parallax and grass sway,
// rather than a screen-space or hero-plane grid. Nothing here projects vertices.
class RoomIndex {
    struct Node {
        hk3ds::RoomCameraBounds bounds;
        unsigned first=0,count=0,left=0,right=0;
    };
    struct Pass {
        struct Entry {unsigned index,cache;};
        std::vector<Entry> ordered;
        std::vector<RoomQuadCache> cached;
        RoomGePlan ge;
        std::vector<unsigned> spatial;
        std::vector<Node> nodes;
        std::vector<RoomDrawRef> candidates;
        std::vector<std::uint32_t> visible;
        bool orderedKeys=true;
    };
    std::array<Pass,4> passes;
    hk3ds::Vec2 visibilityCamera{};
    bool visibilityValid=false;
    std::vector<hk3ds::RoomCameraBounds> bounds;
    std::vector<unsigned> moving;
    std::vector<std::pair<unsigned,std::array<float,9>>> debrisDraws;
    struct TranslatedChild {
        unsigned index,parent;float x,y;
        constexpr hk3ds::Vec2 position(float dx,float dy) const {return {x+dx,y+dy};}
    };
    std::vector<TranslatedChild> translatedChildren;
    std::vector<std::pair<unsigned,float>> mantisGates;
    struct StalactiteDraw { unsigned index, slot; hk3ds::RoomDraw authored; };
    std::vector<StalactiteDraw> stalactiteDraws;
    RoomGeCounts geCounts;
    bool worldGeometry=false;
    const RoomTiles* roomTiles=nullptr;
    RoomGeScene geScene;
    const RoomQuadCache* cached(const Pass& pass,unsigned entry)const{
        if(entry==~0u)return nullptr;
        if(!worldGeometry)return &pass.cached[entry];
        const auto geometry=pass.ge.buffers.ordered.at(entry).geometry;
        return geometry&roomGeCpuBit?&pass.ge.buffers.cpu.at(geometry&~roomGeCpuBit):nullptr;
    }
    // The sparse table exists only for the legacy A/B. Dense IDs are assigned
    // once at room load, including high unsigned synthetic owner IDs.
    std::unordered_map<unsigned,float> ownerAlpha;
    std::vector<unsigned> drawOwners,owners,ownerOrder;
    std::vector<float> denseAlpha;
    std::vector<std::uint32_t> denseTint;  // read when denseAlpha is (re)computed; reset with it
    std::vector<hk3ds::VisualAlphaInput> alphaInputs,previousAlphaInputs;
    // Dense tint of a raw owner as this frame read it (white when not read): the host oracle's full-scan replay uses it.
    std::uint32_t tintOf(unsigned owner) const{
        const auto found=std::lower_bound(ownerOrder.begin(),ownerOrder.end(),owner,
            [&](unsigned id,unsigned raw){return owners[id]<raw;});
        return found!=ownerOrder.end()&&owners[*found]==owner&&*found<denseTint.size()?denseTint[*found]:0xffffffu;
    }
    void invalidateAlpha(unsigned owner){
        const auto found=std::lower_bound(ownerOrder.begin(),ownerOrder.end(),owner,
            [&](unsigned id,unsigned raw){return owners[id]<raw;});
        if(found!=ownerOrder.end()&&owners[*found]==owner){denseAlpha[*found]=-1.f;alphaChanging=true;}
    }
    // Reading every controller's owners costs ~3 ms a frame on the console. While nothing fades or switches, every third
    // frame is enough (a change shows two frames later at most); while something changes, every frame, so fades stay smooth.
    bool alphaChanging=true;unsigned alphaAge=0;
    bool alphaInputsDue(){
#ifdef __PSP__
        if(!alphaChanging&&++alphaAge<3)return false;
        alphaAge=0;
#endif
        return true;
    }
    void updateAlphaInputs(const hk3ds::TutorialSession& game){
        alphaChanging=false;
        game.captureVisualAlphaInputs(owners,alphaInputs);
        const auto less=[](const auto& a,const auto& b){
            return a.owner<b.owner||(a.owner==b.owner&&a.source<b.source);
        };
        std::sort(alphaInputs.begin(),alphaInputs.end(),less);
        alphaInputs.erase(std::unique(alphaInputs.begin(),alphaInputs.end(),[](const auto& a,const auto& b){
            return a.owner==b.owner&&a.source==b.source&&std::memcmp(&a.value,&b.value,sizeof(float))==0;
        }),alphaInputs.end());
        auto a=previousAlphaInputs.begin(),b=alphaInputs.begin();
        while(a!=previousAlphaInputs.end()||b!=alphaInputs.end()){
            if(b==alphaInputs.end()||(a!=previousAlphaInputs.end()&&less(*a,*b))){invalidateAlpha(a->owner);++a;}
            else if(a==previousAlphaInputs.end()||less(*b,*a)){invalidateAlpha(b->owner);++b;}
            else{
                if(std::memcmp(&a->value,&b->value,sizeof(float)))invalidateAlpha(b->owner);
                ++a;++b;
            }
        }
        previousAlphaInputs.swap(alphaInputs);
        // Every owner once a second: cached owner alpha that no longer matches the session (a missed invalidation shows
        // a hidden object, or hides a shown one). Test dumps report the first such owner. A 60th of the owners per frame:
        // all at once cost the King's Pass PSP route a ~10 ms frame every second (2026-12-05 [M]: the simulation-to-submit
        // gap was 20-29 ms on frames 2338, 2398 ... 3298, 11 ms median).
        const unsigned share=unsigned(owners.size()+59)/60;
        for(unsigned n=0;n<share&&!owners.empty();++n){
            if(staleCheckOwner>=owners.size())staleCheckOwner=0;
            const unsigned i=staleCheckOwner++;
            if(denseAlpha[i]<0)continue;
            const float now=game.visualAlpha(owners[i]);
            if((now>0)!=(denseAlpha[i]>0)){++staleAlphaCount;if(!staleAlphaOwner)staleAlphaOwner=owners[i];}
        }
    }
    unsigned staleCheckOwner=0;
    const hk3ds::RoomVisualBank* particles=nullptr;
    unsigned particleFrame=~0u;bool particlesOrdered=false;
    // PSP-1000 perf 2026-11-28: ~200 particles a frame reached the clip test only to fail the blur split.
    // Flat particles (no depth slope) are split once per frame into background/foreground lists.
    std::array<std::vector<unsigned>,2> particleKeep;unsigned keepFrame=~0u;
    const std::vector<unsigned>* keepList(const FrameInfo& info,const hk3ds::RoomVisualBank& room,bool background){
        if(!particles)return nullptr;
        if(keepFrame!=info.frame){keepFrame=info.frame;
            for(auto& k:particleKeep)k.clear();
            const auto& d=particles->draws;
            for(unsigned i=0;i<d.size();++i){const auto& v=d[i].values;
                const bool flat=v[13]==0&&v[14]==0,behind=v[6]>=room.blurSplitDepth;
                if(!flat||behind)particleKeep[0].push_back(i);
                if(!flat||!behind)particleKeep[1].push_back(i);}}
        return &particleKeep[background?0:1];
    }
    // 2026-11-28 PSP-1000: every pass walked all ambient particles and rejected those of the other hero side
    // or split (~1,200 rejects/frame). When the bank is in painter order, give each pass only its range.
    bool particleRange(const FrameInfo& info,unsigned p,const hk3ds::RoomSortBoundary* split,bool afterSplit,
                       hk3ds::RoomDrawRange& range){
        if(!particles||particles->draws.empty())return false;
        const auto& d=particles->draws;
        if(particleFrame!=info.frame){particleFrame=info.frame;
            particlesOrdered=std::is_sorted(d.begin(),d.end(),[](const auto& a,const auto& b){
                if(a.values[11]!=b.values[11])return a.values[11]<b.values[11];
                if(a.values[12]!=b.values[12])return a.values[12]<b.values[12];
                return a.values[6]>b.values[6];});}
        if(!particlesOrdered)return false;
        const auto cut=[&](float layer,float order,float depth){return std::size_t(std::partition_point(d.begin(),d.end(),
            [&](const auto& x){return hk3ds::roomDrawBefore(x,layer,order,depth);})-d.begin());};
        const auto hero=cut(0,0,.004f);
        range=p%2==0?hk3ds::RoomDrawRange{0,hero}:hk3ds::RoomDrawRange{hero,d.size()};
        if(split){const auto s=cut(split->layer,split->order,split->depth);
            if(afterSplit)range.first=std::max(range.first,s);else range.last=std::min(range.last,s);
            if(range.first>range.last)range.last=range.first;}
        return true;
    }
    static void extend(hk3ds::RoomCameraBounds& a,const hk3ds::RoomCameraBounds& b){
        a.left=std::min(a.left,b.left);a.bottom=std::min(a.bottom,b.bottom);
        a.right=std::max(a.right,b.right);a.top=std::max(a.top,b.top);
    }
    static constexpr unsigned nodeCount(unsigned count){
        return count==0?0:count<=8?1:1+nodeCount(count/2)+nodeCount(count-count/2);
    }
    unsigned build(Pass& pass,unsigned first,unsigned count){
        Node node;node.first=first;node.count=count;
        node.bounds=bounds[pass.ordered[pass.spatial[first]].index];
        for(unsigned i=1;i<count;++i)extend(node.bounds,bounds[pass.ordered[pass.spatial[first+i]].index]);
        const unsigned id=static_cast<unsigned>(pass.nodes.size());pass.nodes.push_back(node);
        if(count>8){
            const bool x=node.bounds.right-node.bounds.left>node.bounds.top-node.bounds.bottom;
            const auto center=[&](unsigned i){const auto& b=bounds[pass.ordered[i].index];return x?b.left+b.right:b.bottom+b.top;};
            const unsigned half=count/2;
            std::nth_element(pass.spatial.begin()+first,pass.spatial.begin()+first+half,
                             pass.spatial.begin()+first+count,[&](unsigned a,unsigned b){
                                 const float ca=center(a),cb=center(b);return ca==cb?a<b:ca<cb;
                             });
            const unsigned left=build(pass,first,half),right=build(pass,first+half,count-half);
            pass.nodes[id].left=left;pass.nodes[id].right=right;pass.nodes[id].count=0;
        }
        return id;
    }
    void query(Pass& pass,unsigned id,hk3ds::Vec2 camera){
        const auto& node=pass.nodes[id];if(!node.bounds.contains(camera.x,camera.y))return;
        if(!node.count){query(pass,node.left,camera);query(pass,node.right,camera);return;}
        for(unsigned i=0;i<node.count;++i){
            HKPSP_PROFILE(++perf::current[perf::Draws];)
            const auto slot=pass.spatial[node.first+i];
            const auto& entry=pass.ordered[slot];const auto index=entry.index;
            const bool admitted=bounds[index].contains(camera.x,camera.y);
            HKPSP_PROFILE(++perf::current[perf::SpatialChecks];
                if(!admitted)++perf::current[perf::SpatialRejects];)
            if(admitted){
                if(cpu::roomCandidates)pass.visible[slot/32]|=std::uint32_t(1)<<(slot%32);
                else pass.candidates.push_back({index,cached(pass,entry.cache)});
            }
        }
    }
public:
    RoomIndex()=default;
    RoomIndex(const hk3ds::RoomVisualBank& room,const hk3ds::TerrainBank& terrain,
              const hk3ds::RoomDynamicsBank& dynamics,const hk3ds::PlantBank& plants,const hk3ds::GrassBank& grass,
              const hk3ds::RoomAmbient& ambientState,
              const hk3ds::RoomVisualBank* ambient=nullptr,
              const RoomTiles* tiles=nullptr,const WorldActorArt* actors=nullptr,bool ge=false,
              const hk3ds::RoomFsmAnimation* fsmAnimation=nullptr,bool greenpathHazards=false,
              const hk3ds::RoomBreakables* breakables=nullptr,const hk3ds::RoomFsms* fsms=nullptr):
              worldGeometry(ge),roomTiles(tiles),particles(ambient){
#ifdef HKPSP_ROOM_GE_OFF
        worldGeometry=false;
#endif
        if(worldGeometry&&!cpu::roomCandidates)throw std::invalid_argument("GE requires dense room candidates");
        static_assert(nodeCount(8)==1&&nodeCount(9)==3&&nodeCount(17)==5,
                      "Reserve exactly the existing eight-record-leaf BVH");
        std::vector<bool> dynamic(room.draws.size());
        std::vector<bool> animated(room.draws.size());
        bounds=room.cameraBounds;
        std::vector<unsigned> mask(room.draws.size());
        const auto include=[&](unsigned i,const hk3ds::RoomDraw& d,bool addBounds=true){
            const auto& sprite=room.atlas.sprites[d.sprite];
            if(addBounds)extend(bounds[i],hk3ds::roomCameraBounds(sprite,d,screenWidth,screenHeight));
            for(unsigned p=0;p<4;++p){
                if(hk3ds::roomDrawBehindHero(d)!=(p%2==0))continue;
                hk3ds::RoomSpriteClip clip{sprite};
                if(pspRoomClip(sprite,d,p<2,clip,room.blurSplitDepth))mask[i]|=1u<<p;
            }
        };
        std::vector<unsigned> fsmMovers;
        if(fsms)for(std::size_t slot=0;slot<fsms->count();++slot){
            const auto& machine=fsms->at(slot);
            const auto& definition=machine.definition();
            const auto& table=machine.table();
            static constexpr const char* movingActions[]={
                "SetPosition","SetPositionToObject","SetRotation","SetRandomRotation",
                "SetScale","FlipScale","SetVelocity","SetVelocity2d","SetVelocityAsAngle",
                "SetAngularVelocity2d","SetGravity2dScale","Translate","TranslateV2",
                "iTweenMoveTo","iTweenMoveBy","iTweenRotateTo","iTweenScaleTo",
                "iTweenShakePosition"
            };
            for(unsigned stateIndex=0;stateIndex<definition.states;++stateIndex){
                const auto& state=table.state(definition.firstState+stateIndex);
                for(unsigned actionIndex=0;actionIndex<state.acts;++actionIndex){
                    const auto& action=table.action(state.firstAct+actionIndex);
                    const char* type=table.string(action.type);
                    if(action.enabled&&std::any_of(std::begin(movingActions),std::end(movingActions),
                       [type](const char* candidate){return !std::strcmp(type,candidate);} ))
                        fsmMovers.push_back(machine.owner());
                }
            }
        }
        // Ambient binding already supplies motion envelopes. Dormant particle
        // placeholders sit at (0,0) with zero alpha/scale and are not extra poses.
        for(unsigned i=0;i<room.draws.size();++i){
            include(i,room.draws[i],false);
            if(actors&&actors->dynamic(i))dynamic[i]=true;
            if(breakables&&breakables->isDebris(room.draws[i].owner)){
                dynamic[i]=true;
                const auto& pose=room.draws[i].values;
                debrisDraws.push_back({i,{pose[0],pose[1],pose[2],pose[3],pose[4],pose[5],pose[6],pose[13],pose[14]}});
            }
            // Room-FSM clips swap the sprite and flip/move the draw every frame; the static and GE caches would
            // keep the authored pose (user 2026-12-02: the Shamans did not animate on the PSP).
            if(fsmAnimation&&fsmAnimation->animates(room.draws[i].owner))dynamic[i]=true;
            if(!dynamic[i]&&!fsmMovers.empty()){
                const auto* child=fsms->loadedObject(room.draws[i].owner);
                for(unsigned depth=0;child&&child->parent&&depth<64;++depth){
                    if(std::find(fsmMovers.begin(),fsmMovers.end(),child->parent)!=fsmMovers.end()){
                        const auto& pose=room.draws[i].values;
                        translatedChildren.push_back({i,child->parent,pose[2],pose[5]});
                        dynamic[i]=true;
                        break;
                    }
                    child=fsms->loadedObject(child->parent);
                }
            }
            if(greenpathHazards){
                const auto& owners=hk3ds::TutorialSession::greenpathStalactiteOwners;
                const auto owner=std::find(owners.begin(),owners.end(),room.draws[i].owner);
                if(owner!=owners.end()){
                    dynamic[i]=true;
                    stalactiteDraws.push_back({i,unsigned(owner-owners.begin()),room.draws[i]});
                }
            }
            if(hk3ds::MantisLords::gateOwner(room.draws[i].owner)){
                dynamic[i]=true;
                mantisGates.emplace_back(i,room.draws[i].values[5]);
            }
        }
        const auto mark=[&](unsigned i){if(i<dynamic.size())dynamic[i]=true;};
        const auto owner=[&](unsigned value){for(unsigned i=0;i<room.draws.size();++i)if(room.draws[i].owner==value)mark(i);};
        // These controllers can replace sprites, change depth/pass, or move beyond
        // the authored bounds. Check their CURRENT bounds once per frame instead.
        for(const auto& rock:dynamics.rocks)owner(rock.owner);
        for(unsigned i=0;i<dynamics.crumbleCount;++i)mark(dynamics.crumble[i].draw);
        // Finite sprite animations use the union of every possible pose. Grass
        // binding already supplies its full push/cut envelope; include replacement
        // poses here also to admit every possible pass (including split planes).
        for(unsigned i=0;i<room.draws.size();++i){
            auto pose=room.draws[i];
            // Tiled sprites need one emitted quad per piece; retain their dynamic path.
            if(tiles&&pose.sprite<tiles->size()&&!(*tiles)[pose.sprite].empty())animated[i]=true;
            if(pose.grass.amplitude!=0||pose.grass.push!=0||room.scaleFor(pose)||ambientState.animatesDraw(i))animated[i]=true;
            if(room.switchAnimations)for(const auto& animation:*room.switchAnimations)
                for(unsigned slot=0;slot<animation.slots;++slot)if(animation.draws[slot]==i)animated[i]=true;
            for(const auto& spike:dynamics.spikes)if(pose.owner==spike.owner)animated[i]=true;
            for(unsigned j=0;j<plants.animationCount();++j)if(pose.owner==plants.plants[j].owner)animated[i]=true;
            for(unsigned j=0;j<grass.count;++j)if(pose.owner==grass.bushes[j].drawOwner)animated[i]=true;
            for(const auto& spike:dynamics.spikes)if(pose.owner==spike.owner)
                for(const auto& key:dynamics.keys){pose.sprite=key.sprite;include(i,pose);}
            for(unsigned j=0;j<plants.animationCount();++j)if(pose.owner==plants.plants[j].owner){
                const auto& clip=plants.clips[plants.plants[j].clip];
                for(unsigned k=0;k<clip.count;++k){pose.sprite=clip.keys[k].sprite;include(i,pose);}
            }
            for(unsigned j=0;j<grass.count;++j)if(pose.owner==grass.bushes[j].drawOwner){
                const auto& bush=grass.bushes[j];
                for(const auto sprite:bush.pushSprites){pose.sprite=sprite;include(i,pose);}
                pose.sprite=bush.idleSprite;include(i,pose);
                pose.sprite=bush.stubSprite;pose.values=bush.stubValues;
                pose.grass={bush.stubGrass[0],bush.stubGrass[1],bush.stubGrass[2],bush.stubGrass[3],bush.stubGrass[4]};include(i,pose);
            }
        }
        for(const auto& lift:terrain.lifts)for(const auto& d:lift.draws)mark(d.index);
        for(const auto& lever:terrain.levers){mark(lever.draw);mark(lever.switchDraw);}
        for(const auto& shroom:terrain.shrooms)mark(shroom.draw);
        if(cpu::roomCandidates){
            // Raw owners include sparse synthetic IDs. Assign dense IDs once;
            // no hash table or raw-ID lookup survives on the fast frame path.
            std::unordered_map<unsigned,unsigned> ids;
            ids.reserve(room.draws.size());drawOwners.reserve(room.draws.size());
            for(const auto& draw:room.draws){
                const auto entry=ids.emplace(draw.owner,static_cast<unsigned>(owners.size()));
                if(entry.second)owners.push_back(draw.owner);
                drawOwners.push_back(entry.first->second);
            }
            denseAlpha.resize(owners.size(),-1.f);denseTint.resize(owners.size(),0xffffffu);
            ownerOrder.resize(owners.size());
            for(unsigned i=0;i<owners.size();++i)ownerOrder[i]=i;
            std::sort(ownerOrder.begin(),ownerOrder.end(),[&](unsigned a,unsigned b){return owners[a]<owners[b];});
        }else{
            ownerAlpha.reserve(room.draws.size());
            for(const auto& draw:room.draws)ownerAlpha.emplace(draw.owner,-1.f);
        }
        for(unsigned i=0;i<room.draws.size();++i){
            if(dynamic[i]){moving.push_back(i);continue;}
        }
        movingVisible.reserve(moving.size());
        movingBounds.assign(moving.size(),MovingBounds{});
        // Animated records include every controller that can replace the tint.
        // Only immutable, constant-zero alpha records can be discarded for the room.
        unsigned zeroPairs=0;
        for(unsigned i=0;i<room.draws.size();++i)
            if(!dynamic[i]&&!animated[i]&&room.draws[i].values[10]==0){
                for(unsigned p=0;p<4;++p)if(mask[i]&(1u<<p))++zeroPairs;
                mask[i]=0;
            }
        for(unsigned p=0;p<4;++p){
            auto& pass=passes[p];unsigned count=0,staticCount=0;
            for(unsigned i=0;i<room.draws.size();++i)if((mask[i]&(1u<<p))&&(dynamic[i]||animated[i]))
                geCounts.add(ambientState.animatesDraw(i)?RoomGeReason::Ambient:dynamic[i]?RoomGeReason::Moving:RoomGeReason::Animated);
            for(unsigned i=0;i<room.draws.size();++i)if(!dynamic[i]&&(mask[i]&(1u<<p))){++count;if(!animated[i])++staticCount;}
            pass.ordered.reserve(count);if(!worldGeometry)pass.cached.reserve(staticCount);pass.spatial.reserve(count);
            std::vector<RoomGeSource> sources;if(worldGeometry)sources.reserve(staticCount);
            pass.candidates.reserve(count+moving.size());
            if(cpu::roomCandidates)pass.visible.resize((count+31)/32);
            for(unsigned i=0;i<room.draws.size();++i)if(!dynamic[i]&&(mask[i]&(1u<<p))){
                unsigned cache=~0u;
                if(!animated[i]){
                    RoomQuadCache quad;
                    if(!cacheRoomQuad(room.atlas.sprites[room.draws[i].sprite],room.draws[i],p<2,room.blurSplitDepth,quad))
                        throw std::runtime_error("Static quad/pass admission changed during room load");
                    if(worldGeometry){cache=static_cast<unsigned>(sources.size());
                        const auto sprite=room.draws[i].sprite;
                        sources.push_back({i,bounds[i],roomTiles&&sprite<roomTiles->size()&&!(*roomTiles)[sprite].empty()});}
                    else {cache=static_cast<unsigned>(pass.cached.size());pass.cached.push_back(quad);}
                    geCounts.add(classifyRoomGe(quad,bounds[i],hk3ds::roomFocalLength(screenWidth,screenHeight)),&quad);
                }
                pass.spatial.push_back(static_cast<unsigned>(pass.ordered.size()));pass.ordered.push_back({i,cache});
            }
            if(worldGeometry)pass.ge=buildRoomGePlan(room,std::move(sources),p%2==0,p<2,
                                                   hk3ds::roomFocalLength(screenWidth,screenHeight));
#ifdef __PSP__
            if(worldGeometry)prepareRoomGe(pass.ge.buffers);
#endif
            pass.nodes.reserve(nodeCount(unsigned(pass.spatial.size())));
            if(!pass.spatial.empty())build(pass,0,static_cast<unsigned>(pass.spatial.size()));
        }
        // The PSP has the same four-byte scalar layout; include vector capacities.
        static_assert(sizeof(RoomQuadCache)==124&&sizeof(Pass::Entry)==8,"Report PSP cache layout explicitly");
        // Retag retained cache/index allocations once at room load, so visit
        // budgets separate them from the source room banks without estimating.
        for(const auto& pass:passes){
            memory_report::tagRoomQuadCache(pass.cached.data());
            memory_report::tagRoomQuadCache(pass.ordered.data());
            memory_report::tagRoomQuadCache(pass.spatial.data());
            memory_report::tagRoomQuadCache(pass.nodes.data());
        }
        memory_report::tagRoomQuadCache(bounds.data());
        memory_report::tagRoomQuadCache(moving.data());
        memory_report::tagRoomQuadCache(movingVisible.data());
        memory_report::tagRoomQuadCache(movingBounds.data());
#ifndef __PSP__
        std::size_t bytes=0,pairs=0;
        for(const auto& pass:passes){bytes+=pass.cached.capacity()*sizeof(RoomQuadCache);pairs+=pass.cached.size();}
        std::cout<<"Room quad cache: pairs="<<pairs<<" bytes="<<bytes<<" moving="<<moving.size()<<'\n';
        if(worldGeometry){
            std::size_t planBytes=0,gePairs=0,cpuPairs=0;
            for(const auto& pass:passes){planBytes+=pass.ge.bytes();
                gePairs+=pass.ge.buffers.runs.size();cpuPairs+=pass.ge.buffers.cpu.size();}
            std::cout<<"Room GE plans: ge="<<gePairs<<" cpu="<<cpuPairs<<" bytes="<<planBytes
                     <<" legacy_cache="<<bytes<<'\n';
        }
        std::cout<<"Room GE classification:";
        for(unsigned i=0;i<geCounts.pairs.size();++i)std::cout<<' '<<roomGeReasonNames[i]<<'='<<geCounts.pairs[i];
        std::cout<<" flat="<<geCounts.flatPairs<<" indexed_payload="<<geCounts.indexedBytes()
                 <<" triangle_payload="<<geCounts.triangleBytes()<<" flat_sprite_payload="<<geCounts.spriteBytes()
                 <<" replaced_cache="<<geCounts.eligible()*sizeof(RoomQuadCache)<<'\n';
        std::size_t candidateSlots=0;
        for(const auto& pass:passes)candidateSlots+=pass.candidates.capacity();
        std::cout<<"Room alpha table: owners="<<(cpu::roomCandidates?owners.size():ownerAlpha.size())<<" buckets="<<ownerAlpha.bucket_count()
                 <<" candidate_slots="<<candidateSlots<<" zero_pairs_removed="<<zeroPairs<<'\n';
#endif
        (void)zeroPairs;
#ifndef __PSP__
        if(std::getenv("HKPSP_STATIC_MOVES")){
            loadedDraws.assign(room.draws.begin(),room.draws.end());staticState.resize(room.draws.size());
            for(unsigned i=0;i<room.draws.size();++i)staticState[i]=dynamic[i]?0:animated[i]?2:1;
        }
#endif
    }
    void beginFrame(DrawList& list,const hk3ds::RoomVisualBank& room){
        if(worldGeometry)geScene.clear(list,room);
    }
    void prepare(hk3ds::RoomVisualBank& room,hk3ds::Vec2 camera,const hk3ds::TutorialSession& game){
#ifndef __PSP__
        // HKPSP_VISIBLE=file: the room's static draws shown 60 prepares after it loaded (oneroom/hidden.py compares them
        // with the objects the original scene keeps inactive).
        if(static const char* path=std::getenv("HKPSP_VISIBLE");path){
            static const hk3ds::RoomDraw* seen=nullptr;static unsigned age=0;
            if(seen!=room.draws.data()){seen=room.draws.data();age=0;}
            if(++age==60)if(std::FILE* f=std::fopen(path,"a")){
                for(const auto& draw:room.draws)if(game.visualAlpha(draw.owner)>0)
                    std::fprintf(f,"%s\t%u\t%.2f\t%.2f\n",game.sceneName(),unsigned(draw.owner),double(draw.values[2]),double(draw.values[5]));
                std::fclose(f);
            }
        }
#endif
        constexpr TranslatedChild check{0,1,7,9};
        static_assert(check.position(-3,2).x==4&&check.position(-3,2).y==11&&check.position(0,0).x==7);
        for(const auto& child:translatedChildren)if(const auto* parent=game.roomFsms.object(child.parent)){
            const auto position=child.position(parent->x-parent->initialX,parent->y-parent->initialY);
            auto& pose=room.draws[child.index].values;
            pose[2]=position.x;
            pose[5]=position.y;
        }
        for(const auto& [index,base]:debrisDraws){
            auto& draw=room.draws[index];
            std::copy_n(base.begin(),7,draw.values.begin());
            draw.values[13]=base[7];draw.values[14]=base[8];
            game.roomBreakables.transform(draw,game.presentationTime());
        }
        for(const auto& [index,authoredY]:mantisGates)
            room.draws[index].values[5]=authoredY+game.sceneEnemies.mantis.gateOffset();
        // Mutable records are few. Recompute using the PSP viewport, without
        // changing the shared controllers' simulation/admission bounds.
        for(const auto& record:stalactiteDraws){
            const auto& hazard=game.stalactites[record.slot];
            const auto offset=hazard.visualOffset(game.presentationTime());
            const float angle=hazard.rotation*0.017453292519943295f;
            const float cosine=std::cos(angle),sine=std::sin(angle);
            const auto& base=record.authored.values;
            auto& draw=room.draws[record.index].values;
            draw[0]=cosine*base[0]-sine*base[3];draw[1]=cosine*base[1]-sine*base[4];
            draw[3]=sine*base[0]+cosine*base[3];draw[4]=sine*base[1]+cosine*base[4];
            draw[2]=base[2]+offset.x;draw[5]=base[5]+offset.y;
            draw[10]=hazard.active()?base[10]:0;
        }
#ifndef __PSP__
        // Diagnostics: name each draw treated as immovable whose record changed after the room was loaded.
        for(unsigned i=0;i<staticState.size();++i)if(staticState[i]&&std::memcmp(&loadedDraws[i],&room.draws[i],sizeof(hk3ds::RoomDraw))){
            const auto& a=loadedDraws[i];const auto& b=room.draws[i];
            std::cerr<<"static move: draw "<<i<<" owner "<<b.owner<<(staticState[i]==2?" animated":" static")<<" sprite "<<a.sprite<<"->"<<b.sprite;
            for(unsigned k=0;k<a.values.size();++k)if(a.values[k]!=b.values[k])std::cerr<<" v"<<k<<' '<<a.values[k]<<"->"<<b.values[k];
            std::cerr<<'\n';staticState[i]=0;
        }
#endif
        const bool grouped=cpu::roomCandidates;
        movingVisible.clear();
        if(grouped)movingVisible.resize(moving.size());
        unsigned back=0,front=unsigned(moving.size());
        static_assert(std::is_trivially_copyable_v<hk3ds::RoomDraw>,"Moving bounds cache compares RoomDraw bytes");
        for(unsigned m=0;m<moving.size();++m){
            const auto index=moving[m];
            HKPSP_PROFILE(++perf::current[perf::Draws];)
            HKPSP_PROFILE(++perf::current[perf::SpatialChecks];)
            const auto& d=room.draws[index];
            auto& cache=movingBounds[m];
            if(!cache.valid||std::memcmp(&cache.draw,&d,sizeof d)!=0){
                cache.bounds=hk3ds::roomCameraBounds(room.atlas.sprites[d.sprite],d,screenWidth,screenHeight);
                std::memcpy(&cache.draw,&d,sizeof d);cache.valid=true;
            }
            if(cache.bounds.contains(camera.x,camera.y))
            {
                if(!grouped)movingVisible.push_back(index);
                else if(hk3ds::roomDrawBehindHero(d))movingVisible[back++]=index;
                else movingVisible[--front]=index;
            }
            HKPSP_PROFILE(else ++perf::current[perf::SpatialRejects];)
        }
        const bool reuseVisibility=grouped&&visibilityValid&&camera.x==visibilityCamera.x&&camera.y==visibilityCamera.y;
        visibilityCamera=camera;visibilityValid=grouped;
        for(unsigned p=0;p<passes.size();++p){
            auto& pass=passes[p];
            pass.candidates.clear();
            if(!reuseVisibility){
                std::fill(pass.visible.begin(),pass.visible.end(),0);
                if(!pass.nodes.empty())query(pass,0,camera);
            }
            if(cpu::roomCandidates){
                HKPSP_PHASE(Sort,
                    // BVH leaves mark room-load order slots. Enumerate only set
                    // bits and merge the short, ordered mutable stream: no sort.
                    const bool reverse=grouped&&(p%2!=0);
                    const auto count=grouped?(reverse?moving.size()-front:back):movingVisible.size();
                    const auto at=[&](std::size_t i){return movingVisible[reverse?movingVisible.size()-1-i:i];};
                    std::size_t movingIndex=0;
                    const auto appendMoving=[&](unsigned before){
                        while(movingIndex<count&&at(movingIndex)<before){
                            const auto index=at(movingIndex++);
                            // 2026-11-28 PSP-1000: every visible mutable record entered all four passes and
                            // appendRoom rejected it in the two of the other side of the hero (612 tests/frame
                            // in Tutorial_01). Apply that same rule here, as static records already do.
                            if(!grouped&&hk3ds::roomDrawBehindHero(room.draws[index])!=(p%2==0))continue;
                            pass.candidates.push_back({index,nullptr,drawOwners[index]});
                        }
                    };
                    for(unsigned word=0;word<pass.visible.size();++word){
                        auto bits=pass.visible[word];
                        while(bits){
                            const unsigned slot=word*32+__builtin_ctz(bits);bits&=bits-1;
                            const auto& entry=pass.ordered[slot];appendMoving(entry.index);
                            pass.candidates.push_back({entry.index,cached(pass,entry.cache),drawOwners[entry.index],
                                                       worldGeometry?entry.cache:~0u});
                        }
                    }
                    appendMoving(~0u);
                    // Mutable controllers can change sort keys. Preserve the old
                    // merge/filter sequence if they break authored monotonicity.
                    pass.orderedKeys=(!grouped||p>=2)&&std::is_sorted(pass.candidates.begin(),pass.candidates.end(),[&](const auto& a,const auto& b){
                        const auto& v=room.draws[a.index].values;const auto& w=room.draws[b.index].values;
                        if(v[11]!=w[11])return v[11]<w[11];
                        if(v[12]!=w[12])return v[12]<w[12];
                        return v[6]>w[6];
                    });
                );
            }else for(const auto index:movingVisible)pass.candidates.push_back({index,nullptr});
        }
        HKPSP_PHASE(OwnerTable,
            if(cpu::roomCandidates){
                if(alphaInputsDue())updateAlphaInputs(game);
                for(const auto& pass:passes)for(const auto& ref:pass.candidates){
                    auto& value=denseAlpha[ref.owner];
                    if(value>=0)continue;
                    value=game.visualAlpha(owners[ref.owner]);
                    denseTint[ref.owner]=game.visualTint(owners[ref.owner]);
                    // Pair evaluation counts with their results; cached draws do no owner check.
                    HKPSP_PROFILE(++perf::current[perf::OwnerChecks];if(value<=0)++perf::current[perf::OwnerRejects];)
                }
            }else{
                for(auto& entry:ownerAlpha)entry.second=-1.f;
                for(const auto& pass:passes)for(const auto& ref:pass.candidates){
                    const auto owner=room.draws[ref.index].owner;
                    auto& value=ownerAlpha.at(owner);
                    if(value>=0)continue;
                    value=game.visualAlpha(owner);
                    HKPSP_PROFILE(++perf::current[perf::OwnerChecks];)
                }
            }
            game.clearVisualAlphaCache();
        );
    }
    void append(DrawList& list,const hk3ds::RoomVisualBank& room,hk3ds::Vec2 camera,float seconds,unsigned p,
                float (*alpha)(unsigned,void*),void* context,const hk3ds::RoomSortBoundary* split=nullptr,bool afterSplit=false){
        (void)alpha;(void)context; // The direct callback is retained by the host oracle.
        auto& candidates=passes[p].candidates;hk3ds::RoomDrawRange particleCut{0,0};
        RoomSelection selection{0,candidates.size(),&denseAlpha,false,&denseTint};
        if(cpu::roomCandidates&&split&&passes[p].orderedKeys){
            HKPSP_PHASE(Index,
                const auto cut=std::size_t(std::partition_point(candidates.begin(),candidates.end(),[&](const auto& ref){
                    return hk3ds::roomDrawBefore(room.draws[ref.index],split->layer,split->order,split->depth);
                })-candidates.begin());
                if(afterSplit)selection.first=cut;else selection.last=cut;
                selection.splitSelected=true;
            );
        }
        HKPSP_PROFILE(perf::current[perf::RoomCandidates]+=selection.last-selection.first;)
        if(!cpu::roomCandidates)HKPSP_PHASE(Sort,
            std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.index<b.index;});
        );
#ifndef __PSP__
        // This guard runs in the actual host replay, with the same mutable room,
        // visibility callback and prefix (including the hero). It compares every
        // bit of every quad, so ordering and float reassociation cannot slip by.
        DrawList expected;expandRoomGe(list,expected);
        static const RoomIndex* tintIndex=nullptr;tintIndex=this;
        appendRoom(expected,room,camera,seconds,p%2==0,p<2,alpha,context,split,afterSplit,particles,0,nullptr,nullptr,
                   nullptr,nullptr,[](unsigned owner,void*){return tintIndex->tintOf(owner);});
#endif
        if(worldGeometry){
            geScene.scratch.cpu.roomLitOwners=list.roomLitOwners;
            geScene.scratch.cpu.roomAmbient=list.roomAmbient;
            appendRoomGe(geScene.scratch,passes[p].ge,room,camera,seconds,candidates,selection,
                         split,afterSplit,particles,0,list.nextOrder(),roomTiles);
            geScene.append(list,passes[p].ge);
#ifndef __PSP__
            DrawList actual;expandRoomGe(list,actual);
            if(!actual.quads.same(expected.quads)){
                // Name the first difference; HKPSP_QUAD_CHECK=warn goes on (fight captures).
                std::size_t i=0;const auto n=std::min(actual.quads.size(),expected.quads.size());
                while(i<n&&!std::memcmp(&actual.quads[i],&expected.quads[i],sizeof(Quad)))++i;
                std::cerr<<"quad mismatch: drawn "<<actual.quads.size()<<" full scan "<<expected.quads.size()<<" first "<<i<<"\n";
                const auto show=[&](const char* name,const DrawList& from){
                    if(i>=from.quads.size())return;
                    const auto& q=from.quads[i];
                    std::cerr<<"  "<<name<<" page "<<q.page<<" clut "<<q.clut<<" order "<<q.order<<" material "<<int(q.material)<<" blend "<<int(q.blend)
                        <<" flash "<<q.whiteFlash<<" rgba "<<q.rgba[0]<<','<<q.rgba[1]<<','<<q.rgba[2]<<','<<q.rgba[3]<<" uv "<<q.u0<<','<<q.v0<<','<<q.u1<<','<<q.v1
                        <<" at "<<q.positions[0].x<<','<<q.positions[0].y<<' '<<q.positions[2].x<<','<<q.positions[2].y<<" w "<<q.inverseDepth[0]<<"\n";};
                show("drawn",actual);show("full ",expected);
                static const char* mode=std::getenv("HKPSP_QUAD_CHECK");
                if(!mode||std::strcmp(mode,"warn"))
                    throw std::runtime_error("Production mixed/full-scan quad mismatch at frame "+
                        std::to_string(list.info.frame)+" pass "+std::to_string(p));
            }
#endif
            return;
        }
        appendRoom(list,room,camera,seconds,p%2==0,p<2,[](unsigned owner,void* table){
            const float value=static_cast<const std::unordered_map<unsigned,float>*>(table)->at(owner);
            HKPSP_PROFILE(if(value<=0)++perf::current[perf::OwnerRejects];)
            return value;
        },&ownerAlpha,split,afterSplit,particles,0,&candidates,cpu::roomCandidates?&selection:nullptr,
            particleRange(list.info,p,split,afterSplit,particleCut)?&particleCut:nullptr,keepList(list.info,room,p<2));
#ifndef __PSP__
        static_assert(sizeof(Quad)==sizeof(unsigned)*5+sizeof(float)*21,"Quad equality requires no padding");
        if(!list.quads.same(expected.quads))
            throw std::runtime_error("Indexed/full-scan quad mismatch at frame "+std::to_string(list.info.frame)+" pass "+std::to_string(p));
#endif
    }
private:
    std::vector<unsigned> movingVisible;
#ifndef __PSP__
    std::vector<hk3ds::RoomDraw> loadedDraws;
    std::vector<unsigned char> staticState;  // 0 dynamic or reported, 1 static, 2 animated within its envelope
#endif
    struct MovingBounds {hk3ds::RoomDraw draw;hk3ds::RoomCameraBounds bounds;bool valid=false;};
    std::vector<MovingBounds> movingBounds;
};
}
// Test-only autofight (host --autofight, with --start-pose so the hero is invulnerable): steer at the
// nearest live authored enemy and slash every 12 control steps. A far target pulls the hero beside it
// once a second, as the start pose places the hero. Ordinary play and the PSP never enable it.
#ifndef __PSP__
// HKPSP_AUDIO_LOG=<file>: which objects' AudioSources start and stop (host runs without an audio device).
struct AudioLog final:hk3ds::FsmAudio {
    FILE* file=nullptr;std::map<std::uint32_t,bool> on;
    bool play(hk3ds::FsmAudioClip clip,std::uint32_t owner,float volume,float,bool loop,bool oneShot,float x,float y,bool,
              const hk3ds::AudioRolloff*) override {
        if(!oneShot)on[owner]=loop;
        std::fprintf(file,"play\t%u\t%s:%u\tvolume %.2f\tloop %d\tshot %d\t%.1f %.1f\n",owner,clip.asset?clip.asset:"",clip.pathId,volume,int(loop),int(oneShot),x,y);
        std::fflush(file);return true;
    }
    void stop(std::uint32_t owner) override {if(on.erase(owner)){std::fprintf(file,"stop\t%u\n",owner);std::fflush(file);}}
    bool playing(std::uint32_t owner) override {const auto it=on.find(owner);return it!=on.end()&&it->second;}
};
static AudioLog audioLog;
static void traceFsmStates(hk3ds::TutorialSession& game,unsigned step){
    // HKPSP_CORPSE_LOG=<file>: every active corpse twice a second, to find one that hangs in the air or turns.
    static std::FILE* corpseLog=[]{const char* path=std::getenv("HKPSP_CORPSE_LOG");return path?std::fopen(path,"w"):nullptr;}();
    if(corpseLog&&step%30==0){
        for(const auto& o:game.roomFsms.objects())if(std::strstr(o.name,"orpse")&&!o.destroyed&&game.roomFsms.surveyActive(o.owner)){
            hk3ds::RoomFsms::RigidbodyData body{};const bool has=game.roomFsms.rigidbodyData(o.owner,body);
            const char* state=nullptr;game.roomFsms.eachFsmState([&](std::uint32_t id,const char*,const char* st){if(id==o.owner&&!state)state=st;});
            std::fprintf(corpseLog,"%u\t%u\t%s\t%.3f\t%.3f\t%.2f\t%.2f\t%.2f\t%.2f\t%d\t%s\t%d\n",step,o.owner,o.name,o.x,o.y,o.vx,o.vy,o.scaleX,o.gravity,has?int(body.bodyType):-1,state?state:"",int(o.visible));
        }
        std::fflush(corpseLog);
    }
    // A looping source must fall silent with its object: reported once a second with the log.
    if(audioLog.file&&step%60==59)for(const auto& [owner,loop]:audioLog.on)
        if(const auto* o=game.roomFsms.object(owner);loop&&o&&!game.roomFsms.surveyActive(owner)){std::fprintf(audioLog.file,"inactive\t%u\t%s\t%u\n",owner,o->name,step);std::fflush(audioLog.file);}
    // HKPSP_FSM_TRACE=<file>: every FSM state change, in the original trace's columns (frame, kind, object, fsm,
    // value) with the object's own name, for tools/psp/fsm_trace_diff.py against the original's trace.
    static std::FILE* fsmTrace=nullptr;static bool fsmTraceOpened=false;
    static std::map<std::pair<std::uint32_t,std::string>,std::string> fsmTraceLast;
    if(!fsmTraceOpened){fsmTraceOpened=true;if(const char* path=std::getenv("HKPSP_FSM_TRACE"))fsmTrace=std::fopen(path,"w");}
    if(fsmTrace){
        if(step==0)fsmTraceLast.clear();
        game.roomFsms.eachFsmState([&](std::uint32_t owner,const char* fsm,const char* state){
            auto& last=fsmTraceLast[{owner,fsm?fsm:""}];
            if(state&&last!=state){
                last=state;const auto* object=game.roomFsms.object(owner);
                std::fprintf(fsmTrace,"%u\tstate\t%u:%s\t%s\t%s\n",step,owner,object?object->name:"?",fsm?fsm:"",state);
            }
        });
        // The hero's switches, whenever one changes: gravity left off in play is a floating hero.
        {const auto& h=game.simulation.hero;char now[96];
         std::snprintf(now,sizeof now,"gravity=%d control=%d input=%d dash=%d cast=%d focus=%d actor=%d thorns=%d spirit=%d",int(h.gravityEnabled),int(h.controlEnabled),
             int(h.inputEnabled),int(h.dashing),int(h.castTime>0),int(h.focus),int(h.actor),int(h.thornsCounterTime>=0),int(h.abilities.spiritLevel()));
         auto& last=fsmTraceLast[{0xffffffffu,"Hero"}];
         if(last!=now){last=now;std::fprintf(fsmTrace,"%u\tstate\tK0:Hero\tHero\t%s\n",step,now);}}
        // The Knight's own FSMs (Spell Control ...), with owners marked K.
        game.knightFsms.eachFsmState([&](std::uint32_t owner,const char* fsm,const char* state){
            auto& last=fsmTraceLast[{owner|0x80000000u,fsm?fsm:""}];
            if(state&&last!=state){last=state;const auto* object=game.knightFsms.object(owner);
                std::fprintf(fsmTrace,"%u\tstate\tK%u:%s\t%s\t%s\n",step,owner,object?object->name:"?",fsm?fsm:"",state);}
        });
        if(step%60==0)std::fflush(fsmTrace);
    }
    // HKPSP_FACING=<file>: which way every enemy moves and how its picture is mirrored, one row per control step and enemy
    // that moved (step, scene, owner, bank, clip, x, dx, scale x). An enemy that runs backwards has the other sign than
    // the same clip elsewhere or than the original art's side (tools read the file).
    static std::FILE* const facing=[]{const char* path=std::getenv("HKPSP_FACING");return path?std::fopen(path,"a"):nullptr;}();
    if(facing){
        static hk3ds::SceneEnemyRenderState shown;static std::map<unsigned,float> before;
        if(step==0)before.clear();
        game.sceneEnemies.capture(shown,game.presentationTime());
        const auto row=[&](unsigned owner,unsigned bank,const char* clip,float x,float scale){
            const auto last=before.find(owner);const float dx=last==before.end()?0.f:x-last->second;before[owner]=x;
            const auto* object=game.roomFsms.object(owner);
            if(owner&&std::fabs(dx)>.004f&&std::fabs(dx)<1.f)std::fprintf(facing,"%u\t%s\t%u\t%s\t%u\t%s\t%.3f\t%.4f\t%.2f\n",
                step,game.sceneName(),owner,object?object->name:"?",bank,clip?clip:"",x,dx,scale);
        };
        for(unsigned i=0;i<shown.count;++i){const auto& a=shown.actors[i];row(a.owner,a.bank,a.animation.clip?a.animation.clip->name:nullptr,a.position.x,a.scaleX);}
        for(unsigned i=0;i<shown.c.actors.size();++i){const auto& a=shown.c.actors[i];
            if(a.visible)row(shown.cOwners[i],100,a.animation.clip?a.animation.clip->name:nullptr,a.position.x,a.scaleX);}
        for(unsigned i=0;i<game.greenpath.actors.size();++i){const auto& a=game.greenpath.actors[i];
            if(a.visible())row(game.greenpath.owner(i),200+unsigned(a.kind),a.animation.clip?a.animation.clip->name:nullptr,a.position.x,hk3ds::greenpathArtScale(a.kind,a.facing));}
        if(step%60==0)std::fflush(facing);
    }
}
static void autofightInput(hk3ds::TutorialSession& game,unsigned step,hk3ds::InputLatch& latch,bool dream=false){
    auto& hero=game.simulation.hero;
    // HKPSP_AUTOFIGHT_NAIL=<damage>: the nail of a later save (Pure Nail 21) for late bosses whose fight with the
    // starting nail (5) does not end within a check run (the Radiance: 600 hits). Check runs only.
    static const int nailOverride=[]{const char* v=std::getenv("HKPSP_AUTOFIGHT_NAIL");return v?std::atoi(v):0;}();
    if(nailOverride>0)hero.nailDamage=nailOverride;
    traceFsmStates(game,step);
    // HKPSP_AUTOFIGHT_START=x,y: stand there for the first 180 steps, where a player enters the fight. A bot that
    // hits the boss before its battle trigger starts leaves the battle scene (and its gates) behind.
    static const hk3ds::Vec2 startAt=[]{hk3ds::Vec2 p{};const char* v=std::getenv("HKPSP_AUTOFIGHT_START");
        if(!v||std::sscanf(v,"%f,%f",&p.x,&p.y)!=2)p={};
        return p;}();
    if(step<180&&startAt.x!=0){
        if(step==0){hero.position=startAt;hero.velocity={};}
        latch.sample(0,0,0);return;
    }
    // HKPSP_AUTOFIGHT_TALK=1: walk to anyone whose own npc_control waits for the Knight, press up, then page the text
    // with jump. For fights that end with a conversation (Hornet Sentinel opens the gates only after it).
    static const bool talk=std::getenv("HKPSP_AUTOFIGHT_TALK")!=nullptr;
    static bool itemTaken=false;if(step==0)itemTaken=false;  // a new item may open triggers that refused the hero before
    if(talk){
        // A script that opens the box itself (Grimm's battle lines) has no npc_control: any open box is paged.
        if(game.worldQuestDialogue.visible()&&!game.worldQuestDialogue.choiceVisible){latch.sample(0,0,step%60<2?hk3ds::Jump:0);return;}
        int talking=0;float npcX=0;
        game.roomFsms.eachFsmState([&](std::uint32_t owner,const char* fsm,const char* state){
            if(!fsm||!state||std::strcmp(fsm,"npc_control"))return;
            const auto* npc=game.roomFsms.object(owner);
            if(!std::strcmp(state,"Convo Start"))talking=2;
            else if(npc&&!talking&&(!std::strcmp(state,"Idle")||!std::strncmp(state,"In Range",8))){float y=0;talking=1;game.roomFsms.objectNamed(npc->name,owner,npcX,y);}
        });
        static const bool debugTalk=std::getenv("HKPSP_AUTOFIGHT_DEBUG")!=nullptr;
        // While the game has a body the nail can hurt, the fight comes first: a bystander whose npc_control also waits
        // (Brumm in Grimm's tent, a warrior's own ghost) kept the hero away from the boss for the whole run.
        if(talking==1)game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t id,bool active,const hk3ds::CombatObject& object,
                                                               const hk3ds::Vec2* position,const hk3ds::Vec2*){
            if(active&&position&&object.canReceiveNailHit()&&!object.health.dead&&object.health.hp>0&&
               !(object.health.blocksDirection(hk3ds::Strike::Right)&&object.health.blocksDirection(hk3ds::Strike::Left))&&
               (!game.roomFsms.object(id)||game.roomFsms.surveyActive(id)))talking=0;
        });
        if(talking==1){
            if(debugTalk&&step%120==0)std::cout<<"autofight: talk npc x "<<npcX<<" hero "<<hero.position.x<<","<<hero.position.y<<"\n";
            const float away=npcX-hero.position.x;
            if(std::fabs(away)>.3f)latch.sample(away>0?1.f:-1.f,0,0);
            else latch.sample(0,step%30<4?1.f:0.f,0);
            return;
        }
        if(talking==2){latch.sample(0,0,step%60<2?hk3ds::Jump:0);return;}
        // A shown item (Shiny Control) that waits for the Knight: placed over it once, then up on the ground. The room
        // may open only after it is taken (Hornet's cloak).
        static unsigned itemPlaced=~0u;if(step==0)itemPlaced=~0u;
        bool fighting=false;
        game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t id,bool active,const hk3ds::CombatObject& object,
                                                 const hk3ds::Vec2* position,const hk3ds::Vec2*){
            if(active&&position&&object.canReceiveNailHit()&&!object.health.dead&&object.health.hp>0&&
               (!game.roomFsms.object(id)||game.roomFsms.surveyActive(id)))fighting=true;});
        if(!fighting)for(const auto& object:game.roomFsms.objects()){
            if(!object.owner||!game.roomFsms.surveyActive(object.owner))continue;
            const char* st=game.roomFsms.state(object.owner,"Shiny Control");
            if(!st||(std::strcmp(st,"Idle")&&std::strcmp(st,"In Range")))continue;
            if(itemPlaced==~0u||step<itemPlaced||step-itemPlaced>600){itemPlaced=step;hero.position={object.x,object.y+1.5f};hero.velocity={};game.roomFsms.heroTeleported();itemTaken=true;
                std::cout<<"autofight: to item "<<object.owner<<" at "<<object.x<<","<<object.y<<" step "<<step<<"\n";}
            latch.sample(0,hero.contacts.ground&&step%30<4?1.f:0.f,0);return;
        }
    }
    // HKPSP_AUTOFIGHT_DELAY=<ticks>: keep the host bot idle through a scripted intro before it can
    // damage a target. This is a check-only control; ordinary play and the PSP never enable it.
    // HKPSP_AUTOFIGHT_ONLY=<owner>: fight that owner alone, so other enemies do not draw the bot out of the arena.
    static const std::uint32_t onlyOwner=[]{const char* v=std::getenv("HKPSP_AUTOFIGHT_ONLY");return v?std::uint32_t(std::strtoul(v,nullptr,10)):0u;}();
    static const unsigned startDelay=[]{const char* v=std::getenv("HKPSP_AUTOFIGHT_DELAY");
        return v?unsigned(std::strtoul(v,nullptr,10)):0u;}();
    if(step<startDelay){latch.sample(0,0,0);return;}
    // Targets come only from the game's own hit flags (collider on, not invincible, alive): no per-boss rules.
    // A target whose hp has not changed for 300 steps (5 s) is skipped: unreachable or not hittable.
    static std::map<std::uint32_t,std::pair<int,unsigned>> seen;static std::set<std::uint32_t> skipped;
    static bool dreamNailed=false;
    // A skip expires after 900 steps: a boss with phased invincibility (Grimm's balloon) is hittable again later.
    static std::map<std::uint32_t,unsigned> skippedAt;
    // The owner being worked on; its 300-step budget restarts whenever it drops out of the candidates.
    static std::uint32_t current=0;
    if(step==0){seen.clear();skipped.clear();skippedAt.clear();dreamNailed=false;current=0;}
    for(auto it=skippedAt.begin();it!=skippedAt.end();)
        if(step-it->second>900){skipped.erase(it->first);it=skippedAt.erase(it);}else ++it;
    // The first step can come before the room takes input (the swing was lost and Gorb never woke), so the swing
    // repeats once a second until an FSM accepts it, ten times at most.
    static unsigned dreamLanded=0;
    if(step==0)dreamLanded=game.roomFsms.dreamNailLanded;
    if(dream&&!dreamNailed&&(game.roomFsms.dreamNailLanded!=dreamLanded||step>=600))dreamNailed=true;
    if(dream&&!dreamNailed&&step%60==0){
        float x=0,y=0;
        bool reachable=game.roomFsms.dreamNailTarget(x,y);
#ifndef __PSP__
        // A listener over a pit (Dream_03_Infected_Knight) is no place to stand: the hero fell out of the dream.
        if(const auto* bank=game.terrainBank();reachable&&bank){
            float d=0;reachable=hk3ds::rayTerrain({x,y},{0.f,-1.f},40.f,bank->world(),d);
            if(!reachable)dreamNailed=true;
        }
#endif
        if(reachable){
            game.simulation.hero.position={x,y-.5f};
            game.simulation.hero.velocity={};
            latch.sample(0,0,hk3ds::Dream);
            return;
        }
    }
#ifndef __PSP__
    // A boss challenge prompt still waiting for the player (FSM "Challenge Start" in Idle 2 / In Range) comes before
    // any target: the fight starts only when it is accepted (Radiance's Boss Control waits in Setup for its CHALLENGE).
    for(const auto& object:game.roomFsms.objects()){
        if(!object.owner||!game.roomFsms.surveyActive(object.owner))continue;
        const char* st=game.roomFsms.state(object.owner,"Challenge Start");
        if(!st||(std::strcmp(st,"Idle 2")&&std::strcmp(st,"In Range")))continue;
        // Placed once over the prompt, the hero lands on the floor below it; HeroController.CanTalk needs it grounded.
        static unsigned promptPlaced=~0u;
        if(promptPlaced==~0u||step<promptPlaced||step-promptPlaced>600){promptPlaced=step;hero.position={object.x,object.y+.5f};hero.velocity={};}
        // Up is a fresh press (ListenForUp wasPressed) every other step while the prompt is in range and grounded.
        latch.sample(0,!std::strcmp(st,"In Range")&&hero.contacts.ground&&step%4<2?1.f:0.f,0);return;
    }
    // The Mantis Lords' own challenge prompt: stand in its box and press up once grounded.
    if(const hk3ds::Vec2 seat{30.3f,7.4f};game.sceneEnemies.mantis.challengeAvailable({seat.x,6.6f})){
        if(std::fabs(hero.position.x-seat.x)>2){hero.position=seat;hero.velocity={};}
        latch.sample(0,hero.contacts.ground&&step%20<4?1.f:0.f,0);return;
    }
#endif
    // The last step any target lost hp: targets that are only unreachable must not keep an arena waiting for the hero.
    static unsigned lastHit=0;if(step==0)lastHit=0;
    float best=1e30f;hk3ds::Vec2 target{};std::uint32_t owner=0;bool found=false;
    game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t id,bool active,const hk3ds::CombatObject& object,
                                             const hk3ds::Vec2* position,const hk3ds::Vec2*){
        if(onlyOwner&&id!=onlyOwner)return;
#ifndef __PSP__
        // An invincible body whose FSM takes a nail hit right now is a target too (False Knight's armour while Opened).
        // invincibleFromDirection leaves the other sides open (Crystal Crawler's back): blocked only if both sides are.
        const bool invincible=object.health.blocksDirection(hk3ds::Strike::Right)&&
            object.health.blocksDirection(hk3ds::Strike::Left)&&!game.roomFsms.waitsForHit(id)&&!game.roomFsms.waitsForBlockedHit(id);
        // At hp <= 0 a body the HealthManager left alive (special death: the FSM counts more hits) stays a target
        // while its FSM waits for a hit; one that is dead or waits for nothing is done.
        const bool spent=object.health.hp<=0&&(object.health.dead||!game.roomFsms.waitsForHit(id,true));
#else
        const bool invincible=object.health.invincible;
        const bool spent=object.health.hp<=0;
#endif
#ifndef __PSP__
        // HKPSP_AUTOFIGHT_DEBUG=1: why each owner is or is not a target, every 300 steps.
        static const bool debug=std::getenv("HKPSP_AUTOFIGHT_DEBUG")!=nullptr;
        if(debug&&step%300==5)std::cout<<"autofight-debug "<<step<<" owner "<<id<<" active "<<active<<" collider "
            <<object.colliderEnabled<<" dead "<<object.health.dead<<" hp "<<object.health.hp<<" invincible "
            <<object.health.invincible<<'/'<<object.health.invincibleFromDirection<<" skipped "<<skipped.count(id)
            <<" survey "<<game.roomFsms.surveyActive(id)<<" at "<<(position?position->x:0.f)<<','<<(position?position->y:0.f)
            <<" hero "<<hero.position.x<<','<<hero.position.y<<" control "<<hero.controlEnabled<<" input "<<hero.inputEnabled
            <<" current "<<current<<"\n";
#endif
        if(!active||
           !object.canReceiveNailHit()||invincible||spent||!position||skipped.count(id))return;
#ifndef __PSP__
        // A body whose room GameObject is inactive (a pooled wave enemy parked inside the floor until its cage
        // spawns it, Room_Colosseum_Gold) is not in the scene: the game cannot hit it, so it is no target.
        if(game.roomFsms.object(id)&&!game.roomFsms.surveyActive(id))return;
#endif
        const float dx=position->x-hero.position.x,dy=position->y-hero.position.y,d=dx*dx+dy*dy;
        if(d<best){best=d;target=*position;owner=id;found=true;}
        auto& [hp,since]=seen[id];
        if(hp!=int(object.health.hp)||!since){if(since)lastHit=step;hp=int(object.health.hp);since=step;}
    });
    // Room-FSM-only health owners (child parts such as a boss head): same rule, the game's own flags decide.
    for(const auto& object:game.roomFsms.objects()){
        if(!object.owner||object.hp<=0||object.dead||object.destroyed||object.invincible||!object.colliderOn||
           skipped.count(object.owner)||game.sceneEnemies.combatObject(object.owner)||
           !game.roomFsms.surveyActive(object.owner))continue;
        // Only parts of a live scene enemy (a boss head); free room objects (pooled spawns parked off-room) are not.
        bool part=false;
        for(std::uint32_t up=object.parent;up&&!part;){
            const auto* combat=game.sceneEnemies.combatObject(up);
            part=combat&&!combat->health.dead;
            const auto* parent=game.roomFsms.object(up);up=parent?parent->parent:0;
        }
        if(!part)continue;
        const auto b=hk3ds::RoomFsms::colliderBounds(object);
        const hk3ds::Vec2 aim=b.right>b.left&&b.top>b.bottom?hk3ds::Vec2{(b.left+b.right)*.5f,(b.bottom+b.top)*.5f}
                                                             :hk3ds::Vec2{object.x,object.y};
        const float dx=aim.x-hero.position.x,dy=aim.y-hero.position.y,d=dx*dx+dy*dy;
        if(d<best){best=d;target=aim;owner=object.owner;found=true;}
        auto& [hp,since]=seen[object.owner];
        if(hp!=object.hp||!since){if(since)lastHit=step;hp=object.hp;since=step;}
    }
    // No live target: keep tapping attack so open dialogue (Jump or Attack advance it) and arena intros move on.
    // Nothing to hit but an active boss challenge prompt (FSM "Challenge Start", as at the Mantis Lords): stand at it
    // and press Up, as a player accepts the fight. Generic: any room with that authored prompt.
    if(!found){
        for(const auto& object:game.roomFsms.objects()){
            // Only a prompt still waiting for the player: one parked in "Send Challenge" after the fight started
            // (Dream_Final_Boss) kept the hero at the prompt, away from Radiance's Phase2 Detector climb trigger.
            const char* ps=object.owner?game.roomFsms.state(object.owner,"Challenge Start"):nullptr;
            if(!ps||(std::strcmp(ps,"Idle 2")&&std::strcmp(ps,"In Range"))||!game.roomFsms.surveyActive(object.owner))continue;
            if(step%60==0){hero.position={object.x,object.y+.5f};hero.velocity={};}
            latch.sample(0,step%60>=30&&step%60<34?1.f:0.f,0);return;
        }
    }
#ifndef __PSP__
    // Nothing to hit and no prompt: walk into an authored hero trigger an FSM is waiting on (arena start regions),
    // each once for 120 steps per room. Generic: no per-boss rule. Also when targets exist but none was hit for 900 steps
    // (Crossroads_04: parked Gruzzers below the floor, the sleeping boss is invincible).
    // One trigger at a time, then 400 steps at the targets it may have woken.
    static unsigned resumeAt=0;if(step==0)resumeAt=0;
    const bool stalled=step-lastHit>900&&step>=resumeAt;
    bool triggersDone=false;
    if(!found||stalled){
        static std::set<std::uint32_t> tried;static std::uint32_t triggerOwner=0,triggerSince=0;static const void* triggerRoom=nullptr;
        if(step==0||triggerRoom!=game.sceneName()){tried.clear();triggerOwner=0;triggerRoom=game.sceneName();}
        if(itemTaken){itemTaken=false;tried.clear();triggerOwner=0;}
        bool longPause=false;
        if(triggerOwner&&step-triggerSince>120){tried.insert(triggerOwner);triggerOwner=0;if(found){resumeAt=step+400;longPause=true;}}
        bool walking=false;
        // Only after nothing was hittable for 900 steps in a row: a boss between phases (False Knight's stun) is not
        // hittable for a short while, but the fight is on; an arena that waits for the hero stays empty.
        static unsigned idleSince=0;static unsigned lastFound=0;
        if(step==0||lastFound+1<step)idleSince=step;
        lastFound=step;
        const bool longIdle=stalled||step-idleSince>900;
        // Triggers that belong to an enemy (Soul Master's Start Range) come before the room's own: a scripted one
        // (Ruins1_24 Quake Fake) takes the hero's control when it runs out of order.
        bool enemyTrigger=false;
        const auto ofEnemy=[&](std::uint32_t o){
            for(unsigned depth=0;o&&depth<8;++depth){
                const auto* object=game.roomFsms.object(o);if(!object)return false;
                if(object->hasHealth())return true;
                o=object->parent;}
            return false;};
        if(longIdle&&!longPause&&!triggerOwner)game.roomFsms.eachHeroTrigger([&](std::uint32_t o,float,float){
            if(!tried.count(o)&&ofEnemy(o))enemyTrigger=true;});
        if(longIdle&&!longPause)game.roomFsms.eachHeroTrigger([&](std::uint32_t o,float x,float y){
            if(walking||tried.count(o)||(triggerOwner&&o!=triggerOwner))return;
            if(!triggerOwner&&enemyTrigger&&!ofEnemy(o))return;
            // A pooled object only around the picture: a missed projectile keeps falling with its trigger on
            // (Room_Colosseum_Gold: a sickle at y -5930), and following it takes the hero out of the arena. The room's
            // own triggers count at any distance (Crossroads_22: the arena is a whole room away from the entrance).
            const auto pooled=[&](std::uint32_t owner){
                for(unsigned depth=0;owner&&depth<8;++depth){
                    const auto* object=game.roomFsms.object(owner);if(!object)return false;
                    if(object->flags&128)return true;
                    owner=object->parent;}
                return false;};
            if((std::fabs(x-hero.position.x)>80.f||std::fabs(y-hero.position.y)>60.f)&&pooled(o))return;
            // A trigger at a room gate (an enemy detector spanning the doorway) would walk the hero out of the room.
            if(const auto* rules=game.roomRules())for(const auto& gate:rules->gates)
                if(x>gate.trigger.left-2.f&&x<gate.trigger.right+2.f&&y>gate.trigger.bottom-2.f&&y<gate.trigger.top+2.f){tried.insert(o);return;}
            if(!triggerOwner){triggerOwner=o;triggerSince=step;
                const auto* t=game.roomFsms.object(o);
                std::cout<<"autofight: walking into trigger "<<o<<' '<<(t?t->name:"?")<<" at "<<x<<','<<y<<" step "<<step<<"\n";}
            if(step%60==0){hero.position={x,y};hero.velocity={};game.roomFsms.heroTeleported();}
            walking=true;
        });
        if(walking){current=0;latch.sample(0,0,0);return;}
        triggersDone=longIdle&&!longPause;
    }
#endif
#ifndef __PSP__
    // Still nothing for 900 steps and no trigger left to walk into: strike the objects an FSM waits to be struck
    // (Trigger2dEvent "Nail Attack": the Hollow Knight's chains, levers), nearest first, 600 steps each at most.
    static unsigned strikeSince=0;static std::uint32_t strikeOwner=0;static std::set<std::uint32_t> struck;
    if(step==0){strikeSince=0;strikeOwner=0;struck.clear();}
    if(found&&strikeOwner){struck.insert(strikeOwner);strikeOwner=0;}
    // For 300 steps in a row: a trigger's FSM can start to wait again shortly after another one was visited.
    static unsigned doneSince=0;if(step==0||found||!triggersDone)doneSince=step;
    if(!found&&step-doneSince>300){
        std::uint32_t next=0;hk3ds::Vec2 at{};float nearest=1e30f;bool same=false;
        game.roomFsms.eachNailTrigger([&](std::uint32_t o,float x,float y){
            if(struck.count(o)||same)return;
            const float ex=x-hero.position.x,ey=y-hero.position.y,d=ex*ex+ey*ey;
            if(o==strikeOwner){same=true;next=o;at={x,y};}
            else if(d<nearest){nearest=d;next=o;at={x,y};}
        });
        if(strikeOwner&&step-strikeSince>600){struck.insert(strikeOwner);strikeOwner=0;latch.sample(0,0,0);return;}
        // Between two hits the FSM leaves its waiting state for a moment: hold the place for 60 steps.
        static unsigned lastWaiting=0;if(same)lastWaiting=step;
        if(strikeOwner&&!same&&step-lastWaiting<60){latch.sample(0,0,0);return;}
        if(next){
            if(next!=strikeOwner){
                strikeOwner=next;strikeSince=lastWaiting=step;
                const auto* t=game.roomFsms.object(next);
                std::cout<<"autofight: striking "<<next<<' '<<(t?t->name:"?")<<" at "<<at.x<<','<<at.y<<" step "<<step<<"\n";
            }
            current=0;
            const float side=at.x>hero.position.x?1.f:-1.f;
            if((step-strikeSince)%12==0){hero.position={at.x-side*1.2f,at.y};hero.velocity={};}
            latch.sample((step-strikeSince)%12<2?side*.4f:0.f,0,(step-strikeSince)%12>=4&&(step-strikeSince)%12<6?hk3ds::Attack:0);
            return;
        }
        strikeOwner=0;
    }
#endif
    if(!found){current=0;latch.sample(0,0,step%12<2?hk3ds::Attack:0);return;}
    // The 300-step budget starts when an owner becomes the target, not when it was first seen; time spent not
    // targetable (invincible, collider off) does not count.
    if(owner!=current||!hero.controlEnabled||!hero.inputEnabled){current=owner;seen[owner].second=step;}
    if(step-seen[owner].second>300){
        skipped.insert(owner);skippedAt[owner]=step;current=0;
        const auto* combat=game.sceneEnemies.combatObject(owner);
        std::cout<<"autofight: skipped owner "<<owner<<" at step "<<step<<" (hp unchanged 300 steps) hero "
                 <<hero.position.x<<','<<hero.position.y<<" target "<<target.x<<','<<target.y
                 <<" collider "<<(combat&&combat->colliderEnabled)
                 <<" grounded "<<hero.contacts.ground<<" control "<<hero.controlEnabled<<" input "<<hero.inputEnabled<<"\n";
        latch.sample(0,0,0);return;
    }
    float dx=target.x-hero.position.x;const float dy=target.y-hero.position.y;
#ifndef __PSP__
    // A hovering target with no floor under it (Vengefly King): the hero falls away within a few steps, so it is put
    // back next to the target every 12 steps instead of 60 while it is airborne below it and has not hit it for 120 steps.
    const bool reposition=step%60==0||(!hero.contacts.ground&&dy>3.f&&step-seen[owner].second>120&&step%12==0);
#else
    const bool reposition=step%60==0;
#endif
#ifndef __PSP__
    // Ground under a point within `depth` (terrain ray): the bot never puts or walks the hero over a pit (Gorb's and
    // Markoth's platform arenas: a hovering ghost over a gap sent the hero below the room's restart line).
    const auto* bank=game.terrainBank();
    const auto groundBelow=[&](float x,float y,float depth){
        if(!bank)return true;
        float d=0;return hk3ds::rayTerrain({x,y},{0.f,-1.f},depth,bank->world(),d);
    };
#else
    const auto groundBelow=[](float,float,float){return true;};
#endif
    if(reposition&&(std::fabs(dx)>6.f||std::fabs(dy)>3.f)){
        const float approachY=dy>1.f?target.y-1.f:dy<-1.5f?target.y+1.f:target.y+.5f;
        // Beside the target on the hero's side first, then the other side, then outwards, wherever ground is below.
        const float side=dx>=0?-1.5f:1.5f;bool placed=false;
        for(float off=0;off<=12.f&&!placed;off+=.5f)for(float sign:{1.f,-1.f}){
            const float x=target.x+side*sign+(off*sign*(side>0?1.f:-1.f));
            if(groundBelow(x,approachY,40.f)){hero.position={x,approachY};hero.velocity={};placed=true;break;}
        }
        if(!placed){
            skipped.insert(owner);skippedAt[owner]=step;current=0;
            latch.sample(0,0,0);return;
        }
        dx=target.x-hero.position.x;
    }
    const bool attack=step%12<2;
    float axis=std::fabs(dx)>1.4f?(dx>0?1.f:-1.f):0.f;
    // Grounded at a platform edge over a pit (nothing within 40 below a step ahead): stop rather than walk into it.
    if(axis!=0&&hero.contacts.ground&&!groundBelow(hero.position.x+axis*.8f,hero.position.y+.2f,40.f))axis=0;
    if(!attack&&axis==0&&hero.facingRight!=(dx>0))axis=dx>0?.4f:-.4f;
    // Targets above: jump and slash up; below: jump and slash down (pogo).
    const bool above=dy>.25f,below=dy<-1.5f;
    std::uint16_t held=attack?hk3ds::Attack:0;
    if((above||below)&&step%24<12)held|=hk3ds::Jump;
    latch.sample(attack?0.f:axis,above?1.f:below?-1.f:0.f,held|(below&&attack?hk3ds::Down:0));
}
#else
static void autofightInput(hk3ds::TutorialSession&,unsigned,hk3ds::InputLatch& latch,bool=false){latch.sample(0,0,0);}
#endif

#if (defined(HKPSP_PERF) && !defined(HKPSP_GPU_ATTRIB)) || defined(HKPSP_CPU_ATTRIB)
static GameRunResult runGameConfig(Platform& platform,unsigned frames,MenuRuntime* menus=nullptr) {
#else

static GameRunResult runGameSession(Platform& platform,unsigned frames,MenuRuntime* menus=nullptr) {
#endif
    HKPSP_PROFILE(perf::configStarted=perf::now();)
    GameRunResult result;
    loadGameText(platform);  // Checks the data format before any other data file.
    // main.cpp:1323-1345,1353-1381: resident hero/enemy, physics, rules and entities.
    RoomTiles roomTiles;
    auto room=readRoom(platform.path("static-room-visual.bin"),&roomTiles);
    std::vector<Texture> textures;
    AnimationPages animationPages;
    const auto loadPage=[&](const std::string& name,bool unpack=cpuTextureIndices){
        auto page=readTexture(platform.path(name),unpack);
        if(page.width!=512||page.height!=512)throw std::runtime_error("Atlas/page dimensions disagree: "+name);
        textures.push_back(std::move(page));
    };
    for(unsigned i=0;i<room.atlas.pageCount;++i)loadPage("static-room-page-"+std::to_string(i)+".hpt");
    auto heroAtlas=animationPages.load(platform,textures,"hero.bin","");
    auto& hero=heroAtlas.bank;const unsigned heroPage=heroAtlas.page;
    hk3ds::LightingConfig lighting;load(lighting,platform,"lighting.bin");
    RoomLighting roomLighting(lighting);
    const auto lights=readLightAtlas(platform.path("lighting-atlas.bin"));
    const unsigned lightPage=static_cast<unsigned>(textures.size());
    for(unsigned i=0;i<lights.atlas.pageCount;++i)loadPage("light-page-"+std::to_string(i)+".hpt",true);
    hk3ds::LanternGlowConfig lanternGlow;load(lanternGlow,platform,"lantern-glow.bin");
    // Soul-liquid alpha spans sample this atlas on the CPU every frame.
    auto hudAtlas=animationPages.load(platform,textures,"hud-visual.bin","hud",true,
                                    {"Soul Mask","Liquid Idle","Liquid Shrink"});
    const unsigned hudPage=hudAtlas.page;
    auto fonts=readFonts(platform.path("fonts.bin"));
    const unsigned fontPage=static_cast<unsigned>(textures.size());
    for(unsigned i=0;i<fonts.pageCount;++i){
        auto page=readTexture(platform.path("font-page-"+std::to_string(i)+".hpt"),true);
        if(page.width!=256||page.height!=256||page.bits!=4)throw std::runtime_error("PFT1 page contract failed");
        textures.push_back(std::move(page));
    }
    HudArt hudArt(std::move(hudAtlas.bank),std::move(fonts),hudPage,fontPage);
    auto inventoryAtlas=animationPages.load(platform,textures,"inventory.bin","inventory");
    InventoryArt inventoryArt(std::move(inventoryAtlas.bank),inventoryAtlas.page);
    const auto abilityAtlas=animationPages.load(platform,textures,"ability-panel.bin","ability");
    const auto& abilityArt=abilityAtlas.bank;const unsigned abilityPage=abilityAtlas.page;
    // Cast Vengeful Spirit clips (Ball, Ball End, Ball Lv2), resident once like the other banks.
    const auto spiritAtlas=animationPages.load(platform,textures,"spirit.bin","spirit");
    const auto& spiritArt=spiritAtlas.bank;const unsigned spiritPage=spiritAtlas.page;
    // The positive signed-CLUT path is valid only for this asset contract:
    // an opaque folded light with every used channel at or above neutral128.
    // Fail loudly if a regenerated/different room light needs signed subtraction.
    const auto& light=lights.atlas.sprites[0];const auto& lightTexture=textures.at(lightPage+light.page);
    for(unsigned y=light.y;y<light.y+light.height;++y)for(unsigned x=light.x;x<light.x+light.width;++x){
        const auto& p=lightTexture.paletteFor(light.clut)[lightTexture.indices[y*lightTexture.width+x]];
        if(p[3]!=255||p[0]<128||p[1]<128||p[2]<128)
            throw std::runtime_error("PSL1 HeroLight requires opaque positive folded operands");
    }
#ifdef __PSP__
    for(unsigned i=0;i<lights.atlas.pageCount;++i)
        std::vector<unsigned char>().swap(textures[lightPage+i].indices);
#endif
    auto actorArt=std::make_unique<ActorArt>();actorArt->load(platform,textures,animationPages);
    SceneEnemyArt sceneEnemyArt;
    EnemyParticleArt enemyParticleArt;
    ItemIconArt itemIconArt;
    GreenpathArt greenpathArt;
    BossArt bossArt;
    UumuuArt uumuuArt;
    MonomonArt monomonArt;
    const auto& crawler=actorArt->crawler.bank;const auto& buzzer=actorArt->buzzer.bank;const auto& shade=actorArt->shade.bank;
    hk3ds::CrawlerConfig crawlerConfig;hk3ds::ShadeConfig shadeConfig;
    hk3ds::NailBank nails;hk3ds::RoomConfig rules;hk3ds::RoomEntityBank entities;
    hk3ds::TerrainBank terrain;hk3ds::GreatDoorConfig door;hk3ds::GeoConfig geo;
    hk3ds::DecorBank decor;hk3ds::PlantBank plants;
    load(crawlerConfig,platform,"crawler.bin");load(shadeConfig,platform,"shade.bin");
    load(nails,platform,"nail.bin");load(rules,platform,"room-rules.bin");load(entities,platform,"room-entities.bin");
    load(terrain,platform,"tutorial-room.bin");load(door,platform,"great-door.bin");load(geo,platform,"geo.bin");
    load(decor,platform,"decor.bin");load(plants,platform,"plants.bin");
    // main.cpp:1400,1413-1421: seeded room binding, with PSP viewport aspect.
    crawlerConfig.bodyMaterial=terrain.actorMaterial;crawlerConfig.corpseMaterial=terrain.corpseMaterial;
    std::uint32_t seed=1;
    auto session=std::make_unique<hk3ds::TutorialSession>();auto& game=*session;
    // The Knight's own FSMs (tools/psp/export_knight_fsms_table.py): Baldur Shell and Thorns run from them.
    if(FILE* f=std::fopen(platform.path("knight-fsms.bin").c_str(),"rb")){
        std::vector<std::uint8_t> bytes;std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fseek(f,0,SEEK_SET);
        if(n>0){bytes.resize(std::size_t(n));if(std::fread(bytes.data(),1,bytes.size(),f)!=bytes.size())bytes.clear();}
        std::fclose(f);
        std::vector<std::uint8_t> objects;
        if(FILE* o=std::fopen(platform.path("knight-objects.bin").c_str(),"rb")){
            std::fseek(o,0,SEEK_END);const long m=std::ftell(o);std::fseek(o,0,SEEK_SET);
            if(m>0){objects.resize(std::size_t(m));if(std::fread(objects.data(),1,objects.size(),o)!=objects.size())objects.clear();}
            std::fclose(o);
        }
        if(bytes.empty()||!game.loadKnightFsms(std::move(bytes),std::move(objects)))std::fprintf(stderr,"%s%c","knight-fsms.bin: load failed",10);
    }
    // Room map zones (tools/psp/export_map_zones.py): PlayerData.shadeMapZone for Jiji.
    if(FILE* f=std::fopen(platform.path("map-zones.bin").c_str(),"rb")){
        std::vector<std::uint8_t> bytes;std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fseek(f,0,SEEK_SET);
        if(n>0){bytes.resize(std::size_t(n));if(std::fread(bytes.data(),1,bytes.size(),f)!=bytes.size())bytes.clear();}
        std::fclose(f);
        if(!game.loadMapZones(std::move(bytes)))std::fprintf(stderr,"%s%c","map-zones.bin: load failed",10);
    }
    // The global FSMs (tools/psp/export_global_fsms_table.py): GameCameras CameraParent / CameraShake.
    {
        const auto read=[&](const char* name){
            std::vector<std::uint8_t> b;
            if(FILE* f=std::fopen(platform.path(name).c_str(),"rb")){
                std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fseek(f,0,SEEK_SET);
                if(n>0){b.resize(std::size_t(n));if(std::fread(b.data(),1,b.size(),f)!=b.size())b.clear();}
                std::fclose(f);
            }
            return b;
        };
        auto bytes=read("global-fsms.bin");
        if(!bytes.empty()&&!game.loadGlobalFsms(std::move(bytes),read("global-objects.bin")))
            std::fprintf(stderr,"%s%c","global-fsms.bin: load failed",10);
    }
    actorArt->bindTerrain(platform,game,terrain);
    // ConditionalEvents opens these siblings itself; include them in the host
    // dependency trace so the same binding also succeeds in staged PSP data.
    platform.path("events-fx.bin");platform.path("events-fx-extra.bin");
    if(!game.conditionalEvents.bind(&actorArt->events.bank,platform.path("events-text.bin").c_str()))
        throw std::runtime_error("Conditional events binding failed");
    if(!game.bind(rules,terrain,hero,crawler,crawlerConfig,nails,entities,{&seed,randomUnit},
                  &door,&geo,&buzzer,&decor,float(screenWidth)/screenHeight,false,&plants,&shadeConfig,&shade))
        throw std::runtime_error("Tutorial_01 bind failed");
    // King's Pass enemy FSMs (tools/psp/export_kings_pass_enemy_fsms.py); absent files keep the native enemies.
    const auto readAll=[&](const char* name){std::vector<std::uint8_t> b;
        if(FILE* f=std::fopen(platform.path(name).c_str(),"rb")){std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fseek(f,0,SEEK_SET);
            if(n>0){b.resize(std::size_t(n));if(std::fread(b.data(),1,b.size(),f)!=b.size())b.clear();}std::fclose(f);}
        return b;};
    const auto kingsPassFsms=readAll("kings-pass-fsms.bin"),kingsPassObjects=readAll("kings-pass-objects.bin");
    if(!game.bindEnemyOnlyFsms(kingsPassFsms,kingsPassObjects))throw std::runtime_error("King's Pass enemy FSMs failed");
    game.bindLighting(&lighting);
    // main.cpp:1462-1467,1513-1517,1530: static package indices address the PSR1 bank.
    hk3ds::RoomDynamicsBank dynamics;hk3ds::GrassBank grass;
    load(plants,platform,"static-plants.bin");load(dynamics,platform,"static-room-dynamics.bin");
    load(grass,platform,"static-grass.bin");
    if(!game.roomDynamics.bind(dynamics,room))throw std::runtime_error("Static room-dynamics binding failed");
    if(!game.plants.bind(plants,room,{&seed,randomUnit}))throw std::runtime_error("Static plants binding failed");
    if(!game.grass.bind(grass,room))throw std::runtime_error("Static grass binding failed");
    actorArt->bindEffects(platform,game,hero,grass);
    // Keep the complete source particle pool. Only its duplicate presentation
    // vector grows with emitted records instead of reserving every pool slot.
    game.decorEffects.visuals.draws.shrink_to_fit();
    if(!game.roomAmbient.bind(room,platform.path("static-room-ambient.bin").c_str()))
        throw std::runtime_error("Static room-ambient binding failed");
    auto moteArt=animationPages.load(platform,textures,"motes.bin","mote");
    hk3ds::RoomVisualBank moteAtlas;moteAtlas.atlas=std::move(moteArt.bank);
    const unsigned motePage=moteArt.page;
    for(auto& sprite:moteAtlas.atlas.sprites)sprite.page+=motePage;
    unsigned particleSprite=static_cast<unsigned>(room.atlas.sprites.size());
    const unsigned decorSprites=unsigned(actorArt->decor.bank.sprites.size());
    for(auto sprite:actorArt->decor.bank.sprites){sprite.page+=actorArt->decor.page;room.atlas.sprites.push_back(sprite);}
    room.atlas.sprites.insert(room.atlas.sprites.end(),moteAtlas.atlas.sprites.begin(),moteAtlas.atlas.sprites.end());
    if(!game.ambientParticles.load(platform.path("ambient-particles.bin").c_str(),0)||
       !game.ambientParticles.bindVisuals(moteAtlas))throw std::runtime_error("Tutorial motes binding failed");
    game.ambientParticles.prewarm(game.flow.camera);
    hk3ds::RoomVisualBank particles;
    std::optional<RoomIndex> roomIndex(std::in_place,room,terrain,dynamics,plants,grass,game.roomAmbient,&particles,&roomTiles,nullptr,platform.roomGeEnabled());
    const unsigned menuPage=unsigned(textures.size());
    // Always resident: the selection wings of the Yes/No boxes live on this page in test mode too.
    textures.push_back(readTexture(platform.path("menu-fill.hpt")));
    MapAtlas mapAtlas(platform,textures);
    MapAtlas regionalMapAtlas(platform,textures,"map-regions.hpt");
    MapOverlay map;
    const unsigned retainedPages=unsigned(textures.size());
    unsigned lanternGlowPage=0;
    Texture glowTexture;
    const auto appendGlowPage=[&]{
        const auto path=platform.path("lantern-glow.hpt");
        if(!glowTexture.width){
            glowTexture=readTexture(path,cpuTextureIndices);
            if(glowTexture.width!=512||glowTexture.height!=256||glowTexture.bits!=8)
                throw std::runtime_error("Lantern glow page contract failed");
        }
        lanternGlowPage=unsigned(textures.size());
        textures.push_back(std::move(glowTexture));
    };
    appendGlowPage();
    AnimationAtlas regionTitleArt;
    hk3ds::SceneBank activeScene;
    hk3ds::TownLiftRoomAssets townLiftAssets;
    hk3ds::JijiDoorRoomData jijiDoorData;
    WorldActorArt worldActorArt;
    bool worldActorsAdmitted=false;
    CorniferArt corniferArt;
    WorldQuestArt worldQuestArt;
    WorldQuestArt tisoArt;
    RouteTollArt routeTollArt;
    SlyShopArt slyShopArt;
    hk3ds::WorldSwitchRoomAssets switchAssets;
    // The waterways bank keeps pointers to its data and PSP art (WaterwaysRoom::bindArt): both live here.
    hk3ds::WaterwaysRoomData waterwaysData;
    hk3ds::AnimationBank waterwaysArt;
    // Stag bank (rooms/<scene>/stag-visual.bin, PSP form of stag-anim.bin): bound to the resting state per scene.
    hk3ds::AnimationBank stagArt;
    const auto savePath=menus?menuSlotPath(platform.savePath(),menus->state.title.selectedSlot):platform.savePath();
    auto saveWriter=savePath.empty()?nullptr:std::make_unique<TutorialSaveWriter>(savePath);
    std::vector<hk3ds::RoomGate> roomSurvey;
    // Diagnostic survey walk per frame: "<scene> walk=<l|r><ticks> wait=<ticks>" (ordinary horizontal input),
    // or "<scene> at=<x> wait=<ticks>" / "<scene> at=<x>,<y> wait=<ticks>" (survey-only placement: hero x set, y kept
    // or set when given, velocity zeroed, then settle on the floor), or "<scene> pose=<x>,<y>"
    // (match a frozen source reference: exact camera, hidden hero, three-second trigger settle).
    struct SurveyWalk{int side=0;unsigned ticks=0,wait=0;bool place=false;float x=0;bool placeY=false;float y=0;bool pinned=false;bool stimulus=false;bool fight=false;bool dream=false;char act[24]{};char button=0;char sequence[96]{};};
    std::vector<SurveyWalk> surveyWalks;
#ifndef __PSP__
    const bool surveyMortal=std::getenv("HKPSP_MORTAL")!=nullptr;
#else
    constexpr bool surveyMortal=false;
#endif
    if(frames&&savePath.empty()&&!platform.audioOutput().empty()&&!platform.renderPose()){
#ifdef __PSP__
        const auto path=platform.sceneRoot()+"/room-survey.txt";
#else
        // Host batch runs share one data folder: HKPSP_ROOM_SURVEY names each run's own survey file.
        const char* surveyOverride=std::getenv("HKPSP_ROOM_SURVEY");
        const auto path=surveyOverride&&*surveyOverride?std::string(surveyOverride):platform.sceneRoot()+"/room-survey.txt";
#endif
        std::unique_ptr<FILE,decltype(&std::fclose)> input(std::fopen(path.c_str(),"rb"),&std::fclose);
        if(input){
            char line[256];
            while(std::fgets(line,sizeof line,input.get())){
                const auto length=std::strcspn(line,"\r\n");
                if(length>=sizeof line-1||line[length]=='\0'||roomSurvey.size()>=frames)
                    throw std::runtime_error("Invalid room survey length");
                line[length]='\0';
                SurveyWalk walk{};
                if(auto* space=std::strchr(line,' ')){
                    *space='\0';
                    char side=0,extra=0;unsigned ticks=0,wait=0;float x=0,y=0;
                    if(std::sscanf(space+1,"walk=%c%u wait=%u",&side,&ticks,&wait)==3&&(side=='l'||side=='r')&&ticks)
                        walk={side=='r'?1:-1,ticks,wait};
                    else if(std::sscanf(space+1,"at=%f,%f wait=%u",&x,&y,&wait)==3&&std::isfinite(x)&&std::isfinite(y))
                        walk={0,0,wait,true,x,true,y};
                    else if(std::sscanf(space+1,"at=%f wait=%u",&x,&wait)==2&&std::isfinite(x))
                        walk={0,0,wait,true,x};
                    else if(std::sscanf(space+1,"stimulus wait=%u",&wait)==1&&wait)
                        walk.stimulus=true,walk.wait=wait;
                    // "fight dream wait=N": press Dream Nail on the room's real Dream Attack listener, then autofight.
                    else if(std::sscanf(space+1,"fight dream wait=%u",&wait)==1&&wait)
                        walk.fight=true,walk.dream=true,walk.wait=wait;
#ifndef __PSP__
                    // "act=<name part>,<a|u|d|s> wait=N" (mechanics check, host only): stand next to the first active object
                    // whose name contains <name part> and press attack / up / dream nail / attack-up, then N idle steps.
                    else if(char act[24]{},sequence[96]{};std::sscanf(space+1,"act=%23[^,],%95s wait=%u",act,sequence,&wait)==3&&wait&&sequence[0]){
                        for(const char* p=sequence;*p;p++)if(!std::strchr("audsijlrf,weit0123456789",*p))throw std::runtime_error("Invalid mechanics action sequence");
                        walk.wait=wait;walk.button=sequence[0];std::memcpy(walk.act,act,sizeof act);std::memcpy(walk.sequence,sequence,sizeof sequence);
                    }
#endif
                    // "fight wait=N": N control steps of host autofight against the room's enemies (test only).
                    else if(std::sscanf(space+1,"fight wait=%u",&wait)==1&&wait)
                        walk.fight=true,walk.wait=wait;
                    else if(std::sscanf(space+1,"pose=%f,%f %c",&x,&y,&extra)==2&&std::isfinite(x)&&std::isfinite(y)&&!roomSurvey.empty())
                        walk={0,180,0,false,x,false,y,true};
                    else if(std::sscanf(space+1,"first=%f,%f %c",&x,&y,&extra)==2&&std::isfinite(x)&&std::isfinite(y)&&!roomSurvey.empty())
                        walk={0,0,0,false,x,false,y,true};
                    else throw std::runtime_error("Invalid room survey walk");
                }
                if(std::strlen(line)>=sizeof(hk3ds::RoomGate::scene)||!hk3ds::validSceneIdentifier(line))
                    throw std::runtime_error("Invalid room survey scene");
                hk3ds::RoomGate gate{};
                std::strcpy(gate.scene,line);
                roomSurvey.push_back(gate);
                surveyWalks.push_back(walk);
            }
            if(std::ferror(input.get())||roomSurvey.size()!=frames||std::strcmp(roomSurvey.front().scene,"Tutorial_01"))
                throw std::runtime_error("Room survey requires one scene per frame, starting with Tutorial_01");
        }
    }
    const bool surveying=!roomSurvey.empty();
    std::unique_ptr<FILE,decltype(&std::fclose)> surveyLog(nullptr,&std::fclose);
    std::unique_ptr<FILE,decltype(&std::fclose)> enemySurvey(nullptr,&std::fclose);
    SurveyStateBuffer surveyBuffer;
    std::ostream surveyState(&surveyBuffer);
    bool surveyStorageLimit=false;
    struct SurveyObjectState { unsigned spawnFrame=0, despawnFrame=0, ordinal=0; std::uint32_t spawner=0; bool spawned=false, despawned=false; };
    std::map<std::pair<std::string,std::uint32_t>,SurveyObjectState> surveyObjectState;
    if(surveying){
        surveyLog.reset(std::fopen((platform.audioOutput()+"/room-survey.csv").c_str(),"wb"));
        if(!surveyLog||std::fprintf(surveyLog.get(),"frame,scene,animation_missing_plays,entry_ticks,hero_x,hero_y,camera_x,camera_y,boss_phase,boss_x,boss_y,dual_enemy_owners\n")<0)
            throw std::runtime_error("Cannot open room survey report");
        enemySurvey.reset(std::fopen((platform.audioOutput()+"/enemy-survey.csv").c_str(),"wb"));
        if(!surveyBuffer.open(platform.audioOutput()+"/survey-state.jsonl.gz"))
            throw std::runtime_error("Cannot open survey state report");
        if(!enemySurvey||std::fputs("scene,owner,bank,bound,quads,x,y,path\n",enemySurvey.get())<0)
            throw std::runtime_error("Cannot open enemy survey report");
    }
    unsigned surveyMissing=0;
    bool savesReady=false;
    std::uint32_t playTicks=0, snapshotPlayTicks=0;
    // Snapshot scratch stays out of the physics/room-loader stack frame.
    const auto writeSave=[&](bool flush) __attribute__((noinline)) {
        if(!savesReady||!saveWriter||(!flush&&!saveWriter->needsSnapshot(game.saveRevision)))return;
        if(flush&&playTicks!=snapshotPlayTicks)++game.saveRevision;
        auto snapshot=game.saved();
        snapshot.playTicks=snapshotPlayTicks=playTicks;
        if(flush){
            if(!saveWriter->flush(snapshot,game.saveRevision))throw std::runtime_error("Tutorial save flush failed");
        }else saveWriter->update(snapshot,game.saveRevision);
    };
    std::unique_ptr<hk3ds::DreamDialogueBank> dreamDialogue;
    const auto preload=[&](const char* scene,bool startup){
        for(auto& texture:textures)texture.roomFill=0;
        // Rank only already bound banks. The manifest and free slots still limit the fill.
        unsigned rank=0;
        const auto mark=[&](unsigned first,const hk3ds::AnimationBank& bank){
            ++rank;
            for(unsigned i=0;i<bank.pageCount&&first+i<textures.size();++i){
                auto& hint=textures[first+i].roomFill;
                if(!hint)hint=static_cast<unsigned char>(rank);
            }
        };
        const auto use=[&](const AnimationAtlas& art){mark(art.page,art.bank);};
        mark(motePage,moteAtlas.atlas);use(actorArt->decor);mark(hudPage,hudArt.bank);
        if(game.crawlerCount)use(actorArt->crawler);
        if(game.buzzerCount)use(actorArt->buzzer);
        for(unsigned i=0;i<sceneEnemyArt.banks.size();++i)
            if(sceneEnemyArt.ready[i])use(sceneEnemyArt.banks[i]);
        if(enemyParticleArt.ready)use(enemyParticleArt.atlas);
        use(actorArt->geo);
        if(!game.sceneActive()){
            use(actorArt->fury);
            if(game.greatDoor.visible())use(actorArt->door);
        }
        platform.preloadRoomPages(textures,scene,startup);
    };
    const auto loadScene=[&](hk3ds::RoomGate gate,bool survey=false,[[maybe_unused]] bool fight=false,
                             [[maybe_unused]] bool dream=false){
        if(!hk3ds::validSceneIdentifier(gate.scene)||(!survey&&!hk3ds::validGateIdentifier(gate.entry)))
            throw std::runtime_error("Invalid scene transition");
        const bool returning=std::strcmp(gate.scene,"Tutorial_01")==0;
        const std::string prefix=returning?"":"scenes/"+std::string(gate.scene)+"/";
        const std::string art="rooms/"+std::string(gate.scene)+"/";
        const auto root=platform.sceneRoot();
        const std::string directory=returning?root:root+"/scenes/"+gate.scene;
        // Never overlap slot I/O with synchronous room-bank I/O.
        writeSave(true);
        platform.beginSceneLoad(gate.scene);
        const room_pack::Session roomFiles(root,gate.scene);
        // Save/entry state must be captured before any borrowed room data changes.
        auto saved=std::make_unique<hk3ds::TutorialSave>(game.saved());
        const hk3ds::SceneHeroState entryState(game.simulation.hero);
        game.decorEffects.reset();game.ambientParticles.clear();
        game.sceneEnemies.clear();game.roomBreakables.clear();
        game.worldSwitch.clear();game.townLift.clear();
        corniferArt.clear(game.cartographer);
        worldQuestArt.clear(game.worldQuests);
        tisoArt.clear(game.tiso);game.tiso.bind({});
        routeTollArt.clear(game.routeTolls);
        slyShopArt.clear(game);
        bossArt.clear(game);
        uumuuArt={};
        monomonArt={};
        releaseRoomBinding(game.roomDynamics);releaseRoomBinding(game.plants);
        releaseRoomBinding(game.grass);releaseRoomBinding(game.roomAmbient);
        roomIndex.reset();particles={};
        greenpathArt.clear(game.greenpath);
        platform.releaseRoomAssets(retainedPages);
        glowTexture=std::move(textures.at(lanternGlowPage));
        textures.resize(retainedPages);
        regionTitleArt={};
        sceneEnemyArt.clear();enemyParticleArt.clear();
        // Initial room pages precede the stable shared banks. Vacate those slots
        // once; following rooms use the replaceable tail after the shared banks.
        for(unsigned i=0;i<heroPage;++i)textures[i]=Texture{};
        room={};roomTiles.clear();terrain={};activeScene={};
        dynamics={};plants={};grass={};
        worldActorArt.clear();worldActorsAdmitted=false;townLiftAssets={};jijiDoorData={};switchAssets={};waterwaysData={};waterwaysArt={};
        stagArt={};game.resting.bindStag(nullptr);
        game.releaseRoomFsms();
        platform.roomBanksReleased();
        std::optional<hk3ds::AnimationBank> worldActorRemap;
        const auto sceneLight=returning?std::string{}:platform.path(prefix+"scene-lighting.bin");
        const int previousDarkness=lighting.sceneDarkness;
        const bool lantern=game.hasLantern();
        if(!roomLighting.load(returning?nullptr:sceneLight.c_str(),lighting,lantern))
            throw std::runtime_error("Scene lighting failed: "+sceneLight);
        const float lanternReveal=hk3ds::sceneLanternRevealStart(lighting.sceneDarkness,lantern,previousDarkness);
        if(!returning){
            load(activeScene,platform,prefix+"scene.bin");
            if(survey){
                const char* entry=activeScene.rules.gates.empty()?"initial":activeScene.rules.gates.front().name;
                constexpr const char* surveyEntries[][2]={{"Crossroads_21","left1"},
                    {"Waterways_02","bot2"},{"Ruins2_01","left2"},
                    {"Deepnest_39","right1"},{"Deepnest_41","right1"}};
                for(const auto& item:surveyEntries)
                    if(!std::strcmp(gate.scene,item[0])){entry=item[1];break;}
                std::strcpy(gate.entry,entry);
            }
            const auto& checkpoint=saved->resting;
            const hk3ds::Vec2 position{checkpoint.benchX,checkpoint.benchY};
            if(!activeScene.enter(gate.entry,!std::strcmp(checkpoint.benchScene,gate.scene)?&position:nullptr))
                throw std::runtime_error("Scene entry missing: "+std::string(gate.scene)+"/"+gate.entry);
            hk3ds::inheritHeroHazardRules(activeScene.rules,rules);
        }
        const auto terrainPath=platform.path(prefix+"tutorial-room.bin");
        if(!terrain.load(terrainPath.c_str(),survey))throw std::runtime_error("Failed asset: "+terrainPath);
        game.abilityPickup.dreamText=nullptr;
        if(!std::strcmp(gate.scene,"RestingGrounds_04")||!std::strcmp(gate.scene,"Dream_Nailcollection")){
            if(!dreamDialogue)dreamDialogue=std::make_unique<hk3ds::DreamDialogueBank>();
            load(*dreamDialogue,platform,"dream-dialogue.bin");
            game.abilityPickup.dreamText=dreamDialogue.get();
        }else dreamDialogue.reset();
        if(!returning){
            // User 2026-11-21 (PSP-3000 photo): an exit into a room the package does not stage (Crossroads_30) threw
            // "Scene lighting failed". As on the 3DS (src/main.cpp:1716-1719), such a gate is closed and becomes a
            // wall; the PSP package has scenes/<room>/scene.bin for every staged room.
            for(auto& exit:activeScene.rules.gates){
                if(!exit.scene[0]||!std::strcmp(exit.scene,"Tutorial_01"))continue;
                std::unique_ptr<FILE,decltype(&std::fclose)> staged(
                    std::fopen((root+"/scenes/"+exit.scene+"/scene.bin").c_str(),"rb"),&std::fclose);
                if(!staged){exit.scene[0]=0;exit.unavailable=true;}
            }
            hk3ds::addUnavailableGateBarriers(activeScene.rules,terrain);
        }
        room=readRoom(platform.path(art+"static-room-visual.bin"),&roomTiles);
        const unsigned firstPage=unsigned(textures.size());
        for(unsigned i=0;i<room.atlas.pageCount;++i)loadPage(art+"static-room-page-"+std::to_string(i)+".hpt");
        for(auto& sprite:room.atlas.sprites)sprite.page+=firstPage;
        // Room FSM tk2d/Animator clips swap frames into this bank's draws (src/main.cpp does the same on 3DS).
        game.roomFsmAnimation.attach(&room);
        for(auto& pieces:roomTiles)for(auto& piece:pieces)piece.page+=firstPage;
        terrain.bindMotionVisuals(room);
        if(returning){
            const auto priorClock=game.simulation.clock;
            const auto priorFrameTime=game.simulation.frameTime;
            const auto priorControlTicks=game.simulation.controlTicks;
            const auto priorPhysicsTicks=game.simulation.physicsTicks;
            actorArt->bindTerrain(platform,game,terrain);
            load(plants,platform,"static-plants.bin");load(dynamics,platform,"static-room-dynamics.bin");load(grass,platform,"static-grass.bin");
            if(!game.roomDynamics.bind(dynamics,room)||!game.plants.bind(plants,room,{&seed,randomUnit})||
               !game.grass.bind(grass,room)||!game.roomAmbient.bind(room,platform.path("static-room-ambient.bin").c_str()))
                throw std::runtime_error("Tutorial return visuals failed");
            auto life=std::move(game.enemyLife);
            if(!game.bind(rules,terrain,hero,crawler,crawlerConfig,nails,entities,{&seed,randomUnit},
                          &door,&geo,&buzzer,&decor,float(screenWidth)/screenHeight,false,&plants,&shadeConfig,&shade)||
               !game.restoreSceneEntry(*saved,entryState,gate.entry))throw std::runtime_error("Tutorial return failed");
            game.simulation.clock=priorClock;
            game.simulation.frameTime=priorFrameTime;
            game.simulation.controlTicks=priorControlTicks;
            game.simulation.physicsTicks=priorPhysicsTicks;
            game.simulation.hero.scale=priorClock.scale;
            if(!game.bindEnemyOnlyFsms(kingsPassFsms,kingsPassObjects))throw std::runtime_error("King's Pass enemy FSMs failed");
            game.enemyLife=std::move(life);
            for(const auto& entry:rules.gates)if(!std::strcmp(entry.name,gate.entry)){
                auto& h=game.simulation.hero;h.position=hk3ds::roomEntryPosition(entry,entry.authoredPosition);
                h.inputEnabled=h.controlEnabled=h.gravityEnabled=true;h.velocity={};game.flow.phase=hk3ds::RoomPhase::Playing;
                game.flow.camera=h.position;game.flow.enteredThrough(gate.entry);game.rememberTutorialGate(gate.entry);
            }
            game.ambientParticles.load(platform.path("ambient-particles.bin").c_str(),0);
            if(!game.ambientParticles.bindVisuals(moteAtlas))throw std::runtime_error("Tutorial return motes failed");
            game.setSceneAmbient(true);
        }else{
            // A room on the room FSM runtime runs its own NPC (Room_ruinhouse: Sly Dazed); the native quest stays off.
            game.worldQuests.loadScene(activeScene.roomFsms.empty()?root.c_str():nullptr,gate.scene);
            if(!std::strcmp(gate.scene,"Town")&&activeScene.roomFsms.empty()&&!game.tiso.load(platform.path("tiso.bin").c_str()))
                throw std::runtime_error("Town Tiso table missing or invalid");
            if(hk3ds::Cartographer::hasPlacement(gate.scene))corniferArt.load(platform,textures,game.cartographer);
#ifndef __PSP__
            if(fight){
                if(survey&&dream)game.conditionalEvents.setDreamNailOwned(true);
                if(!game.setPlayerData("hornetOutskirtsDefeated",0)||!game.setPlayerData("encounteredHornet",0)||
                   !game.setPlayerData("crystalGuardianDefeated",0)||!game.setPlayerData("killedCrystalGuardian",0)||
                   !game.setPlayerData("enragedGuardianDefeated",0)||!game.setPlayerData("killedEnragedGuardian",0)||
                   !game.setPlayerData("noskDefeated",0)||!game.setPlayerData("killedNosk",0)||
                   !game.setPlayerData("killedTraitorLord",0)||!game.setPlayerData("newDataTraitorLord",1)||
                   !game.setPlayerData("collectorDefeated",0)||!game.setPlayerData("killedJarCollector",0)||
                   !game.setPlayerData("newDataJarCollector",1))
                    throw std::runtime_error("Cannot prepare survey boss save");
            }
#endif
            game.enterScene(activeScene.rules,terrain,gate.scene,gate.entry);
            if(game.areaTitle.originalRegionLayout())
                regionTitleArt=animationPages.load(platform,textures,"region-title.bin","region-title");
            // main.cpp:1865-1875: the quest art is bound only while the source room holds the NPC. Load it after
            // the scene entry (WorldQuests::enter sets presence); a present quest without a bound bank throws.
            worldQuestArt.load(platform,textures,game.worldQuests);worldQuestArt.require(game.worldQuests);
            if(activeScene.roomFsms.empty()){tisoArt.load(platform,textures,game.tiso);tisoArt.require(game.tiso);}
            if(!std::strcmp(gate.scene,"Room_shop"))slyShopArt.load(platform,textures,game);
            if(!std::strcmp(gate.scene,"Room_mapper"))slyShopArt.loadOrnaments(platform,textures);
            game.sceneWalls.bindVisuals(room);
            game.setSceneAmbient(false);
            if(activeScene.defaultAmbient){
                const bool sharedMotes=activeScene.ambientZone==5;
                const auto config=sharedMotes?"ambient-particles.bin":
                    "deepnest-ambient-"+std::to_string(activeScene.ambientZone)+".bin";
                if(!game.ambientParticles.load(platform.path(config).c_str(),sharedMotes?0:~0u)||
                   !game.ambientParticles.bindVisuals(sharedMotes?moteAtlas:game.decorEffects.visuals))
                    throw std::runtime_error("Scene ambient binding failed: "+config+" ("+game.ambientParticles.bindFailure+")");
                game.setSceneAmbient(true,activeScene.ambientZone);
            }else{
                const bool archive=!std::strcmp(gate.scene,"Fungus3_archive_02");
                const auto path=directory+(archive?"/archive-particles.bin":"/room-particles.bin");
                if(auto* file=std::fopen(path.c_str(),"rb")){
                    std::fclose(file);
                    if(!game.ambientParticles.load(path.c_str())||(game.ambientParticles.ready()&&!game.ambientParticles.bindVisuals(room,true)))
                        throw std::runtime_error(std::string("Room particles failed (")+game.ambientParticles.bindFailure+")");
                }else if(archive)throw std::runtime_error("Missing asset: "+path);
                game.setSceneAmbient(game.ambientParticles.ready());
            }
            std::unique_ptr<hk3ds::SavedPlayerData> dreamArrival;
            if(survey&&!std::strcmp(gate.scene,"Cutscene_Boss_Door")){
                dreamArrival=std::make_unique<hk3ds::SavedPlayerData>();
                if(!dreamArrival->set("maskToBreak",2)||!dreamArrival->set("dreamReturnScene",1))
                    throw std::runtime_error("Room survey could not set Monomon's cutscene arrival");
            }
#ifndef __PSP__
            if(fight){
                const auto& bytes=activeScene.roomFsms;
                const auto references=[&](const char* field){
                    return std::search(bytes.begin(),bytes.end(),field,field+std::strlen(field))!=bytes.end();
                };
                if(references("grimmChildLevel")&&references("flamesRequired")&&references("equippedCharm_40")){
                    if(!game.setPlayerData("metGrimm",1)||!game.setPlayerData("equippedCharm_40",1)||
                       !game.setPlayerData("killedGrimm",0)||!game.setPlayerData("grimmChildLevel",2)||
                       !game.setPlayerData("flamesRequired",3)||!game.setPlayerData("flamesCollected",3))
                        throw std::runtime_error("Cannot prepare survey flame quest save");
                }
                if(references("flukeMotherDefeated")&&!game.setPlayerData("flukeMotherDefeated",0))
                    throw std::runtime_error("Cannot prepare survey undefeated save");
                if(!std::strcmp(gate.scene,"Mines_32")&&!game.setPlayerData("defeatedMegaBeamMiner",1))
                    throw std::runtime_error("Cannot prepare survey Crystal Guardian victory save");
            }
#endif
            const bool sourceCityGate=!std::strcmp(gate.scene,"Fungus2_21");
#ifndef __PSP__
            if(fight){
                game.admitBossScene();
                game.roomFsms.update(0);
            }
#endif
            if(!game.bindSceneEnemies(activeScene,platform.sceneEnemyRoot().c_str(),dreamArrival.get(),!sourceCityGate))
                throw std::runtime_error("Scene enemies failed: "+std::string(gate.scene)+" ("+game.sceneBindFailure+")");
            if(!std::strcmp(gate.scene,"Fungus1_28")&&
               !game.bindGreenpathStalactites(platform.path(art+"stalactites.bin").c_str()))
                throw std::runtime_error("Fungus1_28 stalactite bank missing or invalid");
            // The room FSM table holds its own copy of room-fsms.bin and nothing reads the scene's bytes again:
            // keeping both cost ~200 KB of the PSP-1000 heap in the Shaman temple (peak 16.74 of 16.78 MB).
            std::vector<std::uint8_t>().swap(activeScene.roomFsms);
            // The same for the object, spawn, health and clip files: their loaders copy what they keep (Crossroads_10: 480 KB).
            for(auto* bytes:{&activeScene.roomObjects,&activeScene.roomObjectSections,&activeScene.roomSpawns,
                             &activeScene.roomHealth,&activeScene.roomFsmAnims})std::vector<std::uint8_t>().swap(*bytes);
            // main.cpp:1864-1876: bindSceneEnemies loads the toll definition (RouteTolls::load), and only then is
            // the toll art bound. Loading earlier found no definition and left the machines without a bank.
            routeTollArt.load(platform,textures,animationPages,game.routeTolls,gate.scene);
            if(game.routeTolls.active()&&!routeTollArt.bound())throw std::runtime_error("Route toll art unbound: "+std::string(gate.scene));
            // 2026-11-21 (boss-uumuu Monomon review): door_dreamReturn is a customFade door, so RoomFlow keeps the
            // blanker black for its source owner (src/room.cpp:447). No owner releases it on the PSP, and the
            // Archives stayed black after Monomon's dream (and on a save restored at that gate). Fade in here.
            const auto* arrival=game.flow.entryGate();
            const bool surveyCustomFade=survey&&arrival&&(arrival->flags&hk3ds::RoomGate::CustomFade);
            if(dreamArrival||surveyCustomFade||!std::strcmp(gate.entry,"door_dreamReturn"))game.flow.fadeIn();
            sceneEnemyArt.load(platform,textures,animationPages,game.sceneEnemies);
            enemyParticleArt.load(platform,textures,animationPages,game,gate.scene);
            // Item icons (the room FSM item message): loaded with the room, not mid-frame; only rooms with a shiny.
            itemIconArt.clear();if(game.roomFsms.hasFsmNamed("Shiny Control"))itemIconArt.load(platform,textures,animationPages);
            // main.cpp:1926-1934: the boss bank (False Knight, Gruz Mother) is bound once its encounter is entered.
            bossArt.load(platform,textures,animationPages,game,gate.scene);
            uumuuArt.load(platform,textures,animationPages,game.uumuu);
            monomonArt.load(platform,textures,animationPages,game.monomon);
            if(!std::strcmp(gate.scene,"Town")){
                if(!townLiftAssets.data.load(directory.c_str()))throw std::runtime_error("Town lift assets failed");
                townLiftAssets.art=loadWorldActorArt(platform,textures,art+"town-lift");
                if(!game.bindSavedTownLift(townLiftAssets.data,townLiftAssets.art)||
                   !jijiDoorData.load(directory.c_str())||!game.bindSavedJijiDoor(jijiDoorData))throw std::runtime_error("Town mechanisms failed");
                worldActorsAdmitted=true;
            }
            // main.cpp:1827-1839 (stag bank) and main.cpp:1907-1908 (station): Crossroads_47 binds its station on the
            // shared world-actor path, with the stag bank bound to the resting state. Load after the scene entry (the
            // station needs terrain and rules); a missing bank or station throws instead of drawing nothing.
            // Room_Town_Stag_Station (Dirtmouth, station 0) is the second ride station: it binds the bank only, its stand
            // and bell are drawn from the bank (appendStagStation).
            if(!std::strcmp(gate.scene,"Crossroads_47")||!std::strcmp(gate.scene,"Room_Town_Stag_Station")){
                stagArt=loadWorldActorArt(platform,textures,art+"stag");
                if(stagArt.pageCount!=5)throw std::runtime_error("Stag bank missing or not 5 pages: "+std::string(gate.scene));
                if(!std::strcmp(gate.scene,"Crossroads_47")){
                    if(!game.bindSavedStagStation(directory.c_str()))throw std::runtime_error("Stag station failed");
                    worldActorRemap=loadWorldActorArt(platform,textures,art+"stag-station-art");
                    worldActorsAdmitted=true;
                }
                game.resting.bindStag(&stagArt);
            }
            if(!std::strcmp(gate.scene,"Crossroads_03")){
                if(!switchAssets.load(directory.c_str()))throw std::runtime_error("World switch failed");
                // PSP pages replace the HK3DS 1024 RGBA4 atlas. Sprite order and frame IDs stay HK3DS; page IDs
                // are global texture indices, so the bank's page bound becomes the global texture count.
                switchAssets.art=loadWorldActorArt(platform,textures,art+"world-switch");
                switchAssets.art.pageCount=unsigned(textures.size());
                if(!game.bindSavedWorldSwitch(switchAssets.data,switchAssets.art))throw std::runtime_error("World switch failed");
                worldActorsAdmitted=true;
            }
            if(!std::strcmp(gate.scene,hk3ds::ShamanPillar::scene)){
                if(!game.bindSavedShamanPillar(directory.c_str()))throw std::runtime_error("Shaman pillar failed");
                // With the room's FSMs owning the pillar and switch, ShamanPillar stays unbound and needs no art.
                if(game.shamanPillar.bound()){
                    worldActorRemap=loadWorldActorArt(platform,textures,art+"shaman-pillar");
                    worldActorsAdmitted=true;
                }
            }
            if(!std::strcmp(gate.scene,hk3ds::MantisGates::scene)){
                if(!game.bindSavedMantisGates(directory.c_str()))throw std::runtime_error("Mantis gates failed");
                // On room FSMs the room's own Mantis Gate FSMs run the gates and the native copy stays unbound: no
                // native actor art then (its atlas would not match the empty native bank).
                if(game.mantisGates.bound()){
                    worldActorRemap=loadWorldActorArt(platform,textures,art+"mantis-gate");
                    worldActorsAdmitted=true;
                }
            }
            if(sourceCityGate){
                hk3ds::CityCrestRoomData crest;
                if(!crest.load(directory.c_str())||!game.bindSavedCityCrest(crest))
                    throw std::runtime_error("City Crest gate failed");
                if(!game.cityCrestDust.load(directory.c_str(),true))
                    throw std::runtime_error("City Crest dust data failed");
                auto crestArt=loadWorldActorArt(platform,textures,art+"city-crest-fx");
                if(crestArt.pageCount!=1||crestArt.sprites.size()!=game.cityCrestDust.visuals.atlas.sprites.size())
                    throw std::runtime_error("City Crest dust art failed");
                game.cityCrestDust.visuals.atlas=std::move(crestArt);
                worldActorsAdmitted=true;
            }
            // main.cpp:1915-1916 bindSavedWaterways + loadActors("waterways-art-"): the machine data is the
            // 3DS WWM1 file, the art is the PSP PSA1 table of the same sprite and clip order.
            if(!std::strcmp(gate.scene,"Ruins1_05b")){
                if(!waterwaysData.load(directory.c_str()))throw std::runtime_error("Waterways machine failed");
                waterwaysArt=loadWorldActorArt(platform,textures,art+"waterways-art");
                if(!game.bindSavedWaterways(waterwaysData)||!game.waterways.bindArt(waterwaysArt))
                    throw std::runtime_error("Waterways failed");
                worldActorsAdmitted=true;
            }
            // main.cpp:1917-1918 bindSavedCityToll + loadActors("city-lift-art-"): the lift art is the PSP PSA1 table
            // (same sprite order as HK3DS, PSP pages); its room table and machine data are the scene sidecars.
            if(!std::strcmp(gate.scene,"Crossroads_49b")||!std::strcmp(gate.scene,"Crossroads_49")){
                hk3ds::CityLiftArtAssets liftArt;
                liftArt.art=loadWorldActorArt(platform,textures,art+"city-lift-art");
                if(!liftArt.loadRoom(directory.c_str())||!game.bindSavedCityToll(directory.c_str(),&liftArt))
                    throw std::runtime_error("City lift failed: "+std::string(gate.scene));
                worldActorsAdmitted=true;
            }
            greenpathArt.load(platform,textures,animationPages,game.greenpath,nails,
                              directory+"/greenpath-enemies.bin",saved->flags);
            if(!game.checkGreenpathOwnership())throw std::runtime_error("Dual Greenpath ownership");
        }
        appendGlowPage();
        game.collectibles.bind({});game.collectibles.load((directory+"/collectibles.bin").c_str());
        game.bindLighting(&lighting);
        if(lanternReveal>0)game.darkness.beginLanternReveal(lanternReveal,true);
        particleSprite=unsigned(room.atlas.sprites.size());
        for(auto sprite:actorArt->decor.bank.sprites){sprite.page+=actorArt->decor.page;room.atlas.sprites.push_back(sprite);}
        room.atlas.sprites.insert(room.atlas.sprites.end(),moteAtlas.atlas.sprites.begin(),moteAtlas.atlas.sprites.end());
        if(worldActorsAdmitted)worldActorArt.bind(room,game.worldActorBank(),[&](unsigned owner){
            return game.townLift.moves(owner)||owner==townLiftAssets.data.closedOwner||
                (game.jijiDoor.bound()&&owner==jijiDoorData.owner)||game.cityLift.moves(owner)||
                (game.cityCrest.bound()&&owner==game.cityCrest.data().owner);
        },worldActorRemap?&*worldActorRemap:nullptr);
        game.roomFsmAnimation.prepare(game.roomFsms);  // the index asks which draws follow a moving object
        if(!survey||std::strcmp(gate.scene,"Cutscene_Boss_Door"))
            roomIndex.emplace(room,terrain,dynamics,plants,grass,game.roomAmbient,&particles,&roomTiles,&worldActorArt,platform.roomGeEnabled(),
                              &game.fsmAnimation(),game.stalactiteCount&& !std::strcmp(game.sceneName(),"Fungus1_28"),&game.roomBreakables,&game.roomFsms);
        preload(gate.scene,false);
        std::cout<<"Entered "<<gate.scene<<" / "<<gate.entry<<"; room pages="<<room.atlas.pageCount<<std::endl;
    };
    bool restoredSave=false;
    bool enteredSavedRoom=false;
    // A replay may carry a prepared save beside its tape. Load it read-only:
    // captures exercise ordinary input without ever changing the fixture.
    std::string initialSave=savePath;
    const auto initialReplay=platform.inputReplay();
    if(initialSave.empty()&&!platform.renderPose()&&!initialReplay.empty()){
        const auto slash=initialReplay.find_last_of("/\\");
        initialSave=initialReplay.substr(0,slash==std::string::npos?0:slash+1)+"replay-save.bin";
    }
    if(!initialSave.empty()){
        auto saved=std::make_unique<hk3ds::TutorialSave>();
        if(saved->load(initialSave.c_str())){
            restoredSave=true;
            playTicks=snapshotPlayTicks=saved->playTicks;
            if(!game.restore(*saved))throw std::runtime_error("Tutorial save restore failed");
            // Match the shared startup policy: the last bench takes precedence
            // over the scene/gate recorded while travelling.
            bool keepScene=false;
#ifndef __PSP__
            keepScene=std::getenv("HKPSP_KEEP_SCENE")!=nullptr;  // check runs: start in the saved room, the bench elsewhere
#endif
            if(!keepScene&&saved->resting.benchScene[0]){
                std::snprintf(saved->scene,sizeof(saved->scene),"%s",saved->resting.benchScene);
                std::strcpy(saved->gate,"bench");
            }
            if(std::strcmp(saved->scene,"Tutorial_01")||saved->gate[0]){
                hk3ds::RoomGate gate{};
                std::snprintf(gate.scene,sizeof(gate.scene),"%s",saved->scene);
                std::snprintf(gate.entry,sizeof(gate.entry),"%s",saved->gate);
                loadScene(gate);
                enteredSavedRoom=true;
            }
            std::cout<<"Restored tutorial save: "<<saved->scene<<" / "<<saved->gate
                     <<"; broken="<<saved->broken<<"; flags="<<saved->flags
                     <<"; geo="<<saved->geo<<"; shade="<<saved->shadePresent<<std::endl;
        }
    }
    if(menus&&!game.setPlayerData("backerCredits",menus->state.pause.settings.backerCredits))
        throw std::runtime_error("Cannot apply Backer Credits setting");
    savesReady=true;
    // Bounded save-enabled acceptance only: no per-frame file I/O or snapshots.
    unsigned acceptanceDeaths=0,acceptanceRetries=0,acceptanceTownExits=0;
    // Enemies on their own FSM (also King's Pass, which runs without a save writer): <name>-fsm-enemies.csv with the
    // FSM state, body position, walk speed, facing, clip, FSM turns and vertical speed of each.
    const auto recordFsmEnemies=[&](const char* name){
        const bool kingsPass=!std::strcmp(game.sceneName(),"Tutorial_01");
        bool gruzzers=false;game.sceneEnemies.eachGruzzer([&](std::uint32_t,const hk3ds::CrossroadsEnemy&){gruzzers=true;});
        if(!frames||platform.audioOutput().empty()||(game.fsmEnemies().empty()&&!kingsPass&&!gruzzers))return;
        FILE* csv=std::fopen((platform.audioOutput()+"/"+name+"-fsm-enemies.csv").c_str(),"w");
        if(!csv)return;
        const auto& g=static_cast<const hk3ds::TutorialSession&>(game);
        std::fprintf(csv,"scene,%s%c",game.sceneName(),10);
        game.sceneEnemies.eachGruzzer([&](std::uint32_t owner,const hk3ds::CrossroadsEnemy& z){
            std::fprintf(csv,"gruzzer,%u,%d,%d,%.2f,%.2f,%.2f,%.2f%c",unsigned(owner),int(z.alive()),int(z.fsmDriven()),double(z.position.x),double(z.position.y),double(z.velocity.x),double(z.velocity.y),10);});
        // King's Pass actors, native or FSM-driven, for a side-by-side comparison.
        if(kingsPass){
            for(unsigned i=0;i<game.crawlerCount;++i){const auto& c=game.crawlers[i];if(!c.active())continue;
                std::fprintf(csv,"kpCrawler,%u,%d,%d,%.2f,%.2f,%.2f,%.0f,%d%c",i,int(c.alive()),int(c.fsmDriven()),double(c.position.x),double(c.position.y),double(c.velocity.x),double(c.scaleX),int(c.turning),10);}
            for(unsigned i=0;i<game.buzzerCount;++i){const auto& b=game.buzzers[i];
                std::fprintf(csv,"kpBuzzer,%u,%d,%d,%.2f,%.2f,%.2f,%.2f,%d%c",i,int(b.alive()),int(b.fsmDriven()),double(b.position.x),double(b.position.y),double(b.velocity.x),double(b.velocity.y),int(b.state),10);}
        }
        for(const auto& e:g.fsmEnemies()){
            const auto* o=game.roomFsms.object(e.owner);if(!o)continue;
            hk3ds::Vec2 p{},v{};float sx=1;int driven=0,alive=0;
            if(const auto* c=g.fsmCrawler(e)){p=c->position;v=c->velocity;sx=c->scaleX;driven=c->fsmDriven();alive=c->alive();}
            else if(const auto* b=g.fsmBuzzer(e)){p=b->position;v=b->velocity;sx=b->scaleX;driven=b->fsmDriven();alive=b->alive();}
            else if(e.gp){const int gs=game.greenpath.slotOf(e.owner);
                if(gs>=0){const auto& a=game.greenpath.actors[unsigned(gs)];p=a.position;v=a.velocity;sx=-a.facing;driven=a.fsmDriven;alive=a.alive();}}
            else if(e.jelly){auto& se=const_cast<hk3ds::SceneEnemies&>(game.sceneEnemies);hk3ds::Rect b{};
                if(const auto* j=se.jellyBaby(e.owner)){p=j->position;v=j->velocity;sx=j->scaleX;driven=1;alive=se.jellyBabyAlive(e.owner,b);}}
            else if(e.fungoon){auto& se=const_cast<hk3ds::SceneEnemies&>(game.sceneEnemies);hk3ds::Rect b{};
                if(const auto* fb=se.fungoon(e.owner)){p=fb->position;v=fb->velocity;sx=fb->scaleX;driven=1;alive=se.fungoonAlive(e.owner,b);}}
            else if(e.flyer){hk3ds::Rect b{};bool al=false;const_cast<hk3ds::SceneEnemies&>(game.sceneEnemies).flyerBody(e.owner,p,v,b,al);sx=o->scaleX;driven=1;alive=al;}
            else if(e.spitter){hk3ds::Rect b{};bool al=false;const_cast<hk3ds::SceneEnemies&>(game.sceneEnemies).spitterBody(e.owner,p,v,b,al);sx=o->scaleX;driven=1;alive=al;}
            else if(e.body){if(const auto* fb=const_cast<hk3ds::SceneEnemies&>(game.sceneEnemies).fsmBody(e.owner)){p=fb->position;v=fb->velocity;sx=fb->scale.x;driven=1;alive=!fb->gone;}}
            else if(const auto* k=g.fsmHusk(e)){p=k->position;v=k->velocity;sx=k->scaleX;driven=k->fsmDriven();alive=k->alive();}
            else if(const auto* z=g.fsmGruzzer(e)){p=z->position;v=z->velocity;sx=z->scaleX;driven=z->fsmDriven();alive=z->alive();}
            else continue;
            const char* st=game.roomFsms.state(e.owner);
            std::fprintf(csv,"fsmEnemy,%u,%s,%d,%.2f,%.2f,%.2f,%.2f,%.0f,%s,%u,%.2f,%u,%d%c",unsigned(e.owner),st?st:"",driven,
                double(e.startX),double(p.x),double(p.y),double(v.x),double(sx),o->clip.c_str(),unsigned(e.turns),double(v.y),e.kind,alive,10);
        }
#ifndef __PSP__
        // Gates and doors run by room FSMs: state, collider, visibility and whether their wall stands in the terrain.
        for(const auto& o:game.roomFsms.loadedObjects()){
            if(!o.collider||(!std::strstr(o.name,"Gate")&&!std::strstr(o.name,"oor")))continue;
            const char* st=game.roomFsms.state(o.owner);const auto* live=game.roomFsms.object(o.owner);if(!st||!live)continue;
            int wall=-1;const auto world=game.terrainBank()?game.terrainBank()->world():hk3ds::World{};
            for(unsigned k=0;k<world.shapeCount;++k)if(world.shapes[k].id==o.collider)wall=world.shapes[k].enabled;
            std::fprintf(csv,"fsmGate,%u,%s,%s,%d,%d,%d,%d,%.2f,%.2f%c",unsigned(o.owner),o.name,st,int(live->colliderOn),
                int(live->visible),int(game.roomFsms.objectActive(*live)),wall,double(live->x),double(live->y),10);
        }
#endif
        std::fclose(csv);
    };
    const auto recordSaveState=[&](const char* name){
        if(!frames||(!saveWriter&&platform.inputReplay().empty())||platform.audioOutput().empty())return;
        const auto saved=std::make_unique<hk3ds::TutorialSave>(game.saved());
        const auto path=platform.audioOutput()+"/"+name;
        FILE* file=std::fopen(path.c_str(),"w");
        if(!file)throw std::runtime_error("Tutorial state open failed");
        const int result=std::fprintf(file,
            "{\"restored\":%s,\"scene\":\"%s\",\"gate\":\"%s\",\"broken\":%u,\"flags\":%u,\"geo\":%u,"
            "\"shade_present\":%u,\"shade_geo\":%u,\"health\":%u,\"deaths\":%u,\"retries\":%u,\"town_exits\":%u,"
            "\"save_writes\":%u,\"worker_writes\":%u,\"syncs\":%u,\"mask_enters\":%u,\"mask_enter_timer\":%.3f,\"mask_timer\":%.3f}\n",
            restoredSave?"true":"false",saved->scene,saved->gate,unsigned(saved->broken),unsigned(saved->flags),unsigned(saved->geo),
            unsigned(saved->shadePresent),unsigned(saved->shadeGeo),unsigned(game.simulation.hero.vitals.health),
            acceptanceDeaths,acceptanceRetries,acceptanceTownExits,
            saveWriter?saveWriter->writes():0,saveWriter?saveWriter->workerWrites():0,saveWriter?saveWriter->syncs():0,
            game.monomon.maskEnters(),double(game.monomon.maskEnterTimer()),double(game.monomon.maskTimer()));
        const int closed=std::fclose(file);
        if(result<0||closed)throw std::runtime_error("Tutorial state write failed");
        const auto gameplayPath=platform.audioOutput()+"/"+std::string(name).substr(0,std::string(name).find('.'))+"-gameplay.txt";
        std::ofstream gameplay(gameplayPath);
        const auto prompt=game.gameplayPrompt();
        const auto& hero=game.simulation.hero;
        gameplay<<"prompt="<<(prompt.label?prompt.label:"")<<"\nflame="<<game.conditionalEvents.flameVisible()
                <<"\ngrimm_phase="<<unsigned(game.conditionalEvents.grimmkin)<<"\nbaked_flame="
                <<game.visualAlpha(3714)<<','<<game.visualAlpha(3744)<<"\nhero="<<hero.position.x<<','<<hero.position.y
                <<"\nrecoil="<<hero.recoilStep<<"\nbounce="<<hero.bounceTime<<"\nreturn="<<game.resting.saved.benchScene<<' '<<game.resting.saved.benchX<<','<<game.resting.saved.benchY<<'\n';
        if(!gameplay.flush())throw std::runtime_error("Gameplay state write failed");
        // Room FSM state for automatic checks against the original (tests/psp/room_fsm_ppsspp_check.py): every
        // table object with a renderer or collider, plus the prompt and the PlayerData the temple rows read.
        if(game.roomFsms.empty())return;
        const auto fsmPath=platform.audioOutput()+"/"+std::string(name).substr(0,std::string(name).find('.'))+"-room-fsms.csv";
        FILE* csv=std::fopen(fsmPath.c_str(),"w");
        if(!csv)return;
        const auto& pd=game.playerData();
        std::fprintf(csv,"scene,%s\nconversation,%s\nprompt,%u\nshaman,%d\nfireballLevel,%d\nowner,name,shown,solid,destroyed,state\n",
                     game.sceneName(),game.lastRoomConversation(),unsigned(game.roomFsms.prompt()),int(pd.get("shaman")),int(pd.get("fireballLevel")>0?pd.get("fireballLevel"):game.hasAbility(hk3ds::AbilityReward::VengefulSpirit)?1:0));
        for(const auto& o:game.roomFsms.objects())if(o.renderer||o.collider){
            const char* st=game.roomFsms.state(o.owner);
            std::fprintf(csv,"%u,%s,%d,%d,%d,%s\n",unsigned(o.owner),o.name,int(game.roomFsms.shownInHierarchy(o)),
                         int(o.solid()),int(o.destroyed),st?st:"");
        }
        // The room FSM item message (Charm Get Msg): serial, icon path id, text key.
        std::fprintf(csv,"itemmsg,%u,%u,%s%c",game.roomFsms.itemMsg().serial,unsigned(game.roomFsms.itemMsg().icon),game.roomFsms.itemMsg().text,10);
        // Position and collider bottom of each table object (objpos rows: where moved bodies, items and regions ended).
        for(const auto& o:game.roomFsms.objects())if(o.collider)
            std::fprintf(csv,"objpos,%u,%.2f,%.2f,%.2f%c",unsigned(o.owner),double(o.x),double(o.y),double(o.box.bottom),10);
        // Pooled copies drawn from a tk2d / sprite bank: how often each was spawned (serial) and binds that found no bank.
        for(const auto& v:game.roomFsms.poolVisuals())
            std::fprintf(csv,"poolvis,%u,%s,%s,%u%c",unsigned(v.owner),v.bank,v.clip,v.serial,10);
        // Debris bodies (DebrisParticle / FinishingRigidBody copies): where each ended, shown, finish state and scale.
        for(const auto& v:game.roomFsms.poolVisuals())if(v.body>=0)if(const auto* o=game.roomFsms.object(v.owner))
            std::fprintf(csv,"debris,%u,%d,%d,%.2f,%.2f,%u,%.2f,%.0f%c",unsigned(v.owner),int(o->active),int(o->destroyed),
                         double(o->x),double(o->y),unsigned(v.finish),double(v.scale),double(v.tint),10);
        // Room FSM colliders the terrain has no shape for (tmissing: owner, collider). Solid Terrain-layer colliders
        // should all have one; the FSM switches them by id (Crossroads_10 level48 ids did not match, 2026-12-11).
        if(const auto* t=game.terrainBank()){
            for(const auto& o:game.roomFsms.objects())if(o.collider){bool found=false;
                for(const auto& sh:t->shapes)if(sh.id==o.collider){found=true;break;}
                if(!found)std::fprintf(csv,"tmissing,%u,%u%c",unsigned(o.owner),unsigned(o.collider),10);}
        }
        std::fprintf(csv,"poolmiss,%u%c",game.poolEffectMisses,10);
        std::fprintf(csv,"poolfull,%u%c",game.roomFsms.poolFull(),10);
        for(const auto& q:game.roomFsms.poolFullBy())std::fprintf(csv,"poolfullby,%u,%u%c",unsigned(q.first),q.second,10);
        // Geo in flight and picked up this visit (Geo Rock checks: the FSM's FlingObjectsFromGlobalPool reached GeoBank).
        std::fprintf(csv,"coins,%u,%u%c",game.coins.activeCount(),game.coins.pickups,10);
        // The Knight's own FSMs (knight-fsms.bin) and whether the hero runs its charms from them.
        std::fprintf(csv,"charmFsms,%d%c",int(game.simulation.hero.charmFsms),10);
        std::fprintf(csv,"missingHeroClip,%s%c",game.missingHeroClip,10);
        std::fprintf(csv,"dual_enemy_owners,%u%c",game.dualEnemyOwners,10);
        std::fprintf(csv,"stalealpha,%u,%u%c",staleAlphaCount,staleAlphaOwner,10);
        std::fprintf(csv,"handShaman,%d%c",int(game.spellShamanActor()),10);
        game.sceneEnemies.eachCrawler([&](std::uint32_t owner,const hk3ds::Crawler& c){
            std::fprintf(csv,"crawler,%u,%d,%d,%.2f,%.2f,%.2f,%.0f,%d%c",unsigned(owner),int(c.alive()),int(c.fsmDriven()),
                         double(c.position.x),double(c.position.y),double(c.velocity.x),double(c.scaleX),int(c.turning),10);});
        // Enemies on their own FSM (bindFsmEnemies): FSM state, body position, walk speed, facing, clip, FSM turns.
        for(const auto& e:game.fsmEnemies()){
            const auto* o=game.roomFsms.object(e.owner);if(!o)continue;
            hk3ds::Vec2 p{},v{};float sx=1;int driven=0;
            if(const auto* c=static_cast<const hk3ds::TutorialSession&>(game).fsmCrawler(e)){p=c->position;v=c->velocity;sx=c->scaleX;driven=c->fsmDriven();}
            else if(const auto* b=static_cast<const hk3ds::TutorialSession&>(game).fsmBuzzer(e)){p=b->position;v=b->velocity;sx=b->scaleX;driven=b->fsmDriven();}
            else continue;
            const char* st=game.roomFsms.state(e.owner);
            std::fprintf(csv,"fsmEnemy,%u,%s,%d,%.2f,%.2f,%.2f,%.2f,%.0f,%s,%u,%.2f%c",unsigned(e.owner),st?st:"",driven,
                double(e.startX),double(p.x),double(p.y),double(v.x),double(sx),o->clip.c_str(),unsigned(e.turns),double(v.y),10);}
        // Every visible room draw within 3 units of the hero (what stands beside him on screen).
        if(const auto* bank=game.fsmAnimation().room()){const auto& hp=game.simulation.hero.position;
            for(const auto& d:bank->draws){const float dx=d.values[2]-hp.x,dy=d.values[5]-hp.y;
                if(dx*dx+dy*dy<=9.f){const float a=game.visualAlpha(d.owner);
                    if(a>0)std::fprintf(csv,"herodraw,%u,%u,%.2f,%.2f,%.2f%c",unsigned(d.owner),unsigned(d.sprite),double(d.values[2]),double(d.values[5]),double(a),10);}}}
        // Room art drawn where a hidden room-FSM object stands (a second copy of its picture under another owner).
        if(const auto* bank=game.fsmAnimation().room())for(const auto& o:game.roomFsms.objects()){
            if(!o.renderer||!(o.flags&2)||game.visualAlpha(o.owner)>0)continue;
            for(const auto& d:bank->draws){
                if(d.owner==o.owner)continue;
                const float dx=d.values[2]-o.initialX,dy=d.values[5]-o.initialY;
                if(dx*dx+dy*dy>1.f)continue;
                const float a=game.visualAlpha(d.owner);
                if(a>0)std::fprintf(csv,"near,%u,%u,%u,%.2f,%.2f,%.2f%c",unsigned(o.owner),unsigned(d.owner),unsigned(d.sprite),double(d.values[2]),double(d.values[5]),double(a),10);
            }
        }
        game.roomFsms.dumpTrace(csv);
        game.roomFsms.dumpHits(csv);
        std::fprintf(csv,"view,%.2f,%.2f,%.2f,%.2f%c",double(game.simulation.hero.position.x),double(game.simulation.hero.position.y),
                     double(game.flow.camera.x),double(game.flow.camera.y),10);
        // What the player sees: the room-art opacity of every room-FSM object with a renderer (TutorialSession::visualAlpha,
        // all hide filters). Checks compare it with the FSM's own visibility (user 2026-12-02: the gate Shaman was shown
        // by his FSM but not drawn).
        // Room-FSM animations: bound to the baked draw, clip playing and frame swaps (an unbound entry keeps a still pose).
        std::fprintf(csv,"animclock,%u,%.3f%c",unsigned(game.fsmAnimation().presentCalls),double(game.fsmAnimation().presentedSeconds),10);
        game.fsmAnimation().visit([&](std::uint32_t owner,bool bound,const char* clip,std::uint32_t changes){
            std::fprintf(csv,"anim,%u,%d,%s,%u%c",unsigned(owner),int(bound),clip,unsigned(changes),10);
            // Tk2dPlayAnimation calls on the object: each restarts the clip from frame 0.
            if(const auto* o=game.roomFsms.object(owner))std::fprintf(csv,"plays,%u,%u%c",unsigned(owner),unsigned(o->clipPlays),10);});
        // Objects whose FSMs the game disables (native enemies such as Elder Baldur) are drawn by native code.
        for(const auto& o:game.roomFsms.objects())if(o.renderer&&!game.roomFsms.disabled(o.owner))
            {const float a=game.visualAlpha(o.owner);std::fprintf(csv,"drawn,%u,%.2f%c",unsigned(o.owner),double(a),10);
             if(a<1)std::fprintf(csv,"layer,%u,%s%c",unsigned(o.owner),game.visualAlphaLayer(o.owner),10);}
        for(const auto& o:game.roomFsms.objects())
            if(o.renderer&&((o.flags&64)||game.fsmOpacity(o.owner)<1))std::fprintf(csv,"fsmalpha,%u,%.2f%c",unsigned(o.owner),double(game.fsmOpacity(o.owner)),10);
        {hk3ds::Rect b[32];const std::size_t n=game.sceneEnemies.combat().diagnosticBounds(b,32);
         for(std::size_t i=0;i<n;++i)std::fprintf(csv,"enemybox,%.2f,%.2f,%.2f,%.2f%c",double(b[i].left),double(b[i].bottom),double(b[i].right),double(b[i].top),10);}
        std::fprintf(csv,"knightstats,%u,%u,%u,%u,%d,%u,%u%c",game.knightThornCounters,game.knightThornFrames,game.knightBlockerHits,unsigned(game.simulation.hero.shellHits),game.simulation.hero.vitals.health,game.knightShellSpent,game.knightBlocksWhileShelled,10);
        // Fury of the Fallen: the slash Multiplier Charm Effects / Fury set, and the nail damage the hero deals.
        std::fprintf(csv,"nailMultiplier,%.3f,%d,%d%c",double(game.simulation.hero.nailMultiplier),
                     game.simulation.hero.effectiveNailDamage(),game.simulation.hero.vitals.health,10);
        for(std::size_t i=0;i<game.knightFsms.count();++i){
            const auto& f=game.knightFsms.at(i);
            std::fprintf(csv,"knight,%u,%s,%s%c",unsigned(f.owner()),f.name(),f.state()?f.state():"",10);
        }
        // Every FSM's own state (an object can carry several, e.g. door1: Set Compass Point and Door Control).
        for(std::size_t i=0;i<game.roomFsms.count();++i){
            const auto& f=game.roomFsms.at(i);
            std::fprintf(csv,"fsm,%u,%s,%s%c",unsigned(f.owner()),f.name(),f.state()?f.state():"",10);
        }
        std::fclose(csv);
    };
    recordSaveState("tutorial-start.json");
    recordFsmEnemies("tutorial-start");
    // main.cpp:1630-1661: replay is consumed by the simulation's InputLatch source,
    // once per control tick, including entry/transition phases (never per draw).
    hk3ds::InputReplay replay;
    // A zero frame limit selects interactive play; the host/test path keeps its tape.
    const auto* fixedPose=platform.renderPose();
    hk3ds::AnimationPlayer captureIdle;
    if(fixedPose){
        const auto* idle=hero.find("Idle");if(!idle)throw std::runtime_error("Capture Idle clip missing");
        captureIdle.play(idle);
        // stable-v1 provenance: first render after a three-second scene settle,
        // HeroController disabled, Rigidbody2D frozen but simulated. Keep the
        // source player-triggered remask/reveal callbacks during the settle.
        game.setFrameCaptureActive(true,true);game.testFreezeEnemies=true;game.testInvulnerable=true;
        game.testPinnedHeroTriggers=true;
        game.flow.phase=hk3ds::RoomPhase::Playing;
        game.flow.camera={fixedPose->cameraX,fixedPose->cameraY};
        game.simulation.hero.position={fixedPose->heroX,fixedPose->heroY};
        game.simulation.hero.velocity={};game.simulation.hero.actor=hk3ds::Actor::Idle;
        // stable-v1/stable-room-state.json: right; HeroLight scale is (-3,3,1).
        game.simulation.hero.facingRight=true;
        hk3ds::InputLatch neutral;
        const hk3ds::Vec2 emitterCamera{fixedPose->cameraX,fixedPose->cameraY};
        game.ambientParticles.prewarm(emitterCamera);
        for(unsigned i=0;i<180;++i)game.advance(hk3ds::tuning::controlStep,neutral,&emitterCamera);
    }
    // Test-only start pose: the run plays normally from here (tape input, live enemies), hero invulnerable.
    if(const auto* start=platform.startPose()){
        game.testInvulnerable=!start->mortal;game.simulation.hero.transitionInvincible=false;
        // A mortal start also fills Soul, so a test can focus at once (Baldur Shell blocks need a focus).
        if(start->mortal)game.simulation.hero.vitals.soul=game.simulation.hero.vitals.maxSoul;
        // The gate entry (Entering) would walk the hero back from the gate: start already in play, as the fixed pose does.
        game.flow.phase=hk3ds::RoomPhase::Playing;
        game.flow.fadeIn(0.f);
        if(game.flow.transitionFade()>0.f)throw std::runtime_error("Start pose retained gate fade");
        auto& h=game.simulation.hero;
        h.controlEnabled=h.inputEnabled=h.gravityEnabled=true;h.actor=hk3ds::Actor::Idle;
        h.position={start->heroX,start->heroY};h.velocity={};h.facingRight=true;
        game.flow.camera={start->cameraX,start->cameraY};
    }
#ifndef HKPSP_DIAG
    const auto replayPath=platform.inputReplay();
    if(!surveying&&!fixedPose&&!replayPath.empty()){
#ifndef __PSP__
        if(platform.stateTraceInterval()){
            std::ifstream input(replayPath,std::ios::binary);
            std::vector<unsigned char> bytes(12+32768*12+1);
            input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
            bytes.resize(static_cast<std::size_t>(input.gcount()));
            if(!input.eof()||bytes.size()<8||std::memcmp(bytes.data(),"HKIR0001",8)||!replay.loadBytes(bytes.data(),bytes.size()))
                throw std::runtime_error("Invalid diagnostic replay: "+replayPath);
            std::ofstream captured(platform.audioOutput()+"/replay-input.hkir",std::ios::binary);
            if(!captured.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())).flush())
                throw std::runtime_error("Cannot write diagnostic replay evidence");
        }else
#endif
        if(!replay.load(replayPath.c_str()))throw std::runtime_error("Input replay invalid: "+replayPath);
    }else if(frames&&!menus&&!surveying&&!fixedPose&&!replay.loadBytes(hk3ds::tutorialReplay,sizeof(hk3ds::tutorialReplay)))throw std::runtime_error("Built-in replay invalid");
    if(frames&&!menus&&!surveying&&!fixedPose&&replayPath.empty()){
#if (defined(HKPSP_PERF) || defined(HKPSP_CPU_ATTRIB)) && !defined(HKPSP_GPU_ATTRIB)
    // Optional ordinary-input tape. Invalid supplied data must never fall back.
    const auto tapePath=platform.path("perf-tape.hkir");
#else
    // Test-mode captures replay the same combat input without PERF disabling I/O.
    const auto tapePath=platform.path("residency-tape.hkir");
#endif
        if(auto* tape=std::fopen(tapePath.c_str(),"rb")){
            std::fclose(tape);if(!replay.load(tapePath.c_str()))throw std::runtime_error("Perf tape invalid");
            // Ordinary neutral settling matches the tutorial boot before measured combat.
            hk3ds::InputLatch neutral;neutral.sample(0,0,0);
            // Not through a control-locked cutscene a test save starts in: 780 ticks (13.0 s) ran Cutscene_Boss_Door's
            // 13.1 s mask sequence before frame 0, so its room check never saw the room (2026-12-04).
            // Nor after a test start pose: the run is meant to play from that spot. 13 s of settling beside a crawler
            // killed the hero and respawned it at the gate before frame 0 (Fury check, 2026-12-05).
            if(!game.monomon.locked()&&!platform.startPose())
                for(unsigned tick=0;tick<780;++tick)game.advance(hk3ds::tuning::controlStep,neutral);
        }
    }
#endif
#ifndef __PSP__
    if(const char* path=std::getenv("HKPSP_AUDIO_LOG");path&&!audioLog.file&&(audioLog.file=std::fopen(path,"w")))hk3ds::setFsmAudio(&audioLog);
    if(platform.waitForReplayControl()){
        if(!enteredSavedRoom||!replay.active())throw std::runtime_error("Replay boundary requires a restored room and tape");
        hk3ds::InputLatch neutral;
        const auto ready=[&]{const auto& actor=game.simulation.hero;
            return game.flow.phase==hk3ds::RoomPhase::Playing&&!game.flow.transition&&actor.controlEnabled&&
                actor.inputEnabled&&actor.contacts.ground&&actor.vitals.health>0;};
        unsigned settleTicks=0;
        while(!ready()){
            if(settleTicks==1800||game.flow.transition)
                throw std::runtime_error("Host replay entry never became playable: "+std::string(game.sceneName()));
            game.advance(hk3ds::tuning::controlStep,neutral);
            ++settleTicks;
        }
        if(platform.replaySpiritFixture()){
            if(!game.hasAbility(hk3ds::AbilityReward::VengefulSpirit)&&
               !game.collectAbility(hk3ds::AbilityReward::VengefulSpirit))
                throw std::runtime_error("Cannot prime replay spell fixture");
            game.simulation.hero.vitals.soul=33;
        }
        if(const auto phaseText=platform.replayClockPhase();!phaseText.empty()){
            std::size_t end=0;
            const double remainder=std::stod(phaseText,&end);
            if(end!=phaseText.size()||!std::isfinite(remainder)||remainder<0||remainder>=hk3ds::tuning::physicsStep)
                throw std::runtime_error("Invalid pre-Update replay clock phase: "+phaseText);
            game.simulation.frameTime.remainder=remainder;
        }
        const auto position=game.simulation.hero.position;
        std::cout<<"Host replay ready: "<<game.sceneName()<<" after "<<settleTicks<<" neutral updates; hero="
            <<position.x<<','<<position.y<<std::endl;
        if(const auto fixturePath=platform.replayStartPath();!fixturePath.empty()){
            std::ifstream fixture(fixturePath);
            std::string room,actor,extra;
            hk3ds::Vec2 start{},velocity{};
            int facing=0,health=0,soul=0,geo=0,spell=0,dash=0,walljump=0;
            auto& hero=game.simulation.hero;
            if(!(fixture>>room>>start.x>>start.y>>velocity.x>>velocity.y>>actor>>facing>>health>>soul>>geo>>spell>>dash>>walljump)||
               (fixture>>extra)||room!=game.sceneName()||actor!="idle"||
               !std::isfinite(start.x)||!std::isfinite(start.y)||velocity.x!=0||velocity.y!=0||
               facing<0||facing>1||health!=hero.vitals.health||soul!=hero.vitals.soul||geo<0||unsigned(geo)!=game.geo||
               spell!=int(hero.abilities.spiritLevel())||dash!=int(hero.abilities.dash)||walljump!=int(hero.abilities.wallJump))
                throw std::runtime_error("Incompatible grounded replay fixture: "+fixturePath);
            hero.position=start;hero.velocity=velocity;hero.actor=hk3ds::Actor::Idle;hero.facingRight=facing!=0;
            std::ofstream matched(platform.audioOutput()+"/fixture-start.tsv");
            matched<<std::setprecision(9)<<room<<'\t'<<hero.position.x<<'\t'<<hero.position.y<<'\t'
                <<hero.velocity.x<<'\t'<<hero.velocity.y<<'\t'<<actor<<'\t'<<hero.facingRight<<'\t'
                <<hero.vitals.health<<'\t'<<hero.vitals.soul<<'\t'<<game.geo<<'\t'<<hero.abilities.spiritLevel()<<'\t'
                <<hero.abilities.dash<<'\t'<<hero.abilities.wallJump<<'\n';
            if(!matched)throw std::runtime_error("Cannot write grounded replay fixture evidence");
        }
    }
#endif
#ifndef __PSP__
    std::vector<float> unscaledDeltas;
    if(const auto path=platform.replayUnscaledDeltas();!path.empty()){
        std::ifstream values(path);
        float value;
        while(values>>value){
            if(!std::isfinite(value)||value<0||unscaledDeltas.size()==replay.total())
                throw std::runtime_error("Invalid replay unscaled delta or excess samples");
            unscaledDeltas.push_back(value);
        }
        if(!values.eof()||unscaledDeltas.size()!=replay.total()||unscaledDeltas.empty())
            throw std::runtime_error("Replay needs one unscaled delta per tape Update");
    }
#endif
    HKPSP_DIAG_ONLY(diag::start(game);)
    struct Source {hk3ds::InputReplay* replay;Platform* platform;hk3ds::TutorialSession* game;
        GameplayMenuGuard* guard;bool neutral;unsigned steps=0;bool autofight=false;};
    Source source{&replay,&platform,&game,menus?&menus->guard:nullptr,menus&&menus->replay.active()};hk3ds::InputLatch input;
    source.autofight=platform.autofight();
    std::map<std::uint32_t,unsigned> surveyOrdinals;
    struct SurveyLifetimeContext { decltype(surveyObjectState)* states; unsigned* frame; hk3ds::TutorialSession* game; std::map<std::uint32_t,unsigned>* ordinals; };
    SurveyLifetimeContext lifetime{&surveyObjectState,&source.steps,&game,&surveyOrdinals};
    if(surveying){
        game.roomFsms.observeLifetime(&lifetime,[](void* context,std::uint32_t owner,std::uint32_t spawner,[[maybe_unused]] std::uint32_t parent,bool spawn){
            auto& trace=*static_cast<SurveyLifetimeContext*>(context);
            const auto key=std::make_pair(std::string(trace.game->sceneName()),owner);
            auto& state=(*trace.states)[key];
            if(spawn){state.spawned=true;state.spawnFrame=*trace.frame;state.spawner=spawner;state.ordinal=++(*trace.ordinals)[spawner];}
            else {state.despawned=true;state.despawnFrame=*trace.frame;}
        });
    }
    input.bindSource(&source,[](void* context,hk3ds::InputLatch& latch){
        HKPSP_PROFILE(const auto inputRunStart=perf::runClock(perf::gameThread);const auto inputStart=perf::now();)
        auto& s=*static_cast<Source*>(context);++s.steps;
        if(s.autofight)autofightInput(*s.game,s.steps,latch);
        else if(s.replay->active())s.replay->sample(latch,s.game->shopMenuOpen());
        else {const auto i=s.neutral?hk3ds::Input{}:s.platform->poll();latch.sample(i.x,i.y,s.guard?s.guard->filter(i.held):i.held);}
        HKPSP_PROFILE(const auto elapsed=perf::now()-inputStart;
            perf::current[perf::Input]+=elapsed;perf::inputRun+=perf::runClock(perf::gameThread)-inputRunStart;
            // Input is subtracted from Simulation; exclude it from parent probes too.
            if(hk3ds::performanceObservation.row)hk3ds::performanceObservation.simulationAccounted+=elapsed;)
    });
    DrawList list;list.textures=&textures;list.roomTiles=&roomTiles;
    // A PSP-1000 has no free piece left for more after a dozen rooms; take the usual need while the heap is still whole.
    list.quads.reserve(1024);
    TextCanvas textCanvas(list,hudArt);
    textCanvas.setRegionTitleArt(regionTitleArt);
    textCanvas.setMenuArrowPage(menuPage);
    if(!game.bindLore(platform.path("lore-tablets.bin").c_str()))
        throw std::runtime_error("Native lore binding failed");
    textCanvas.prepareLore(game.loreBank);
    textCanvas.setShopIcons(slyShopArt.icons);
#ifdef __PSP__
    // Canvas keeps only the fill texel coordinates; GE uses the packed payload.
    for(unsigned i=0;i<hudArt.fonts.pageCount;++i)
        std::vector<unsigned char>().swap(textures[fontPage+i].indices);
#endif
    if(!enteredSavedRoom)preload("Tutorial_01",true);
#ifdef HKPSP_SIM_TRACE
    // Host work counts only: a zero clock deliberately supplies no timing data.
    std::unique_ptr<FILE,decltype(&std::fclose)> simulationCounts(
        std::fopen((platform.audioOutput()+"/simulation-counts.csv").c_str(),"wb"),&std::fclose);
    if(!simulationCounts)throw std::runtime_error("Cannot open simulation counts");
    std::fprintf(simulationCounts.get(),"frame,bodies,collider_visits,combat_tests,decor_tests,decor_particles,ambient_slots,decor_emission_slots,state_hash_lo,state_hash_hi,state_leaves,decor_terrain_tests,decor_terrain_queries,sim_us_decor,sim_us_ambient,sim_us_hero,sim_us_enemies,sim_us_flow,sim_us_particles,sim_us_schedule,sim_us_physics_callbacks,sim_us_contacts,sim_us_combat,sim_us_snapshot,sim_us_world,sim_us_interactions,sim_us_session,sim_us_observe,sim_us_shade,sim_us_spirits,sim_us_geo_contact,sim_us_enemy_contacts\n");
#endif
#ifdef HKPSP_PERF
    // Opt-in functional evidence. Hash after perf::end(), outside all measured
    // phases; never enable this marker for PSP-3000 timing acceptance.
    auto* stateMarker=std::fopen(platform.path("simulation-state.cfg").c_str(),"rb");
    const bool stateHashRequested=stateMarker!=nullptr;
    if(stateMarker)std::fclose(stateMarker);
#endif
#ifndef __PSP__
    const unsigned stateInterval=platform.stateTraceInterval();
    unsigned stateTick=0;
    double scaledGameTime=0;
    std::ofstream stateTrace,clockTrace,dispatchTrace,lifetimeTrace;
    struct DispatchTraceContext { const Source& source; std::ofstream& stream; } dispatchContext{source,dispatchTrace};
    struct LifetimeTraceContext {
        const Source& source;
        std::ofstream& stream;
        std::unordered_map<std::uint32_t,unsigned> ordinals;
        std::unordered_map<std::uint32_t,std::pair<std::uint32_t,unsigned>> live;
    } lifetimeContext{source,lifetimeTrace,{},{}};
    if(stateInterval){
        stateTrace.open(platform.audioOutput()+"/state.jsonl",std::ios::binary);
        clockTrace.open(platform.audioOutput()+"/clock.tsv",std::ios::binary);
        dispatchTrace.open(platform.audioOutput()+"/fsm-dispatch.tsv",std::ios::binary);
        lifetimeTrace.open(platform.audioOutput()+"/spawn-lifetime.tsv",std::ios::binary);
        if(!stateTrace||!clockTrace||!dispatchTrace||!lifetimeTrace)throw std::runtime_error("Cannot open host trace");
        lifetimeTrace<<"update\towner\tparent\tspawner\tordinal\tevent\n";
        game.roomFsms.observeLifetime(&lifetimeContext,[](void* context,std::uint32_t owner,
                std::uint32_t spawner,[[maybe_unused]] std::uint32_t parent,bool spawn){
            auto& trace=*static_cast<LifetimeTraceContext*>(context);
            const auto prior=trace.live.find(owner);
            if(prior!=trace.live.end()){
                trace.stream<<trace.source.steps<<'\t'<<owner<<'\t'<<parent<<'\t'<<prior->second.first
                    <<'\t'<<prior->second.second<<"\tdespawn\n";
                trace.live.erase(prior);
            }
            if(spawn){
                const auto ordinal=++trace.ordinals[spawner];
                trace.live.emplace(owner,std::make_pair(spawner,ordinal));
                trace.stream<<trace.source.steps<<'\t'<<owner<<'\t'<<parent<<'\t'<<spawner<<'\t'<<ordinal<<"\tspawn\n";
            }
        });
        dispatchTrace<<"update\towner\tfsm\tevent\n";
        game.roomFsms.observeDispatch(&dispatchContext,[](void* context,const hk3ds::FsmInstance& fsm,const char* event){
            auto& trace=*static_cast<DispatchTraceContext*>(context);
            if(trace.source.steps)
                trace.stream<<trace.source.steps<<'\t'<<fsm.owner()<<'\t'<<std::quoted(fsm.name())<<'\t'<<std::quoted(event)<<'\n';
        });
        stateTrace<<"{\"diagnostic_schema\":1,\"source\":\"port\",\"complete\":false,\"hero_flags\":true}\n"<<std::setprecision(9)<<std::boolalpha;
        clockTrace<<"frame\tupdateTime\tgameTime\tfixedDeltaTime\tfixedSteps\n"<<std::setprecision(17);
    }
#endif
    // Opt-in parity evidence only; ordinary captures and hardware timings do no
    // hashing or trace I/O. Compare logical draws before backend grade variants.
    std::unique_ptr<FILE,decltype(&std::fclose)> parity(nullptr,&std::fclose);
    if(frames)if(auto* marker=std::fopen(platform.path("gpu-parity.cfg").c_str(),"rb")){
        std::fclose(marker);
#ifdef HKPSP_GPU_ATTRIB
        const auto name=std::string(gpu::config().name)+"-parity.csv";
#else
        const std::string name="simulation-parity.csv";
#endif
        parity.reset(std::fopen((platform.audioOutput()+"/"+name).c_str(),"wb"));
        if(!parity)throw std::runtime_error("Cannot open simulation parity trace");
        std::fprintf(parity.get(),"frame,control_steps,seed,seconds,hero_x,hero_y,camera_x,camera_y,quads,draw_hash\n");
    }
    // main.cpp:1611-1625,2349-2359: committed vitals/Geo, retry epoch,
    // shared HUD clocks advanced only by elapsed scaled simulation time.
    const auto hudSnapshot=[&](){const auto& h=game.simulation.hero;
        return hk3ds::HudSnapshot::from(h.vitals,game.geo,h.focus==hk3ds::FocusPhase::Draining,game.shade.recovering());};
    hk3ds::HudPresentation hud;
    const auto resetHud=[&](){hud.reset(hudSnapshot(),fixedPose||game.playerData().get("firstGeo"));};
    resetHud();
    HudTextCache hudText;
    unsigned hudEpoch=game.audioEpoch;float hudSeconds=game.levelSeconds(),hudClock=0;
    std::unique_ptr<AudioScene> audio;
    // Fixed-pose captures are a silent visual fixture with no gameplay input.
    if(!fixedPose&&!surveying&&!platform.audioOutput().empty())audio=std::make_unique<AudioScene>(platform,frames!=0&&platform.audioDiagnostics());
    const auto applyMenuVolumes=[&]{
        if(audio&&menus){
            const auto& settings=menus->state.pause.settings;
            audio->volumes(settings.musicVolume,settings.soundVolume,settings.masterVolume);
        }
    };
    applyMenuVolumes();
    const auto eventCounter=[&]()->unsigned{
        const auto& heroState=game.simulation.hero;
        switch(captureEvent){
            case CaptureEvent::Break: return game.roomBreakables.brokenCount();
            case CaptureEvent::Damage: return heroState.redDamageSerial;
            case CaptureEvent::Cast: return heroState.spellSerial;
            default: return 0;
        }
    };
    bool capturedEvent=false,pendingEvent=false;
    for(unsigned frame=0;(!frames||frame<frames)&&(!menus||menus->available(frames));++frame){
        captureEventThisFrame=pendingEvent;
        pendingEvent=false;
        const bool watchEvent=!capturedEvent&&captureEvent!=CaptureEvent::None;
        const unsigned beforeEvent=watchEvent?eventCounter():0;
#ifndef __PSP__
        // Some warrior ghosts leave without the lantern (No Eyes: Ghost Warrior NPC / FSM / Check reads hasLantern).
        if(surveying&&frame&&surveyWalks[frame].dream)game.setPlayerData("hasLantern",1);
#endif
        if(surveying&&frame)loadScene(roomSurvey[frame],true,surveyWalks[frame].fight,surveyWalks[frame].dream);
        const auto* surveyPose=surveying&&surveyWalks[frame].pinned?&surveyWalks[frame]:nullptr;
        unsigned surveyEntryTicks=0;
        if(surveying){
            namespace mask=hk3ds::monomon_mask_data;
            constexpr unsigned maxEntryTicks=600;
            constexpr float step=float(hk3ds::tuning::controlStep);
            constexpr auto maskDisappear=mask::bodySprite[std::size(mask::bodySprite)-1].time;
            constexpr auto maskCaptureTick=unsigned((maskDisappear-step*.5f)/step);
            const bool maskCinematic=!std::strcmp(game.sceneName(),"Cutscene_Boss_Door");
            hk3ds::InputLatch neutral;
            hk3ds::SavedPlayerData isolatedMaskProgress;
            while(game.credits.blankerAlpha()>0||game.flow.transitionFade()>0||game.flow.deathFade()>0||
                  (!frame&&game.flow.phase!=hk3ds::RoomPhase::Playing)||
                  (maskCinematic&&surveyEntryTicks<maskCaptureTick)){
                if(surveyEntryTicks==maxEntryTicks||game.flow.transition)
                    throw std::runtime_error("Room survey entry did not clear: "+std::string(game.sceneName()));
                if(!frame)game.advance(step,neutral);
                else if((game.flow.phase==hk3ds::RoomPhase::DoorArrival||game.flow.phase==hk3ds::RoomPhase::SideArrival)&&
                        !game.monomon.locked())
                    game.flow.update(step,game.simulation,terrain.world(),&terrain,step,false,&hero);
                else game.flow.advanceArrivalFade(step);
                if(maskCinematic){
                    game.monomon.update(step,game.simulation.hero,neutral.consume(),isolatedMaskProgress,false);
                    if(game.monomon.transition())throw std::runtime_error("Room survey missed the visible mask cinematic");
                }
                ++surveyEntryTicks;
            }
            if(maskCinematic){
                game.flow.camera={mask::rootX[0].d,mask::rootY[0].d};
                bool hasMaskBody=false;
                for(unsigned index=0;index<room.draws.size();++index){
                    auto& draw=room.draws[index];
                    game.monomon.present(draw);
                    if(draw.owner>=mask::ownerBase&&draw.owner<mask::ownerBase+24&&draw.values[10]>0)
                        hasMaskBody=true;
                    room.cameraBounds[index]=hk3ds::roomCameraBounds(room.atlas.sprites[draw.sprite],draw,screenWidth,screenHeight);
                }
                if(!hasMaskBody)throw std::runtime_error("Room survey mask body is missing");
                roomIndex.emplace(room,terrain,dynamics,plants,grass,game.roomAmbient,&particles,&roomTiles,&worldActorArt,platform.roomGeEnabled(),
                              &game.fsmAnimation(),game.stalactiteCount&& !std::strcmp(game.sceneName(),"Fungus1_28"),&game.roomBreakables,&game.roomFsms);
            }
            // Diagnostic walk or placement (survey only): same control step as the entry loop; normal play never reaches here.
            if(surveyPose){
                const hk3ds::Vec2 position{surveyPose->x,surveyPose->y};
                game.setFrameCaptureActive(true,true);
                game.testPinnedHeroTriggers=true;
                game.flow.phase=hk3ds::RoomPhase::Playing;
                game.flow.camera=position;
                game.simulation.hero.position=position;
                game.simulation.hero.velocity={};
                game.simulation.hero.facingRight=true;
                for(unsigned tick=0;tick<surveyPose->ticks;++tick){
                    game.advance(step,neutral,&position);
                    if(game.flow.transition)throw std::runtime_error("Room survey pose left the scene: "+std::string(game.sceneName()));
                }
                game.setFrameCaptureActive(false);
                game.testPinnedHeroTriggers=false;
#ifndef __PSP__
            }else if(frame&&surveyWalks[frame].button){
                // Mechanics check: stand at the named object and use it the way a player does, then idle; the FSM
                // trace (HKPSP_FSM_TRACE) and the last frame show what happened.
                const auto& walk=surveyWalks[frame];
                game.testInvulnerable=true;game.flow.phase=hk3ds::RoomPhase::Playing;
                auto& h=game.simulation.hero;
                h.controlEnabled=h.inputEnabled=h.gravityEnabled=true;h.actor=hk3ds::Actor::Idle;h.velocity={};
                std::uint32_t target=0;float tx=0,ty=0;
                // "@x;y": a native object without a room FSM (bench, stag): stand at that world position.
                if(walk.act[0]=='@'&&std::sscanf(walk.act+1,"%f;%f",&tx,&ty)==2){}
                else if(!game.roomFsms.objectNamed(walk.act,target,tx,ty)){
                    std::cout<<"act: objects:";
                    for(const auto& o:game.roomFsms.objects())if(o.collider)std::cout<<" ["<<o.name<<"]";
                    std::cout<<"\n";
                    throw std::runtime_error("act: no active object named "+std::string(walk.act)+" in "+game.sceneName());
                }
                const float offset=walk.button=='u'?0.f:walk.button=='d'?1.5f:1.2f;
                // An object with a collider: the hero stands with its feet on the collider's top (a thin range strip on
                // the floor, as at the toll machines); centring the hero on it put the feet inside the floor below.
                // Otherwise the hero drops onto the object from 1.5 above (an inspect region over the floor).
                float lift=1.5f;
                if(const auto* o=target&&walk.button=='u'?game.roomFsms.object(target):nullptr;o&&o->collider){
                    const auto b=hk3ds::RoomFsms::colliderBounds(*o);
                    if(b.right>b.left&&b.top>b.bottom){const auto body=hk3ds::bodyBounds({0,0});ty=b.top-body.bottom+.02f;tx=(b.left+b.right)*.5f;lift=0;}
                }
                h.position={tx-offset,ty+lift};h.facingRight=true;
                std::cout<<"act: "<<walk.act<<" owner "<<target<<" at "<<tx<<","<<ty<<" button "<<walk.button<<"\n";
                hk3ds::InputLatch actInput;
                std::unique_ptr<FILE,decltype(&std::fclose)> actTrace(nullptr,&std::fclose);
                if(const char* path=std::getenv("HKPSP_FSM_TRACE"))actTrace.reset(std::fopen(path,"w"));
                std::map<std::pair<std::uint32_t,std::string>,std::string> actLast;
                const auto traceStates=[&](unsigned tick){
                    if(!actTrace)return;
                    game.roomFsms.eachFsmState([&](std::uint32_t owner,const char* fsm,const char* state){
                        auto& last=actLast[{owner,fsm?fsm:""}];
                        if(state&&last!=state){last=state;const auto* o=game.roomFsms.object(owner);
                            std::fprintf(actTrace.get(),"%u\tstate\t%u:%s\t%s\t%s\n",tick,owner,o?o->name:"",fsm?fsm:"",state);}
                    });
                };
                traceStates(0);
                hk3ds::InputLatch settleInput;
                settleInput.sample(0,0,0);
                for(unsigned tick=0;tick<30;++tick)game.advance(step,settleInput);
                std::vector<std::pair<unsigned,char>> actionEvents;
                if(walk.sequence[0]){
                    unsigned at=0;
                    const std::string script=walk.sequence;
                    std::size_t begin=0;
                    while(begin<=script.size()){
                        const std::size_t end=script.find(',',begin);
                        const std::string token=script.substr(begin,end==std::string::npos?std::string::npos:end-begin);
                        if(token.rfind("wait",0)==0)at+=static_cast<unsigned>(std::strtoul(token.c_str()+4,nullptr,10));
                        else if(token.size()==1&&std::strchr("audsijlrf",token[0])){actionEvents.emplace_back(at,token[0]);at+=30;}
                        if(end==std::string::npos)break;
                        begin=end+1;
                    }
                }
                for(unsigned tick=0;tick<walk.wait;++tick){
                    float ax=0,ay=0;std::uint16_t held=0;
                    char action=walk.button;
                    for(const auto& event:actionEvents)if(event.first<=tick)action=event.second;
                    if(walk.sequence[0]&&actionEvents.size()&&tick<actionEvents.front().first)action=0;
                    unsigned actionTick=0;
                    for(const auto& event:actionEvents)if(event.first<=tick)actionTick=tick-event.first;
                    if((action=='a'||action=='s')&&tick%24==0){h.position={tx-offset,ty+lift};h.velocity={};h.facingRight=true;}
                    if((action=='a'||action=='s')&&(!walk.sequence[0]||actionTick<2)){
                        // Keep within nail reach (recoil pushes the hero back after each hit).
                        const float dx=tx-h.position.x;
                        if(std::fabs(dx)>1.4f)ax=dx>0?1.f:-1.f;
                        else if(tick<480&&tick%24<2)held=hk3ds::Attack;
                        if(action=='s')ay=1;
                    }else if(walk.sequence[0]&&action=='u'&&actionTick<4)ay=1;
                    else if(walk.sequence[0]&&action=='d'&&actionTick<4)ay=-1;
                    else if(!walk.sequence[0]&&action=='u'&&actionTick<4)ay=1;
                    else if(!walk.sequence[0]&&action=='d'&&actionTick<90)held=hk3ds::Dream;
                    if(walk.sequence[0]&&action=='a'&&actionTick<2)held=hk3ds::Attack|hk3ds::Jump;
                    if(walk.sequence[0]&&action=='j'&&actionTick<2)held=hk3ds::Jump;
                    // f: hurt, with Soul and the "hold to focus" hint up, then the button held for 180 steps.
                    if(walk.sequence[0]&&action=='f'){
                        if(actionTick==0){h.vitals.health=std::max(1,h.vitals.maxHealth-1);h.vitals.soul=h.vitals.maxSoul;
                            game.prompts.remind(hk3ds::TutorialReminder::Focus);}
                        if(actionTick>=30&&actionTick<210)held=hk3ds::Focus;
                    }
                    if(walk.sequence[0]&&action=='i'&&actionTick<2)held=hk3ds::Down;
                    if(walk.sequence[0]&&(action=='l'||action=='r'))ax=action=='l'?-1.f:1.f;  // walk until the next token
                    if(walk.sequence[0]&&(action=='u'||action=='i')){
                        h.position.x=tx-offset;
                        h.velocity={};
                        h.facingRight=true;
                    }
                    if(!walk.sequence[0]){
                        if(walk.button=='u'&&tick>=10&&tick<14)ay=1;
                        if(walk.button=='u'&&tick>=90&&tick<450&&tick%60<2)held=hk3ds::Jump;
                        if(walk.button=='d'&&tick>=10&&tick<100)held=hk3ds::Dream;
                    }
                    actInput.sample(ax,ay,held);
                    game.advance(step,actInput);
                    traceStates(tick+1);
                    if(actTrace&&tick%10==0)std::fprintf(actTrace.get(),"%u\thero\t%.3f\t%.3f\t%.2f\tgravity %d\tcontrol %d\tground %d\tanim %d\tfocus %d\thealth %d\thint %d %.2f\n",tick+1,h.position.x,h.position.y,h.velocity.y,int(h.gravityEnabled),int(h.controlEnabled),int(h.contacts.ground),int(h.animationControl),int(h.focus),h.vitals.health,int(game.prompts.reminder()),game.prompts.alpha());
                    if(game.flow.transition){
                        std::cout<<"act: room change at step "<<tick<<" to "<<game.flow.transition->scene<<"\n";
                        break;
                    }
                }
                game.roomFsms.eachFsmState([&](std::uint32_t owner,const char* fsm,const char* state){
                    if(owner==target)std::cout<<"act: end "<<(fsm?fsm:"")<<" = "<<(state?state:"")<<"\n";});
                if(const auto* o=game.roomFsms.object(target)){const auto b=hk3ds::RoomFsms::colliderBounds(*o);std::cout<<"act: target collider "<<b.left<<","<<b.bottom<<" - "<<b.right<<","<<b.top<<" on "<<o->colliderOn<<" hero "<<h.position.x<<","<<h.position.y<<" geo "<<game.geo<<"\n";}
#endif
            }else if(frame&&(surveyWalks[frame].side||surveyWalks[frame].place||surveyWalks[frame].stimulus||surveyWalks[frame].fight)){
                const auto& walk=surveyWalks[frame];
                hk3ds::InputLatch walkInput;
                if(walk.place){
                    // Settle 30 control ticks (0.5 s) on the floor after placement with neutral input.
                    game.simulation.hero.position.x=walk.x;
                    if(walk.placeY)game.simulation.hero.position.y=walk.y;
                    game.simulation.hero.velocity={};
                    for(unsigned tick=0;tick<30;++tick){
                        walkInput.sample(0.f,0,0);
                        game.advance(step,walkInput);
                        if(game.flow.transition)throw std::runtime_error("Room survey placement left the scene: "+std::string(game.sceneName()));
                    }
                }
                unsigned ticks=walk.stimulus?900:walk.fight?walk.wait:walk.ticks+walk.wait;
                if(walk.fight){
                    // As the start pose: in play, hero under control (a gate arrival would hold control off).
                    game.testInvulnerable=!surveyMortal;game.flow.phase=hk3ds::RoomPhase::Playing;
                    if(surveyMortal)game.simulation.hero.transitionInvincible=false;  // the skipped gate arrival clears it in play
                    auto& h=game.simulation.hero;
                    h.controlEnabled=h.inputEnabled=h.gravityEnabled=true;h.actor=hk3ds::Actor::Idle;h.velocity={};
#ifndef __PSP__
                    // The gate arrival walk is skipped, so step inward from a side entry as that walk would (up to 8
                    // units): from the Colosseum's left1 the hero would drop straight into the floor exit below.
                    if(const auto* entry=game.flow.entryGate()){
                        const float inward=!std::strncmp(entry->name,"left",4)?1.f:!std::strncmp(entry->name,"right",5)?-1.f:0.f;
                        const auto nearGate=[&]{auto b=hk3ds::bodyBounds(h.position);b.left-=1.5f;b.right+=1.5f;b.bottom-=3.f;b.top+=1.f;
                            for(const auto& g:activeScene.rules.gates){if(g.scene[0]&&hk3ds::roomOverlap(b,g.trigger))return true;}
                            return false;};
                        for(int i=0;inward!=0.f&&i<32&&nearGate();++i)h.position.x+=.25f*inward;
                    }
#endif
                }
#ifndef __PSP__
                bool enteringArena=walk.fight,haveFloor=false;hk3ds::Vec2 lastFloor{};unsigned floorResets=0;
                unsigned entrySteps=0;
#endif
#ifndef __PSP__
                int surveyHealth=game.simulation.hero.vitals.health;
                struct SurveyTouch{unsigned steps=0,open=0;int damage=-2;std::string state;};
                std::map<std::string,SurveyTouch> surveyTouches;
#endif
                for(unsigned tick=0;tick<ticks;++tick){
                    if(surveyStorageLimit){
                        surveyState<<"{\"frame\":"<<tick<<",\"scene\":"<<std::quoted(game.sceneName())
                                   <<",\"objects\":{},\"coverage\":{\"storage_limit\":true}}\n";
                        if(!surveyState)throw std::runtime_error("Survey state report write failed");
                        break;
                    }
                    if(walk.stimulus){
                        auto safeBounds=hk3ds::bodyBounds(game.simulation.hero.position);
                        // Stop the room stimulus before a gate can consume the next control tick.
                        safeBounds.left-=1.f;safeBounds.right+=1.f;
                        safeBounds.bottom-=1.f;safeBounds.top+=1.f;
                        bool nearGate=false;
                        const auto& surveyRules=!std::strcmp(game.sceneName(),"Tutorial_01")?rules:activeScene.rules;
                        for(const auto& gate:surveyRules.gates)
                            if(&gate!=game.flow.entryGate()&&gate.scene[0]&&hk3ds::roomOverlap(safeBounds,gate.trigger)){nearGate=true;break;}
                        if(nearGate){
                            surveyState<<"{\"frame\":"<<tick<<",\"scene\":"<<std::quoted(game.sceneName())
                                       <<",\"objects\":{},\"coverage\":{\"stimulus_stopped_at_gate\":true}}\n";
                            if(!surveyState)throw std::runtime_error("Survey state report write failed");
                            break;
                        }
                    }
                    float axis=walk.stimulus?(tick<180?-1.f:tick<360?1.f:0.f)
                                             :(tick<walk.ticks?float(walk.side):0.f);
                    std::uint16_t held=walk.stimulus&&tick>=360&&tick<420?hk3ds::Jump:
                                       walk.stimulus&&tick>=420&&tick<480?hk3ds::Attack:0;
                    if(walk.fight){
#ifndef __PSP__
                        float centre=0;
                        if(enteringArena&&game.roomFsms.arenaEntryTarget(centre)&&
                           std::fabs(centre-game.simulation.hero.position.x)>.5f){
                            walkInput.sample(centre>game.simulation.hero.position.x?1.f:-1.f,0,0);
                            ++entrySteps;
                        }else{
                            enteringArena=false;
                            autofightInput(game,tick-entrySteps,walkInput,walk.dream);
                        }
#ifndef __PSP__
                        // The bot teleports next to targets and does not jump pits: falling into a gate below (the drop gate
                        // under the Vengefly King's arena in Fungus1_20_v02), the hero goes back to the last floor it stood on
                        // away from gates, so the fight is not ended by a room change. Side gates are left alone.
                        auto& fh=game.simulation.hero;
                        const auto pitBelow=[&]{auto b=hk3ds::bodyBounds(fh.position);b.bottom-=.5f;
                            for(const auto& g:activeScene.rules.gates){if(g.scene[0]&&!g.unavailable&&g.trigger.top<fh.position.y&&hk3ds::roomOverlap(b,g.trigger))return true;}
                            return false;};
                        const auto nearGate=[&]{auto b=hk3ds::bodyBounds(fh.position);b.left-=3.f;b.right+=3.f;b.bottom-=3.f;b.top+=3.f;
                            for(const auto& g:activeScene.rules.gates){if(g.scene[0]&&hk3ds::roomOverlap(b,g.trigger))return true;}
                            return false;};
                        if(fh.contacts.ground&&!nearGate())lastFloor=fh.position,haveFloor=true;
                        if(!haveFloor)lastFloor=fh.position,haveFloor=true;
                        if(fh.velocity.y<0&&pitBelow()){if(!floorResets++)std::cout<<"autofight: back to the floor at step "<<tick<<" from "<<fh.position.x<<","<<fh.position.y<<" to "<<lastFloor.x<<","<<lastFloor.y<<"\n";fh.position=lastFloor;fh.velocity={};}
#endif
#else
                        autofightInput(game,tick,walkInput,walk.dream);
#endif

                    }else{
#ifndef __PSP__
                        traceFsmStates(game,tick);
#endif
                        walkInput.sample(axis,0,held);
                    }

                    game.advance(step,walkInput);
#ifndef __PSP__
                    // HKPSP_MORTAL in a survey fight: every loss of health is reported and filled up again.
                    if(surveyMortal&&walk.fight){
                        {
                            // Everything whose collider touches the hero: its DamageHero amount and whether he could be hurt.
                            const auto& hero=game.simulation.hero;const auto body=hk3ds::bodyBounds(hero.position);
                            const bool open=!hero.testInvulnerable&&!hero.transitionInvincible&&hero.invulnerableTime<=0&&!hero.shadeDashing;
                            static const char* const boxes=std::getenv("HKPSP_BOX");  // <object name>: its collider while it is on
                            for(const auto& o:game.roomFsms.objects()){
                                if(o.destroyed||!o.active||!o.colliderOn)continue;
                                const auto c=hk3ds::RoomFsms::colliderBounds(o);
                                if(boxes&&!std::strncmp(o.name,boxes,std::strlen(boxes))&&game.roomFsms.surveyActive(o.owner))
                                    std::printf("box: %u %s #%u %.2f,%.2f..%.2f,%.2f at %.2f,%.2f hero %.2f,%.2f\n",tick,o.name,unsigned(o.owner),double(c.left),double(c.bottom),
                                        double(c.right),double(c.top),double(o.x),double(o.y),double(hero.position.x),double(hero.position.y));
                                if(!hk3ds::roomOverlap(body,hk3ds::Rect{c.left,c.bottom,c.right,c.top})||!game.roomFsms.surveyActive(o.owner))continue;
                                auto& t=surveyTouches[std::string(o.name)+" #"+std::to_string(o.owner)];++t.steps;t.open+=open;t.damage=std::max(t.damage,o.damageHero);
                            }
                            auto& self=surveyTouches[std::string("hero test ")+(hero.testInvulnerable?"1":"0")+" transition "+(hero.transitionInvincible?"1":"0")+" actor "+std::to_string(int(hero.actor))];
                            ++self.steps;self.open+=open;
                        }
                        auto& vitals=game.simulation.hero.vitals;
                        if(vitals.health<surveyHealth){
                            std::printf("hero hurt: %s step %u health %d -> %d at %.2f,%.2f\n",game.sceneName(),tick,int(surveyHealth),int(vitals.health),
                                double(game.simulation.hero.position.x),double(game.simulation.hero.position.y));
                            if(vitals.health>0)vitals.health=vitals.maxHealth;
                        }
                        surveyHealth=vitals.health;
                    }
#endif
                    if(game.flow.transition){
                        if(!walk.stimulus&&!walk.fight)throw std::runtime_error("Room survey walk left the scene: "+std::string(game.sceneName()));
                        if(walk.fight)std::cout<<"autofight: left the room at step "<<tick<<" hero "<<game.simulation.hero.position.x<<","<<game.simulation.hero.position.y<<" gate "<<game.flow.transition->name<<" -> "<<game.flow.transition->scene<<"\n";
                        surveyState<<"{\"frame\":"<<tick<<",\"scene\":"<<std::quoted(game.sceneName())
                                   <<",\"objects\":{},\"coverage\":{\"stimulus_stopped_at_gate\":true}}\n";
                        if(!surveyState)throw std::runtime_error("Survey state report write failed");
                        break;
                    }
#ifndef __PSP__
                    // HKPSP_AUTOFIGHT_STOP_HIT=N[:owner]: the fight ends 4 steps after hit N on that owner (default: on all
                    // owners together), so the frame drawn after the walk shows the enemy next to the hero.
                    if(walk.fight){
                        static const char* stopHit=std::getenv("HKPSP_AUTOFIGHT_STOP_HIT");
                        unsigned wanted=0,only=0;
                        if(stopHit&&std::sscanf(stopHit,"%u:%u",&wanted,&only)>=1&&wanted){
                            unsigned hits=0;
                            game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t id,bool,const hk3ds::CombatObject& body,const hk3ds::Vec2*,const hk3ds::Vec2*){
                                if(!only||id==only)hits+=unsigned(body.health.hits);});
                            if(hits>=wanted&&tick+5<ticks){ticks=tick+5;
                                std::cout<<"autofight: stop at hit "<<hits<<" step "<<tick<<"\n";}
                        }
                    }
                    if(walk.fight&&tick%60&&tick+1<ticks)continue;
#endif
                    surveyState<<"{\"frame\":"<<tick<<",\"scene\":"<<std::quoted(game.sceneName())<<",\"objects\":{";
                    std::string separator;
                    for(const auto& object:game.roomFsms.objects()){
#ifndef __PSP__
                        if(walk.fight&&!game.sceneEnemies.combatObject(object.owner))continue;
#endif
                        const auto* state=game.roomFsms.state(object.owner);
                        const float timeout=game.roomFsms.stateTimeout(object.owner);
                        const bool active=game.roomFsms.surveyActive(object.owner);
                        const float elapsed=game.roomFsms.stateElapsed(object.owner);
                        const auto key=std::make_pair(std::string(game.sceneName()),object.owner);
                        auto& history=surveyObjectState[key];

                        surveyState<<separator<<std::quoted(std::to_string(object.owner))<<":{\"kind\":"<<std::quoted(object.name)
                            <<",\"active\":"<<active<<",\"position\":["<<object.x<<","<<object.y
                            <<"],\"facing\":"<<(object.scaleX>=0)<<",\"velocity\":["<<object.vx<<","<<object.vy
                            <<"],\"collider_enabled\":"<<object.colliderOn<<",\"renderer_visible\":"<<object.shown()
                            <<",\"animation\":"<<std::quoted(object.clip)<<",\"fsm_states\":["<<std::quoted(state?state:"")
                            <<"],\"sets_velocity_x\":"<<(game.roomFsms.stateSetsHorizontalVelocity(object.owner) || game.roomFsms.stateWalkFacingConvention(object.owner)!=0)
                            <<",\"facing_convention\":"<<game.roomFsms.stateWalkFacingConvention(object.owner)
                            <<",\"fsm_events\":[],\"hp\":"<<object.hp<<",\"damage\":"<<object.damageHero
                            <<",\"damage_active\":"<<(object.damageHero>=0)
                            <<",\"parent\":"<<object.parent<<",\"spawner\":"<<(history.spawned?std::to_string(history.spawner):"null")
                            <<",\"spawn_ordinal\":"<<(history.spawned?std::to_string(history.ordinal):"null")
                            <<",\"spawn_frame\":"<<(history.spawned?std::to_string(history.spawnFrame):"null")
                            <<",\"despawn_frame\":"<<(history.despawned?std::to_string(history.despawnFrame):"null")
                            <<",\"fsm_state_age\":null,\"fsm_elapsed_seconds\":";
                        if(elapsed<0.f) surveyState<<"null";
                        else surveyState<<elapsed;
                        surveyState<<",\"fsm_timeout\":";
                        if(timeout<0.f) surveyState<<"null";
                        else surveyState<<timeout;
                        surveyState<<"}";
                        separator=",";
                    }
#ifndef __PSP__
                    surveyState<<"},\"authored_health\":{";
                    {
                        const char* comma="";
                        game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t owner,bool active,const hk3ds::CombatObject& body,
                                                                 const hk3ds::Vec2* position,const hk3ds::Vec2*){
                            surveyState<<comma<<'"'<<owner<<"\":["<<body.health.hp<<','<<body.health.dead<<','<<body.health.hits
                                <<','<<active<<','<<(position?position->x:0.f)<<','<<(position?position->y:0.f)
                                <<','<<(body.health.hp<=0&&game.roomFsms.reachedDeadEnd(owner))<<','<<game.roomFsms.mainReachedDeadEnd(owner)<<']';
                            comma=",";
                        });
                    }
                    surveyState<<"},\"unsupported\":[";
                    {
                        const auto writeJsonString=[&](const std::string& value){
                            surveyState<<'"';
                            for(const unsigned char character:value){
                                switch(character){
                                case '"':surveyState<<"\\\"";break;
                                case '\\':surveyState<<"\\\\";break;
                                case '\b':surveyState<<"\\b";break;
                                case '\f':surveyState<<"\\f";break;
                                case '\n':surveyState<<"\\n";break;
                                case '\r':surveyState<<"\\r";break;
                                case '\t':surveyState<<"\\t";break;
                                default:
                                    if(character<0x20){
                                        constexpr char hex[]="0123456789abcdef";
                                        surveyState<<"\\u00"<<hex[character>>4]<<hex[character&0xf];
                                    }else surveyState<<character;
                                }
                            }
                            surveyState<<'"';
                        };
                        const char* comma="";
                        for(const auto& miss:game.roomFsms.unsupported()){
                            surveyState<<comma;
                            writeJsonString(miss);
                            comma=",";
                        }
                    }
                    surveyState<<']';
#else
                    surveyState<<"},\"authored_health\":{}";
#endif
                    surveyState<<",\"coverage\":{\"room_objects\":"<<game.roomFsms.objects().size()<<"}";
                    if(!std::strcmp(game.sceneName(),"Fungus1_28")){
                        surveyState<<",\"stalactites\":[";
                        for(unsigned slot=0;slot<game.stalactiteCount;++slot){
                            const auto& hazard=game.stalactites[slot];
                            if(slot)surveyState<<',';
                            surveyState<<"{\"owner\":"<<hk3ds::TutorialSession::greenpathStalactiteOwners[slot]
                                <<",\"state\":"<<unsigned(hazard.state)<<",\"y\":"<<hazard.position.y<<'}';
                        }
                        surveyState<<"],\"combat_health\":{";
                        const char* delimiter="";
                        for(const auto& object:game.roomFsms.objects()){
                            const auto* body=game.sceneEnemies.combatObject(object.owner);
                            if(!body||!body->hasHealth)continue;
                            surveyState<<delimiter<<std::quoted(std::to_string(object.owner))
                                <<":{\"hp\":"<<body->health.hp<<",\"dead\":"<<body->health.dead<<'}';
                            delimiter=",";
                        }
                        surveyState<<'}';
                    }
                    surveyState<<"}\n";
                    if(!surveyState)throw std::runtime_error("Survey state report write failed");
                    if(surveyBuffer.atLimit())surveyStorageLimit=true;
                }
#ifndef __PSP__
                if(surveyMortal&&walk.fight)for(const auto& [name,t]:surveyTouches)
                    std::printf("hero touched: %s damage %d steps %u vulnerable %u\n",name.c_str(),t.damage,t.steps,t.open);
#endif
            }
        }
        bool quitToTitle=false;
        std::size_t mapRoom=hk3ds::savedMapRoomCount;
        if(menus){
            const auto ui=menus->pollUi(platform);
            const bool wasPaused=map.pauses();
            auto menuUi=ui;
            // main.cpp:2151: START does not open the pause menu while Jiji's door owns the hero.
            if(game.jijiDoor.controlsHero()||game.cityToll.controlsHero()||game.cityLift.controlsHero()||game.cityTransport.locked())
                menuUi.pressed&=~UiStart;
            const auto action=menus->state.update(menuUi);
            if(action==MenuState::Action::SettingsChanged){
                menus->saveSettings();applyMenuVolumes();
            }
            if(ui.selectHoldPressed||map.showsMap()||wasPaused)mapRoom=hk3ds::savedMapRoomIndex(game.sceneName());
            map.update(ui,menus->state.simulate()&&!game.flow.transition&&!game.shopMenuOpen()&&
                !game.cartographer.locked()&&!game.worldQuestDialogue.locked(),
                game.cartographer.progress.ownsMap(),mapRoom<hk3ds::savedMapRoomCount&&
                game.cartographer.progress.ownsArea(hk3ds::savedMapRoom(mapRoom).area));
            // Charms page: d-pad/nub move the grid (CharmsPage, as the 3DS Charms tab); Cross is Jump
            // and Circle (menu confirm, docs/psp/controls.md) toggles the selected charm. toggleCharm refuses
            // unless the player rests at a bench.
            if(map.view()==MapView::Charms){
                hk3ds::Input charmInput;
                charmInput.x=float(int(bool(ui.pressed&UiRight))-int(bool(ui.pressed&UiLeft)));
                charmInput.y=float(int(bool(ui.pressed&UiUp))-int(bool(ui.pressed&UiDown)));
                game.charmsPage.navigate(charmInput);
                if(ui.pressed&UiCircle)game.toggleCharm();
            }
            mapAtlas.setVisible(platform,textures,map.showsMap());
            regionalMapAtlas.setVisible(platform,textures,map.showsMap()&&
                (game.cartographer.progress.flags&hk3ds::CartographySave::regionalMaps)&&
                (map.view()!=MapView::Quick||mapRoom>=hk3ds::mapdata::roomCount));
            if(!menus->state.simulate()||map.pauses()||wasPaused){
                menus->guard.block(platform.poll().held);input.sample(0,0,0);
            }
            quitToTitle=action==MenuState::Action::QuitToTitle;
        }
        HKPSP_PROFILE(perf::begin();cpu::times={};cpu::runTimes={};cpu::drawCalls=0;)
#ifdef __PSP__
        platform.beginFrame();
#endif
        // Share phase boundaries with the coarse timer: a preemption between
        // separate clock reads must not become unattributed draw-list time.
        HKPSP_PROFILE(const auto drawStart=cpu::change(cpu::Prepare);)
#ifdef HKPSP_RENDER_PROBE
        cpu::focal=hk3ds::roomFocalLength(screenWidth,screenHeight);
#endif
        // main.cpp:2095,2270-2301,2477-2483: present the committed simulation.
        // Frame zero deliberately records startup before consuming the first tick.
        HKPSP_PHASE(Plants,if(!game.sceneActive())game.presentPlants();else game.presentRoomFsmAnimation());
        HKPSP_PHASE(Ambient,if(!game.sceneActive())game.roomAmbient.present(game.presentationTime(),game.levelSeconds());game.presentAmbient());
        HKPSP_PHASE(Decor,appendDecor(game));
        HKPSP_PROFILE(cpu::change(cpu::Particles);)
        HKPSP_PROFILE(perf::current[perf::SrcDecorParticles]=unsigned(game.decorEffects.visuals.draws.size());
            perf::current[perf::SrcAmbientParticles]=unsigned(game.ambientParticles.visuals.draws.size());)
        if(worldActorsAdmitted){
            particles.draws=game.decorEffects.visuals.draws;
            for(auto& draw:particles.draws)draw.sprite+=particleSprite;
            if(game.ambientEnabled())for(auto draw:game.ambientParticles.visuals.draws){
                if(game.ambientParticles.visuals.usesRoomTextures){
                    if(draw.sprite>=particleSprite)throw std::runtime_error("Room particle sprite outside room atlas");
                }else{
                    draw.sprite+=particleSprite;
                    if(!activeScene.defaultAmbient||activeScene.ambientZone==5)draw.sprite+=decorSprites;
                }
                particles.draws.push_back(draw);
            }
        }
        HKPSP_PROFILE(cpu::change(cpu::Prepare);)
        HKPSP_PHASE(Motion,terrain.presentMotion(room,game.presentationTime(),&game.roomFsms);
            if(room.switchAnimations)game.sceneWalls.presentVisuals(room,game.presentationTime());
            if(worldActorsAdmitted){
                const auto time=game.presentationTime();
                game.shamanPillar.present(time);
                game.cityCrestDust.present(time);
                worldActorArt.present(room,particles,game.worldActorBank(),[&](auto& draw){
                    game.townLift.presentDraw(draw,time);
                    game.jijiDoor.presentDraw(draw,time);
                    game.cityLift.presentDraw(draw,time);
                    game.cityCrest.presentDraw(draw,time);
                });
            });
        HKPSP_PROFILE(cpu::change(cpu::Particles);)
        if(!worldActorsAdmitted){
            const auto& decorBank=game.decorEffects.visuals.draws;
            const std::vector<hk3ds::RoomDraw> emptyAmbient;
            const auto& ambientBank=game.ambientEnabled()?game.ambientParticles.visuals.draws:emptyAmbient;
            const unsigned cut=unsigned(decorBank.size());
            struct ParticleKey {float layer,order,z;std::uint32_t owner;};
            static std::vector<ParticleKey> keys;
            keys.clear();keys.reserve(cut+ambientBank.size());
            const auto less=[](const ParticleKey& a,const ParticleKey& b){
                if(a.layer!=b.layer)return a.layer<b.layer;
                if(a.order!=b.order)return a.order<b.order;
                if(a.z!=b.z)return a.z>b.z;
                return a.owner<b.owner;
            };
            // Reuse only the permutation. Recheck every key by source index before merging.
            static std::vector<ParticleKey> ambientOrder;
            bool valid=ambientOrder.size()==ambientBank.size();
            if(valid)for(const auto& key:ambientOrder){
                const auto& v=ambientBank[key.owner].values;
                if(key.layer!=v[11]||key.order!=v[12]||key.z!=v[6]){valid=false;break;}
            }
            if(!valid){
                ambientOrder.clear();ambientOrder.reserve(ambientBank.size());unsigned rank=0;
                for(const auto& d:ambientBank)ambientOrder.push_back({d.values[11],d.values[12],d.values[6],rank++});
                std::sort(ambientOrder.begin(),ambientOrder.end(),less);
            }
            unsigned rank=0;
            for(const auto& d:decorBank)keys.push_back({d.values[11],d.values[12],d.values[6],rank++});
            std::sort(keys.begin(),keys.end(),less);
            // Merge backwards; owner breaks ties in original emission order.
            keys.resize(cut+ambientOrder.size());
            unsigned left=cut,right=unsigned(ambientOrder.size());
            while(right){
                auto next=ambientOrder[right-1];next.owner+=cut;
                if(left&&less(next,keys[left-1])){keys[left+right-1]=keys[left-1];--left;}
                else{keys[left+right-1]=next;--right;}
            }
            particles.draws.clear();particles.draws.reserve(keys.size());
            const bool roomTextures=game.ambientParticles.visuals.usesRoomTextures;
            const unsigned ambientOffset=roomTextures?0:particleSprite+((!activeScene.defaultAmbient||activeScene.ambientZone==5)?decorSprites:0);
            for(const auto& key:keys){
                const bool local=key.owner<cut;
                particles.draws.push_back(local?decorBank[key.owner]:ambientBank[key.owner-cut]);
                auto& draw=particles.draws.back();draw.owner=key.owner;
                if(!local&&roomTextures&&draw.sprite>=particleSprite)throw std::runtime_error("Room particle sprite outside room atlas");
                draw.sprite+=local?particleSprite:ambientOffset;
            }
        }else{
            for(unsigned i=0;i<particles.draws.size();++i)particles.draws[i].owner=i;
            // room_renderer.cpp:390-408: stable bank rank (decor, ambient, actors),
            // then original index for identical authored layer/order/depth.
            // King's Pass PSP (2026-12-03): sort compact keys, then move each draw once. The owner
            // tie-break makes the order total, so the result equals sorting the draws themselves.
            {
                struct ParticleKey {float layer,order,z;std::uint32_t owner;};
                static std::vector<ParticleKey> keys;static std::remove_reference_t<decltype(particles.draws)> sorted;
                keys.clear();
                for(const auto& d:particles.draws)keys.push_back({d.values[11],d.values[12],d.values[6],d.owner});
                std::sort(keys.begin(),keys.end(),[](const ParticleKey& a,const ParticleKey& b){
                    if(a.layer!=b.layer)return a.layer<b.layer;
                    if(a.order!=b.order)return a.order<b.order;
                    if(a.z!=b.z)return a.z>b.z;
                    return a.owner<b.owner;
                });
                sorted.clear();sorted.reserve(particles.draws.size());
                for(const auto& k:keys)sorted.push_back(particles.draws[k.owner]);
                particles.draws.swap(sorted);
            }
        }
        HKPSP_PROFILE(perf::current[perf::SrcParticleDraws]=unsigned(particles.draws.size());)
        HKPSP_PROFILE(cpu::change(cpu::Prepare);)
        const auto pose=surveyPose?hk3ds::Vec2{surveyPose->x,surveyPose->y}:
            (fixedPose?hk3ds::Vec2{fixedPose->heroX,fixedPose->heroY}:game.heroRenderPosition());
        auto camera=fixedPose?hk3ds::Vec2{fixedPose->cameraX,fixedPose->cameraY}:game.flow.camera;
        if(!fixedPose)camera=slyShopCamera(camera,game.slyShop.open);
        if(const auto* start=platform.startPose())if(start->watch&&frame>=start->watchFrom)camera={start->watchX,start->watchY};
        if(const auto* start=platform.startPose())if(start->place&&frame>=start->watchFrom){
            auto& h=game.simulation.hero;h.position={start->placeX,start->placeY};h.velocity={};}
        const auto shake=game.decorEffects.shake(),chestShake=game.furyChest.shake(),fsmShake=game.cameraShake();
        const float shakeScale=menus?menus->state.pause.settings.cameraShakeMultiplier():1.f;
        if(surveyPose)camera=pose;
        else {camera.x+=(shake.x+chestShake.x+fsmShake.x)*shakeScale;camera.y+=(shake.y+chestShake.y+fsmShake.y)*shakeScale;}
        const auto& h=game.simulation.hero;
        const auto heroLighting=roomLighting.present(list,h.position);
        list.info={menus?menus->presented:frame,source.steps+(menus?menus->controlSteps:0),pose.x,pose.y,camera.x,camera.y,h.velocity.x,h.velocity.y,
                   unsigned(h.actor),unsigned(game.flow.phase),unsigned(h.vitals.health),unsigned(h.vitals.soul),game.geo,game.sceneName(),
                   h.position.x,h.position.y,unsigned(game.abilityPickup.phase),std::max({game.flow.transitionFade(),game.roomFsms.blankerAlpha(),game.hudBlanker()})};list.quads.clear();list.hudSpans=nullptr;list.hudMarker=~0u;
        roomIndex->beginFrame(list,room);
        HKPSP_PROFILE(list.roomRanges.clear();)
        HKPSP_PROFILE(cpu::change(cpu::Other);)
        HKPSP_PHASE(Index,roomIndex->prepare(room,camera,game));
        // Keep the cumulative prefix alive as the texture residency fence.
        // The PSP emits only the appended tail; host parity still submits once.
        const auto submitPass=[&]{
#ifdef __PSP__
            HKPSP_PROFILE(cpu::change(-1);)
            const bool mark=frameClock&&passCount<16;
            if(mark)passPreUs[passCount]=frameClock();
            platform.submit(list);
            if(mark)passPostUs[passCount++]=frameClock();
            HKPSP_PROFILE(cpu::change(cpu::Other);)
#endif
        };
        // main.cpp:401-415: both far/background sort groups are composited before
        // near behind-hero draws. Preserve that order even without the blur pass.
        HKPSP_GPU_PASS(list,Far,roomIndex->append(list,room,camera,game.levelSeconds(),0,visibility,&game));
        HKPSP_GPU_PASS(list,Far,roomIndex->append(list,room,camera,game.levelSeconds(),1,visibility,&game));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        const hk3ds::RoomSortBoundary lightSplit{0,0,lighting.transform[2]};
        HKPSP_GPU_PASS(list,Near,roomIndex->append(list,room,camera,game.levelSeconds(),2,visibility,&game,&lightSplit,false));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Lights,appendLight(list,lights,lighting,pose,camera,game.simulation.hero.facingRight,lightPage,0,game.heroLight.scale(),heroLighting.heroRgb,heroLighting.heroAlpha));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Near,roomIndex->append(list,room,camera,game.levelSeconds(),2,visibility,&game,&lightSplit,true));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Lights,(appendLanternGlow(list,lanternGlow,game.darkness,pose,camera,lanternGlowPage),
            appendLight(list,lights,lighting,pose,camera,game.simulation.hero.facingRight,lightPage,2,1)));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        hk3ds::MonomonRoomDraw monomonDraw;
        game.monomon.capture(monomonDraw);
        HKPSP_PROFILE(const unsigned actorQuadsBefore=unsigned(list.quads.size());)
        // main.cpp:462-628,724-729: actors in the original pass positions.
        HKPSP_GPU_PASS(list,Actors,(appendDoor(list,*actorArt,game,camera),appendGeo(list,*actorArt,game,camera),
            corniferArt.append(list,game.cartographer,camera),worldQuestArt.append(list,game.worldQuests,camera),
            tisoArt.append(list,game.tiso,camera),routeTollArt.append(list,game.routeTolls,camera),
            slyShopArt.append(list,game,camera),
            appendFury(list,*actorArt,game,camera,false),appendCrawlers(list,*actorArt,game,camera,enemySurvey.get()),
            appendShade(list,*actorArt,game,camera),appendBuzzers(list,*actorArt,game,camera,enemySurvey.get()),
            appendGreenpath(list,greenpathArt,game,camera,enemySurvey.get()),appendSceneEnemies(list,sceneEnemyArt,actorArt->crawler,game,camera,enemySurvey.get()),appendEnemyParticles(list,enemyParticleArt,game,camera),bossArt.append(list,game,camera),
            monomonArt.append(list,monomonDraw,camera),uumuuArt.append(list,textCanvas,game.uumuu,game.presentationTime(),camera),
            appendConditional(list,*actorArt,game,camera),appendStagStation(list,stagArt,game,game.presentationTime(),camera)));
        HKPSP_PROFILE(perf::current[perf::SrcActorQuads]=unsigned(list.quads.size())-actorQuadsBefore;
            const unsigned heroQuadsBefore=unsigned(list.quads.size());)
        const auto phase=game.flow.phase;
        if(!surveyPose&&!monomonDraw.maskScene&&game.simulation.hero.actor!=hk3ds::Actor::Dead&&phase!=hk3ds::RoomPhase::Dead&&phase!=hk3ds::RoomPhase::HazardDeath){
            const bool presentation=!fixedPose&&game.flow.presentation.clip!=nullptr;
            HKPSP_GPU_PASS(list,Actors,appendHero(list,hero,fixedPose?captureIdle:(presentation?game.flow.presentation:game.simulation.animator.player),
                       pose,camera,game.simulation.hero.facingRight,heroPage,presentation,game.focusEffects.healFlash()));
        }
        appendFocus(list,hero,heroPage,game,camera,hk3ds::FocusDrawPass::BeforeForeground);
        if(!surveyPose)appendHeroEffects(list,hero,heroPage,game,camera);
        appendSpellShaman(list,spiritArt,spiritPage,game,camera);
        appendAbilityFlash(list,game.abilityPickup,abilityArt,abilityPage,camera);
        if(game.simulation.hero.actor!=hk3ds::Actor::Dead&&phase!=hk3ds::RoomPhase::Dead&&phase!=hk3ds::RoomPhase::HazardDeath)
            appendSlash(list,hero,heroPage,game,nails,pose,camera);
        HKPSP_PROFILE(perf::current[perf::SrcHeroFxQuads]=unsigned(list.quads.size())-heroQuadsBefore;)
        // main.cpp:798-807,898-902: hero above near background, below near foreground.
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        const hk3ds::RoomSortBoundary vignetteSplit{13,0,lighting.transform[5]};
        HKPSP_GPU_PASS(list,Near,roomIndex->append(list,room,camera,game.levelSeconds(),3,visibility,&game,&vignetteSplit,false));
        submitPass();
        for(const auto& spirit:game.simulation.spirits.actors)
            appendSpiritProjectile(list,spiritArt,spiritPage,spirit,game.presentationTime(),camera,hero,heroPage);
        HKPSP_GPU_PASS(list,Actors,(appendFocus(list,hero,heroPage,game,camera,hk3ds::FocusDrawPass::AfterForeground),
            appendFury(list,*actorArt,game,camera,true),appendSceneEnemiesOver(list,sceneEnemyArt,actorArt->crawler,camera)));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Lights,appendLight(list,lights,lighting,pose,camera,game.simulation.hero.facingRight,lightPage,1,game.darkness.scale()));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Near,roomIndex->append(list,room,camera,game.levelSeconds(),3,visibility,&game,&vignetteSplit,true));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_GPU_PASS(list,Grade,appendCameraGrade(list));
#if defined(HKPSP_PERF) || defined(HKPSP_GPU_ATTRIB) || defined(HKPSP_DIAG)
        submitPass();
#endif
        HKPSP_PROFILE(cpu::change(cpu::Hud);const unsigned hudQuadsBefore=unsigned(list.quads.size());)
        const float nextHudSeconds=game.levelSeconds();
        if(hudEpoch!=game.audioEpoch){hudEpoch=game.audioEpoch;resetHud();}
        else {const float dt=std::max(0.f,nextHudSeconds-hudSeconds);hud.update(hudSnapshot(),dt);hudClock+=dt;
            // HUD masks driven by their original health_display FSMs (global-fsms.bin).
            for(unsigned i=0;i<11;++i){const int k=game.hudMaskFromFsm(i);
                if(k>=0)hud.setMaskKind(i,k==0?hk3ds::HudMaskKind::Hidden:k==1?hk3ds::HudMaskKind::Empty:hk3ds::HudMaskKind::White);}}
        hudSeconds=nextHudSeconds;
        // main.cpp:1015-1018: opening credits before the blanker (blanker covers them).
        HKPSP_GPU_PASS(list,Hud,appendCredits(textCanvas,game.credits,game.crossroadsBoss.active()));
        // main.cpp:1017-1020: opening blanker over the world, under the HUD.
        HKPSP_GPU_PASS(list,Hud,appendOpeningBlanker(list,game.credits.blankerAlpha(),game.crossroadsBoss.active()));
        // Original HudCamera overlays the completed world and final colour effect.
        if(menus&&quitToTitle)appendMenuDim(list);
        // Original FSM: the tablet's "Box Up" sends OUT to HUD Canvas and "Box Down" sends IN. The lore fade
        // covers Opening..Down; the tablet alpha also covers the interrupt path, where inspection jumps to
        // Cooldown (alpha 0) while the tablet is still fading out for .15 s.
        const bool loreUp=game.inspection.alpha()>0||game.prompts.tabletAlpha()>0;
        const bool hudVisible=!monomonDraw.maskScene&&!map.pauses()&&!loreUp&&!dialogueBoxOpen(game)&&(!menus||!menus->state.pause.pspHudHidden());
        const bool largeHud=menus&&menus->state.pause.settings.hudAppearance==hk3ds::SystemSettings::HudAppearance::Large;
#ifndef __PSP__
        DrawList expectedHud;expandRoomGe(list,expectedHud);
        if(hudVisible)appendHud(expectedHud,hudArt,hud,hudClock,nullptr,largeHud);
#endif
        if(hudVisible)HKPSP_GPU_PASS(list,Hud,appendHud(list,hudArt,hud,hudClock,&hudText,largeHud));
#ifndef __PSP__
        DrawList actualHud;expandRoomGe(list,actualHud);
        if(!actualHud.quads.same(expectedHud.quads))
            throw std::runtime_error("Cached/uncached HUD mismatch at frame "+std::to_string(frame));
#endif
        if(map.view()==MapView::Closed)
            HKPSP_GPU_PASS(list,Hud,appendText(list,textCanvas,*actorArt,game,camera));
        HKPSP_GPU_PASS(list,Hud,appendRoomFades(list,game.flow,game.roomFsms.blankerAlpha(),game.hudBlankerWhite()));
        // Item and spell messages sit above the HUD Blanker: the original spawns them (CreateUIMsgGetItem) while the
        // blanker is black (Crossroads_ShamanTemple Knight Cutscene Animator Black -> Spawn Msg).
        HKPSP_GPU_PASS(list,Hud,appendAbility(list,game.abilityPickup,abilityArt,abilityPage,hudArt,&inventoryArt.bank(),inventoryAtlas.page));
        HKPSP_GPU_PASS(list,Hud,appendItemMsg(list,game.roomFsms,itemIconArt,abilityArt,abilityPage,hudArt,&inventoryArt.bank(),inventoryAtlas.page));
        HKPSP_GPU_PASS(list,Hud,monomonArt.overlay(textCanvas,monomonDraw));
        if(map.showsMap()){
            const bool compass=game.charmInventory.wears(2);
            const auto hero=compass&&mapRoom<hk3ds::savedMapRoomCount?
                hk3ds::mapHeroPosition(hk3ds::savedMapRoom(mapRoom),hk3ds::collisionMapBounds(terrain.world()),
                    game.simulation.hero.position):hk3ds::Vec2{};
            HKPSP_GPU_PASS(list,Hud,appendMap(list,textCanvas.canvas(),mapAtlas.page(),map.view(),
                game.cartographer.progress,mapRoom,hero,compass,map.pan(),regionalMapAtlas.page()));
        }else if(map.view()==MapView::Items||map.view()==MapView::Charms||inventoryPreview!=InventoryPreview::Off){
            const auto& hero=game.simulation.hero;
            const hk3ds::InventorySnapshot inventory{hero.vitals,hero.abilities,game.geo,
                game.playerData().get("hasCityKey")!=0,hero.abilities.spiritLevel()};
            if(map.view()==MapView::Items||map.view()==MapView::Charms){
                auto canvas=textCanvas.canvas();
                const InventoryLabels labels{&canvas,[](void* context,const char* text,inventorylayout::Rect bounds,bool heading){
                    hk3ds::ui::wrappedText(*static_cast<hk3ds::ui::Canvas*>(context),text,
                        {bounds.x,bounds.y,bounds.w,bounds.h},heading?hk3ds::ui::Size::Heading:hk3ds::ui::Size::Body);
                }};
                const auto preview=inventoryPreview;
                const bool charms=map.view()==MapView::Charms;
                inventoryPreview=charms?InventoryPreview::Charms:InventoryPreview::Items;
                HKPSP_GPU_PASS(list,Hud,inventoryArt.append(list,inventory,game.charmInventory,
                    hk3ds::InventoryItem::Nail,charms?game.charmsPage.selected:0u,labels));
                inventoryPreview=preview;
                if(!charms&&game.cartographer.progress.ownsCrossroads())
                    HKPSP_GPU_PASS(list,Hud,canvas.text(canvas.user,"< Map",16,243,hk3ds::ui::Size::Body,hk3ds::ui::white));
            }else inventoryArt.append(list,inventory,game.charmInventory);
        }
        // The pause dim is drawn after the HUD so the HUD is dimmed too, as in the original.
        if(menus&&menus->state.screen==MenuState::Screen::Pause&&!quitToTitle){
            appendMenuDim(list,pauseDimAlpha);
            appendPauseMenu(list,menus->state.pause,menuPage,textCanvas.canvas());
        }
        HKPSP_PROFILE(perf::current[perf::SrcHudQuads]=unsigned(list.quads.size())-hudQuadsBefore;)
        submitPass();
#ifdef __PSP__
        HKPSP_PROFILE(cpu::change(-1);(void)drawStart;
            for(unsigned i=0;i<=cpu::Clip;++i)perf::current[perf::DrawList]+=cpu::times[i];)
#else
        HKPSP_PROFILE(perf::current[perf::DrawList]=cpu::change(-1)-drawStart;)
#endif
        HKPSP_PROFILE(const auto audioSubmitStart=perf::now();)
        if(audio)audio->update(game,frame);
        HKPSP_PROFILE(perf::current[perf::AudioSubmit]=perf::now()-audioSubmitStart;)
#ifndef __PSP__
        platform.beginFrame();platform.submit(list);
#endif
        if(parity){
#ifndef __PSP__
            DrawList parityExpanded;
            const auto& paritySource=list;
            if(paritySource.roomGe())expandRoomGe(paritySource,parityExpanded);
            const auto& list=paritySource.roomGe()?parityExpanded:paritySource;
#endif
            std::uint64_t hash=14695981039346656037ull;
            const auto add=[&](const auto& value){
                const auto* bytes=reinterpret_cast<const unsigned char*>(&value);
                for(unsigned i=0;i<sizeof(value);++i){hash^=bytes[i];hash*=1099511628211ull;}
            };
            for(const auto& q:list.quads){
                add(q.page);add(q.u0);add(q.v0);add(q.u1);add(q.v1);
                for(const auto& p:q.positions){add(p.x);add(p.y);}
                for(auto v:q.inverseDepth)add(v);
                for(auto v:q.rgba)add(v);
                add(q.whiteFlash);add(q.material);add(q.blend);add(q.order);
            }
            const auto& i=list.info;
            if(std::fprintf(parity.get(),"%u,%u,%u,%.9g,%.9g,%.9g,%.9g,%.9g,%u,%016llx\n",
                frame,source.steps,unsigned(seed),double(game.levelSeconds()),double(i.heroX),double(i.heroY),
                double(i.cameraX),double(i.cameraY),unsigned(list.quads.size()),
                static_cast<unsigned long long>(hash))<0)throw std::runtime_error("Parity trace write failed");
        }
        const bool filmEnded=game.monomon.cinematicRequested()&&platform.presentMonomonMovie();
        platform.endFrame();
        if(filmEnded)game.monomon.cinematicEnded();
        if(surveying){
            const unsigned missing=hk3ds::animationMissingPlayCount();
            if(std::strcmp(game.sceneName(),roomSurvey[frame].scene)||
               std::fprintf(surveyLog.get(),"%u,%s,%u,%u,%.9g,%.9g,%.9g,%.9g,%u,%.9g,%.9g,%u\n",frame,game.sceneName(),
                   missing-surveyMissing,surveyEntryTicks,double(pose.x),double(pose.y),
                   double(camera.x),double(camera.y),unsigned(game.crossroadsBoss.phase),
                   double(game.crossroadsBoss.position.x),double(game.crossroadsBoss.position.y),game.dualEnemyOwners)<0||
               std::fflush(surveyLog.get())||std::fflush(enemySurvey.get()))throw std::runtime_error("Room survey report failed");
            surveyMissing=missing;
        }
        ++result.frames;bootFirstFrame();
        if(menus)++menus->presented;
        if(quitToTitle)break;
        // main.cpp:2270-2301 / TutorialSession::advance; tuning::controlStep=1/60.
        // Exactly two control updates per locked 30 Hz presentation. Physics retains
        // its own shared fixed-step accumulator; no host wall-clock enters the rules.
        HKPSP_PROFILE(const auto simulationRun=perf::runClock(perf::gameThread);const auto simulationStart=perf::now();)
#if defined(HKPSP_SIM_TRACE) && !defined(HKPSP_PROFILE_ACTIVE) // profile builds declare the same rows below
        hk3ds::PerformanceObservation::Ticks simulationTimes{};
        hk3ds::PerformanceObservation::Work simulationWork{};
        hk3ds::performanceObservation.row=&simulationTimes;
        hk3ds::performanceObservation.clock=+[]()->std::uint64_t{return frameClock?frameClock():0;};
        hk3ds::performanceObservation.simulationAccounted=0;
        hk3ds::performanceObservation.simulationWork=&simulationWork;
#endif
        HKPSP_PROFILE(hk3ds::PerformanceObservation::Ticks simulationTimes{};
            hk3ds::PerformanceObservation::Work simulationWork{};
            hk3ds::performanceObservation.row=&simulationTimes;
            hk3ds::performanceObservation.clock=+[]()->std::uint64_t{return perf::now();};
            hk3ds::performanceObservation.simulationAccounted=0;
            hk3ds::performanceObservation.simulationWork=&simulationWork;
            hk3ds::SimulationScope observeTiming(hk3ds::PerformanceSection::SimObserve);)
        HKPSP_PROFILE(unsigned hitsBefore=0,cutsBefore=0;
            for(const auto& o:game.objects)if(o.hasHealth)hitsBefore+=o.health.hits;
            cutsBefore=game.grass.cuts();
            for(const auto& d:game.decor)cutsBefore+=d.broken();
            for(const auto& p:game.plantBreaks)cutsBefore+=p.broken();
            const auto healthBefore=game.simulation.hero.vitals.health+game.simulation.hero.vitals.blueHealth;
            const auto geoBefore=game.geo;)
        if(frameClock)simulationStartUs=frameClock();
        if(!fixedPose&&!surveying&&!map.pauses()&&(!menus||menus->state.simulate()))for(unsigned tick=0;tick<2;++tick){
            const auto deathsBefore=game.flow.progress.deaths,retriesBefore=game.flow.progress.retries;
#ifndef __PSP__
            const auto physicsBefore=stateInterval?game.simulation.physicsTicks:0;
            const auto controlBefore=stateInterval?game.simulation.controlTicks:0;
            const float coroutineDelta=source.steps<unscaledDeltas.size()?unscaledDeltas[source.steps]:-1;
            game.advance(hk3ds::tuning::controlStep,input,nullptr,coroutineDelta);
            {static unsigned played=0;traceFsmStates(game,played++);}  // the traces also follow an ordinary replay
#else
            game.advance(hk3ds::tuning::controlStep,input);
#endif
#ifndef __PSP__
            const auto fixedSteps=stateInterval?game.simulation.physicsTicks-physicsBefore:0;
            if(stateInterval&&game.simulation.controlTicks!=controlBefore)scaledGameTime+=game.simulation.scaledSeconds;
#endif
            if(playTicks!=UINT32_MAX)++playTicks;
            acceptanceDeaths+=game.flow.progress.deaths-deathsBefore;
            acceptanceRetries+=game.flow.progress.retries-retriesBefore;
            // The host oracle commits a transition on its exact control tick.
            // An odd-tick gate must load before the second tick samples input.
            if(game.flow.transitionReady()){
                if(!std::strcmp(game.flow.transition->scene,"Town"))++acceptanceTownExits;
                if(audio)audio->leaveScene();
                const auto gate=*game.flow.transition;loadScene(gate);
            }
#ifndef __PSP__
            if(stateInterval&&source.steps!=stateTick){
                stateTick=source.steps;
                const double updateTime=(stateTick-1)*hk3ds::tuning::controlStep;
                if(stateTick==1)scaledGameTime=0;
                clockTrace<<stateTick<<'\t'<<updateTime<<'\t'<<scaledGameTime<<'\t'<<hk3ds::tuning::physicsStep<<'\t'<<fixedSteps<<'\n';
                if(!clockTrace||!dispatchTrace)throw std::runtime_error("Host clock or FSM dispatch trace write failed");
                if((stateTick-1)%stateInterval!=0)continue;
                const auto& hero=game.simulation.hero;
                stateTrace<<"{\"frame\":"<<stateTick<<",\"update_time\":"<<updateTime<<",\"game_time\":"<<scaledGameTime<<",\"fixed_steps\":"<<fixedSteps
                    <<",\"scene\":"<<std::quoted(game.sceneName())
                    <<",\"hero\":{\"position\":["<<hero.position.x<<','<<hero.position.y
                    <<"],\"velocity\":["<<hero.velocity.x<<','<<hero.velocity.y<<"],\"actor\":"<<unsigned(hero.actor)
                    <<",\"grounded\":"<<hero.contacts.ground<<",\"attacking\":"<<hero.nail.active
                    <<",\"facing_right\":"<<hero.facingRight
                    <<",\"spell_serial\":"<<hero.spellSerial<<"}"
                    <<",\"camera\":["<<game.flow.camera.x<<','<<game.flow.camera.y<<"]"
                    <<",\"player_data\":{\"health\":"<<int(hero.vitals.health)<<",\"soul\":"<<int(hero.vitals.soul)<<",\"geo\":"<<game.geo
                    <<",\"hasDash\":"<<game.hasAbility(hk3ds::AbilityReward::MothwingCloak)
                    <<",\"hasWalljump\":"<<game.hasAbility(hk3ds::AbilityReward::MantisClaw)
                    <<",\"fireballLevel\":"<<hero.abilities.spiritLevel()<<"}"
                    <<",\"objects\":{";
                const char* separator="";
                for(const auto& object:game.roomFsms.objects()){
                    const auto* body=game.sceneEnemies.fsmBodyObject(object.owner);
                    stateTrace<<separator<<'"'<<object.owner<<"\":{\"parent\":"<<object.parent
                        <<",\"active\":"<<object.active<<",\"destroyed\":"<<object.destroyed
                        <<",\"position\":["<<object.x<<','<<object.y<<"],\"velocity\":["<<object.vx<<','<<object.vy
                        <<"],\"scale_sign\":["<<(object.scaleX>0)-(object.scaleX<0)<<','<<(object.scaleY>0)-(object.scaleY<0)
                        <<"],\"collider\":"<<object.colliderOn<<",\"collider_id\":"<<object.collider<<",\"renderer\":"<<object.visible
                        <<",\"animation\":"<<std::quoted(object.clip)
                        <<",\"hp\":"<<(body&&body->hasHealth?body->health.hp:object.hp)<<",\"damage\":"<<object.damageHero<<'}';
                    separator=",";
                }
                stateTrace<<"},\"fsm_states\":[";
                separator="";
                for(std::size_t slot=0;slot<game.roomFsms.count();++slot){
                    if(!game.roomFsms.running(slot))continue;
                    const auto& fsm=game.roomFsms.at(slot);
                    stateTrace<<separator<<"{\"owner\":"<<fsm.owner()<<",\"fsm\":"<<std::quoted(fsm.name())
                        <<",\"state\":"<<std::quoted(fsm.state())<<'}';
                    separator=",";
                }
                stateTrace<<"],\"authored_enemy_health\":{";
                separator="";
                game.sceneEnemies.eachAuthoredHealth([&](std::uint32_t owner,bool active,const hk3ds::CombatObject& object,
                                                         const hk3ds::Vec2* position,const hk3ds::Vec2* velocity){
                    stateTrace<<separator<<'"'<<owner<<"\":{\"active\":"<<active
                        <<",\"hp\":"<<object.health.hp<<",\"dead\":"<<object.health.dead
                        <<",\"hits\":"<<object.health.hits;
                    if(position)stateTrace<<",\"position\":["<<position->x<<','<<position->y
                        <<"],\"velocity\":["<<velocity->x<<','<<velocity->y<<']';
                    stateTrace<<'}';
                    separator=",";
                });
                stateTrace<<"},\"tutorial_actors\":[";
                separator="";
                if(!std::strcmp(game.sceneName(),"Tutorial_01")){
                    const auto recordActor=[&](const char* kind,unsigned slot,unsigned objectSlot,const auto& actor,bool active,int state){
                        const auto& health=game.objects[objectSlot].health;
                        stateTrace<<separator<<"{\"kind\":"<<std::quoted(kind)<<",\"slot\":"<<slot
                            <<",\"active\":"<<active<<",\"state\":"<<state<<",\"table_driven\":"<<actor.fsmDriven()
                            <<",\"position\":["<<actor.position.x<<','<<actor.position.y<<"],\"velocity\":["<<actor.velocity.x<<','<<actor.velocity.y
                            <<"],\"hp\":"<<health.hp<<",\"dead\":"<<health.dead<<",\"hits\":"<<health.hits<<'}';
                        separator=",";
                    };
                    for(unsigned slot=0;slot<game.crawlerCount;++slot){
                        const auto& actor=game.crawlers[slot];
                        recordActor("crawler",slot,slot,actor,actor.active(),int(actor.turning));
                    }
                    for(unsigned slot=0;slot<game.buzzerCount;++slot){
                        const auto& actor=game.buzzers[slot];
                        recordActor("buzzer",slot,game.crawlerCount+game.doorCount+slot,actor,true,int(actor.state));
                    }
                }
                stateTrace<<"]}\n";
                if(!stateTrace)throw std::runtime_error("Host state trace write failed");
            }
#endif
        }
        if(frameClock)simulationEndUs=frameClock();
        if(!fixedPose&&hk3ds::saveMayStart(game.flow.transition!=nullptr))writeSave(false);
        HKPSP_PROFILE(unsigned hitsAfter=0,cutsAfter=0;
            for(const auto& o:game.objects)if(o.hasHealth)hitsAfter+=o.health.hits;
            cutsAfter=game.grass.cuts();
            for(const auto& d:game.decor)cutsAfter+=d.broken();
            for(const auto& p:game.plantBreaks)cutsAfter+=p.broken();
            perf::current[perf::NailHits]=hitsAfter>=hitsBefore?hitsAfter-hitsBefore:0;
            perf::current[perf::DecorCuts]=cutsAfter>=cutsBefore?cutsAfter-cutsBefore:0;
            const auto healthAfter=game.simulation.hero.vitals.health+game.simulation.hero.vitals.blueHealth;
            perf::current[perf::DamageTaken]=unsigned(std::max(0,healthBefore-healthAfter));
            perf::current[perf::Pickups]=game.geo>=geoBefore?game.geo-geoBefore:0;)
        HKPSP_PROFILE(observeTiming.finish();
            hk3ds::performanceObservation.row=nullptr;hk3ds::performanceObservation.simulationWork=nullptr;
            constexpr hk3ds::PerformanceSection sections[]={hk3ds::PerformanceSection::SimHero,hk3ds::PerformanceSection::SimEnemies,
                hk3ds::PerformanceSection::SimFlow,hk3ds::PerformanceSection::DecorUpdate,hk3ds::PerformanceSection::AmbientUpdate,
                hk3ds::PerformanceSection::SimParticles};
            for(unsigned i=0;i<6;++i)perf::current[perf::SimHero+i]=simulationTimes[unsigned(sections[i])];
            for(unsigned i=0;i<=unsigned(hk3ds::PerformanceSection::SimEnemyContacts)-unsigned(hk3ds::PerformanceSection::SimSchedule);++i)
                perf::current[perf::SimSchedule+i]=simulationTimes[unsigned(hk3ds::PerformanceSection::SimSchedule)+i];
            for(unsigned i=0;i<=unsigned(hk3ds::SimulationWork::DecorEmissionSlots);++i)perf::current[perf::SimBodies+i]=simulationWork[i];
            perf::current[perf::SimDecorTerrainTests]=simulationWork[unsigned(hk3ds::SimulationWork::DecorTerrainTests)];
            perf::current[perf::SimDecorTerrainQueries]=simulationWork[unsigned(hk3ds::SimulationWork::DecorTerrainQueries)];)
        if(watchEvent&&eventCounter()>beforeEvent){
            pendingEvent=true;
            capturedEvent=true;
        }
        HKPSP_PROFILE(perf::current[perf::Simulation]=perf::now()-simulationStart-perf::current[perf::Input];
            perf::current[perf::SimulationRun]=perf::runClock(perf::gameThread)-simulationRun-perf::inputRun;
            const auto bookkeepingStart=perf::now();
            for(unsigned i=0;i<=cpu::Clip;++i)perf::current[perf::DrawListRun]+=cpu::runTimes[i];
            for(unsigned i=cpu::Upload;i<cpu::Phases;++i)perf::current[perf::GuRun]+=cpu::runTimes[i];
            perf::current[perf::Bookkeeping]+=perf::now()-bookkeepingStart;perf::end();)
#ifdef HKPSP_SIM_TRACE
        hk3ds::performanceObservation.row=nullptr;hk3ds::performanceObservation.simulationWork=nullptr;
        const auto stateHash=hk3ds::simulationStateHash(game,terrain,seed);
        if(std::fprintf(simulationCounts.get(),"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",frame,unsigned(simulationWork[0]),unsigned(simulationWork[1]),
            unsigned(simulationWork[2]),unsigned(simulationWork[3]),unsigned(simulationWork[4]),unsigned(simulationWork[5]),unsigned(simulationWork[6]),
            unsigned(stateHash.value),unsigned(stateHash.value>>32),unsigned(stateHash.leaves),unsigned(simulationWork[7]),unsigned(simulationWork[8]))<0)
            throw std::runtime_error("Simulation counts write failed");
        {   // Section times follow the counts on the same row (zero on the host: no clock).
            std::fseek(simulationCounts.get(),-1,SEEK_CUR);
            const unsigned first=unsigned(hk3ds::PerformanceSection::SimHero),last=unsigned(hk3ds::PerformanceSection::SimEnemyContacts);
            std::fprintf(simulationCounts.get(),",%u,%u",unsigned(simulationTimes[unsigned(hk3ds::PerformanceSection::DecorUpdate)]),
                unsigned(simulationTimes[unsigned(hk3ds::PerformanceSection::AmbientUpdate)]));
            for(unsigned i=first;i<=last;++i)std::fprintf(simulationCounts.get(),",%u",unsigned(simulationTimes[i]));
            std::fputc(10,simulationCounts.get());
        }
#endif
#ifdef HKPSP_PERF
        if(stateHashRequested){
            const auto stateHash=hk3ds::simulationStateHash(game,terrain,seed);
            perf::rows[frame][perf::SimHashLo]=unsigned(stateHash.value);
            perf::rows[frame][perf::SimHashHi]=unsigned(stateHash.value>>32);
            perf::rows[frame][perf::SimStateLeaves]=stateHash.leaves;
        }
#endif
#if defined(HKPSP_PERF) && !defined(HKPSP_GPU_ATTRIB)
        cpu::records[cpu::configIndex][frame].phases=cpu::times;
        cpu::records[cpu::configIndex][frame].calls=cpu::drawCalls;
#endif
    }
    // No next beginFrame will present the queued frame. Do it before blocking save and report I/O.
    platform.drainDisplay();
    if(surveying&&!surveyBuffer.close())throw std::runtime_error("Survey state report close failed");
    writeSave(true);
#ifndef __PSP__
    game.roomFsms.observeDispatch(nullptr,nullptr);
    if(stateInterval){
        dispatchTrace.close();
        if(!dispatchTrace)throw std::runtime_error("Host FSM dispatch trace close failed");
    }
#endif
    recordSaveState("tutorial-end.json");
    recordFsmEnemies("tutorial-end");
    if(audio)audio->finish();
    if(menus)platform.releaseSessionAssets();
#ifndef __PSP__
    std::cout<<"Indexed/full-scan bit-identical quad lists: "<<frames<<" frames, "<<frames*4<<" passes\n";
#endif
    std::cout<<"Rendered "<<frames<<" frames; control steps="<<source.steps<<"; pages="<<textures.size()<<"\n";
    result.controlSteps=source.steps;
    if(menus)menus->controlSteps+=source.steps;
    return result;
}
#if (defined(HKPSP_PERF) && !defined(HKPSP_GPU_ATTRIB)) || defined(HKPSP_CPU_ATTRIB)
#ifdef __PSP__
void resetCpu(Platform&);
void captureCpu(Platform&);
#endif
GameRunResult runGame(Platform& platform,unsigned frames){
    GameRunResult result;
    for(unsigned c=0;c<cpu::configCount();++c){
        cpu::configIndex=c;
#ifdef __PSP__
        resetCpu(platform);
#endif
        const auto run=runGameConfig(platform,frames);if(!c)result=run;
#ifdef __PSP__
        captureCpu(platform);cpu::finishConfig();
#endif
    }
#ifdef __PSP__
    // Keep the original baseline report/marker contract for existing tools.
    for(unsigned f=0;f<perf::frames;++f)perf::rows[f]=cpu::records[0][f].row;
    perf::recorded=perf::frames;cpu::write();
#endif
    cpu::configIndex=0;
    return result;
}
#else
GameRunResult runGame(Platform& platform,unsigned frames){
    if(!platform.menusEnabled())return runGameSession(platform,frames);
    bootStep("menus");
    MenuRuntime menus;
    menus.loadInput(platform.uiReplay());
    menus.loadSettings(platform.savePath());
    bootStep("settings loaded");
    while(menus.available(frames)&&presentTitle(platform,menus,frames)){
        bootStep("title done");
        if(menus.available(frames))runGameSession(platform,frames,&menus);
    }
    return {menus.presented,menus.controlSteps};
}
#endif
}
