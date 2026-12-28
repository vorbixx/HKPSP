#pragma once
#include "build_config.hpp"
#include "scene.hpp"
#include "crossroads_enemy.hpp"
#include "enemy_b.hpp"
#include "enemy_c.hpp"
#include "crossroads_boss.hpp"
#include "watcher_knights.hpp"
#include "mantis_lords.hpp"
#include "broken_vessel.hpp"
#include "enemy_rewards.hpp"
#include "fsm_body_kinds.hpp"
#include "elder_baldur.hpp"
#include "scene_gate_fsms.hpp"
#include "encounter_ownership.hpp"
#include <cmath>

namespace hk3ds {
class RoomFsms;
enum class SceneEnemyKind { Unsupported, Crawler, Tiktik, Gruzzer, Vengefly, Hatchling,
    Wandering, Hornhead, Leaping, Goam, Bully, Baldur, Mother, Mawlek,
    Brawler, Sentry, HeavySentry, FlyingSentry, ElderBaldur, ZombieGuard, Spitter, FungusFlyer, Jellyfish, JellyfishBaby, JellyfishInert, FungoonBaby, FungCrawler, CeilingDropper, MossFlyer, ZombieMiner, SpiderMini, CrystalFlyer, BabyCentipede, SlashSpider, BeeStinger, BeeHatchling, Flukeman, FlukeFly, Inflater, HeavyFlyer, LazyFlyer, MinesCrawler, LazerBug, MushroomTurret, MushroomBaby, MushroomRoller, MantisFlyer, Mage, MageBlob, PlantTrap, RoyalZombieCoward, GreatShieldZombie, GardenZombie, GraveZombie, BurstingZombie, FlipHopper, ZombieFungus, MossmanRunner, AcidFlyer, FatFly, PlantTurret, MantisHeavy, CrystalCrawler, BeamMiner, RoyalZombie, RoyalZombieFat, MageBalloon, MageKnight, SpittingZombie, BurstingBouncer, ZombieShield, AngryBuzzer, Hopper, GiantHopper, SuperSpitter, BlowFly, CentipedeHatcher, ZombieHive, BigBee, MegaFatBee, LesserMawlek, MawlekTurret, FalseKnightBody, GhostWarriorGorb, GhostWarriorGalien, GhostWarriorElderHu, GhostWarriorMarkoth, GhostWarriorMarmu, GhostWarriorNoEyes, GhostWarriorXero, MassiveMossCharger, FlukeMother, RoyalZombieGuard, WhitePalaceFly, WhitePalaceServant, FatFluke, ColosseumShield, ColosseumMiner, ColosseumRoller, ColosseumWorm, ColosseumSentry, ColosseumMosquito, ColosseumBuzzer, ColosseumBlobble, ColosseumHopper, ColosseumMawlek, GruzMother, FalseKnight, DungDefender, BrokenVessel, Nosk, HiveKnight, GodTamer, GreyPrinceZote, HollowKnight, SoulMaster, CrystalGuardian, EnragedGuardian, TraitorLord, Collector, VengeflyKing, Grimm, Hornet2, MossKnightFat, ParasiteBalloon, MantisLords, WatcherKnights, UumuuBody, NightmareGrimm, Radiance, Nailmasters, PaintmasterSheo, GreatNailsageSly, WingedNosk, ZoteBoss, ZoteCrew, Zoteling, PaleLurker };
bool usesEnemyB(SceneEnemyKind kind);
// Enemies with no native code: one shared body their original FSM drives (FsmBody); kinds in fsm_body_kinds.hpp.
inline bool usesSharedEncounterBank(SceneEnemyKind kind){return kind==SceneEnemyKind::Bully||kind==SceneEnemyKind::Sentry;}
inline constexpr SceneEnemyKind fsmBodySceneKinds[]={
    SceneEnemyKind::Jellyfish, SceneEnemyKind::CeilingDropper, SceneEnemyKind::MossFlyer, SceneEnemyKind::ZombieMiner,
    SceneEnemyKind::SpiderMini, SceneEnemyKind::CrystalFlyer, SceneEnemyKind::BabyCentipede, SceneEnemyKind::SlashSpider,
    SceneEnemyKind::BeeStinger, SceneEnemyKind::BeeHatchling, SceneEnemyKind::Flukeman, SceneEnemyKind::FlukeFly,
    SceneEnemyKind::Inflater, SceneEnemyKind::HeavyFlyer, SceneEnemyKind::LazyFlyer, SceneEnemyKind::MinesCrawler,
    SceneEnemyKind::LazerBug, SceneEnemyKind::MushroomTurret, SceneEnemyKind::MushroomBaby, SceneEnemyKind::MushroomRoller,
    SceneEnemyKind::MantisFlyer, SceneEnemyKind::Mage, SceneEnemyKind::MageBlob, SceneEnemyKind::PlantTrap,
    SceneEnemyKind::RoyalZombieCoward, SceneEnemyKind::GreatShieldZombie, SceneEnemyKind::GardenZombie, SceneEnemyKind::GraveZombie,
    SceneEnemyKind::BurstingZombie, SceneEnemyKind::FlipHopper, SceneEnemyKind::ZombieFungus, SceneEnemyKind::MossmanRunner,
    SceneEnemyKind::AcidFlyer, SceneEnemyKind::FatFly, SceneEnemyKind::PlantTurret, SceneEnemyKind::MantisHeavy,
    SceneEnemyKind::CrystalCrawler, SceneEnemyKind::BeamMiner, SceneEnemyKind::RoyalZombie, SceneEnemyKind::RoyalZombieFat,
    SceneEnemyKind::MageBalloon, SceneEnemyKind::MageKnight, SceneEnemyKind::SpittingZombie, SceneEnemyKind::BurstingBouncer,
    SceneEnemyKind::ZombieShield, SceneEnemyKind::AngryBuzzer, SceneEnemyKind::Hopper, SceneEnemyKind::GiantHopper,
    SceneEnemyKind::SuperSpitter, SceneEnemyKind::BlowFly, SceneEnemyKind::CentipedeHatcher, SceneEnemyKind::ZombieHive,
    SceneEnemyKind::BigBee, SceneEnemyKind::MegaFatBee, SceneEnemyKind::LesserMawlek, SceneEnemyKind::MawlekTurret,
    SceneEnemyKind::FalseKnightBody, SceneEnemyKind::Hatchling, SceneEnemyKind::Mother, SceneEnemyKind::GhostWarriorGorb,
    SceneEnemyKind::GhostWarriorGalien, SceneEnemyKind::GhostWarriorElderHu, SceneEnemyKind::GhostWarriorMarkoth,
    SceneEnemyKind::GhostWarriorMarmu, SceneEnemyKind::GhostWarriorNoEyes, SceneEnemyKind::GhostWarriorXero,
    SceneEnemyKind::MassiveMossCharger, SceneEnemyKind::FlukeMother, SceneEnemyKind::GruzMother, SceneEnemyKind::Mawlek,
    SceneEnemyKind::Leaping, SceneEnemyKind::ZombieGuard, SceneEnemyKind::Brawler, SceneEnemyKind::Baldur,
    SceneEnemyKind::Nosk, SceneEnemyKind::HiveKnight, SceneEnemyKind::GodTamer, SceneEnemyKind::GreyPrinceZote,
    SceneEnemyKind::HollowKnight, SceneEnemyKind::BrokenVessel, SceneEnemyKind::SoulMaster, SceneEnemyKind::CrystalGuardian,
    SceneEnemyKind::EnragedGuardian, SceneEnemyKind::TraitorLord, SceneEnemyKind::Collector, SceneEnemyKind::Hornet2,
    SceneEnemyKind::VengeflyKing, SceneEnemyKind::Grimm, SceneEnemyKind::MossKnightFat, SceneEnemyKind::ParasiteBalloon,
    SceneEnemyKind::DungDefender, SceneEnemyKind::MantisLords, SceneEnemyKind::WatcherKnights, SceneEnemyKind::UumuuBody,
    SceneEnemyKind::NightmareGrimm, SceneEnemyKind::Radiance,
    SceneEnemyKind::RoyalZombieGuard, SceneEnemyKind::WhitePalaceFly, SceneEnemyKind::WhitePalaceServant,
    SceneEnemyKind::Nailmasters, SceneEnemyKind::PaintmasterSheo, SceneEnemyKind::GreatNailsageSly, SceneEnemyKind::WingedNosk,
    SceneEnemyKind::ZoteBoss, SceneEnemyKind::ZoteCrew, SceneEnemyKind::Zoteling, SceneEnemyKind::PaleLurker, SceneEnemyKind::FatFluke,
    SceneEnemyKind::ColosseumShield, SceneEnemyKind::ColosseumMiner, SceneEnemyKind::ColosseumRoller, SceneEnemyKind::ColosseumWorm, SceneEnemyKind::ColosseumSentry, SceneEnemyKind::ColosseumMosquito,
    SceneEnemyKind::ColosseumBuzzer, SceneEnemyKind::ColosseumBlobble, SceneEnemyKind::ColosseumHopper, SceneEnemyKind::ColosseumMawlek,
};
inline bool isFsmBodyKind(SceneEnemyKind k){
    for(auto entry:fsmBodySceneKinds)if(entry==k)return true;
    return k==SceneEnemyKind::Wandering||k==SceneEnemyKind::Hornhead||usesSharedEncounterBank(k);
}
inline constexpr bool isDreamWarriorKind(SceneEnemyKind k){
    return k>=SceneEnemyKind::GhostWarriorGorb&&k<=SceneEnemyKind::GhostWarriorXero;
}
inline bool usesEncounterActor(SceneEnemyKind kind){return kind>=SceneEnemyKind::Baldur&&kind<=SceneEnemyKind::FlyingSentry&&!isFsmBodyKind(kind);}
static_assert(sizeof(fsmBodySceneKinds)/sizeof(fsmBodySceneKinds[0])==fsmBodyKindCount);
// The fsmBodyKinds row of a shared-body kind, found by its prefab names (src/scene_enemies.cpp).
// The fsmBodyKinds row of a shared-body kind, found by its prefab names (src/scene_enemies.cpp), so rows may be
// inserted anywhere without shifting another kind onto the wrong bank.
unsigned fsmBodyIndex(SceneEnemyKind k);
inline FsmBodyConfig fsmBodyConfig(SceneEnemyKind k){
    if(k==SceneEnemyKind::Wandering||k==SceneEnemyKind::Hornhead||usesSharedEncounterBank(k))return {1,0,0,nullptr,nullptr};
    if(k==SceneEnemyKind::Leaping)return {.8f,0,0,nullptr,nullptr};
    if(k==SceneEnemyKind::ZombieGuard)return {1.f,0,0,nullptr,nullptr};
    return isFsmBodyKind(k)?fsmBodyKinds[fsmBodyIndex(k)].config:FsmBodyConfig{};
}
SceneEnemyKind sceneEnemyKind(const char* prefab);
FsmBodyConfig fsmBodyPlacementConfig(SceneEnemyKind kind,const char* prefabName);
struct SceneEnemyMovementAudio {
    std::uint32_t serial=0;
    EnemyClip clip=EnemyClip::Count;
    Vec2 position{};
    float depth=0;
    float pitch=1;
    // AudioSource.Play restarts within one activation (e.g. Walker.EndTurning).
    std::uint32_t playSerial=0;
    EnemyLoopProfile profile=EnemyLoopProfile::Default;
};
struct SceneEnemyDraw {
    AnimationPlayer animation;
    Vec2 position{};
    float scaleX=1,scaleY=1,rotation=0,depth=.004f,alpha=1;  // alpha: a pooled copy's colour alpha (WaveEffectControl)
    float tint=1;  // colour multiplier of a pooled copy (DebrisParticle black: 0)
    float flash=0;std::array<float,3> flashRgb{{1,1,1}};  // SpriteFlash of an FSM body (and its child parts)
    unsigned bank=0;
    bool foreground=false;
    // A pooled copy on a sorting layer over the room foreground (room_prefab_pool flag 32768): drawn in the pass
    // after the foreground, not among the enemies.
    bool over=false;
    unsigned owner=0;
};
struct FsmBodyDiagnostic {
    bool found=false,visible=false,gone=false;
    Vec2 position{};
    const char* clip=nullptr;
    std::uint32_t frame=0;
    int page=-1;
};
struct SceneEnemyRenderState {
    // Pooled copies come first: the False Knight Floor rubble alone is 150 rocks.
    static constexpr unsigned capacity=320;
    std::array<SceneEnemyDraw,capacity> actors{};
    unsigned count=0;
    bool locked=false,watcherBattle=false;
    float mantisTitleAlpha=0;
    float mantisGateOffset=0;
    AnimationPlayer mantisHeroAnimation;
    Rect arena{};
    EnemyCRenderState c;
    std::array<unsigned,EnemyCEncounter::capacity> cOwners{};
    template<class Part,std::size_t Size> void appendBody(const SceneEnemyDraw& body,bool visible,const std::array<Part,Size>& parts){
        const bool drawRoot=visible&&body.animation.clip;
        std::array<const Part*,Size> ordered;
        unsigned used=0;
        for(const auto& part:parts){
            if(!part.show||!part.animation.clip)continue;
            unsigned index=used++;
            while(index&&ordered[index-1]->depth<part.depth){
                ordered[index]=ordered[index-1];
                --index;
            }
            ordered[index]=&part;
        }
        const auto appendParts=[&](bool behind,unsigned reserve){
            for(unsigned index=0;index<used;++index){
                if(count+reserve>=actors.size())break;
                const auto& part=*ordered[index];
                if((part.depth>0)!=behind)continue;
                auto& draw=actors[count++];draw=body;draw.animation=part.animation;draw.position=part.position;
                draw.scaleX=part.scaleX;draw.scaleY=std::fabs(part.scaleX)*(body.scaleY<0?-1.f:1.f);draw.rotation=0;
            }
        };
        appendParts(true,drawRoot?1u:0u);
        if(drawRoot&&count<actors.size())actors[count++]=body;
        appendParts(false,0);
    }
};
// One resident room. Banks and actor storage change only at room entry.
class SceneEnemies {
    friend struct SimulationStateHash;
public:
    static constexpr unsigned capacity=pools::sceneEnemies,bankCount=16+fsmBodyKindCount+fsmEffectBankCount;
    static constexpr unsigned movementCapacity=capacity+EnemyCEncounter::capacity;
    // Line in src/scene_enemies.cpp where bind/restart last failed (the game names it in "Scene enemies failed").
    int failLine=0;
    bool bind(const SceneBank&,const char* root,const NailBank&,const AnimationBank& crawlerArt,
              const CrawlerConfig&,EnemyRandom,const World&,std::uint32_t flags,CrossroadsBoss&,
              WatcherProgress={},unsigned nailSmithUpgrades=0,const char* sceneName="",EnemyLifeState* life=nullptr,const SceneActivationState* activation=nullptr,SceneBoolSave* sceneBools=nullptr,bool mantisDefeated=false,BrokenVesselProgress brokenProgress={},bool cityCrestSpent=false,bool roomFsmTableBound=false,RoomFsms* room=nullptr);
    bool restart(const World&,std::uint32_t flags);
    bool updateActivation(const SceneActivationState&,const World&);
    bool setRoomEnemyActive(std::uint32_t owner,bool on,const World&);
    bool addRoomEnemy(std::uint32_t owner,const char* prefab,Vec2 position,Vec2 scale,const World&);
    void clear();
    void fixedUpdate(float,Hero&,const World&,bool frozen=false);
    void update(float,Hero&,const World&,bool frozen=false,Vec2 camera={});
    void capture(SceneEnemyRenderState&,PresentationTime)const;
    const AnimationBank& bank(unsigned i)const{return i==0?*crawlerArt_:banks_[i-1];}
    bool usesBank(unsigned i)const{return used_[i];}
    const char* encounterArtStem()const{return gruzRoom_?"boss":mantisRoom_?"mantis":brokenRoom_?"broken-vessel":"watcher";}
    unsigned count()const{return count_;}
    // The native Brooding Mawlek's fight: started (Mawlek Control Wake) and, once started, whether it died.
    bool mawlekFight(bool& dead)const{
        if(mawlek_>=EnemyCEncounter::capacity)return false;
        dead=!c_.actors[mawlek_].alive();return mawlekStarted_;}
    // A bound scene enemy of this owner (found) and whether it died (HealthManager.Die).
    bool ownerDead(std::uint32_t owner,bool& found)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner){found=true;return objects_[i].health.dead;}
        found=false;return false;}
    // Every bound, live scene enemy with a collider: owner and world bounds (trigger contacts of room FSMs).
    template<class F> void eachLiveBody(F f)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner&&!objects_[i].health.dead&&objects_[i].colliderEnabled)
            f(slots_[i].owner,objects_[i].bounds);}
    // The HealthManager (CombatObject) of a bound scene enemy, nullptr for other owners.
    CombatObject* combatObject(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner)return &objects_[i];
        return nullptr;}
#ifndef __PSP__
    template<class F> void eachAuthoredHealth(F visit)const{
        for(unsigned index=0;index<count_;++index){
            const auto& slot=slots_[index];
            // A native encounter actor (Heavy Sentry, Baldur...) keeps its health in the encounter's own object.
            const auto& object=usesEncounterActor(slot.kind)?c_.objects[slot.actor]:objects_[index];
            if(!slot.owner||!object.hasHealth)continue;
            const Vec2* position=nullptr;
            const Vec2* velocity=nullptr;
            const auto motion=[&](const auto& actor){position=&actor.position;velocity=&actor.velocity;};
            if(usesEncounterActor(slot.kind))motion(c_.actors[slot.actor]);
            else if(slot.kind==SceneEnemyKind::Crawler)motion(crawlers_[slot.actor]);
            else if(isFsmBodyKind(slot.kind))motion(fsmBodies_[slot.actor]);
            else if(slot.kind>=SceneEnemyKind::Tiktik&&slot.kind<=SceneEnemyKind::Hatchling)motion(a_[slot.actor]);
            else if(slot.kind>=SceneEnemyKind::Wandering&&slot.kind<=SceneEnemyKind::Goam)motion(b_[slot.actor]);
            // Other kinds (native bosses and controllers): the centre of the hurt bounds.
            Vec2 centre{};
            if(!position){
                const auto& b=object.bounds;
                if(b.right>b.left){centre={(b.left+b.right)*.5f,(b.bottom+b.top)*.5f};position=&centre;}
            }
            visit(slot.owner,slot.active,object,position,velocity);
        }
    }
#endif
    // Every bound scene crawler with its owner (diagnostics: native and FSM-run crawlers side by side).
    template<class F> void eachCrawler(F f){
        for(unsigned i=0;i<count_;++i)if(slots_[i].kind==SceneEnemyKind::Crawler)f(slots_[i].owner,crawlers_[slots_[i].actor]);}
    // Every bound scene Gruzzer with its owner (diagnostics: native and FSM-run side by side).
    template<class F> void eachGruzzer(F f){
        for(unsigned i=0;i<count_;++i)if(slots_[i].kind==SceneEnemyKind::Gruzzer)f(slots_[i].owner,a_[slots_[i].actor]);}
    // The native Wandering Husk / Hornhead on `owner` (nullptr for other enemies).
    EnemyB* husk(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&!isFsmBodyKind(slots_[i].kind)&&(slots_[i].kind==SceneEnemyKind::Wandering||slots_[i].kind==SceneEnemyKind::Hornhead))
            return b_[slots_[i].actor].active()?&b_[slots_[i].actor]:nullptr;
        return nullptr;}
    EnemyB* enemyB(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&usesEnemyB(slots_[i].kind))
            return b_[slots_[i].actor].active()?&b_[slots_[i].actor]:nullptr;
        return nullptr;}
    // A scene Spitter run on its FSM, by owner: body state in, FSM drive out.
    bool spitterBody(std::uint32_t owner,Vec2& p,Vec2& v,Rect& b,bool& alive){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Spitter){
            const auto& a=spitters_[slots_[i].actor];p=a.position;v=a.velocity;b=objects_[i].bounds;alive=!objects_[i].health.dead;return true;}
        return false;}
    bool spitterDrive(std::uint32_t owner,bool on){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Spitter){spitters_[slots_[i].actor].fsmDriven=on;return true;}
        return false;}
    bool projectileBodyFsmDriven(std::uint32_t owner)const{
        for(unsigned index=0;index<count_;++index){
            const auto& slot=slots_[index];if(slot.owner!=owner)continue;
            if(slot.kind==SceneEnemyKind::Spitter)return spitters_[slot.actor].fsmDriven;
            if(slot.kind==SceneEnemyKind::FungusFlyer)return flyers_[slot.actor].fsmDriven;
        }
        return false;
    }
    void spitterStep(std::uint32_t owner,float vx,float vy,float scaleX,const char* clip,bool replay,bool fire,bool dribble,const Vec2* position=nullptr){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Spitter){
            auto& a=spitters_[slots_[i].actor];if(objects_[i].health.dead)return;
            if(position)a.position=*position;
            a.fsmVelocity={vx,vy};a.scaleX=scaleX<0?-1.f:1.f;a.fsmFire=a.fsmFire||fire;a.fsmDribble=a.fsmDribble||dribble;
            if(replay&&clip)if(const auto* c=banks_[9].find(clip))a.animation.play(c,0,true);
            return;}
    }
    float spitterClipSeconds(const char* name)const{const auto* c=banks_[9].find(name);return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
    float nativeTriggerSeconds(unsigned bank,const char* name,float after)const{return bankTriggerSeconds(&banks_[bank],name,after);}
    float spitterTriggerSeconds(const char* name,float after)const{return bankTriggerSeconds(&banks_[9],name,after);}
    // The native Ruins Sentry / Ruins Sentry Fat on `owner`: its C-encounter actor (nullptr / -1 when that enemy is not a scene Ruins Sentry).
    int sentryIndex(std::uint32_t owner)const{
        for(unsigned index=0;index<count_;++index){
            const auto& slot=slots_[index];
            if(slot.active&&slot.owner==owner&&(slot.kind==SceneEnemyKind::HeavySentry||slot.kind==SceneEnemyKind::FlyingSentry)&&
               c_.actors[slot.actor].occupied()&&c_.actors[slot.actor].audioSerial==slot.cSerial)return int(slot.actor);
        }
        return -1;}
    EnemyCActor* sentry(std::uint32_t owner){const int k=sentryIndex(owner);return k>=0?&c_.actors[unsigned(k)]:nullptr;}
    void bindSentryFsmOwner(std::uint32_t owner);
    EnemyCEncounter& encounterC(){return c_;}
    // The native Gruzzer on `owner` (nullptr when that enemy is not a scene Gruzzer).
    CrossroadsEnemy* gruzzer(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Gruzzer)return &a_[slots_[i].actor];
        return nullptr;}
    // The native Vengefly flight body on `owner` (nullptr when that enemy is not a scene Vengefly).
    Buzzer* vengefly(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Vengefly)return a_[slots_[i].actor].vengefly();
        return nullptr;}
    // The native crawler on `owner` (nullptr when that enemy is not a scene crawler).
    Crawler* crawler(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::Crawler)return &crawlers_[slots_[i].actor];
        return nullptr;}
    // Native play-on-awake sources; FSMActivator only disables FSMs, not audio.
    SceneEnemyMovementAudio movementAudio(unsigned slot)const;
    CombatScene& combat(){return combat_;}
    const CombatScene& combat()const{return combat_;}
    unsigned unsupported=0;
    unsigned takeGeo(){auto n=geo_;geo_=0;return n;}
    void releaseRewards(GeoBank& bank){rewards_.release(bank);}
    void setGreed(bool enabled){rewards_.setGreed(enabled);}
    bool takeFreeze(){auto f=freeze_;freeze_=false;return f;}
    std::uint32_t savedFlags()const{return flags_;}
    const SceneSpawn* bossSpawn()const;
    const std::vector<SceneSpawn>& spawns()const{return spawns_;}
    bool spawnActive(std::uint32_t owner)const{for(const auto& spawn:spawns_)if(spawn.owner==owner)return spawn.active;return false;}
    Rect arenaFor(const SceneSpawn&,const World&)const;
    World world(const World&,const CrossroadsBoss&);
    bool hides(unsigned owner,const CrossroadsBoss&)const;
    template<class Emit> void visitDungGateOwners(Emit emit)const{
        if(std::strcmp(scene_,"Waterways_05"))return;
        for(const auto& gate:bossRoom_.gates)for(const auto owner:gate.owners)emit(owner);
    }
    bool locked()const{return mantis.locked()||brokenVessel.locked()||watchers.locked()||(mawlekStarted_&&c_.actors[mawlek_].alive());}
    bool nativeBrokenVessel()const{return brokenRoom_;}
    WatcherEncounter watchers;
    MantisLords mantis;
    BrokenVesselEncounter brokenVessel;
    const char* roomArtStem()const{return encounterArtStem();}
    void restoreBrokenVesselProgress(BrokenVesselProgress p){brokenProgress_=p;}
    SceneBattle battle;
    // Room scripts that talk to a gate FSM directly (Shaman Killed Blocker sends OPEN to the Bone Gate).
    void gateFsmEvent(const char* name){gateFsms_.event(name);}
    const SceneGateFsms::Gate* gateFsm(unsigned owner)const{return gateFsms_.gate(owner);}
    const char* gateFsmState(unsigned owner)const{return gateFsms_.state(owner);}
    void restoreWatcherProgress(WatcherProgress p){watcherProgress_=p;}
private:
    struct Slot {SceneEnemyKind kind=SceneEnemyKind::Unsupported;unsigned actor=0,bank=0,spawn=0;float scaleY=1;bool active=true;std::uint32_t owner=0;EnemyRewardConfig reward{};float goamRotation=0;std::uint32_t cSerial=0;};
    EnemyRewardQueue<capacity> rewards_;
    EnemyLifeState* life_=nullptr;
    RoomFsms* room_=nullptr;
    bool bindCombat();
    char scene_[32]{};
    void killed(const Slot&,Vec2,float,float rotation=0);
    std::vector<SceneSpawn> spawns_;
    std::vector<unsigned> activationSpawns_;
    SceneBossRoom bossRoom_;
    std::array<Slot,capacity> slots_{};
    std::array<EnemySourceDepth,capacity> audioDepths_{};
    std::array<std::uint32_t,capacity> audioSerials_{};
    std::uint32_t nextAudioSerial_=0;
    double audioSeconds_=0;
    void activateMovementAudio(unsigned slot);
    std::array<CrossroadsEnemy,pools::sceneEnemiesA> a_{};
    std::array<EnemyB,pools::sceneEnemiesB> b_{};
    std::array<Crawler,pools::sceneCrawlers> crawlers_{};
    // Save-driven spawns can grow count_; encounter objects keep fixed slots.
    static constexpr unsigned watcherObjectBegin=capacity+CrossroadsBoss::objectCapacity;
    std::array<CombatObject,watcherObjectBegin+WatcherEncounter::capacity> objects_{};
    EncounterOwnershipPool<watcherObjectBegin+WatcherEncounter::capacity> ownership_;
    static constexpr std::uint32_t mantisEncounterOwner=0xe1000000u;
    static constexpr std::uint32_t watcherEncounterOwner=0xe2000000u;
    std::array<AnimationBank,bankCount-1> banks_;
    std::array<bool,bankCount> used_{};
    struct PoolEffect{std::uint32_t owner=0;unsigned bank=0,serial=0,plays=0;const Clip* clip=nullptr;AnimationPlayer animation;
        Vec2 position{};float scaleX=1,scaleY=1,rotation=0,alpha=1,tint=1;Rect box{};int damage=0;bool show=false,live=false,over=false;};
    std::vector<PoolEffect> poolEffects_;
    // A dead enemy's corpse whose prefab has no bank of its own: the enemy's bank at the room corpse's place.
    struct CorpseView{std::uint32_t enemy=0,owner=0;unsigned bank=0;bool landed=false,show=false;AnimationPlayer animation;
        Vec2 position{};float scaleX=1,scaleY=1,rotation=0;};
    std::vector<CorpseView> corpseViews_;
    std::array<CrossroadsEnemyConfig,4> aConfig_{};
    EnemyBConfigs bConfig_{};
    CrawlerConfig crawlerConfig_{};
    const AnimationBank* crawlerArt_=nullptr;
    const NailBank* nails_=nullptr;
    EnemyRandom random_{};
    CrossroadsBoss* boss_=nullptr;
    EnemyCEncounter c_;
    // One per Blocker placement (elderPlacements): Fungus1_28 has Blocker 1 and Blocker 2.
    static constexpr unsigned elderCapacity=2;
    std::array<ElderBaldur,elderCapacity> elders_{};
    struct ZombieGuard {
        enum class Phase { Dormant, Wake, Idle, Turn, Walk, Run, Stop, Return, Anticipate,
            Strike, Recoil, StrikeEnd, StompAntic, StompJump, Land, Cooldown, Dead, Startle };
        Phase phase=Phase::Dead;
        Vec2 position{},velocity{},home{};
        PresentationPosition presentation;
        AnimationPlayer animation;
        AnimationPlayer swipe;
        struct Spurt {Vec2 position{};AnimationPlayer animation;float age=0;};
        // Shockwave Wave (sharedassets48:63): Speed 18 -> 0.45 at start, +36 per second.
        struct Wave {Vec2 position{};bool active=false;float speed=0,endTimer=0;};
        std::array<Wave,2> waves{};
        std::array<std::array<Spurt,20>,2> spurts{};
        float scaleX=-1,timer=0;
        unsigned clubRepeats=0,stompRepeats=0;
        // Woken (cleared by Return Left/Right; the next alert plays Startle).
        bool woken=true;
        bool bind(CombatObject&,const AnimationBank&,Vec2,float);
        void step(CombatObject&,const AnimationBank&,EnemyRandom,float,Hero&,const World&);
        void enter(Phase,const AnimationBank&,const char*,float=0);
    } guard_;
    struct Spitter {
        enum class Phase { Idle, Chase, Back, Fire, Dead };
        struct Shot {
            Vec2 position{},velocity{};
            PresentationPosition presentation;
            AnimationPlayer animation;
            float age=0;
            bool impact=false;
        };
        std::array<Shot,12> shots{};
        Phase phase=Phase::Idle;
        Vec2 position{},home{},velocity{},idleAcceleration{};
        PresentationPosition presentation;
        AnimationPlayer animation;
        float timer=0,scaleX=1,shotAngle=0,idleWait=0,rangeOutTimer=0;
        bool fired=false,spread=false;
        // Run on its original spitter FSM (TutorialSession::bindFsmEnemies): velocity, facing and clip come from the
        // FSM; its Fire / Fire Dribble states fire the native shots (fsmFire / fsmDribble), the body stays native.
        bool fsmDriven=false,fsmFire=false,fsmDribble=false;Vec2 fsmVelocity{};
        bool bind(CombatObject&,const AnimationBank&,Vec2,float);
        void step(CombatObject&,const AnimationBank&,EnemyRandom,float,Hero&,const World&);
        void shoot(const AnimationBank&,float,float);
    };
    // Crossroads_22 (the Aspid arena) places 12 Spitters; every other room at most 4.
    std::array<Spitter,pools::sceneSpitters> spitters_{};
    struct FungusFlyer {
        enum class Phase { Sleep, Idle, Antic, Spit, Recover, Cooldown, Dead };
        struct Gas {
            Vec2 position{},velocity{};
            PresentationPosition presentation;
            float age=0;
            bool active=false;
        };
        std::array<Gas,23> gas{};
        Phase phase=Phase::Sleep;
        Vec2 position{},home{},velocity{},target{};
        PresentationPosition presentation;
        AnimationPlayer animation,effect;
        float timer=0,scaleX=1,nextGas=0;
        // Run on its original Fungus Flyer FSM: velocity, facing and clip come from it; while the FSM is in Spit the
        // native gas is emitted (FlingObjectsFromGlobalPoolTime), and in Sleep the body is still (kinematic).
        bool fsmDriven=false,fsmSpit=false,fsmAwake=false;Vec2 fsmVelocity{};
        bool bind(CombatObject&,const AnimationBank&,Vec2,float);
        void step(CombatObject&,const AnimationBank&,EnemyRandom,float,Hero&,const World&);
    };
    std::array<FungusFlyer,4> flyers_{};
public:
    // A scene Fungus Flyer (Ambloom) run on its FSM, by owner.
    bool flyerBody(std::uint32_t owner,Vec2& p,Vec2& v,Rect& b,bool& alive){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungusFlyer){
            const auto& a=flyers_[slots_[i].actor];p=a.position;v=a.velocity;b=objects_[i].bounds;alive=!objects_[i].health.dead;return true;}
        return false;}
    bool flyerDrive(std::uint32_t owner,bool on){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungusFlyer){flyers_[slots_[i].actor].fsmDriven=on;return true;}
        return false;}
    void flyerStep(std::uint32_t owner,float vx,float vy,float scaleX,const char* clip,bool replay,bool spit,bool awake,const Vec2* position=nullptr){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungusFlyer){
            auto& a=flyers_[slots_[i].actor];if(objects_[i].health.dead)return;
            if(position)a.position=*position;
            a.fsmVelocity={vx,vy};a.scaleX=scaleX<0?-1.f:1.f;a.fsmSpit=spit;a.fsmAwake=awake;
            if(replay&&clip)if(const auto* c=banks_[10].find(clip))a.animation.play(c,0,true);
            return;}
    }
    // What the Ambloom's C# Wake Region (56 x 32 on the flyer) and its Attack R / Attack L triggers report for this hero
    // box: the FSM gets WAKE / SLEEP and HERO ENTER R / L from them (the trigger children are not in the FSM table).
    bool flyerSenses(std::uint32_t owner,Rect hero,bool& wake,bool& right,bool& left)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungusFlyer){
            const auto& a=flyers_[slots_[i].actor];
            const Rect attack{-.05581f,-8.80893f,3.66158f,-.64966f};
            wake=overlaps(boxBounds(a.position,{-28,-16,28,16}),hero);
            right=overlaps(boxBounds(a.position,attack),hero);left=overlaps(boxBounds(a.position,attack,-1),hero);
            return true;}
        return false;}
    float flyerClipSeconds(const char* name)const{const auto* c=banks_[10].find(name);return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
private:
    struct Jellyfish {
        enum class Phase { Sleep, Idle, Jump, Corpse, Startle, Chase, Dead };
        Phase phase=Phase::Sleep;
        SceneEnemyKind kind=SceneEnemyKind::Unsupported;
        Vec2 position{},home{},velocity{},direction{};
        PresentationPosition presentation;
        AnimationPlayer animation;
        float timer=0,scaleX=1;
        // A Jellyfish Baby run on its original FSM (Init / Randomise / Idle IdleBuzzV2): velocity and facing come
        // from it; the body still moves and collides here.
        bool fsmDriven=false;Vec2 fsmVelocity{};
        bool bind(CombatObject&,const AnimationBank&,SceneEnemyKind,Vec2,float,EnemyRandom);
        Rect body()const;
        void die(CombatObject&,const AnimationBank&,EnemyRandom);
        void step(CombatObject&,const AnimationBank&,EnemyRandom,float,Hero&,const World&);
    };
    std::array<Jellyfish,capacity> jellyfish_{};
public:
    // A scene Jellyfish Baby (or its inert variant) run on its FSM, by owner.
    Jellyfish* jellyBaby(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&(slots_[i].kind==SceneEnemyKind::JellyfishBaby||slots_[i].kind==SceneEnemyKind::JellyfishInert))return &jellyfish_[slots_[i].actor];
        return nullptr;}
    bool jellyBabyAlive(std::uint32_t owner,Rect& b)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&(slots_[i].kind==SceneEnemyKind::JellyfishBaby||slots_[i].kind==SceneEnemyKind::JellyfishInert)){b=objects_[i].bounds;return !objects_[i].health.dead;}
        return false;}
    // Tk2dPlayFrame / Tk2dPlayAnimation on a Jellyfish Baby (or inert) run on its FSM: replay the clip (the default
    // Baby Idle when none has played) from that frame.
    void jellyBabyClip(std::uint32_t owner,const char* clip,unsigned frame){
        if(auto* j=jellyBaby(owner))if(const auto* c=banks_[11].find(clip?clip:"Baby Idle"))
            j->animation.play(c,std::min(frame,c->count?unsigned(c->count)-1:0u),true);}
    float jellyBabyFrameSeconds(const char* name,unsigned frame)const{
        const auto* c=banks_[11].find(name&&*name?name:"Baby Idle");return c&&c->fps>0?float(frame)/float(c->fps):-1.f;}
    // The Blocker run on its Blocker Control FSM, by owner.
    ElderBaldur* elderFsm(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].active&&slots_[i].kind==SceneEnemyKind::ElderBaldur)return &elders_[slots_[i].actor];
        return nullptr;}
    float elderClipSeconds(const char* name)const{const auto* c=banks_[7].find(name);return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
    float jellyBabyClipSeconds(const char* name)const{const auto* c=banks_[11].find(name);return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
private:
    struct FungoonBaby {
        enum class Phase { Sleep, Awake, Dead };
        Phase phase=Phase::Sleep;
        Vec2 home{},position{},velocity{},acceleration{};
        // FaceDirection pauseBetweenTurns 0.5 s.
        float turnPause=0;
        PresentationPosition presentation;
        AnimationPlayer animation;
        float timer=0,scaleX=1;
        // Run on its original Fungoon baby FSM: velocity, facing and clip come from it; the body still moves and
        // collides here and reports the sides it bumps (fsmBonks: 2 right, 8 left) for CheckCollisionSideEnter.
        bool fsmDriven=false,fsmAwake=false;Vec2 fsmVelocity{};unsigned fsmBonks=0;
        bool bind(CombatObject&,const AnimationBank&,Vec2,float);
        Rect body()const;
        void step(CombatObject&,const AnimationBank&,EnemyRandom,float,Hero&,const World&);
    };
    std::array<FungoonBaby,capacity> fungoonBabies_{};
    // The shared body of an enemy that has only its original FSM (Ceiling Dropper first, 2026-12-07): the FSM sets
    // velocity, angle and clip (TutorialSession::syncFsmEnemiesOut); the body moves against the terrain, reports the
    // sides it hits (bonks: 1 roof, 2 right, 4 ground, 8 left), takes nail hits (HP from the room's HealthManager
    // table) and hurts the hero on contact while its collider is on.
public:
    struct WalkerDrive {
        Vec2 position{},velocity{},scale{1,1};
        Rect local{-.5f,-.5f,.5f,.5f};  // collider around the pivot (the FSM object's table box)
        AnimationPlayer animation;
        AnimationPlayer* carriedAnimation=nullptr;
        AnimationPlayer& walkerPlayer(){return carriedAnimation?*carriedAnimation:animation;}
        bool walking=false;
        const AnimationBank* bank=nullptr;
        const char* clipPrefix=nullptr;
        // Walker (decompiled Walker.cs) of a kind that has one (fsmBodyWalkers): state, facing, timers, and the TURN RIGHT /
        // TURN LEFT events it sends to the FSM object (walkerEvents 1 / 2). walking: Walking or Turning (it owns velocity x).
        const WalkerConfig* walker=nullptr;
        enum class WalkerState:std::uint8_t{NotReady,Waiting,Stopped,Walking,Turning};
        WalkerState wstate=WalkerState::NotReady;
        bool controlled=false,inactive=false,camOk=false,heroXOk=false,seesHero=false;
        int facing=0,turningFacing=0;
        float walkTime=0,pauseTime=0,turnCooldown=0,lastDt=0;
        std::uint32_t rng=1;unsigned walkerEvents=0;
        Vec2 camera{},heroPos{};
        // The terrain of the last step, copied: FSM actions (Walker Go / StartMoving) run walkerUpdate outside step,
        // after a per-frame World argument is gone (2026-12-09 Waterways_01 crash: rayContours read a dead World).
        // A World is a few pointers into the room's terrain and counts; copying it allocates nothing.
        World world{};bool hasWorld=false;
        float rand01(){rng=rng*1664525u+1013904223u;return float(rng>>8)/16777216.f;}
        float range(float a,float b){return a+(b-a)*rand01();}
        const Clip* findClip(const char* name)const;
        void walkerInit(const WalkerConfig* config);void walkerUpdate(float dt);void walkerPlay(const char* name);
        bool sweep(int dir,Vec2 off,float dist)const;
        void beginStopped(bool controlledStop);void endStopping();void beginWalkingOrTurning(int f);
        void beginWalking(int f);void beginTurning(int f);void endTurning();
        void go(int f);void startMoving();void cancelTurn();void changeFacing(int f);void recieveGo(int f);
        bool drives() const { return wstate!=WalkerState::NotReady&&!(wstate==WalkerState::Stopped&&controlled); }
        bool ownsHorizontal() const { return walking||(wstate==WalkerState::Stopped&&!controlled); }
    };
private:
    struct FsmBody : EnemySpriteFlash, WalkerDrive {
        Rect bounds()const{return boxBounds(position,local,1);}
        float angle=0;
        float fsmGravity=0;
        // The body's own collider is off and a child collider on the enemy layer stands in for it (Hollow Knight Boss /
        // Colliders: Idle, Slash, Dash ...): its box from the body position. HitTaker passes a hit on it to the body.
        Rect childHit{};bool childHitOn=false;
        PresentationPosition presentation;
        struct Part{std::uint32_t owner=0,plays=0;Vec2 position{};float scaleX=1,depth=0;AnimationPlayer animation;bool show=false;};
        std::array<Part,4> parts{};
        unsigned bonks=0,injurySerial=0;
        int lastHp=0;unsigned lastHits=0;bool lastKnown=false;
        bool dead=false,gone=false,show=true,transformDriven=false,kinematic=false;
        int contactDamage=-1;
        float recoilTime=0,recoilSpeed=15,recoilBaseSpeed=15,recoilDuration=.15f,recoilDx=0,recoilDy=0;
        bool recoilEnabled=true,recoilFreeze=false,preventRecoilUp=false;
        FsmBodyConfig config{};
        const std::vector<Rect>* frameBodies=nullptr;
        void initWalker(SceneEnemyKind kind,bool startInactive);
        bool bind(CombatObject&,const AnimationBank&,Vec2,Vec2);
        void playAuthoredClip(){if(config.authoredClip)if(const Clip* c=bank?bank->find(config.authoredClip):nullptr)animation.play(c);}
        void step(CombatObject&,float,Hero&,const World&);
        static void acceptedHit(void*,const NailHit&,const NailContact*);
    };
    std::array<FsmBody,capacity> fsmBodies_{};
    bool brokenVesselLocked()const{for(unsigned i=0;i<count_;++i)if(slots_[i].kind==SceneEnemyKind::BrokenVessel){const auto& body=fsmBodies_[slots_[i].actor];return !body.dead&&!body.gone;}return false;}
    bool brokenVesselExitOpen()const{return !brokenVesselLocked();}
public:
    bool pendingFsmBody(std::uint32_t owner)const{
        for(const auto& spawn:spawns_)if(spawn.owner==owner)return isFsmBodyKind(sceneEnemyKind(spawn.prefab));
        return false;}
    FsmBody* fsmBody(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==owner&&isFsmBodyKind(slots_[i].kind))return &fsmBodies_[slots_[i].actor];
        return nullptr;}
    CombatObject* fsmBodyObject(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==owner&&isFsmBodyKind(slots_[i].kind))return &objects_[i];
        return nullptr;}
    const FsmBody* fsmBody(std::uint32_t owner)const{return const_cast<SceneEnemies*>(this)->fsmBody(owner);}
    FsmBodyDiagnostic fsmBodyDiagnostic(std::uint32_t owner)const;
    const AnimationBank* fsmBodyBank(std::uint32_t owner)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&isFsmBodyKind(slots_[i].kind)&&slots_[i].bank)return &banks_[slots_[i].bank-1];
        return nullptr;}
    float fsmBodyFrameSeconds(std::uint32_t owner,const char* name,std::uint32_t frame)const{
        const auto* body=fsmBody(owner);const auto* c=body?body->findClip(name):nullptr;
        return c&&c->fps>0&&c->count?float(std::min<std::uint32_t>(frame,c->count-1))/float(c->fps):-1.f;}
    float fsmBodyClipSeconds(std::uint32_t owner,const char* name)const{
        const auto* body=fsmBody(owner);const auto* c=body?body->findClip(name):nullptr;return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
    // A child part of an FSM body (FsmBody::Part): its world position, mirror, renderer state and the clip the FSM
    // played on it (plays: the table's Tk2dPlayAnimation count, a new count restarts the clip). False when the bank has
    // no such clip or the four part slots are full.
    // Pooled prefab instances drawn from a converted tk2d library (room-spawns.bin HRPV, tools/psp/room_prefab_pool.py):
    // False Knight Shockwave Spurt, Mace Head Bug. bindPoolEffect loads the bank (an enemy kind's or an effect bank)
    // at room entry; poolEffect sets the instance's table state each frame (a new spawn serial replays its default
    // clip: tk2dSpriteAnimator playAutomatically / RecycleAfter2dtkAnimation.OnEnable PlayFromFrame(0)) and returns
    // true once a Once clip has ended (tk2dSpriteAnimator.Playing false).
    bool bindPoolEffect(const char* root,std::uint32_t owner,const char* bankStem,const char* clip);
    const AnimationBank* poolEffectBank(std::uint32_t owner)const;
    void corpseView(std::uint32_t enemy,std::uint32_t corpse,bool active,bool landed,Vec2 position,float scaleX,float scaleY,float rotation);
    // The room's corpse has art of its own: the enemy's native corpse is not drawn beside it.
    void corpseCovers(std::uint32_t enemy,std::uint32_t corpse){
        for(auto& c:corpseViews_)if(c.owner==corpse){c.enemy=enemy;return;}
        corpseViews_.push_back({});corpseViews_.back().enemy=enemy;corpseViews_.back().owner=corpse;}
    // Owners whose picture this class draws from the enemy art: enemies, their thrown corpses, pooled effects.
    template<class F> void visitArtOwners(F visit)const{
        for(unsigned i=0;i<count_;++i){const auto& s=slots_[i];
            if(s.owner&&(!isFsmBodyKind(s.kind)||fsmBodies_[s.actor].animation.clip))visit(s.owner);}
        for(const auto& c:corpseViews_)if(c.animation.clip)visit(c.owner);
        for(const auto& e:poolEffects_)if(e.animation.clip)visit(e.owner);
    }
    bool hasCorpseView(std::uint32_t enemy)const{for(const auto& c:corpseViews_)if(c.enemy==enemy)return true;return false;}
    bool poolEffect(std::uint32_t owner,bool active,bool visible,unsigned serial,Vec2 position,float scaleX,float scaleY,float rotation,
                    Rect box,int damage,float alpha=1,const char* clip=nullptr,float tint=1,bool over=false,
                    unsigned plays=0,std::uint32_t frame=0);
    bool fsmBodyPart(std::uint32_t owner,std::uint32_t child,bool show,const char* clip,std::uint32_t plays,std::uint32_t frame,
                     Vec2 position,float scaleX,float depth){
        auto* f=fsmBody(owner);const auto* b=fsmBodyBank(owner);if(!f||!b)return false;
        FsmBody::Part* part=nullptr;
        for(auto& q:f->parts)if(q.owner==child){part=&q;break;}
        const Clip* c=clip&&*clip?b->find(clip):nullptr;
        if(!part){if(!c)return false;for(auto& q:f->parts)if(!q.owner){part=&q;part->owner=child;part->plays=plays-1;break;}}
        if(!part)return false;
        if(c&&(part->plays!=plays||part->animation.clip!=c)){part->animation.play(c,frame,true);part->plays=plays;}
        part->show=show&&part->animation.clip;part->position=position;part->scaleX=scaleX;part->depth=depth;
        return part->animation.clip!=nullptr;}
    void fsmBodyPartHide(std::uint32_t owner,std::uint32_t child){
        if(auto* f=fsmBody(owner))for(auto& part:f->parts)if(part.owner==child){part.show=false;return;}}
    // frame: Tk2dPlayFrame (tk2dSpriteAnimator.PlayFromFrame) starts the clip there; 0 for a plain play.
    void fsmBodyClip(std::uint32_t owner,const char* clip,std::uint32_t frame=0){
        if(auto* f=fsmBody(owner))if(const auto* c=f->findClip(clip))f->animation.play(c,frame,true);}
    // The FSM ended the enemy (InstaDeath, deactivated): the body dies once, as a nail kill would.
    // tk2d frame triggers of the body's clip: seconds from the clip start of its first trigger frame after `after`.
    float fsmBodyTriggerSeconds(std::uint32_t owner,const char* name,float after)const{
        const auto* b=fsmBodyBank(owner);const auto* body=fsmBody(owner);const auto* c=body?body->findClip(name):nullptr;
        if(!c||c->fps<=0)return -1;
        const long from=after<0?-1:long(after*c->fps+1e-3f);
        for(const auto& e:b->events.entries()){
            if(e.frame<c->first||e.frame>=c->first+c->count)continue;
            const long f=long(e.frame-c->first);if(f>from)return float(f)/c->fps;}
        return -1;}
    void fsmBodyWalker(std::uint32_t owner,bool walk,int facing){
        auto* f=fsmBody(owner);if(!f||!f->config.walkClip)return;
        if(facing)f->scale.x=facing>0?std::fabs(f->scale.x):-std::fabs(f->scale.x);
        if(walk&&!f->walking&&f->bank)if(const auto* c=f->bank->find(f->config.walkClip))f->animation.play(c,0,true);
        f->walking=walk;if(!walk)f->velocity.x=0;}
    void fsmBodyEnd(std::uint32_t owner){if(auto* o=fsmBodyObject(owner);o&&!o->health.dead){o->health.hp=0;o->health.dead=true;}}
    // Quirrel shares Uumuu's body; without a health row he has no HealthManager. Other kinds always have one.
    bool fsmBodyWithoutHealth(std::uint32_t owner)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==owner)return slots_[i].kind==SceneEnemyKind::UumuuBody;
        return false;
    }
    bool fsmBodyDeathManaged(std::uint32_t owner)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==owner)
            return isDreamWarriorKind(slots_[i].kind);
        return false;
    }
private:
    static float bankTriggerSeconds(const AnimationBank* bank,const char* name,float after){
        const auto* clip=bank?bank->find(name):nullptr;
        if(!clip||clip->fps<=0)return -1;
        const long from=after<0?-1:long(after*clip->fps+1e-3f);
        for(const auto& event:bank->events.entries()){
            if(event.frame<clip->first||event.frame>=clip->first+clip->count)continue;
            const long frame=long(event.frame-clip->first);if(frame>from)return float(frame)/clip->fps;}
        return -1;}
public:
    // A scene Fungoon Baby run on its FSM, by owner.
    FungoonBaby* fungoon(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungoonBaby)return &fungoonBabies_[slots_[i].actor];
        return nullptr;}
    bool fungoonAlive(std::uint32_t owner,Rect& b)const{
        for(unsigned i=0;i<count_;++i)if(slots_[i].owner==owner&&slots_[i].kind==SceneEnemyKind::FungoonBaby){b=objects_[i].bounds;return !objects_[i].health.dead;}
        return false;}
    void fungoonClip(std::uint32_t owner,const char* clip){
        if(auto* f=fungoon(owner))if(const auto* c=banks_[12].find(clip))f->animation.play(c,0,true);}
    float fungoonClipSeconds(const char* name)const{const auto* c=banks_[12].find(name);return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;}
private:
    SceneBoolSave* sceneBools_=nullptr;
    bool elderPlacement_=false;
    unsigned elderCount_=0;  // Blocker placements in this room; each keeps its roller in objects_[capacity-1-i]
    int elderIndex(std::uint32_t owner)const;
    bool elderDefeated(unsigned index)const;
    CombatScene combat_;
    std::vector<Solid> solids_;
    std::vector<TerrainShape> lockShapes_;
    std::vector<Vec2> lockVertices_;
    std::uint32_t lockVertexCount_=0,lockVertexRevision_=0;  // terrain vertices copied, and their revision
    Rect mawlekArena_{};
    unsigned count_=0,geo_=0,mawlek_=EnemyCEncounter::capacity;
    bool cityCrestSpent_=false;
    std::uint32_t flags_=0;
    bool freeze_=false,mawlekStarted_=false,watcherRoom_=false,mantisRoom_=false,mantisDefeated_=false,brokenRoom_=false,gruzRoom_=false;
    // Battle gates run by their own PlayMaker FSMs (Crossroads_10, include/scene_gate_fsms.hpp). The FSM runtime
    // is not hashed; gateFsmBits_ mirrors the collider/destroyed state the simulation reads from it.
    SceneGateFsms gateFsms_;
    std::vector<unsigned> gateFsmColliders_,gateFsmOwners_;
    // 0 before the fight, 1 closed, 2 waiting End Wait 2 s, 3 opened.
    unsigned gateFsmStage_=0;
    float gateFsmOpenWait_=0;
    std::uint32_t gateFsmBits_=0;
    void updateGateFsms(float dt);
    bool gateFsmCollider(unsigned collider,bool& enabled)const;
    bool roomFsmCollider(unsigned collider)const{return std::binary_search(roomFsmColliders_.begin(),roomFsmColliders_.end(),collider);}
    std::vector<unsigned> roomFsmColliders_;
    std::vector<std::uint32_t> sentryFsmOwners_;
    bool sentryFsmOwner(std::uint32_t owner)const;
    WatcherProgress watcherProgress_{};
    BrokenVesselProgress brokenProgress_{};
    unsigned nailSmithUpgrades_=0;
    bool activateSpawn(unsigned,const World&);
    unsigned combatObjectCount() const;
};
}
