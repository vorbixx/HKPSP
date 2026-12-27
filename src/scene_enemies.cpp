#include "contact_sides.hpp"
#include "scene_enemies.hpp"
#include "broken_vessel_data.hpp"
#include "room_fsms.hpp"
#include "hero_tuning.hpp"
#include <algorithm>
#include <cmath>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace hk3ds {
namespace {
constexpr std::size_t fsmPageBytes=512u*512u+1040u;
constexpr std::size_t fsmPreloadBudget=31u*(512u*512u+3072u);
std::size_t fsmBankBytes(const char* path){
    auto* file=std::fopen(path,"rb");
    if(!file)return 0;
    char magic[4];std::uint32_t header[4]{};
    const bool valid=std::fread(magic,1,4,file)==4&&!std::memcmp(magic,"HKA1",4)&&
        std::fread(header,4,4,file)==4&&header[0]>0&&header[0]<=32&&header[1]<=8192;
    const long length=valid&&std::fseek(file,0,SEEK_END)==0?std::ftell(file):-1;
    std::fclose(file);
    return length>=20?std::size_t(header[0])*fsmPageBytes:0;
}
// Flying Sentry Nail "Start Idle" per placement (crossroads-scenes dumps, build 22529139):
// false (wall rest until woken) for these owners, true for every other Ruins Flying Sentry.
bool flyingSentryStartIdle(const char* scene,std::uint32_t owner){
    static constexpr struct {const char* scene;std::uint32_t owner;} wall[]={{"Ruins1_05",215},{"Ruins1_05",30},
        {"Ruins2_01",845},{"Ruins2_03b",628},{"Abyss_01",927},{"Waterways_13",1602},{"Waterways_13",766}};
    for(const auto& w:wall)if(owner==w.owner&&!std::strcmp(scene,w.scene))return false;
    return true;
}
// Shroom Brawler "Facing Right" per placement (crossroads-scenes dumps, build 22529139).
bool brawlerFacingRight(const char* scene,std::uint32_t owner){
    return (owner==76&&!std::strcmp(scene,"Fungus2_05"))||(owner==2678&&!std::strcmp(scene,"Fungus2_30"));
}
// Worm Control "Start Down" false per placement (crossroads-scenes dumps, build 22529139).
bool goamStartDown(const char* scene,std::uint32_t owner){
    static constexpr struct {const char* scene;std::uint32_t owner;} up[]={{"Crossroads_12",596},{"Crossroads_13",120},
        {"Crossroads_13",437},{"Crossroads_13",527},{"Crossroads_13",588},{"Crossroads_13",685},{"Crossroads_42",1285},
        {"Crossroads_42",199},{"Crossroads_42",539},{"Crossroads_42",872},{"Deepnest_44",1113},{"Deepnest_44",2100},
        {"Deepnest_44",79},{"Deepnest_44",931}};
    for(const auto& u:up)if(owner==u.owner&&!std::strcmp(scene,u.scene))return false;
    return true;
}
bool prefab(const char* name,const char* base){
    const auto n=std::strlen(base);if(std::strncmp(name,base,n))return false;
    if(!name[n])return true;
    const char* p=name+n;if(*p++!=' ')return false;
    const bool bracket=*p=='(';if(bracket)++p;
    if(*p<'0'||*p>'9')return false;
    while(*p>='0'&&*p<='9')++p;
    if(bracket&&*p++!=')')return false;
    return !*p;
}
bool enabled(const SceneSpawn& e){
    const auto kind=sceneEnemyKind(e.prefab);
    // Boss prefabs start inactive in the source; their encounter owns activation.
    return e.saveActive&&(e.active||isDreamWarriorKind(kind)||kind==SceneEnemyKind::Mawlek||
        kind>=SceneEnemyKind::GruzMother);
}
bool isJellyfish(SceneEnemyKind kind){
    return kind>=SceneEnemyKind::Jellyfish&&kind<=SceneEnemyKind::JellyfishInert;
}

}  // namespace
unsigned fsmBodyIndex(SceneEnemyKind k){
    static unsigned short rows[256];static bool ready=false;
    if(!ready){
        for(auto& row:rows)row=0xffff;
        for(unsigned i=0;i<fsmBodyKindCount;++i)
            rows[unsigned(fsmBodySceneKinds[i])]=static_cast<unsigned short>(i);
        ready=true;
    }
    const unsigned row=rows[unsigned(k)&255];
    return row==0xffff?0:row;
}
namespace {
unsigned asset(SceneEnemyKind k){

    if(k==SceneEnemyKind::Wandering||k==SceneEnemyKind::Hornhead)return 5;

    if(usesSharedEncounterBank(k))return 6;
    if(k==SceneEnemyKind::FungoonBaby)return 13;
    if(k==SceneEnemyKind::FungCrawler)return 14;
    if(isFsmBodyKind(k))return fsmBodyBankSlot(fsmBodyKinds[fsmBodyIndex(k)].stem);
    if(isJellyfish(k))return 12;
    if(k==SceneEnemyKind::ZombieGuard)return 9;
    if(k==SceneEnemyKind::Spitter)return 10;
    if(k==SceneEnemyKind::FungusFlyer)return 11;
    if(k==SceneEnemyKind::ElderBaldur)return 8;
    if(k==SceneEnemyKind::Crawler)return 0;
    if(k>=SceneEnemyKind::Tiktik&&k<=SceneEnemyKind::Hatchling)return 1+unsigned(k)-unsigned(SceneEnemyKind::Tiktik);
    if(k>=SceneEnemyKind::Wandering&&k<=SceneEnemyKind::Goam)return 5;
    return 6;
}
EnemyCKind cKind(SceneEnemyKind k){
    switch(k){
    case SceneEnemyKind::Baldur:return EnemyCKind::Baldur;
    case SceneEnemyKind::Mother:return EnemyCKind::AspidMother;
    case SceneEnemyKind::Brawler:return EnemyCKind::MushroomBrawler;
    case SceneEnemyKind::HeavySentry:return EnemyCKind::HeavySentry;
    case SceneEnemyKind::FlyingSentry:return EnemyCKind::FlyingSentry;
    default:return EnemyCKind::BroodingMawlek;
    }
}
const EnemyRewardConfig& rewardFor(const SceneSpawn& e,SceneEnemyKind k){
    static const EnemyRewardConfig empty{};
    static const EnemyRewardConfig elder{25,5,0,{},true,false,false}; // level50-4585/4637
    static const EnemyRewardConfig guard{20,5,0,{},false,true,false};
    static const EnemyRewardConfig spitter{6,0,0,{},false,false,false};
    static const EnemyRewardConfig jellyfish{5,0,0,{},false,false,false};
    static const EnemyRewardConfig fungoonBaby{2,0,0,{},false,false,false};
    if(e.hasReward)return e.reward;
    if(k==SceneEnemyKind::FungoonBaby||k==SceneEnemyKind::FungCrawler)return fungoonBaby;
    if(k==SceneEnemyKind::Jellyfish)return jellyfish;
    if(k==SceneEnemyKind::ZombieGuard)return guard;
    if(k==SceneEnemyKind::Spitter||k==SceneEnemyKind::FungusFlyer)return spitter;
    if(k==SceneEnemyKind::ElderBaldur)return elder;
    if(k>=SceneEnemyKind::Brawler)return empty;
    return enemyRewardConfig(EnemyRewardKind(unsigned(k)-unsigned(SceneEnemyKind::Crawler)));
}
struct ElderPlacement { unsigned owner, terrainOwner, collider; };
// Blocker placements by scene: owner, the wall it guards and that wall's collider (0: none). Fungus1_28 Blocker 2 /
// Blocker 1 stand in the open (their Blocker Control FSMs, no Battle Scene wall).
struct ElderPlacements { ElderPlacement at[2]; unsigned count; };
ElderPlacements elderPlacements(const char* scene){
    if(!std::strcmp(scene,"Crossroads_11_alt"))return {{{729,731,2936}},1};
    if(!std::strcmp(scene,"Crossroads_ShamanTemple"))return {{{2371,2369,9301}},1};
    if(!std::strcmp(scene,"Fungus1_28"))return {{{566,0,0},{1614,0,0}},2};
    return {};
}
bool elderPlaced(const char* scene,unsigned owner){
    const auto p=elderPlacements(scene);
    for(unsigned i=0;i<p.count;++i)if(p.at[i].owner==owner)return true;
    return false;
}
SceneEnemyKind placementKind(const SceneSpawn& e,const char* scene){
    const auto k=sceneEnemyKind(e.prefab);
    if(prefab(e.prefab,"Tiny Spider"))return SceneEnemyKind::Unsupported;
    if(k==SceneEnemyKind::ZombieGuard&&(std::strcmp(scene,"Crossroads_21")||e.owner!=1207))return SceneEnemyKind::Unsupported;
    if(isFsmBodyKind(k)&&!fsmBodyBankSlot(fsmBodyKinds[fsmBodyIndex(k)].stem))return SceneEnemyKind::Unsupported;
    // Other Blocker instances need their own source placement/range audit.
    if(k==SceneEnemyKind::ElderBaldur){
        if(!elderPlaced(scene,e.owner))return SceneEnemyKind::Unsupported;
    }
    return k;
}
EnemyBConfig fungCrawlerConfig(){
    EnemyBConfig config{};
    config.hp=12;config.damage=1;config.smallGeo=2;
    config.body={-0.6874996f,-0.989348f,0.5332104f,0.044912f};
    config.speed=4;config.gravity=1;config.recoilSpeed=15;config.recoilDuration=.15f;
    config.hideTime=config.upTime=config.downTime=config.exposedTime=1;
    return config;
}
}
bool usesEnemyB(SceneEnemyKind kind){
    return (kind>=SceneEnemyKind::Wandering&&kind<=SceneEnemyKind::Goam&&kind!=SceneEnemyKind::Wandering&&kind!=SceneEnemyKind::Hornhead)||kind==SceneEnemyKind::FungCrawler;
}
FsmBodyConfig fsmBodyPlacementConfig(SceneEnemyKind kind,const char* prefabName){
    (void)prefabName;
    auto config=fsmBodyConfig(kind);
    return config;
}
SceneEnemyKind sceneEnemyKind(const char* name){
    if(!name)return SceneEnemyKind::Unsupported;
    if(prefab(name,"Crawler")||prefab(name,"Crawler Fixed"))return SceneEnemyKind::Crawler;
    if(prefab(name,"Hatcher Baby Spawner"))return SceneEnemyKind::Hatchling;
    for(unsigned i=0;i<4;++i)if(prefab(name,crossroadsEnemyRegistry[i].prefab)||(i==2&&prefab(name,"Buzzer 2")))return SceneEnemyKind(unsigned(SceneEnemyKind::Tiktik)+i);
    for(unsigned i=0;i<4;++i)if(prefab(name,enemyBRegistry[i].prefab))return SceneEnemyKind(unsigned(SceneEnemyKind::Wandering)+i);
    if(prefab(name,"Zombie Runner Sp"))return SceneEnemyKind::Wandering;
    if(prefab(name,"Zombie Hornhead Sp"))return SceneEnemyKind::Hornhead;
    if(prefab(name,"Zombie Barger"))return SceneEnemyKind::Bully;
    if(prefab(name,"Roller"))return SceneEnemyKind::Baldur;
    if(prefab(name,"Blocker"))return SceneEnemyKind::ElderBaldur;
    if(prefab(name,"Zombie Guard"))return SceneEnemyKind::ZombieGuard;
    if(prefab(name,"Spitter"))return SceneEnemyKind::Spitter;
    if(prefab(name,"Fungus Flyer"))return SceneEnemyKind::FungusFlyer;
    if(prefab(name,"Jellyfish"))return SceneEnemyKind::Jellyfish;
    if(prefab(name,"Jellyfish Baby"))return SceneEnemyKind::JellyfishBaby;
    if(prefab(name,"Jellyfish Baby Inert"))return SceneEnemyKind::JellyfishInert;
    if(prefab(name,"Fungoon Baby"))return SceneEnemyKind::FungoonBaby;
    if(prefab(name,"Fung Crawler"))return SceneEnemyKind::FungCrawler;
    if(prefab(name,"Infected Knight"))return SceneEnemyKind::BrokenVessel;
    if(prefab(name,"Mega Moss Charger"))return SceneEnemyKind::MassiveMossCharger;
    if(prefab(name,"Fluke Mother"))return SceneEnemyKind::FlukeMother;
    if(prefab(name,"Mage Balloon"))return SceneEnemyKind::MageBalloon;
    if(prefab(name,"Hopper")||prefab(name,"Grass Hopper"))return SceneEnemyKind::Hopper;
    if(prefab(name,"Colosseum_Miner"))return SceneEnemyKind::ZombieMiner;
    if(prefab(name,"Zombie Beam Miner Rematch"))return SceneEnemyKind::BeamMiner;
    if(prefab(name,"Spider Flyer")||prefab(name,"Tiny Spider")||prefab(name,"Zombie Spider"))return SceneEnemyKind::SpiderMini;
    if(prefab(name,"Ruins Flying Sentry Javelin"))return SceneEnemyKind::FlyingSentry;
    if(prefab(name,"Moss Knight Fat"))return SceneEnemyKind::MossKnightFat;
    if(prefab(name,"Parasite Balloon"))return SceneEnemyKind::ParasiteBalloon;
    for(unsigned index=0;index<fsmBodyKindCount;++index)
        for(const char* entry:fsmBodyKinds[index].prefabs)
            if(entry&&prefab(name,entry))return fsmBodySceneKinds[index];
    if(prefab(name,"Hatcher"))return SceneEnemyKind::Mother;
    if(prefab(name,"Mawlek Body"))return SceneEnemyKind::Mawlek;
    if(prefab(name,"Mushroom Brawler"))return SceneEnemyKind::Brawler;
    if(prefab(name,"Ruins Sentry")||prefab(name,"Ruins Sentry 1")||prefab(name,"Ruins SentryB"))return SceneEnemyKind::Sentry;
    if(prefab(name,"Ruins Sentry Fat")||prefab(name,"Ruins Sentry FatB")||prefab(name,"Ruins Sentry Fat B"))return SceneEnemyKind::HeavySentry;
    if(prefab(name,"Ruins Flying Sentry")||prefab(name,"Ruins Flying SentryB"))return SceneEnemyKind::FlyingSentry;
    if(prefab(name,"Giant Fly"))return SceneEnemyKind::GruzMother;
    if(prefab(name,"False Knight New"))return SceneEnemyKind::FalseKnight;
    if(prefab(name,"False Knight Dream"))return SceneEnemyKind::FalseKnightBody;
    if(prefab(name,"Dung Defender"))return SceneEnemyKind::DungDefender;
    if(prefab(name,"Mantis Lord")||prefab(name,"Mantis Lord S1")||prefab(name,"Mantis Lord S2"))return SceneEnemyKind::MantisLords;
    if(prefab(name,"Black Knight 1")||prefab(name,"Black Knight 2")||prefab(name,"Black Knight 3")||
       prefab(name,"Black Knight 4")||prefab(name,"Black Knight 5")||prefab(name,"Black Knight 6"))return SceneEnemyKind::WatcherKnights;
    if(prefab(name,"Mega Jellyfish")||prefab(name,"Quirrel Land"))return SceneEnemyKind::UumuuBody;

    if(prefab(name,"Mimic Spider"))return SceneEnemyKind::Nosk;
    if(prefab(name,"Hive Knight"))return SceneEnemyKind::HiveKnight;
    if(prefab(name,"Lobster")||prefab(name,"Lobster Lancer"))return SceneEnemyKind::GodTamer;
    if(prefab(name,"Grey Prince"))return SceneEnemyKind::GreyPrinceZote;
    if(prefab(name,"Hollow Knight Boss"))return SceneEnemyKind::HollowKnight;
    if(prefab(name,"Mage Lord")||prefab(name,"Mage Lord Phase2")||
       prefab(name,"Dream Mage Lord")||prefab(name,"Dream Mage Lord Phase2"))return SceneEnemyKind::SoulMaster;
    if(prefab(name,"Crystal Guardian"))return SceneEnemyKind::CrystalGuardian;
    if(prefab(name,"Enraged Crystal Guardian"))return SceneEnemyKind::EnragedGuardian;
    if(prefab(name,"Traitor Lord")||prefab(name,"Mantis Traitor Lord"))return SceneEnemyKind::TraitorLord;
    if(prefab(name,"Collector")||prefab(name,"Jar Collector"))return SceneEnemyKind::Collector;
    if(prefab(name,"Hornet Boss 1")||prefab(name,"Hornet Boss 2"))return SceneEnemyKind::Hornet2;

    if(prefab(name,"Giant Buzzer")||prefab(name,"Giant Buzzer Col"))return SceneEnemyKind::VengeflyKing;
    if(prefab(name,"Grimm Boss"))return SceneEnemyKind::Grimm;
    if(prefab(name,"Nightmare Grimm Boss"))return SceneEnemyKind::NightmareGrimm;
    if(prefab(name,"Radiance"))return SceneEnemyKind::Radiance;
    if(prefab(name,"Mato")||prefab(name,"Oro"))return SceneEnemyKind::Nailmasters;
    if(prefab(name,"Sheo Boss"))return SceneEnemyKind::PaintmasterSheo;
    if(prefab(name,"Sly Boss"))return SceneEnemyKind::GreatNailsageSly;
    if(prefab(name,"Hornet Nosk"))return SceneEnemyKind::WingedNosk;

    return SceneEnemyKind::Unsupported;
}
void SceneEnemies::clear(){
    lazyFsmBanks_=false;
#ifdef HKPSP_SIM_TRACE
    fsmBankOpens_=0;
#endif
    audioSerials_={};audioSeconds_=0;
    battle.bind({});
    gateFsms_.clear();gateFsmColliders_.clear();gateFsmOwners_.clear();gateFsmStage_=0;gateFsmOpenWait_=0;gateFsmBits_=0;
    count_=geo_=unsupported=0;freeze_=false;spawns_.clear();activationSpawns_.clear();sentryFsmOwners_.clear();used_.fill(false);poolEffects_.clear();
    rewards_.clear();life_=nullptr;room_=nullptr;scene_[0]=0;
    elders_={};elderPlacement_=false;elderCount_=0;sceneBools_=nullptr;
    c_.clear();watchers.reset();mantis.reset();brokenVessel.reset();watcherRoom_=mantisRoom_=mantisDefeated_=brokenRoom_=gruzRoom_=false;boss_=nullptr;mawlek_=EnemyCEncounter::capacity;mawlekStarted_=false;
    for(auto& o:objects_)o.colliderEnabled=false;
}
bool SceneEnemies::bind(const SceneBank& scene,const char* root,const NailBank& nails,const AnimationBank& art,
                        const CrawlerConfig& crawler,EnemyRandom random,const World& terrain,std::uint32_t flags,CrossroadsBoss& boss,
                        WatcherProgress progress,unsigned upgrades,const char* sceneName,EnemyLifeState* life,const SceneActivationState* activation,SceneBoolSave* sceneBools,bool mantisDefeated,BrokenVesselProgress brokenProgress,bool cityCrestSpent,bool roomFsmTableBound,RoomFsms* room){
    clear();std::snprintf(assetRoot_,sizeof(assetRoot_),"%s",root?root:"");cityCrestSpent_=cityCrestSpent;spawns_=scene.enemies;bossRoom_=scene.bossRoom;gruzRoom_=std::any_of(spawns_.begin(),spawns_.end(),[](const SceneSpawn& e){return sceneEnemyKind(e.prefab)==SceneEnemyKind::GruzMother;});nails_=&nails;crawlerArt_=&art;crawlerConfig_=crawler;random_=random;
    life_=life;std::snprintf(scene_,sizeof(scene_),"%s",sceneName?sceneName:"");
    sceneBools_=sceneBools;room_=room;
    {const auto placements=elderPlacements(scene_);
        if(std::any_of(scene.enemies.begin(),scene.enemies.end(),[this](const SceneSpawn& e){
            return elderPlaced(scene_,e.owner)&&sceneEnemyKind(e.prefab)==SceneEnemyKind::ElderBaldur;}))
            elderCount_=placements.count;
        elderPlacement_=elderCount_!=0;}
    battle.bind(scene.battle,sceneBools);
    // A room on the room FSM runtime runs its gates there (Crossroads_ShamanTemple Bone Gate opens on the Shaman's
    // OPEN). A second copy here kept the gate's collider shut after the room FSM had hidden it: an invisible wall
    // at the gate (user 2026-12-01).
    const bool roomOwnsGateFsms=roomFsmTableBound||!scene.roomFsms.empty();
    if(!roomOwnsGateFsms&&!scene.gateFsms.empty()&&!gateFsms_.loadBytes(scene.gateFsms))return (failLine=__LINE__,false);
    // Solid colliders of room-FSM objects (HRO2/HRO3 records, tools/psp/export_room_objects.py): the room FSM runtime
    // switches them in the terrain; the battle lock must not override them.
    roomFsmColliders_.clear();
    if(roomOwnsGateFsms&&scene.roomObjects.size()>=8&&
       (!std::memcmp(scene.roomObjects.data(),"HRO2",4)||!std::memcmp(scene.roomObjects.data(),"HRO3",4))){
        const std::size_t record=!std::memcmp(scene.roomObjects.data(),"HRO3",4)?84:76;
        std::uint32_t n=0;std::memcpy(&n,scene.roomObjects.data()+4,4);
        for(std::uint32_t i=0;i<n&&8+record*std::size_t(i+1)<=scene.roomObjects.size();++i){
            const auto* r=scene.roomObjects.data()+8+record*std::size_t(i);std::uint32_t collider=0;std::memcpy(&collider,r+12,4);
            const bool nativeArenaGate=!std::strcmp(scene_,"Waterways_05")&&
                std::any_of(bossRoom_.gates.begin(),bossRoom_.gates.end(),
                            [collider](const auto& gate){return gate.collider==collider;});
            if(collider&&(r[40]&16)&&!(r[40]&32)&&!nativeArenaGate)roomFsmColliders_.push_back(collider);
        }
        std::sort(roomFsmColliders_.begin(),roomFsmColliders_.end());
    }
    for(const auto& g:scene.battle.gates)for(auto owner:g.owners)if(gateFsms_.gate(owner)){
        gateFsmColliders_.push_back(g.collider);gateFsmOwners_.push_back(owner);
    }
    for(unsigned i=0;i<spawns_.size();++i)for(const auto& target:scene.rules.activation.targets)
        if(target.kind==SceneActivationTarget::Spawn&&target.id==spawns_[i].owner){
            activationSpawns_.push_back(i);
            if(activation){spawns_[i].saveActive=activation->enabled(target.kind,target.id);spawns_[i].active=spawns_[i].saveActive;}
            break;
        }
    boss_=&boss;
    watcherRoom_=sceneName&&!std::strcmp(sceneName,"Ruins2_03");watcherProgress_=progress;nailSmithUpgrades_=upgrades;
    const auto joinedMantisLords = [&] {
        if (!roomFsmTableBound || !room) return false;
        unsigned count = 0;
        bool battleControl = false;
        for (const auto& object : room->loadedObjects()) {
            if (room->fsm(object.owner, "Battle Control")&&!room->disabledInHierarchy(object.owner)) battleControl = true;
            if (std::strncmp(object.name, "Mantis Lord", 11)) continue;
            if (room->fsm(object.owner, "Mantis Lord") || room->fsm(object.owner, "Mantis Lord S1") ||
                room->fsm(object.owner, "Mantis Lord S2") || room->fsm(object.owner, "Mantis Lord S3")) ++count;
        }
        return battleControl && count >= MantisLords::capacity;
    };
    mantisRoom_=!std::strcmp(scene_,"Fungus2_15")&&!joinedMantisLords();mantisDefeated_=mantisDefeated;
    brokenRoom_=!std::strcmp(scene_,"Abyss_19")&&!(roomFsmTableBound&&room&&room->fsm(78,"IK Control"));brokenProgress_=brokenProgress;
    // Gruz Mother's art is the room's own boss bank (CrossroadsBossArt); the player data has no root boss-art.bin.
    if(watcherRoom_||mantisRoom_)used_[7]=true;
    std::array<bool,bankCount> roomFsmBanks{};
    for(unsigned i=0;i<spawns_.size();++i){const auto& e=spawns_[i];
        const auto k=placementKind(e,scene_);
        if(isFsmBodyKind(k))roomFsmBanks[fsmBodyBankSlot(fsmBodyKinds[fsmBodyIndex(k)].stem)]=true;
        const bool canEnable=std::find(activationSpawns_.begin(),activationSpawns_.end(),i)!=activationSpawns_.end();
        if(k!=SceneEnemyKind::Unsupported&&(k<SceneEnemyKind::GruzMother||isFsmBodyKind(k))&&
           (enabled(e)||canEnable||(!isFsmBodyKind(k)&&battle.staged(e.owner))||
            (room_&&(k==SceneEnemyKind::Spitter||k==SceneEnemyKind::FungusFlyer))||usesEncounterActor(k)))used_[asset(k)]=true;
    }
    char path[256];
    std::size_t totalFsmBytes=0;
    for(const auto& kind:fsmBodyKinds){
        if(!roomFsmBanks[fsmBodyBankSlot(kind.stem)])continue;
        std::snprintf(path,sizeof(path),"%s/%s-anim.bin",root,kind.stem);
        const auto bytes=fsmBankBytes(path);
        totalFsmBytes+=bytes;
        if(!bytes)roomFsmBanks[fsmBodyBankSlot(kind.stem)]=false;
    }
    lazyFsmBanks_=totalFsmBytes>fsmPreloadBudget;
    if(!lazyFsmBanks_)for(unsigned index=1;index<bankCount;++index)
        used_[index]=used_[index]||roomFsmBanks[index];
#ifdef HKPSP_SIM_TRACE
    std::printf("FSM bank plan scene=%s bytes=%zu budget=%zu lazy=%u opens=%u\n",
                scene_,totalFsmBytes,fsmPreloadBudget,unsigned(lazyFsmBanks_),fsmBankOpens_);
#endif
    for(unsigned i=1;i<=4;++i)if(used_[i]){
        const auto* stem=crossroadsEnemyRegistry[i-1].assetStem;
        std::snprintf(path,sizeof(path),"%s/%s.bin",root,stem);if(!aConfig_[i-1].load(path))return (failLine=__LINE__,false);
        std::snprintf(path,sizeof(path),"%s/%s-anim.bin",root,stem);if(!banks_[i-1].load(path))return (failLine=__LINE__,false);
    }
    if(used_[5]){
        std::snprintf(path,sizeof(path),"%s/enemy-b.bin",root);if(!loadEnemyBConfigs(path,bConfig_))return (failLine=__LINE__,false);
        std::snprintf(path,sizeof(path),"%s/enemy-b-anim.bin",root);if(!banks_[4].load(path))return (failLine=__LINE__,false);
    }
    if(used_[6]){
        std::snprintf(path,sizeof(path),"%s/enemy-c-anim.bin",root);if(!banks_[5].load(path))return (failLine=__LINE__,false);
    }
    if(used_[7]){
        std::snprintf(path,sizeof(path),"%s/%s-art.bin",root,encounterArtStem());if(!banks_[6].load(path))return (failLine=__LINE__,false);
    }
    if(used_[8]){
        std::snprintf(path,sizeof(path),"%s/elder-baldur-art.bin",root);if(!banks_[7].load(path))return (failLine=__LINE__,false);
    }
    if(used_[9]){
        std::snprintf(path,sizeof(path),"%s/zombie-guard-anim.bin",root);if(!banks_[8].load(path))return (failLine=__LINE__,false);
    }
    if(used_[10]){
        std::snprintf(path,sizeof(path),"%s/spitter-anim.bin",root);if(!banks_[9].load(path))return (failLine=__LINE__,false);
    }
    if(used_[11]){
        std::snprintf(path,sizeof(path),"%s/fungus-flyer-anim.bin",root);if(!banks_[10].load(path))return (failLine=__LINE__,false);
    }
    if(used_[12]){
        std::snprintf(path,sizeof(path),"%s/jellyfish-anim.bin",root);if(!banks_[11].load(path))return (failLine=__LINE__,false);
    }
    if(used_[13]){
        std::snprintf(path,sizeof(path),"%s/fungoon-baby-anim.bin",root);if(!banks_[12].load(path))return (failLine=__LINE__,false);
    }
    if(used_[14]){
        std::snprintf(path,sizeof(path),"%s/fung-crawler-anim.bin",root);if(!banks_[13].load(path))return (failLine=__LINE__,false);
    }
    for(unsigned i=0;i<fsmBodyKindCount;++i)if(used_[fsmBodyBankSlot(fsmBodyKinds[i].stem)]){
        std::snprintf(path,sizeof(path),"%s/%s-anim.bin",root,fsmBodyKinds[i].stem);
        const auto slot=fsmBodyBankSlot(fsmBodyKinds[i].stem);
        if(!banks_[slot-1].load(path)){
            std::printf("FSM bank unavailable: stem=%s slot=%u path=%s\n",fsmBodyKinds[i].stem,slot,path);
            used_[slot]=false;
        }
    }
    solids_.reserve(terrain.count+3);
    lockShapes_.clear();lockVertices_.clear();
    if(terrain.shapeCount){
        lockShapes_.assign(terrain.shapes,terrain.shapes+terrain.shapeCount);
        std::uint32_t vertices=0,id=0;
        for(const auto& s:lockShapes_){vertices=std::max(vertices,s.first+s.count);id=std::max(id,s.id);}
        lockVertices_.assign(terrain.vertices,terrain.vertices+vertices);
        lockVertexCount_=vertices;lockVertexRevision_=terrain.vertexRevision;
        for(unsigned i=0;i<3;++i){
            TerrainShape s;s.id=id+1+i;s.first=vertices+4*i;s.count=4;s.queryBoundsValid=true;
            lockShapes_.push_back(s);
        }
        lockVertices_.resize(vertices+12);
    }
    return restart(terrain,flags);
}
bool SceneEnemies::restart(const World& terrain,std::uint32_t flags){
    audioSerials_={};audioSeconds_=0;
    battle.restart();
    count_=geo_=unsupported=0;flags_=flags;freeze_=false;mawlekStarted_=false;mawlek_=EnemyCEncounter::capacity;
    gateFsmStage_=0;gateFsmOpenWait_=0;gateFsmBits_=0;
    if(!gateFsms_.empty()){
        // Battle Gate Prayer Check reads PlayerData falseKnightDefeated.
        gateFsms_.start([](const char* name,void* self){
            return !std::strcmp(name,"falseKnightDefeated")&&
                (static_cast<SceneEnemies*>(self)->flags_&TutorialSave::falseKnightFlag)!=0;},this);
        // Battle Control Init: a won arena sends BG QUICK OPEN on entry.
        if(flags_&TutorialSave::falseKnightFlag){gateFsms_.event("BG QUICK OPEN");gateFsmStage_=3;}
        updateGateFsms(0);
    }
    rewards_.clear();
    c_.bind(used_[6]?&banks_[5]:nullptr,nails_,random_);
    elders_={};guard_={};spitters_={};flyers_={};
    unsigned na=0,nb=0,nc=0,spitterCount=0,flyerCount=0;
    for(auto& o:objects_){o={};o.colliderEnabled=false;}
    for(const auto& e:spawns_)if(enabled(e)&&!battle.staged(e.owner)){
        const auto k=placementKind(e,scene_);
        if(k==SceneEnemyKind::Unsupported){++unsupported;continue;}
        if(isFsmBodyKind(k)&&!used_[asset(k)]){++unsupported;continue;}
        if(k>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(k))continue;
        if(k==SceneEnemyKind::ElderBaldur&&elderDefeated(unsigned(elderIndex(e.owner))))continue;
        if(k==SceneEnemyKind::Mawlek&&(flags&TutorialSave::mawlekFlag))continue;
        const auto& reward=rewardFor(e,k);
        if(k!=SceneEnemyKind::Mawlek&&reward.persistent&&life_&&life_->dead(scene_,e.owner))continue;
        if(count_==capacity-elderCount_)return (failLine=__LINE__,false);
        const unsigned spawn=unsigned(&e-spawns_.data());
        auto& slot=slots_[count_];slot={k,0,asset(k),spawn,e.scale.y,true,e.owner,reward};slot.goamRotation=e.goamRotation;auto& object=objects_[count_];
        if(k==SceneEnemyKind::ElderBaldur){
            slot.actor=unsigned(elderIndex(e.owner));
            if(!elders_[slot.actor].bind(object,banks_[7],e.position,e.scale.x,random_,&objects_[capacity-1-slot.actor]))return (failLine=__LINE__,false);
        }else if(k==SceneEnemyKind::ZombieGuard&&!isFsmBodyKind(k)){
            if(!guard_.bind(object,banks_[8],e.position,e.scale.x))return (failLine=__LINE__,false);
        }else if(k==SceneEnemyKind::Spitter){
            if(spitterCount==spitters_.size())return (failLine=__LINE__,false);
            slot.actor=spitterCount++;
            if(!spitters_[slot.actor].bind(object,banks_[9],e.position,e.scale.x))return (failLine=__LINE__,false);
        }else if(k==SceneEnemyKind::FungusFlyer){
            if(flyerCount==flyers_.size())return (failLine=__LINE__,false);
            slot.actor=flyerCount++;
            if(!flyers_[slot.actor].bind(object,banks_[10],e.position,e.scale.x))return (failLine=__LINE__,false);
        }else if(isJellyfish(k)&&!isFsmBodyKind(k)){
            slot.actor=count_;
            if(!jellyfish_[count_].bind(object,banks_[11],k,e.position,e.scale.x,random_))return (failLine=__LINE__,false);
        }else if(k==SceneEnemyKind::FungoonBaby){
            slot.actor=count_;
            if(!fungoonBabies_[count_].bind(object,banks_[12],e.position,e.scale.x))return (failLine=__LINE__,false);
        }else if(isFsmBodyKind(k)){
            slot.actor=count_;
            if(!fsmBodies_[count_].bind(object,banks_[asset(k)-1],e.position,e.scale))return (failLine=__LINE__,false);
            object.health.ignoreAcid=e.ignoreAcid;
            if(const auto* loaded=room_?room_->loadedObject(e.owner):nullptr)loaded->applyBodyHealth(object.health);
            if(asset(k)==5)fsmBodies_[count_].frameBodies=bConfig_[0].frameBodies.get();
            fsmBodies_[count_].config=fsmBodyPlacementConfig(k,e.prefab);
            fsmBodies_[count_].defaultAnimationClip=room_?room_->defaultAnimationClip(e.owner):nullptr;
            if(room_){
                RoomFsms::RigidbodyData physics{};
                if(room_->rigidbodyData(e.owner,physics)){
                    fsmBodies_[count_].config.hasRigidbody=physics.bodyType!=2;
                    fsmBodies_[count_].config.gravity=physics.bodyType==0?physics.gravityScale:0;
                }else fsmBodies_[count_].config.hasRigidbody=false, fsmBodies_[count_].config.gravity=0;
                int damage=0;
                fsmBodies_[count_].contactDamage=room_->damageHeroData(e.owner,damage)?damage:0;
                float speed=0,duration=0;std::uint8_t recoilFlags=0;
                if(room_->recoilData(e.owner,speed,duration,recoilFlags)){
                    fsmBodies_[count_].recoilSpeed=speed;fsmBodies_[count_].recoilBaseSpeed=speed;fsmBodies_[count_].recoilDuration=duration;
                    fsmBodies_[count_].recoilFreeze=(recoilFlags&1)!=0;fsmBodies_[count_].preventRecoilUp=(recoilFlags&2)!=0;
                }else fsmBodies_[count_].recoilEnabled=false;
            }
            fsmBodies_[count_].playAuthoredClip();
            if(k==SceneEnemyKind::Leaping)fsmBodies_[count_].local={-.390625f,-1.46875f,.375f,1.109375f};
        if(k==SceneEnemyKind::ZombieGuard)fsmBodies_[count_].local={-1.625f,-3.875f,.984375f,.34375f};
            if(!fsmBodyWithoutWalker(e.prefab))fsmBodies_[count_].initWalker(k,walkerStartsInactive(scene_,e.owner));
        }else if(k==SceneEnemyKind::Crawler){
            if(nc==crawlers_.size())return (failLine=__LINE__,false);
            slot.actor=nc++;
            if(!crawlers_[slot.actor].bind(crawlerConfig_,*crawlerArt_,object,e.position,terrain,random_,e.scale.x))return (failLine=__LINE__,false);
        }else if(k<=SceneEnemyKind::Hatchling){
            if(na==a_.size())return (failLine=__LINE__,false);
            slot.actor=na++;
            if(!a_[slot.actor].bind(aConfig_[slot.bank-1],banks_[slot.bank-1],object,e.position,terrain,random_,e.scale.x))return (failLine=__LINE__,false);
        }else if(usesEnemyB(k)){
            if(nb==b_.size())return (failLine=__LINE__,false);
            slot.actor=nb++;
            const bool fungCrawler=k==SceneEnemyKind::FungCrawler;
            const auto kind=fungCrawler?EnemyBKind::FungCrawler:EnemyBKind(unsigned(k)-unsigned(SceneEnemyKind::Wandering));
            if(!b_[slot.actor].bind(kind,fungCrawler?fungCrawlerConfig():bConfig_[unsigned(kind)],banks_[slot.bank-1],object,e.position,e.scale.x,
                k==SceneEnemyKind::Goam?e.goamRotation:0,e.scale.y))return (failLine=__LINE__,false);
            if(k==SceneEnemyKind::Goam&&!goamStartDown(scene_,e.owner))b_[slot.actor].startUp();
        }else{
            const auto kind=cKind(k);
            unsigned index=0;while(index<c_.capacity&&c_.actors[index].occupied())++index;
            if(!c_.spawn(kind,e.position,0,e.scale))return (failLine=__LINE__,false);
            c_.actors[index].scaleX=e.scale.x;
            c_.actors[index].fsmDriven=sentryFsmOwner(e.owner);
            if(k==SceneEnemyKind::FlyingSentry){
                c_.actors[index].battleRegions=prefab(e.prefab,"Ruins Flying SentryB");
                c_.actors[index].startIdle=!c_.actors[index].battleRegions&&flyingSentryStartIdle(scene_,e.owner);
            }
            if(k==SceneEnemyKind::Brawler)c_.actors[index].facingRight=brawlerFacingRight(scene_,e.owner);
            if(k==SceneEnemyKind::Mawlek){mawlek_=index;mawlekArena_=arenaFor(e,terrain);}
            slot.actor=index;
            slot.cSerial=c_.actors[index].audioSerial;
        }
        activateMovementAudio(count_);
        ++count_;
    }
    if(boss_)boss_->reset();
    // A boss the room runs on its FSMs (False Knight, FsmBody): the native arena (gates, floor collapse, camera box)
    // of boss-room.bin stays off; the room's Battle Control, Floor Control and camera locks run it.
    if(std::any_of(spawns_.begin(),spawns_.end(),[](const SceneSpawn& spawn){return sceneEnemyKind(spawn.prefab)==SceneEnemyKind::FalseKnightBody;})&&
       std::none_of(spawns_.begin(),spawns_.end(),[](const SceneSpawn& spawn){return sceneEnemyKind(spawn.prefab)>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(sceneEnemyKind(spawn.prefab));}))
        bossRoom_={};
    if(const auto* e=bossSpawn()){
        const auto kind=sceneEnemyKind(e->prefab)==SceneEnemyKind::DungDefender?CrossroadsBossKind::DungDefender:
            sceneEnemyKind(e->prefab)==SceneEnemyKind::GruzMother?CrossroadsBossKind::GruzMother:CrossroadsBossKind::FalseKnight;
        if(!boss_->bind(kind,arenaFor(*e,terrain),objects_.data()+capacity,CrossroadsBoss::objectCapacity,nullptr,flags,cityCrestSpent_))return (failLine=__LINE__,false);
        boss_->place(e->position,e->scale.x);
        if(!ownership_.bind(e->owner,&objects_[capacity]))return (failLine=__LINE__,false);
        if(bossRoom_.authored)boss_->activationRegion(bossRoom_.trigger);
    }
    watchers.reset();
    mantis.reset();
    if(mantisRoom_&&!mantis.bind(objects_.data()+watcherObjectBegin,WatcherEncounter::capacity,&banks_[6],random_,mantisDefeated_))return (failLine=__LINE__,false);
    if(mantisRoom_)for(unsigned i=0;i<MantisLords::capacity;++i)
        if(!ownership_.bind(mantisEncounterOwner+i,&objects_[watcherObjectBegin+i]))return (failLine=__LINE__,false);
    if(watcherRoom_){
        if(!watchers.bind(objects_.data()+watcherObjectBegin,WatcherEncounter::capacity,&banks_[6],random_,watcherProgress_,nailSmithUpgrades_))return (failLine=__LINE__,false);
        for(unsigned i=0;i<WatcherEncounter::capacity;++i)
            if(!ownership_.bind(watcherEncounterOwner+i,&objects_[watcherObjectBegin+i]))return (failLine=__LINE__,false);
    }
    brokenVessel.reset();
    return bindCombat();
}
bool SceneEnemies::bindCombat(){
    if(room_)for(unsigned index=0;index<count_;++index){
        const auto& slot=slots_[index];
        if(!slot.active)continue;
        auto& object=usesEncounterActor(slot.kind)?
            c_.objects[slot.actor]:objects_[index];
        object.bigBouncer=room_->bigBouncer(slot.owner);
    }
    return combat_.bind(objects_.data(),combatObjectCount(),nails_);
}
unsigned SceneEnemies::combatObjectCount() const{
    if(elderPlacement_)return capacity; // Last objects are the spawned Rollers, independently spell-targetable.
    if(watcherRoom_||mantisRoom_||brokenRoom_)return objects_.size();
    return bossSpawn()?watcherObjectBegin:count_;
}
bool SceneEnemies::sentryFsmOwner(std::uint32_t owner)const{
    return std::find(sentryFsmOwners_.begin(),sentryFsmOwners_.end(),owner)!=sentryFsmOwners_.end();
}
void SceneEnemies::bindSentryFsmOwner(std::uint32_t owner){
    if(!sentryFsmOwner(owner))sentryFsmOwners_.push_back(owner);
    if(auto* actor=sentry(owner))actor->fsmDriven=true;
}
bool SceneEnemies::activateSpawn(unsigned spawn,const World& terrain){
    if(spawn>=spawns_.size())return false;
    auto e=spawns_[spawn];const auto k=placementKind(e,scene_);
    // A pooled copy (export flag 128) spawned by an FSM (CreateObject + ActivateGameObject) stands where the FSM put
    // its room object; the serialized spawn position is the parking place.
    if(room_)if(const auto* placed=room_->sharedObject(e.owner);placed&&(placed->flags&128))e.position={placed->x,placed->y};
    if(k==SceneEnemyKind::Unsupported)return true;
    if(k>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(k))return false;
    if(isFsmBodyKind(k)&&!ensureFsmBank(k))return false;
    if(k==SceneEnemyKind::ElderBaldur&&elderDefeated(unsigned(elderIndex(e.owner))))return true;
    if(k==SceneEnemyKind::Mawlek&&(flags_&TutorialSave::mawlekFlag))return true;
    const auto& reward=rewardFor(e,k);
    if(k!=SceneEnemyKind::Mawlek&&reward.persistent&&life_&&life_->dead(scene_,e.owner))return true;
    unsigned slotIndex=count_;
    for(unsigned i=0;i<count_;++i)if(slots_[i].spawn==spawn){slotIndex=i;break;}
    if(slotIndex==count_){
        for(unsigned i=0;i<count_;++i)if(!slots_[i].active){slotIndex=i;break;}
        if(slotIndex==count_&&count_==capacity-elderCount_)return false;
    }
    if(k==SceneEnemyKind::ElderBaldur){
        const unsigned index=unsigned(elderIndex(e.owner));
        if(!elders_[index].bind(objects_[slotIndex],banks_[7],e.position,e.scale.x,random_,&objects_[capacity-1-index]))return false;
        slots_[slotIndex]={k,index,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(k==SceneEnemyKind::ZombieGuard&&!isFsmBodyKind(k)){
        if(!guard_.bind(objects_[slotIndex],banks_[8],e.position,e.scale.x))return false;
        slots_[slotIndex]={k,0,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(k==SceneEnemyKind::Spitter||k==SceneEnemyKind::FungusFlyer){
        unsigned actor=0;
        const auto limit=k==SceneEnemyKind::Spitter?spitters_.size():flyers_.size();
        for(;actor<limit;++actor){
            bool occupied=false;
            for(unsigned i=0;i<count_;++i)
                occupied|=i!=slotIndex&&slots_[i].active&&slots_[i].kind==k&&slots_[i].actor==actor;
            if(!occupied)break;
        }
        if(actor==limit)return false;
        auto& object=objects_[slotIndex];
        if(k==SceneEnemyKind::Spitter?!spitters_[actor].bind(object,banks_[9],e.position,e.scale.x):
            !flyers_[actor].bind(object,banks_[10],e.position,e.scale.x))return false;
        slots_[slotIndex]={k,actor,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(isFsmBodyKind(k)){
        if(!fsmBodies_[slotIndex].bind(objects_[slotIndex],banks_[asset(k)-1],e.position,e.scale))return false;
        if(!room_){objects_[slotIndex].acceptedHitReceiver=&fsmBodies_[slotIndex];
            objects_[slotIndex].onAcceptedHit=&FsmBody::acceptedHit;}
        objects_[slotIndex].health.ignoreAcid=e.ignoreAcid;
        if(const auto* loaded=room_?room_->loadedObject(e.owner):nullptr){
            loaded->applyBodyHealth(objects_[slotIndex].health);
            if(k==SceneEnemyKind::UumuuBody&&!loaded->hasHealth())objects_[slotIndex].hasHealth=false;
        }
        if(asset(k)==5)fsmBodies_[slotIndex].frameBodies=bConfig_[0].frameBodies.get();
        fsmBodies_[slotIndex].config=fsmBodyPlacementConfig(k,e.prefab);
        fsmBodies_[slotIndex].defaultAnimationClip=room_?room_->defaultAnimationClip(e.owner):nullptr;
        if(room_){
            RoomFsms::RigidbodyData physics{};
            if(room_->rigidbodyData(e.owner,physics)){
                fsmBodies_[slotIndex].config.hasRigidbody=physics.bodyType!=2;
                fsmBodies_[slotIndex].config.gravity=physics.bodyType==0?physics.gravityScale:0;
            }else fsmBodies_[slotIndex].config.hasRigidbody=false, fsmBodies_[slotIndex].config.gravity=0;
        }
        fsmBodies_[slotIndex].playAuthoredClip();
        if(k==SceneEnemyKind::Leaping)fsmBodies_[slotIndex].local={-.390625f,-1.46875f,.375f,1.109375f};
        if(k==SceneEnemyKind::ZombieGuard)fsmBodies_[slotIndex].local={-1.625f,-3.875f,.984375f,.34375f};
        if(!fsmBodyWithoutWalker(e.prefab))fsmBodies_[slotIndex].initWalker(k,walkerStartsInactive(scene_,e.owner));
        if(auto* object=room_?room_->sharedObject(e.owner):nullptr){
            auto& body=fsmBodies_[slotIndex];
            if(!room_->hasFall(e.owner))object->gravity=body.config.gravity;
            body.fsmGravity=room_->bodyGravity(*object,&body.kinematic);
            object->scaleX=body.scale.x;object->scaleY=body.scale.y;
            const auto box=object->box;
            if(box.right>box.left&&box.top>box.bottom)
            {   // a pooled copy's box is stored around its origin, a scene object's in world space (RoomFsms::worldBox)
                const float ox=(object->flags&128)?0.f:object->x,oy=(object->flags&128)?0.f:object->y;
                body.local={box.left-ox,box.bottom-oy,box.right-ox,box.top-oy};
            }
            objects_[slotIndex].bounds=body.bounds();
            object->applyBodyHealth(objects_[slotIndex].health);
            // Quirrel shares Uumuu's body and has no HealthManager. Other enemies without a health row do have one
            // (Grass Hopper), so the missing row alone says nothing.
            if(k==SceneEnemyKind::UumuuBody&&!object->hasHealth())
                objects_[slotIndex].hasHealth=false;
        }
        slots_[slotIndex]={k,slotIndex,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(k==SceneEnemyKind::FungoonBaby){
        if(!fungoonBabies_[slotIndex].bind(objects_[slotIndex],banks_[12],e.position,e.scale.x))return false;
        slots_[slotIndex]={k,slotIndex,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(isJellyfish(k)){
        if(!jellyfish_[slotIndex].bind(objects_[slotIndex],banks_[11],k,e.position,e.scale.x,random_))return false;
        slots_[slotIndex]={k,slotIndex,asset(k),spawn,e.scale.y,true,e.owner,reward};
        if(slotIndex==count_)++count_;
        return true;
    }
    if(k>=SceneEnemyKind::Bully&&!usesEnemyB(k)){
        unsigned actor=0;while(actor<c_.capacity&&c_.actors[actor].occupied())++actor;
        if(actor==c_.capacity||!c_.spawn(cKind(k),e.position,0,e.scale))return false;
        c_.actors[actor].scaleX=e.scale.x;
        c_.actors[actor].fsmDriven=sentryFsmOwner(e.owner);
        if(k==SceneEnemyKind::FlyingSentry){
            c_.actors[actor].battleRegions=prefab(e.prefab,"Ruins Flying SentryB");
            c_.actors[actor].startIdle=!c_.actors[actor].battleRegions&&flyingSentryStartIdle(scene_,e.owner);
        }
        if(k==SceneEnemyKind::Brawler)c_.actors[actor].facingRight=brawlerFacingRight(scene_,e.owner);
        if(k==SceneEnemyKind::Mawlek){mawlek_=actor;mawlekArena_=arenaFor(e,terrain);}
        slots_[slotIndex]={k,actor,asset(k),spawn,e.scale.y,true,e.owner,reward};
        slots_[slotIndex].cSerial=c_.actors[actor].audioSerial;
        if(slotIndex==count_)++count_;
        return true;
    }
    const unsigned limit=k==SceneEnemyKind::Crawler?crawlers_.size():k<=SceneEnemyKind::Hatchling?a_.size():b_.size();
    unsigned actor=0;
    const auto pool=[](SceneEnemyKind kind){return kind==SceneEnemyKind::Crawler?0:kind<=SceneEnemyKind::Hatchling?1:2;};
    for(;actor<limit;++actor){
        bool used=false;
        for(unsigned i=0;i<count_;++i){
            if(i!=slotIndex&&slots_[i].active&&(slots_[i].kind<SceneEnemyKind::Bully||usesEnemyB(slots_[i].kind))&&
               pool(slots_[i].kind)==pool(k)&&slots_[i].actor==actor){used=true;break;}
        }
        if(!used)break;
    }
    if(actor==limit)return false;
    auto& object=objects_[slotIndex];object={};
    bool ok=false;
    if(k==SceneEnemyKind::Crawler)
        ok=crawlers_[actor].bind(crawlerConfig_,*crawlerArt_,object,e.position,terrain,random_,e.scale.x);
    else if(k<=SceneEnemyKind::Hatchling)
        ok=a_[actor].bind(aConfig_[asset(k)-1],banks_[asset(k)-1],object,e.position,terrain,random_,e.scale.x);
    else {
        const bool fungCrawler=k==SceneEnemyKind::FungCrawler;
        const auto kind=fungCrawler?EnemyBKind::FungCrawler:EnemyBKind(unsigned(k)-unsigned(SceneEnemyKind::Wandering));
        ok=b_[actor].bind(kind,fungCrawler?fungCrawlerConfig():bConfig_[unsigned(kind)],banks_[asset(k)-1],object,e.position,e.scale.x,
            k==SceneEnemyKind::Goam?e.goamRotation:0,e.scale.y);
        if(ok&&k==SceneEnemyKind::Goam&&!goamStartDown(scene_,e.owner))b_[actor].startUp();
    }
    if(!ok)return false;
    slots_[slotIndex]={k,actor,asset(k),spawn,e.scale.y,true,e.owner,reward};
    activateMovementAudio(slotIndex);
    if(slotIndex==count_)++count_;
    return true;
}
bool SceneEnemies::updateActivation(const SceneActivationState& activation,const World& terrain){
    bool changed=false;
    // Release disabled actors before admitting replacements into fixed pools.
    for(unsigned pass=0;pass<2;++pass)for(const auto spawn:activationSpawns_){
        auto& e=spawns_[spawn];const bool wanted=activation.enabled(SceneActivationTarget::Spawn,e.owner);
        if(wanted!=(pass!=0)||wanted==e.saveActive)continue;
        if(!wanted){
            e.saveActive=e.active=false;changed=true;
            for(unsigned i=0;i<count_;++i)if(slots_[i].spawn==spawn&&slots_[i].active){
                auto& slot=slots_[i];slot.active=false;
                ownership_.unbind(slot.owner);
                if(usesEncounterActor(slot.kind)){
                    c_.actors[slot.actor].phase=EnemyCPhase::Gone;
                    if(slot.kind==SceneEnemyKind::Mawlek&&mawlek_==slot.actor){
                        mawlek_=EnemyCEncounter::capacity;mawlekStarted_=false;mawlekArena_={};
                    }
                }
                else if(slot.kind<SceneEnemyKind::GruzMother)objects_[i].colliderEnabled=false;
                break;
            }
            if(sceneEnemyKind(e.prefab)>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(sceneEnemyKind(e.prefab)))boss_->reset();
        }else if(sceneEnemyKind(e.prefab)>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(sceneEnemyKind(e.prefab))){
            const auto* boss=bossSpawn();
            if(!boss)return false;
            const auto kind=sceneEnemyKind(boss->prefab)==SceneEnemyKind::DungDefender?CrossroadsBossKind::DungDefender:
                sceneEnemyKind(boss->prefab)==SceneEnemyKind::GruzMother?CrossroadsBossKind::GruzMother:CrossroadsBossKind::FalseKnight;
            if(!boss_->bind(kind,arenaFor(*boss,terrain),objects_.data()+capacity,CrossroadsBoss::objectCapacity,nullptr,flags_,cityCrestSpent_))return false;
            boss_->place(boss->position,boss->scale.x);
            e.saveActive=e.active=true;changed=true;
        }else if(!activateSpawn(spawn,terrain))return false;
        else {e.saveActive=e.active=true;changed=true;}
    }
    if(changed){
        if(!bindCombat())return false;
    }
    return true;
}
bool SceneEnemies::setRoomEnemyActive(std::uint32_t owner,bool on,const World& terrain){
    unsigned spawn=spawns_.size();
    for(unsigned i=0;i<spawns_.size();++i)if(spawns_[i].owner==owner){spawn=i;break;}
    if(spawn==spawns_.size())return false;
    auto& e=spawns_[spawn];
    const auto kind=sceneEnemyKind(e.prefab);
    if(kind==SceneEnemyKind::Unsupported)return false;
    unsigned slot=capacity;
    for(unsigned i=0;i<count_;++i)if(slots_[i].spawn==spawn){slot=i;break;}
    if(on){
        if(slot<count_&&slots_[slot].active)return true;
        if(!activateSpawn(spawn,terrain))return false;
        e.saveActive=e.active=true;
        return bindCombat();
    }
    if(slot<count_&&slots_[slot].active){
        slots_[slot].active=false;ownership_.unbind(slots_[slot].owner);
        if(slots_[slot].kind<SceneEnemyKind::GruzMother)objects_[slot].colliderEnabled=false;
    }
    e.saveActive=e.active=false;
    return bindCombat();
}bool SceneEnemies::ensureFsmBank(SceneEnemyKind kind){
    if(!isFsmBodyKind(kind))return true;
    const unsigned slot=asset(kind);
    if(!slot||used_[slot])return true;
    releaseUnusedFsmBanks();
    const char* stem=slot==5?"enemy-b":slot==6?"enemy-c":fsmBodyKinds[fsmBodyIndex(kind)].stem;
    char path[512];std::snprintf(path,sizeof(path),"%s/%s-anim.bin",assetRoot_,stem);
#ifdef HKPSP_SIM_TRACE
    std::printf("FSM bank open scene=%s stem=%s opens=%u bytes=%zu\n",scene_,stem,++fsmBankOpens_,fsmBankBytes(path));
#endif
    // A kind without a bank file still runs, as after bind() (which reports the file once): the enemy must not disappear.
    if(!banks_[slot-1].load(path))return true;
    used_[slot]=true;
    return true;
}void SceneEnemies::releaseUnusedFsmBanks(){
    if(!lazyFsmBanks_)return;
    for(unsigned i=0;i<fsmBodyKindCount;++i){
        const unsigned slot=fsmBodyBankSlot(fsmBodyKinds[i].stem);
        if(!slot||!used_[slot])continue;
        bool retained=false;
        for(unsigned j=0;j<count_;++j)
            if(slots_[j].bank==slot){retained=true;break;}
        if(!retained)for(const auto& spawn:spawns_){
            const auto kind=sceneEnemyKind(spawn.prefab);
            if(isFsmBodyKind(kind)&&fsmBodyBankSlot(fsmBodyKinds[fsmBodyIndex(kind)].stem)==slot&&battle.claimed(spawn.owner)){
                retained=true;break;
            }
        }
        if(!retained)for(const auto& effect:poolEffects_)
            if(effect.bank==slot){retained=true;break;}
        if(!retained&&room_)for(const auto& object:room_->loadedObjects()){
            const auto kind=sceneEnemyKind(object.name);
            if(isFsmBodyKind(kind)&&asset(kind)==slot){retained=true;break;}
        }
        if(!retained){
            assert(std::none_of(slots_.begin(),slots_.begin()+count_,[slot](const Slot& entry){return entry.bank==slot;}));
            assert(std::none_of(poolEffects_.begin(),poolEffects_.end(),[slot](const PoolEffect& effect){return effect.bank==slot;}));
            banks_[slot-1]={};used_[slot]=false;
        }
    }
}

bool SceneEnemies::addRoomEnemy(std::uint32_t owner,const char* prefab,Vec2 position,Vec2 scale,const World& terrain){
    if(!owner||!prefab)return false;
    for(const auto& spawn:spawns_)if(spawn.owner==owner)return setRoomEnemyActive(owner,true,terrain);
    const auto kind=sceneEnemyKind(prefab);
    if(kind==SceneEnemyKind::Unsupported)return false;
    if(isFsmBodyKind(kind)&&!ensureFsmBank(kind))return false;
    SceneSpawn spawn{};spawn.owner=owner;std::snprintf(spawn.prefab,sizeof(spawn.prefab),"%s",prefab);
    spawn.position=position;spawn.scale=scale;spawn.active=spawn.saveActive=true;spawns_.push_back(spawn);
    activationSpawns_.push_back(unsigned(spawns_.size()-1));
    const bool activated=activateSpawn(unsigned(spawns_.size()-1),terrain);
    if(!activated){spawns_.pop_back();activationSpawns_.pop_back();return false;}
    return bindCombat();
}void SceneEnemies::ZombieGuard::enter(Phase next,const AnimationBank& bank,const char* clip,float duration){
    phase=next;
    timer=duration;
    if(clip)animation.play(bank.require(clip),0,true);
}
bool SceneEnemies::ZombieGuard::bind(CombatObject& object,const AnimationBank& bank,Vec2 spawn,float scale){
    for(const char* clip:{"Dormant","Wake","Idle","Turn","Walk","Run","Stop Walk","Stop Run","Startle",
                          "Anticipate","Attack2","Swipe","Stomp Antic","Stomp Jump","Stomp Land","Shockwave Spurt"})
        if(!bank.find(clip))return false;
    *this={};
    home=position=spawn;
    presentation.reset(spawn);
    scaleX=scale<0?-1.f:1.f;
    object={};object.hasHealth=true;object.health.hp=70;object.health.enemyType=5;object.name="Zombie Guard";
    object.bounds=boxBounds(position,{-1.625f,-3.875f,.984375f,.34375f},scaleX);
    enter(Phase::Dormant,bank,"Dormant");
    return true;
}
void SceneEnemies::ZombieGuard::step(CombatObject& object,const AnimationBank& bank,EnemyRandom random,
                                    float dt,Hero& hero,const World& terrain){
    if(object.health.dead||phase==Phase::Dead)return;
    PresentationPosition::Step history(presentation,position);
    animation.advance(dt);
    swipe.advance(dt);
    timer-=dt;
    const Rect heroBox=bodyBounds(hero.position);
    const float delta=hero.position.x-position.x;
    const float distance=std::abs(delta);
    const float direction=delta<0?-1.f:1.f;
    const bool roam=std::abs(hero.position.x-home.x)<=23.5f;
    // Attack Range: (0,-0.56) x (16.29,6.39); Wake sets its X scale to 10.
    const float reach=phase==Phase::Dormant?8.145f:5.f;
    const bool inAttackRange=overlaps(boxBounds(position,{-reach,-3.755f,reach,2.635f}),heroBox);
    const bool inAlertRange=roam&&overlaps(boxBounds(position,{-16.83f,-3.965f,16.83f,2.765f}),heroBox);
    const Vec2 toHero{delta,hero.position.y-position.y};
    const float length=std::sqrt(toHero.x*toHero.x+toHero.y*toHero.y);
    float hitDistance=0;
    const bool visible=(inAttackRange||inAlertRange)&&(length==0||!rayTerrain(
        position,{toHero.x/length,toHero.y/length},length,terrain,hitDistance,TerrainShape::terrainQueryExcluded));
    const bool chase=visible&&inAlertRange;
    const bool attack=visible&&inAttackRange;
    const auto next=[&](Phase state,const char* clip,float wait=0){enter(state,bank,clip,wait);};
    const auto chooseAttack=[&]{
        const bool stomp=clubRepeats>=4||(stompRepeats<2&&random.range(0,1)<.25f);
        if(stomp){++stompRepeats;clubRepeats=0;next(Phase::StompAntic,"Stomp Antic",.35f);}
        else{++clubRepeats;stompRepeats=0;next(Phase::Anticipate,"Anticipate");}
    };
    velocity.x=0;
    switch(phase){
    case Phase::Dormant:
        if(object.health.hp<70||attack)next(Phase::Wake,"Wake");
        break;
    case Phase::Wake:if(animation.complete)next(Phase::Cooldown,"Idle",.21f);break;
    case Phase::Startle:if(animation.complete)next(Phase::Idle,"Idle");break;
    case Phase::Idle:
    case Phase::Walk:
    case Phase::Run:
    case Phase::Return: {
        // Idle: Wait 4 -> Return Check (Idle Spot +-1), walking back at 5; Return clears Woken.
        // ALERT with Woken false plays Startle first.
        if(phase==Phase::Idle&&!attack&&chase&&!woken){woken=true;next(Phase::Startle,"Startle");break;}
        const bool returning=!chase&&!attack&&std::abs(position.x-home.x)>1&&(phase==Phase::Return||(phase==Phase::Idle&&timer<=-4));
        if(returning)woken=false;
        const float facing=returning?(home.x<position.x?-1.f:1.f):direction;
        if((attack||chase||returning)&&scaleX!=facing){scaleX=facing;next(Phase::Turn,"Turn");}
        else if(attack)chooseAttack();
        else if(!chase&&(phase==Phase::Walk||phase==Phase::Run))
            next(Phase::Stop,phase==Phase::Run?"Stop Run":"Stop Walk");
        else if(chase||returning){
            const Phase moving=returning?Phase::Return:(phase==Phase::Run||distance>9?Phase::Run:Phase::Walk);
            if(phase!=moving)next(moving,moving==Phase::Run?"Run":"Walk");
            velocity.x=scaleX*(moving==Phase::Run?10.f:5.f);
        }else if(phase!=Phase::Idle)next(Phase::Idle,"Idle");
        break;
    }
    case Phase::Turn:{
        // Turn Left/Right: HERO ABOVE (Overhead Detect (0,1.963) 3.09 x 3.533) -> Anticipate.
        const Rect overhead{position.x-1.545f,position.y+1.9629359f-1.76641f,position.x+1.545f,position.y+1.9629359f+1.76641f};
        if(overlaps(overhead,heroBox)){++clubRepeats;stompRepeats=0;next(Phase::Anticipate,"Anticipate");}
        else if(animation.complete)next(Phase::Idle,"Idle");
        break;
    }
    case Phase::Stop:
        if(animation.complete)next(Phase::Idle,"Idle");
        break;
    case Phase::Anticipate:
        if(animation.complete){
            next(Phase::Strike,"Attack2",.201f);
            swipe.play(bank.require("Swipe"),0,true);
        }
        break;
    case Phase::Strike:if(timer<=0)next(Phase::Recoil,nullptr,.14f);break;
    case Phase::Recoil:
        velocity.x=-scaleX*5;
        if(timer<=0)next(Phase::StrikeEnd,nullptr);
        break;
    case Phase::StrikeEnd:if(animation.complete)next(Phase::Cooldown,"Idle",.21f);break;
    case Phase::StompAntic:if(timer<=0)next(Phase::StompJump,"Stomp Jump");break;
    case Phase::StompJump:
        velocity.x=-scaleX*10;
        if(animation.complete){
            velocity.x=0;
            for(auto& wave:waves){wave={};wave.position={position.x,position.y-4};wave.active=true;wave.speed=18*.025f;}
            next(Phase::Land,"Stomp Land");
        }
        break;
    case Phase::Land:if(animation.complete)next(Phase::Cooldown,"Idle",.61f);break;
    case Phase::Cooldown:if(timer<=0)next(Phase::Idle,"Idle");break;
    case Phase::Dead:break;
    }
    const Rect body=boxBounds({}, {-1.625f,-3.875f,.984375f,.34375f},scaleX);
    velocity.y-=60*dt;
    moveBox(position,velocity,body,dt,terrain);
    object.bounds=boxBounds(position,body);
    if(overlaps(object.bounds,heroBox))hero.takeDamage(1,position.x<hero.position.x?-1:1);
    if(swipe.clip&&!swipe.complete){
        Vec2 polygon[]={{-1,4.5625f},{-2.875f,3.703125f},{-4.9375f,1.484375f},
                        {-3.96875f,-1.078125f},{2.171875f,2.65625f}};
        for(auto& vertex:polygon){vertex.x=position.x+vertex.x*scaleX;vertex.y+=position.y;}
        // Swipe DamageHero damageDealt 2.
        if(polygonOverlapsBox(polygon,5,heroBox))hero.takeDamage(2,position.x<hero.position.x?-1:1);
    }
    for(unsigned index=0;index<waves.size();++index){
        auto& wave=waves[index];
        const float sign=index==0?-1.f:1.f;
        auto& trail=spurts[index];
        for(auto& spurt:trail){
            if(!spurt.animation.clip)continue;
            spurt.age+=dt;
            spurt.animation.advance(dt);
            if(spurt.animation.complete||spurt.age>=.3f){spurt={};continue;}
            // Spurts take the wave's Scale X 1.25.
            if(spurt.age>=.05f&&spurt.age<.10f&&overlaps(
                boxBounds(spurt.position,{-.249505f*1.25f,-.001806f,.154885f*1.25f,1.741806f},sign),heroBox))
                hero.takeDamage(1,spurt.position.x<hero.position.x?-1:1);
        }
        if(!wave.active)continue;
        // Move: Speed += 36/s; no ground 1.6 below (Raycast From (+-1,1)) -> HIT ends it; its box
        // (-0.237,1.045) 0.657 x 1.443 entering terrain -> WALL: 0.15 s more, then the end.
        float floorDistance=0;
        if(wave.endTimer>0){wave.endTimer-=dt;if(wave.endTimer<=0){wave.active=false;continue;}}
        else{
            if(!rayTerrain({wave.position.x+sign*1.25f,wave.position.y+1},{0,-1},1.6f,terrain,floorDistance,TerrainShape::terrainQueryExcluded)){
                wave.active=false;continue;
            }
            wave.speed+=36*dt;
            const Rect box=boxBounds(wave.position,{-.23742104f-.32852966f,1.0447369f-.72151971f,-.23742104f+.32852966f,1.0447369f+.72151971f},sign*1.25f);
            if(terrainSensorOverlap(box,terrain))wave.endTimer=.15f;
        }
        wave.position.x+=sign*wave.speed*dt;
        for(auto& spurt:trail){
            if(spurt.animation.clip)continue;
            spurt.position=wave.position;
            spurt.animation.play(bank.require("Shockwave Spurt"),0,true);
            break;
        }
    }
}
bool SceneEnemies::Spitter::bind(CombatObject& object,const AnimationBank& bank,Vec2 spawn,float scale){
    for(const char* clip:{"Fly","TurnToFly","Fire Long","Death Air","Shot Idle","Shot Impact"})
        if(!bank.find(clip))return false;
    *this={};
    position=home=spawn;
    presentation.reset(spawn);
    scaleX=scale<0?-1.f:1.f;
    object={};object.hasHealth=true;object.health.hp=15;object.health.enemyType=5;object.name="Spitter";
    object.bounds=boxBounds(position,{-.609375f,-.65625f,.484375f,.578125f},scaleX);
    animation.play(bank.require("Fly"));
    return true;
}
void SceneEnemies::Spitter::shoot(const AnimationBank& bank,float angle,float speed){
    for(auto& shot:shots){
        if(shot.animation.clip)continue;
        shot.position=position;
        shot.presentation.reset(position);
        shot.velocity={speed*std::cos(angle),speed*std::sin(angle)};
        shot.animation.play(bank.require("Shot Idle"));
        return;
    }
}
void SceneEnemies::Spitter::step(CombatObject& object,const AnimationBank& bank,EnemyRandom random,
                                float dt,Hero& hero,const World& terrain){
    const Rect heroBox=bodyBounds(hero.position);
    for(auto& shot:shots){
        if(!shot.animation.clip)continue;
        if(shot.impact){
            shot.animation.advance(dt);
            if(shot.animation.complete)shot={};
            continue;
        }
        shot.age+=dt;
        if(shot.age>=5.f){shot={};continue;}
        PresentationPosition::Step history(shot.presentation,shot.position);
        const float speed=std::hypot(shot.velocity.x,shot.velocity.y);
        const Vec2 direction{shot.velocity.x/speed,shot.velocity.y/speed};
        float travel=speed*dt;
        float hitDistance=0;
        const bool hitTerrain=rayTerrain(shot.position,direction,travel,terrain,hitDistance,
                                        TerrainShape::terrainQueryExcluded);
        if(hitTerrain)travel=hitDistance;
        shot.position.x+=direction.x*travel;
        shot.position.y+=direction.y*travel;
        const bool hitHero=overlaps(boxBounds(shot.position,{-.25f,-.25f,.25f,.25f}),heroBox);
        if(hitHero)hero.takeDamage(1,direction.x<0?-1:1);
        if(hitTerrain||hitHero){
            shot.impact=true;
            shot.animation.play(bank.require("Shot Impact"),0,true);
        }else shot.animation.advance(dt);
    }
    animation.advance(dt);
    if(object.health.dead)return;
    PresentationPosition::Step history(presentation,position);
    timer-=dt;
    const Vec2 delta{hero.position.x-position.x,hero.position.y-position.y};
    const float distance=std::hypot(delta.x,delta.y);
    const Vec2 direction=distance>0?Vec2{delta.x/distance,delta.y/distance}:Vec2{};
    const auto enter=[&](Phase next,const char* clip,float delay){
        phase=next;timer=delay;animation.play(bank.require(clip),0,true);
    };
    // Crossroads_19 Spitter (level57-670) FSM "spitter" 4449; PSP keeps the same states.
    const auto chase=[&]{enter(Phase::Chase,"Fly",random.range(1.5f,2.25f));};
    // DistanceFly.DoBuzz, once per fixed update: each axis gains or loses `acceleration`
    // toward (beyond `range`) or away from the hero, then clamps to speedMax.
    const auto distanceFly=[&](float range,float speedMax){
        const float toward=distance>range?.1f:-.1f;
        velocity.x=std::clamp(velocity.x+(position.x<hero.position.x?toward:-toward),-speedMax,speedMax);
        velocity.y=std::clamp(velocity.y+(position.y<hero.position.y?toward:-toward),-speedMax,speedMax);
    };
    const auto clear=[&]{
        float hitDistance=0;
        return distance<=0||!rayTerrain(position,direction,distance,terrain,hitDistance,
                                         TerrainShape::terrainQueryExcluded)||hitDistance>=distance;
    };
    // Distance Fly: Range Out Timer counts seconds outside the 12.1-unit Unalert Range; > 8 -> Idle.
    const auto unalert=[&]{
        rangeOutTimer=distance>12.1f?rangeOutTimer+dt:0;
        if(rangeOutTimer<=8)return false;
        rangeOutTimer=0;home=position;idleWait=0;idleAcceleration={};
        phase=Phase::Idle;animation.play(bank.require("Fly"));return true;
    };
    if(fsmDriven){
        // The spitter FSM drives: DistanceFly / IdleBuzz velocity, facing and clip; Fire shoots at the hero (15 u/s),
        // Fire Dribble flings Range(3, 5+1) shots at 10..20 u/s within 25 degrees of it (FlingObjectsFromGlobalPool).
        velocity=fsmVelocity;
        if(fsmFire){fsmFire=false;shotAngle=std::atan2(delta.y,delta.x);shoot(bank,shotAngle,15);}
        if(fsmDribble){fsmDribble=false;
            const unsigned count=std::min(5u,unsigned(random.range(3,6)));
            for(unsigned index=0;index<count;++index){const float speed=random.range(10,20);
                shoot(bank,shotAngle+random.range(-.4363323f,.4363323f),speed);}}
    }else{
    if(phase!=Phase::Idle&&phase!=Phase::Fire&&delta.x!=0)scaleX=delta.x>0?-1.f:1.f;
    switch(phase){
    case Phase::Idle:{
        // Alert Range New: CircleCollider radius .5 x scale 15.608528 against the hero
        // collider, with CheckCanSeeHero (terrain line of sight).
        constexpr float radius=7.804264f;
        const float nearX=std::clamp(position.x,heroBox.left,heroBox.right)-position.x;
        const float nearY=std::clamp(position.y,heroBox.bottom,heroBox.top)-position.y;
        if(nearX*nearX+nearY*nearY<=radius*radius&&clear()){rangeOutTimer=0;chase();break;}
        // IdleBuzz waitMin .75 waitMax 1 speedMax 1.75 accelerationMax 15 roamingRange 1:
        // acceleration is per callback (/2000), boundary damping, RNG order Y then X.
        constexpr float accelerationMax=15.f;
        const auto boundary=[&](float p,float origin,float& v,float& a){
            if((p<origin-1&&v<0)||(p>origin+1&&v>0)){
                a=(p<origin?accelerationMax:-accelerationMax)/2000;v/=1.125f;idleWait=random.range(.75f,1.f);
            }
        };
        boundary(position.y,home.y,velocity.y,idleAcceleration.y);
        boundary(position.x,home.x,velocity.x,idleAcceleration.x);
        if(idleWait<=0){
            const auto sample=[&](float p,float origin){
                return random.range(p<origin-1?0.f:-accelerationMax,p>origin+1?0.f:accelerationMax)/2000;
            };
            idleAcceleration.y=sample(position.y,home.y);
            idleAcceleration.x=sample(position.x,home.x);
            idleWait=random.range(.75f,1.f);
        }
        if(idleWait>0)idleWait-=dt;
        velocity.x=std::clamp(velocity.x+idleAcceleration.x,-1.75f,1.75f);
        velocity.y=std::clamp(velocity.y+idleAcceleration.y,-1.75f,1.75f);
        if(std::abs(velocity.x)>.01f)scaleX=velocity.x>0?-1.f:1.f;
        break;
    }
    case Phase::Chase:
        distanceFly(7,4);
        if(unalert())break;
        // Raycast: farther than 14 or blocked -> another Distance Fly wait; clear -> Fly Back.
        if(timer<=0){
            if(distance<=14&&clear())enter(Phase::Back,"Fly",.5f);
            else chase();
        }
        break;
    case Phase::Back:
        distanceFly(8.25f,4);
        if(timer<=0){enter(Phase::Fire,"Fire Long",0);fired=spread=false;}
        break;
    case Phase::Fire:
        // Fire Anticipate flies at distance 9 until the Fire Long trigger frame; Fire and
        // Fire Dribble have no movement action, so the velocity is kept.
        if(!fired)distanceFly(9,2);
        if(!fired&&animation.frame>=9){
            shotAngle=std::atan2(delta.y,delta.x);
            shoot(bank,shotAngle,15);
            fired=true;
        }else if(fired&&!spread){
            // FlingObjectsFromGlobalPool: Range(3, 5+1) objects; per object speed, then angle.
            const unsigned count=std::min(5u,unsigned(random.range(3,6)));
            for(unsigned index=0;index<count;++index){
                const float speed=random.range(10,20);
                shoot(bank,shotAngle+random.range(-.4363323f,.4363323f),speed);
            }
            spread=true;
        }
        if(animation.complete)chase();
        break;
    case Phase::Dead:break;
    }
    }
    const Rect body=boxBounds({}, {-.609375f,-.65625f,.484375f,.578125f},scaleX);
    moveBox(position,velocity,body,dt,terrain);
    object.bounds=boxBounds(position,body);
    if(overlaps(object.bounds,heroBox))hero.takeDamage(1,position.x<hero.position.x?-1:1);
}
bool SceneEnemies::FungusFlyer::bind(CombatObject& object,const AnimationBank& bank,Vec2 spawn,float scale){
    for(const char* clip:{"Float","Spit Antic","Spit","Spit Recover","Effect","Death","Gas"})
        if(!bank.find(clip))return false;
    *this={};
    position=home=target=spawn;
    presentation.reset(spawn);
    scaleX=scale<0?-1.f:1.f;
    object={};object.hasHealth=true;object.health.hp=15;object.name="Fungus Flyer";
    object.bounds=boxBounds(position,{-1.765f,-1.44f,1.765f,2.f});
    animation.play(bank.require("Float"));
    return true;
}
void SceneEnemies::FungusFlyer::step(CombatObject& object,const AnimationBank& bank,EnemyRandom random,
                                    float dt,Hero& hero,const World& terrain){
    const Rect heroBox=bodyBounds(hero.position);
    for(auto& puff:gas){
        if(!puff.active)continue;
        puff.age+=dt;
        if(puff.age>=1.15f){puff={};continue;}
        PresentationPosition::Step history(puff.presentation,puff.position);
        // Gas Projectile: Idle (scale 1 + 2/s) for 0.75 s, then Stop keeps its velocity and collider
        // until recycled at 1.15 s with the scale frozen at 2.5 (radius 1.25).
        const float speed=std::hypot(puff.velocity.x,puff.velocity.y);
        if(speed>0){
            const Vec2 direction{puff.velocity.x/speed,puff.velocity.y/speed};
            float hit=0;
            const bool blocked=rayTerrain(puff.position,direction,speed*dt,terrain,hit,
                                          TerrainShape::terrainQueryExcluded);
            const float travel=blocked?hit:speed*dt;
            puff.position.x+=direction.x*travel;puff.position.y+=direction.y*travel;
        }
        const float dx=puff.position.x-std::clamp(puff.position.x,heroBox.left,heroBox.right);
        const float dy=puff.position.y-std::clamp(puff.position.y,heroBox.bottom,heroBox.top);
        const float radius=.5f+std::min(puff.age,.75f);
        if(dx*dx+dy*dy<=radius*radius)hero.takeDamage(1,puff.position.x<hero.position.x?1:-1);
    }
    if(phase!=Phase::Sleep||(fsmDriven&&fsmAwake))animation.advance(dt);
    effect.advance(dt);
    if(object.health.dead)return;
    PresentationPosition::Step history(presentation,position);
    timer-=dt;
    const auto enter=[&](Phase next,const char* clip,float duration=0){
        phase=next;timer=duration;animation.play(bank.require(clip),0,true);
    };
    const auto roam=[&](float speed){
        const Vec2 offset{target.x-position.x,target.y-position.y};
        const float distance=std::hypot(offset.x,offset.y);
        if(distance<.15f)target={home.x+random.range(-3,3),home.y+random.range(-1,1)};
        const float ratio=distance>0?std::min(speed,distance/dt)/distance:0;
        velocity.x+=std::clamp(offset.x*ratio-velocity.x,-20*dt,20*dt);
        velocity.y+=std::clamp(offset.y*ratio-velocity.y,-20*dt,20*dt);
    };
    const auto emitGas=[&]{
        nextGas-=dt;
        while(nextGas<-.00001f){
            nextGas+=.05f;
            for(auto& puff:gas)if(!puff.active){
                const float angle=(scaleX<0?random.range(278,292):random.range(248,262))*.017453293f;
                const float speed=random.range(10,11);
                puff.position={position.x-.46f*scaleX,position.y-2.71f};
                puff.presentation.reset(puff.position);
                puff.velocity={std::cos(angle)*speed,std::sin(angle)*speed};
                puff.active=true;
                break;
            }
        }
    };
    if(fsmDriven){
        // The Fungus Flyer FSM drives (Sleep / Wake / Idle IdleBuzzV2 / Attack / Spit Antic / Spit / Recover / CD).
        velocity=fsmAwake?fsmVelocity:Vec2{};
        if(fsmSpit)emitGas();else nextGas=0;
        const Rect body{-1.765f,-1.44f,1.765f,2.f};
        if(fsmAwake)moveBox(position,velocity,body,dt,terrain);
        object.bounds=boxBounds(position,{-1.2138922f,-1.1582252f,1.1172038f,1.6781452f},scaleX);
        if(overlaps(object.bounds,heroBox))hero.takeDamage(1,position.x<hero.position.x?1:-1);
        return;
    }
    // Wake Region (56 x 32, on the flyer): enter -> WAKE, exit -> global SLEEP (kinematic, still).
    const bool awake=overlaps(boxBounds(position,{-28,-16,28,16}),heroBox);
    if(phase!=Phase::Sleep&&!awake){phase=Phase::Sleep;velocity={};effect={};}
    switch(phase){
    case Phase::Sleep:
        if(awake)enter(Phase::Idle,"Float");
        break;
    case Phase::Idle:{
        const Rect attack{-.05581f,-8.80893f,3.66158f,-.64966f};
        const bool right=overlaps(boxBounds(position,attack),heroBox);
        const bool left=overlaps(boxBounds(position,attack,-1),heroBox);
        if(right||left){
            scaleX=right&&(!left||hero.position.x>=position.x)?-1.f:1.f;
            enter(Phase::Antic,"Spit Antic");
        }else roam(4);
        break;
    }
    case Phase::Antic:
        if(animation.complete){
            enter(Phase::Spit,"Spit",1);
            nextGas=0;
            effect.play(bank.require("Effect"),0,true);
        }
        break;
    case Phase::Spit:
        // AddForce2d (0,1) every frame, mass 1.
        velocity.y+=1*dt;
        emitGas();
        if(timer<=.00001f){enter(Phase::Recover,"Spit Recover");effect={};}
        break;
    case Phase::Recover:
        // Spit CD: SetScale X 1.
        if(animation.complete){enter(Phase::Cooldown,"Float",1);scaleX=1;}
        break;
    case Phase::Cooldown:
        roam(2.5f);
        if(timer<=0)enter(Phase::Idle,"Float");
        break;
    case Phase::Dead:break;
    }
    // Terrain Block (0,0.28) 3.53 x 3.44 collides; the root box (-0.048,0.260) 2.331 x 2.836 hurts.
    const Rect body{-1.765f,-1.44f,1.765f,2.f};
    if(phase!=Phase::Sleep)moveBox(position,velocity,body,dt,terrain);
    object.bounds=boxBounds(position,{-1.2138922f,-1.1582252f,1.1172038f,1.6781452f},scaleX);
    if(overlaps(object.bounds,heroBox))hero.takeDamage(1,position.x<hero.position.x?1:-1);
}
bool SceneEnemies::Jellyfish::bind(CombatObject& object,const AnimationBank& bank,SceneEnemyKind variant,
                                 Vec2 spawn,float scale,EnemyRandom random){
    const bool adult=variant==SceneEnemyKind::Jellyfish;
    const Clip* idle=bank.find(adult?"Idle":"Baby Idle");
    if(!idle||(adult&&(!bank.find("Jump")||!bank.find("Death")||
                       !bank.find("Lil Startle")||!bank.find("Lil Fly"))))return false;
    *this={};kind=variant;home=position=spawn;
    scaleX=scale;
    if(adult)position.y+=random.range(0,3);
    else{
        // Jellyfish Baby Randomise: random start frame, then FlipScale (always).
        phase=Phase::Idle;timer=random.range(.75f,1.f);
        scaleX=-scaleX;
    }
    presentation.reset(position);
    animation.play(idle,adult?0:std::min(unsigned(idle->count)-1,unsigned(random.range(0,float(idle->count)))));
    object={};object.hasHealth=true;object.health.hp=1;object.name="Jellyfish";
    object.colliderEnabled=variant!=SceneEnemyKind::JellyfishInert;
    object.bounds=boxBounds(position,body(),scaleX);
    return true;
}
Rect SceneEnemies::Jellyfish::body()const{
    return kind==SceneEnemyKind::Jellyfish?Rect{-.66555f,1.202845f,.59461f,2.533955f}:
                                           Rect{-.51481f,-.60384f,.49589f,.47516f};
}
void SceneEnemies::Jellyfish::die(CombatObject& object,const AnimationBank& bank,EnemyRandom random){
    object.colliderEnabled=false;
    if(kind!=SceneEnemyKind::Jellyfish){phase=Phase::Dead;animation={};return;}
    phase=Phase::Corpse;timer=2;
    animation.play(bank.require("Death"),0,true);
    float angle=10,speed=35;
    switch(object.health.lastDirection){
    case Strike::Right: break;
    case Strike::Left: angle=170;scaleX=-scaleX;break;
    case Strike::Up: angle=random.range(75,105);speed*=1.3f;break;
    case Strike::Down: angle=270;break;
    }
    angle*=.01745329252f;
    velocity={speed*std::cos(angle),speed*std::sin(angle)};
}
void SceneEnemies::Jellyfish::step(CombatObject& object,const AnimationBank& bank,EnemyRandom random,
                                 float dt,Hero& hero,const World& terrain){
    if(phase==Phase::Dead)return;
    if(phase==Phase::Corpse){
        PresentationPosition::Step history(presentation,position);
        animation.advance(dt);
        velocity.y-=30*dt;
        const Contacts contact=moveBox(position,velocity,boxBounds({}, {-.9f,1.04f,.7f,2.64f},scaleX),dt,terrain);
        if(contact.ground||contact.roof||contact.left||contact.right){
            phase=Phase::Startle;velocity={};
            animation.play(bank.require("Lil Startle"),0,true);
            object.health={};object.health.hp=1;object.colliderEnabled=true;
            object.bounds=boxBounds(position,{-.5f,-.5f,.5f,.5f},scaleX);
        }else if((timer-=dt)<=0){phase=Phase::Dead;animation={};}
        return;
    }
    if(phase==Phase::Startle||phase==Phase::Chase){
        if(object.health.dead)return;
        PresentationPosition::Step history(presentation,position);
        animation.advance(dt);
        if(phase==Phase::Startle){
            if(!animation.complete)return;
            phase=Phase::Chase;animation.play(bank.require("Lil Fly"));
        }
        const Vec2 delta{hero.position.x-position.x,hero.position.y-position.y};
        const float distance=std::hypot(delta.x,delta.y);
        if(distance>0){velocity.x+=90*dt*delta.x/distance;velocity.y+=90*dt*delta.y/distance;}
        const float speed=std::hypot(velocity.x,velocity.y);
        if(speed>80){velocity.x*=80/speed;velocity.y*=80/speed;}
        const Rect bounds{-.5f,-.5f,.5f,.5f};
        const Contacts contact=moveBox(position,velocity,bounds,dt,terrain);
        object.bounds=boxBounds(position,bounds);
        const bool touchedHero=overlaps(object.bounds,bodyBounds(hero.position));
        if(touchedHero)hero.takeDamage(2,position.x<hero.position.x?1:-1);
        if(touchedHero||contact.ground||contact.roof||contact.left||contact.right){
            phase=Phase::Dead;object.colliderEnabled=false;animation={};
        }
        return;
    }
    if(object.health.dead)return;
    PresentationPosition::Step history(presentation,position);
    if(kind==SceneEnemyKind::Jellyfish){
        const float dx=hero.position.x-position.x,dy=hero.position.y-position.y;
        const float distanceSquared=dx*dx+dy*dy;
        if(phase==Phase::Sleep&&distanceSquared<31*31){phase=Phase::Idle;animation.play(bank.require("Idle"));}
        if(phase==Phase::Idle&&position.y<home.y){
            if(distanceSquared>32*32){phase=Phase::Sleep;velocity={};}
            else{
                // Check Dir: X Min is overwritten to Start X + 0.5 and X Max is Start X, so X < Start X
                // + 0.5 jumps right (0..1), otherwise left (-1..0). X and Y Veloc apply together at the
                // Jump clip's trigger (Shoot).
                direction.x=position.x<home.x+.5f?random.range(0,1):random.range(-1,0);
                phase=Phase::Jump;
                animation.play(bank.require("Jump"),0,true);
            }
        }
        struct JumpEvent { Jellyfish& actor; EnemyRandom random; } event{*this,random};
        animation.advance(dt,bank,[](void* context,const Clip&,std::uint32_t,const AnimationEvent&){
            auto& jump=*static_cast<JumpEvent*>(context);
            if(jump.actor.phase==Phase::Jump)jump.actor.velocity={jump.actor.direction.x,jump.random.range(7.7f,8.3f)};
        },&event);
        if(phase==Phase::Jump&&animation.complete){phase=Phase::Idle;animation.play(bank.require("Idle"));}
        if(phase!=Phase::Sleep){
            velocity.y-=60.f*.03f*dt;
            const float damping=1/(1+1.1f*dt);
            velocity.x*=damping;velocity.y*=damping;
            position.x+=velocity.x*dt;position.y+=velocity.y*dt;
        }
    }else if(fsmDriven){
        // The Jellyfish Baby FSM drives (Init / Randomise / Idle IdleBuzzV2).
        animation.advance(dt);
        velocity=fsmVelocity;
        if(kind==SceneEnemyKind::JellyfishBaby)
            moveBox(position,velocity,{-.6346f,-1.09384f,.59368f,.68706f},dt,terrain);
        else{position.x+=velocity.x*dt;position.y+=velocity.y*dt;}
    }else{
        animation.advance(dt);
        timer-=dt;
        if(timer<=0){
            const Vec2 target{home.x+random.range(-1,1),home.y+random.range(-1,1)};
            const Vec2 offset{target.x-position.x,target.y-position.y};
            const float distance=std::hypot(offset.x,offset.y);
            direction=distance>0?Vec2{offset.x/distance,offset.y/distance}:Vec2{};
            timer=random.range(.75f,1.f);
        }
        velocity.x+=std::clamp(1.5f*direction.x-velocity.x,-10*dt,10*dt);
        velocity.y+=std::clamp(1.5f*direction.y-velocity.y,-10*dt,10*dt);
        if(kind==SceneEnemyKind::JellyfishBaby)
            moveBox(position,velocity,{-.6346f,-1.09384f,.59368f,.68706f},dt,terrain);
        else{position.x+=velocity.x*dt;position.y+=velocity.y*dt;}
    }
    object.bounds=boxBounds(position,body(),scaleX);
    const Rect heroBox=bodyBounds(hero.position);
    const bool tentacles=kind==SceneEnemyKind::Jellyfish&&
        overlaps(boxBounds(position,{-.40540f,-1.65592f,.33445f,.76016f},scaleX),heroBox);
    if(object.colliderEnabled&&(tentacles||overlaps(object.bounds,heroBox)))
        hero.takeDamage(1,position.x<hero.position.x?1:-1);
}
bool SceneEnemies::FsmBody::bind(CombatObject& object,const AnimationBank& bank,Vec2 spawn,Vec2 placementScale){
    *this={};position=spawn;scale=placementScale;this->bank=&bank;
    presentation.reset(position);
    // The first clip the FSM would show before it plays one: Idle (Ceiling Dropper), Rest (Moss Flyer in its grass).
    if(const Clip* idle=bank.find("Idle"))animation.play(idle);
    else if(const Clip* rest=bank.find("Rest"))animation.play(rest);
    else if(const Clip* run=bank.find("Run"))animation.play(run);  // Spider Mini: no idle clip
    else if(const Clip* fly=bank.find("Fly"))animation.play(fly);  // Crystal Flyer
    else if(const Clip* walk=bank.find("Walk"))animation.play(walk);  // Baby Centipede: no idle clip
    else for(const auto& c:bank.clips)if(std::strncmp(c.name,"Death",5)){animation.play(&c);break;}  // any non-death clip
    // HP 1 until the game binds the FSM and copies the room's HealthManager HP (TutorialSession::bindFsmEnemies).
    object={};object.hasHealth=true;object.health.hp=1;object.name="FSM enemy";
    object.colliderEnabled=true;object.bounds=boxBounds(position,local,1);
    return true;
}
void SceneEnemies::FsmBody::initWalker(SceneEnemyKind kind,bool startInactive){
    transformDriven=isDreamWarriorKind(kind);
    static constexpr WalkerConfig wandering{"Idle","Turn","Walk",0,false,false,2.5f,1.5f,4,1.5f,true,-1,false,0,1,false,0,-1.5f,1.5f,false,false,false,true};
    static constexpr WalkerConfig hornhead{"Idle","Turn","Walk",0,false,false,2.5f,1.5f,4.5f,2,true,-1,false,0,1,false,0,-2.5f,2.5f,false,false,false,true};
    static constexpr WalkerConfig leaping{"Idle","Turn","Walk",0,false,false,2.5f,1.5f,4,1.5f,true,-1,false,0,1,false,0,-1.5f,1.5f,false,false,false,true};
    static constexpr WalkerConfig bully{"Idle","Turn","Walk",0,false,false,1,1.5f,1.5f,4,true,-1,false,0,1,false,0,-1.5f,1.5f,false,false,false,true};
    const WalkerConfig* settings=nullptr;
    switch(kind){
    case SceneEnemyKind::Wandering:clipPrefix="wandering";settings=&wandering;break;
    case SceneEnemyKind::Hornhead:clipPrefix="hornhead";settings=&hornhead;break;
    case SceneEnemyKind::Leaping:clipPrefix="leaping";settings=&leaping;break;
    case SceneEnemyKind::Bully:clipPrefix="bully";settings=&bully;break;
    case SceneEnemyKind::Sentry:clipPrefix=enemyCProfile(EnemyCKind::Sentry).prefix;settings=&sentryWalker;break;
    default:settings=hk3ds::fsmBodyWalker(fsmBodyKinds[fsmBodyIndex(kind)].stem);break;
    }
    walkerInit(settings);
    if(startInactive)inactive=true;
    if(defaultAnimationClip)walkerPlay(defaultAnimationClip);
    else if(config.authoredClip)walkerPlay(config.authoredClip);
    else if(clipPrefix)walkerPlay("Idle");
}
void SceneEnemies::FsmBody::acceptedHit(void* context,const NailHit& hit,const NailContact*){
    auto& body=*static_cast<FsmBody*>(context);
    if(body.dead||body.gone||body.recoilTime>0||!body.recoilEnabled)return;
    if(hit.direction==Strike::Up&&body.preventRecoilUp)return;
    switch(hit.direction){
    case Strike::Right:body.recoilDx=1;body.recoilDy=0;break;
    case Strike::Up:body.recoilDx=0;body.recoilDy=1;break;
    case Strike::Left:body.recoilDx=-1;body.recoilDy=0;break;
    case Strike::Down:body.recoilDx=0;body.recoilDy=-1;break;
    }
    body.recoilSpeed=body.recoilBaseSpeed*hit.recoilMultiplier;
    body.recoilTime=body.recoilDuration;
}
void SceneEnemies::FsmBody::step(CombatObject& object,float dt,Hero& hero,const World& terrain){
    if(gone)return;
    PresentationPosition::Step history(presentation,position);
    if(transformDriven||kinematic){
        position.x+=velocity.x*dt;
        position.y+=velocity.y*dt;
    }else{
        // Rigidbody2D gravity: Physics2DSettings m_Gravity (0, -60) (globalgamemanagers, tuning::gravity) x gravity scale.
        if(fsmGravity!=0)velocity.y+=tuning::gravity*fsmGravity*dt;
        world=terrain;hasWorld=true;heroPos=hero.position;
        if(recoilTime>0){
            velocity=recoilFreeze?Vec2{}:Vec2{recoilDx*recoilSpeed,recoilDy*recoilSpeed};
            recoilTime=std::max(0.f,recoilTime-dt);
        }else if(walker)walkerUpdate(dt);
        else if(walking){
            const bool right=scale.x>0;
            velocity.x=right?config.walkR:config.walkL;
            // Walker turns at a hole ahead (ignoreHoles false): no ground one unit below the leading foot.
            float hit=0;
            const Vec2 foot{position.x+(right?local.right:local.left),position.y+local.bottom+.1f};
            if(!rayTerrain(foot,{0,-1},1.f,terrain,hit)){
                scale.x=-scale.x;velocity.x=-velocity.x;
                if(bank&&config.turnClip)if(const auto* c=bank->find(config.turnClip))animation.play(c,0,true);}
        }
        // A room FSM can add gravity through SetGravity2dScale without an HRG1 export row. It still owns a
        // dynamic Rigidbody2D in the original, so its body must collide with the room terrain while falling.
        const Contacts contacts=(config.hasRigidbody||fsmGravity!=0)?moveBox(position,velocity,local,dt,terrain):Contacts{};
        if(!walker&&walking&&((contacts.right&&scale.x>0)||(contacts.left&&scale.x<0))){
            scale.x=-scale.x;
            if(bank&&config.turnClip)if(const auto* c=bank->find(config.turnClip))animation.play(c,0,true);}
        if(contacts.ground && velocity.y==0) position.y-=2.f*terrain.contact.offset;
        bonks|=contactSides(contacts,velocity,dt);
    }
    object.bounds=childHitOn?Rect{position.x+childHit.left,position.y+childHit.bottom,position.x+childHit.right,position.y+childHit.top}:bounds();
    if(!childHitOn&&frameBodies&&bank&&frameBodies->size()==bank->frames.size()&&animation.clip&&animation.clip->count){
        const auto index=animation.clip->first+std::min(animation.frame,animation.clip->count-1);
        if(index<frameBodies->size()){
            const auto body=(*frameBodies)[index];
            if(body.left<body.right&&body.bottom<body.top){
                const float bottom=body.bottom*scale.y,top=body.top*scale.y;
                object.bounds=boxBounds(position,{body.left,std::min(bottom,top),body.right,std::max(bottom,top)},scale.x);
            }
        }
    }
    // HealthManager.TakeDamage: the FSM hears TOOK DAMAGE (Ceiling Dropper Dive -> Explode).
    // A special-death body keeps taking hits below 0 hp (floor -50): each accepted hit counts too, so a death state
    // that counts TOOK DAMAGE (Collector's Death Wound -> Hit Check) gets every one.
    if(lastKnown&&(object.health.hp<lastHp||unsigned(object.health.hits)>lastHits)){++injurySerial;startFlash();}
    stepFlash(dt);
    lastHp=object.health.hp;lastHits=unsigned(object.health.hits);lastKnown=true;
    animation.advance(dt);
    for(auto& part:parts)if(part.owner&&part.animation.clip)part.animation.advance(dt);
    if(contactDamage!=0&&object.colliderEnabled&&!object.health.dead&&overlaps(object.bounds,bodyBounds(hero.position)))
        hero.takeDamage(contactDamage<0?1:contactDamage,position.x<hero.position.x?-1:1);
}
// Walker (decompiled Walker.cs, Assembly-CSharp). Start: currentFacing from localScale.x * rightScale, then
// WaitingForConditions. Update runs from step() once per frame before the body moves.
void SceneEnemies::WalkerDrive::walkerInit(const WalkerConfig* config){
    walker=config;if(!walker)return;
    rng=0x9e3779b9u^std::uint32_t(std::int32_t(position.x*977.f))^(std::uint32_t(std::int32_t(position.y*131.f))<<11);
    inactive=walker->startInactive;
    facing=scale.x*walker->rightScale>=0?1:-1;turnCooldown=-1e-6f;
    wstate=WalkerState::Waiting;camOk=heroXOk=false;
}
// tk2dSpriteAnimator.Play(clip): a clip already playing is not restarted; a missing clip plays nothing.
const Clip* SceneEnemies::WalkerDrive::findClip(const char* name)const{
    if(!bank||!name||!*name)return nullptr;
    char key[64];
    if(clipPrefix){
        std::snprintf(key,sizeof(key),"%s/%s",clipPrefix,name);
        name=key;
    }
    return bank->find(name);
}
void SceneEnemies::WalkerDrive::walkerPlay(const char* name){
    const Clip* clip=findClip(name);if(!clip)return;
    auto& player=walkerPlayer();
    if(player.clip!=clip||player.complete)player.play(clip,0,true);
}
// Sweep(collider, cardinal, 3).Check(offset, distance, terrain): three rays from the collider's side (skin 0.1 inside,
// spread over the side), true when one hits terrain within distance.
bool SceneEnemies::WalkerDrive::sweep(int dir,Vec2 off,float dist)const{
    if(!hasWorld||dist<=0)return false;  // no step yet: no terrain known
    const float dx=dir==0?1.f:dir==2?-1.f:0.f,dy=dir==1?1.f:dir==3?-1.f:0.f;
    const float cx=(local.left+local.right)*.5f,cy=(local.bottom+local.top)*.5f;
    const float ex=(local.right-local.left)*.5f,ey=(local.top-local.bottom)*.5f;
    for(int i=0;i<3;++i){
        const float k=float(i)-1.f;
        const Vec2 o{off.x+cx+ex*dx+ex*std::fabs(dy)*k-dx*.1f,off.y+cy+ey*dy+ey*std::fabs(dx)*k-dy*.1f};
        float h=0;
        if(rayTerrain(o,Vec2{dx,dy},dist+.1f,world,h)&&h-.1f<dist)return true;
    }
    return false;
}
void SceneEnemies::WalkerDrive::walkerUpdate(float dt){
    lastDt=dt;turnCooldown-=dt;
    const WalkerConfig& w=*walker;
    switch(wstate){
    case WalkerState::Waiting:{
        // Main camera within 60 (3D: the camera stands at z -38.1) and, with waitForHeroX, the hero within 1 of waitHeroX.
        const float cx=camera.x-position.x,cy=camera.y-position.y;
        if(!camOk&&cx*cx+cy*cy+38.1f*38.1f<3600.f)camOk=true;
        if(camOk&&!heroXOk&&std::fabs(heroPos.x-w.waitHeroX)<1.f)heroXOk=true;
        if(camOk&&(!w.waitForHeroX||heroXOk)&&!inactive&&!w.ambush){beginStopped(false);startMoving();}
        break;}
    case WalkerState::Stopped:
        if(!controlled&&(pauseTime-=dt)<=0)endStopping();
        break;
    case WalkerState::Walking:{
        const float ex=(local.right-local.left)*.5f;
        if(turnCooldown<=0&&hasWorld){
            if(sweep(facing>0?0:2,position,ex+.5f)){beginTurning(-facing);break;}
            if(!w.preventTurningToFaceHero&&(heroPos.x>position.x)!=(facing>0)&&w.sight&&seesHero){beginTurning(-facing);break;}
            if(!w.ignoreHoles&&!sweep(3,Vec2{position.x+(ex+.5f+w.edgeXAdjuster)*float(facing),position.y},.25f)){beginTurning(-facing);break;}
        }
        if(w.pauses&&(walkTime-=dt)<=0){beginStopped(false);break;}
        velocity.x=facing>0?w.walkSpeedR:w.walkSpeedL;
        break;}
    case WalkerState::Turning:
        velocity.x=0;
        if(!walkerPlayer().clip||walkerPlayer().complete)endTurning();
        break;
    default:break;
    }
    walking=wstate==WalkerState::Walking||wstate==WalkerState::Turning;
}
void SceneEnemies::WalkerDrive::beginStopped(bool controlledStop){
    wstate=WalkerState::Stopped;controlled=controlledStop;walking=false;
    if(controlledStop)return;
    walkerPlay(walker->idleClip);velocity.x=0;
    if(walker->pauses)pauseTime=range(walker->pauseTimeMin,walker->pauseTimeMax);
    else endStopping();
}
void SceneEnemies::WalkerDrive::endStopping(){
    if(facing==0)beginWalkingOrTurning(rand01()<.5f?1:-1);
    else if(int(rand01()*100.f)<walker->turnAfterIdlePercentage)beginTurning(-facing);
    else beginWalking(facing);
}
void SceneEnemies::WalkerDrive::beginWalkingOrTurning(int f){if(facing==f)beginWalking(f);else beginTurning(f);}
void SceneEnemies::WalkerDrive::beginWalking(int f){
    wstate=WalkerState::Walking;walkerPlay(walker->walkClip);
    if(!walker->preventScaleChange)scale.x=float(f)*walker->rightScale;
    walkTime=range(walker->pauseWaitMin,walker->pauseWaitMax);
    velocity.x=f>0?walker->walkSpeedR:walker->walkSpeedL;
    walking=true;
}
void SceneEnemies::WalkerDrive::beginTurning(int f){
    wstate=WalkerState::Turning;turningFacing=f;
    if(walker->preventTurn){endTurning();return;}
    turnCooldown=walker->turnPause;velocity.x=0;walkerPlay(walker->turnClip);
    walkerEvents|=f>0?1u:2u;walking=true;
}
void SceneEnemies::WalkerDrive::endTurning(){facing=turningFacing;beginWalking(facing);}
void SceneEnemies::WalkerDrive::go(int f){
    turnCooldown=-1e-6f;
    if(wstate==WalkerState::Stopped||wstate==WalkerState::Walking)beginWalkingOrTurning(f);
    else if(wstate==WalkerState::Turning&&facing==f)cancelTurn();
    walkerUpdate(lastDt);
}
void SceneEnemies::WalkerDrive::startMoving(){
    if(wstate==WalkerState::Stopped||wstate==WalkerState::Waiting){
        inactive=false;beginWalkingOrTurning(facing?facing:(rand01()<.5f?-1:1));}
    walkerUpdate(lastDt);
}
void SceneEnemies::WalkerDrive::cancelTurn(){if(wstate==WalkerState::Turning)beginWalking(facing);}
void SceneEnemies::WalkerDrive::changeFacing(int f){if(wstate==WalkerState::Turning){turningFacing=f;facing=-f;}else facing=f;}
void SceneEnemies::WalkerDrive::recieveGo(int f){if(!(wstate==WalkerState::Stopped&&controlled))go(f);}
bool SceneEnemies::FungoonBaby::bind(CombatObject& object,const AnimationBank& bank,Vec2 spawn,float scale){
    const Clip* idle=bank.find("Idle");
    if(!idle||!bank.find("TurnToIdle")||!bank.find("Death"))return false;
    *this={};home=position=spawn;scaleX=scale;
    presentation.reset(position);
    animation.play(idle);
    object={};object.hasHealth=true;object.health.hp=10;object.name="Fungoon Baby";
    object.colliderEnabled=true;object.bounds=boxBounds(position,body(),scaleX);
    return true;
}
Rect SceneEnemies::FungoonBaby::body()const{
    return {-.71154414f,-.70876513f,.49588786f,.47515307f};
}
void SceneEnemies::FungoonBaby::step(CombatObject& object,const AnimationBank& bank,EnemyRandom random,
                                    float dt,Hero& hero,const World& terrain){
    if(phase==Phase::Dead){
        animation.advance(dt);
        if(animation.complete)animation={};
        return;
    }
    if(object.health.dead)return;
    PresentationPosition::Step history(presentation,position);
    const Rect heroBox=bodyBounds(hero.position);
    if(fsmDriven){
        // The Fungoon baby FSM drives (Sleep / Wake / Idle IdleBuzzV2 + FaceDirection / Bump R / Bump L).
        if(fsmAwake){
            velocity=fsmVelocity;
            const Contacts contacts=moveBox(position,velocity,boxBounds({},{-.93625f,-.96267f,.73795f,.93623f},scaleX),dt,terrain);
            fsmBonks|=contactSides(contacts,velocity,dt)&10u;
            animation.advance(dt);
        }else velocity={};
        object.bounds=boxBounds(position,body(),scaleX);
        if(object.colliderEnabled&&overlaps(object.bounds,heroBox))hero.takeDamage(1,position.x<hero.position.x?1:-1);
        return;
    }
    // Wake Region 56 x 32 is a child of the moving baby.
    const bool awake=overlaps(boxBounds(position,{-28,-16,28,16}),heroBox);
    if(awake){
        if(phase==Phase::Sleep){phase=Phase::Awake;timer=0;}
        if((timer-=dt)<=0){
            timer=random.range(.75f,1.f);
            acceleration={random.range(-20,20),random.range(-20,20)};
        }
        const auto buzz=[dt](float speed,float acceleration,float offset,float limit){
            if(std::abs(offset)>limit){
                if(speed*offset>0)speed*=std::pow(1.f/1.125f,dt/.02f);
                acceleration=offset>0?-20.f:20.f;
            }
            return std::clamp(speed+acceleration*(dt/(2000.f*.02f)),-2.5f,2.5f);
        };
        velocity.x=buzz(velocity.x,acceleration.x,position.x-home.x,3.f);
        velocity.y=buzz(velocity.y,acceleration.y,position.y-home.y,1.f);
        // Terrain Block (-0.099,-0.013) 1.674 x 1.899 collides (the root box only hurts).
        const Contacts contacts=moveBox(position,velocity,boxBounds({},{-.93625f,-.96267f,.73795f,.93623f},scaleX),dt,terrain);
        const float size=std::abs(scaleX);
        turnPause=std::max(0.f,turnPause-dt);
        if(contacts.left!=contacts.right){
            // Bump L / Bump R: absolute SetScale and AddForce2d -+20 for one step.
            scaleX=contacts.right?-size:size;
            velocity.x+=contacts.right?-20.f*dt:20.f*dt;
            animation.play(bank.require("TurnToIdle"),0,true);
        }else if(turnPause<=0&&velocity.x!=0&&(velocity.x>0)!=(scaleX>0)){
            // FaceDirection (sprite faces right) with TurnToIdle and 0.5 s between turns.
            scaleX=velocity.x>0?size:-size;turnPause=.5f;
            animation.play(bank.require("TurnToIdle"),0,true);
        }
        animation.advance(dt);
        if(animation.complete)animation.play(bank.require("Idle"));
    }else if(phase==Phase::Awake){
        phase=Phase::Sleep;velocity={};
    }
    object.bounds=boxBounds(position,body(),scaleX);
    if(object.colliderEnabled&&overlaps(object.bounds,heroBox))
        hero.takeDamage(1,position.x<hero.position.x?1:-1);
}
void SceneEnemies::fixedUpdate(float dt,Hero& hero,const World& terrain,bool frozen){
    // Native NailSlash precedes HeroBox on the shared physics contact; the latter cancels the slash.
    hero.beginEnemyContacts();
    if(!frozen)for(unsigned i=0;i<count_;++i){const auto& s=slots_[i];
        if(!s.active)continue;
        if(s.kind==SceneEnemyKind::ElderBaldur)elders_[s.actor].fixedUpdate(dt,hero,terrain);
        else if(s.kind==SceneEnemyKind::ZombieGuard&&!isFsmBodyKind(s.kind))guard_.step(objects_[i],banks_[8],random_,dt,hero,terrain);
        else if(s.kind==SceneEnemyKind::Spitter)spitters_[s.actor].step(objects_[i],banks_[9],random_,dt,hero,terrain);
        else if(s.kind==SceneEnemyKind::FungusFlyer)flyers_[s.actor].step(objects_[i],banks_[10],random_,dt,hero,terrain);
        else if(s.kind==SceneEnemyKind::FungoonBaby)fungoonBabies_[s.actor].step(objects_[i],banks_[12],random_,dt,hero,terrain);
        else if(isFsmBodyKind(s.kind))fsmBodies_[s.actor].step(objects_[i],dt,hero,terrain);
        else if(isJellyfish(s.kind))jellyfish_[s.actor].step(objects_[i],banks_[11],random_,dt,hero,terrain);
        else if(s.kind==SceneEnemyKind::Crawler){auto& a=crawlers_[s.actor];a.fixedUpdate(dt,terrain);a.afterPhysics(terrain);a.contactHero(hero);}
        else if(s.kind<=SceneEnemyKind::Hatchling){auto& a=a_[s.actor];a.fixedUpdate(dt,hero,terrain);a.contactHero(hero);}
        else if(usesEnemyB(s.kind)){auto& a=b_[s.actor];a.fixedUpdate(dt,hero.position,terrain);a.contactHero(hero);}
    }
    if(!frozen)c_.fixedUpdate(dt,hero,terrain);
    if(!frozen&&boss_&&boss_->active()){
        const auto bossWorld=world(terrain,*boss_);boss_->fixedUpdate(dt,hero,&bossWorld);
    }
    if(!frozen&&watchers.active())watchers.fixedUpdate(dt,hero,world(terrain,*boss_));
    if(!frozen&&mantis.active())mantis.fixedUpdate(dt,hero);

    combat_.fixedUpdate(hero);
    hero.resolveEnemyContacts();
}
bool SceneEnemies::bindPoolEffect(const char* root,std::uint32_t owner,const char* stem,const char* clip){
    if(!std::strcmp(stem,"moss-knight-fat")||!std::strcmp(stem,"parasite-balloon"))return false;
    unsigned slot=0;
    slot=fsmBodyBankSlot(stem);
    if(!slot)slot=fsmEffectBankSlot(stem);
    if(!slot)return false;
    if(!used_[slot]){
        char path[256];std::snprintf(path,sizeof(path),"%s/%s-anim.bin",root,stem);
        if(!banks_[slot-1].load(path))return false;
        used_[slot]=true;
    }
    PoolEffect e;e.owner=owner;e.bank=slot;e.clip=banks_[slot-1].find(clip);
    if(!e.clip)return false;
    poolEffects_.push_back(e);
    return true;
}
void SceneEnemies::unbindPoolEffect(std::uint32_t owner){
    unsigned bank=0;
    for(const auto& e:poolEffects_)if(e.owner==owner){bank=e.bank;break;}
    poolEffects_.erase(std::remove_if(poolEffects_.begin(),poolEffects_.end(),[owner](const PoolEffect& e){return e.owner==owner;}),poolEffects_.end());
    if(!bank)return;
    for(const auto& e:poolEffects_)if(e.bank==bank)return;
    banks_[bank-1]=AnimationBank{};used_[bank]=false;
}
const AnimationBank* SceneEnemies::poolEffectBank(std::uint32_t owner)const{
    for(const auto& effect:poolEffects_)if(effect.owner==owner&&effect.bank)return &banks_[effect.bank-1];
    return nullptr;
}
bool SceneEnemies::poolEffect(std::uint32_t owner,bool active,bool visible,unsigned serial,Vec2 position,float scaleX,float scaleY,
                              float rotation,Rect box,int damage,float alpha,const char* clip,float tint,bool over,
                              unsigned plays,std::uint32_t frame){
    for(auto& e:poolEffects_)if(e.owner==owner){
        const bool spawned=active&&(!e.live||e.serial!=serial);
        if(active&&(spawned||e.plays!=plays)){
            const Clip* next=clip&&e.bank?banks_[e.bank-1].find(clip):nullptr;
            if(spawned||next)e.animation.play(next?next:e.clip,frame,true);
            e.serial=serial;e.plays=plays;}
        e.live=active;e.show=active&&visible&&e.animation.clip;
        e.position=position;e.scaleX=scaleX;e.scaleY=scaleY;e.rotation=rotation;e.alpha=alpha;e.tint=tint;e.box=box;e.damage=active?damage:0;e.over=over;
        return active&&e.animation.complete;
    }
    return false;
}
void SceneEnemies::update(float dt,Hero& hero,const World& terrain,bool frozen,Vec2 camera){
    const auto requestKillFreeze=[&](std::uint32_t owner){
        if(!freeze_&&(!room_||!room_->suppressKillFreeze(owner)))freeze_=true;
    };
    if(!frozen)audioSeconds_+=dt;
    // Pooled effects: the clip advances each frame; DamageHero (damageDealt > 0, collider on) hurts the hero on overlap.
    if(!frozen)for(auto& e:poolEffects_)if(e.live){
        e.animation.advance(dt);
        if(e.damage>0&&overlaps(e.box,bodyBounds(hero.position)))hero.takeDamage(e.damage,e.position.x<hero.position.x?1:-1);
    }
    if(!frozen)battle.step(dt,hero.position,[&](unsigned owner)->int{
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==owner){
            const auto& slot=slots_[i];
            return std::max(0,usesEncounterActor(slot.kind)?
                c_.objects[slot.actor].health.hp:objects_[i].health.hp);
        }
        if(life_&&life_->dead(scene_,owner))return 0;
        for(const auto& spawn:spawns_)if(spawn.owner==owner&&spawn.saveActive&&battle.staged(owner)&&
            sceneEnemyKind(spawn.prefab)!=SceneEnemyKind::Unsupported)return 1;
        return -1;
    },[&](const SceneBattleData::Spawn& spawn){
        if(life_&&life_->dead(scene_,spawn.owner))return true;
        for(unsigned i=0;i<count_;++i)if(slots_[i].active&&slots_[i].owner==spawn.owner)return true;
        for(unsigned i=0;i<spawns_.size();++i)if(spawns_[i].owner==spawn.owner){
            if(spawn.reposition)spawns_[i].position=spawn.position;
            if(isFsmBodyKind(placementKind(spawns_[i],scene_))&&!ensureFsmBank(placementKind(spawns_[i],scene_)))return false;
            if(!activateSpawn(i,terrain))return false;
            return bindCombat();
        }
        return false;
    });
    combat_.update(hero,dt);
    if(battle.bankReleaseNeeded())releaseUnusedFsmBanks();
    if(mantis.active()){
        if(!frozen)mantis.update(dt);
        mantisDefeated_=mantis.victoryEarned();
    }

    if(watchers.active()){
        if(!frozen)watchers.update(dt);
        watcherProgress_=watchers.progress();
    }
    for(unsigned i=0;i<count_;++i){const auto& s=slots_[i];
        if(!s.active)continue;
        if(s.kind==SceneEnemyKind::Mawlek&&objects_[i].health.dead)flags_|=TutorialSave::mawlekFlag;
        if(s.kind==SceneEnemyKind::ElderBaldur){
            auto& elder=elders_[s.actor];
            if(!frozen)elder.update(dt);
            if(elder.takeDeath()){
                killed(s,elder.position,elder.scaleX);
                // The Battle Scene Destroy FSM records the walled Blocker; open-field ones (Fungus1_28) have none.
                if(sceneBools_&&elderPlacements(scene_).at[s.actor].terrainOwner)sceneBools_->set(SceneBoolSave::key(scene_,"Battle Scene"));
                requestKillFreeze(s.owner);
            }
        }else if(s.kind==SceneEnemyKind::ZombieGuard&&!isFsmBodyKind(s.kind)){
            if(objects_[i].health.dead&&guard_.phase!=ZombieGuard::Phase::Dead){
                guard_.phase=ZombieGuard::Phase::Dead;objects_[i].colliderEnabled=false;
                killed(s,guard_.position,guard_.scaleX);requestKillFreeze(s.owner);
            }
        }else if(s.kind==SceneEnemyKind::Spitter){
            auto& actor=spitters_[s.actor];
            if(objects_[i].health.dead&&actor.phase!=Spitter::Phase::Dead){
                actor.phase=Spitter::Phase::Dead;objects_[i].colliderEnabled=false;
                actor.animation.play(banks_[9].require("Death Air"),0,true);
                killed(s,actor.position,actor.scaleX);requestKillFreeze(s.owner);
            }
        }else if(s.kind==SceneEnemyKind::FungusFlyer){
            auto& actor=flyers_[s.actor];
            if(objects_[i].health.dead&&actor.phase!=FungusFlyer::Phase::Dead){
                actor.phase=FungusFlyer::Phase::Dead;objects_[i].colliderEnabled=false;
                actor.animation.play(banks_[10].require("Death"),0,true);actor.effect={};
                killed(s,actor.position,actor.scaleX);requestKillFreeze(s.owner);
            }
        }else if(isFsmBodyKind(s.kind)){
            auto& actor=fsmBodies_[s.actor];
            if(objects_[i].health.dead&&!actor.dead){
                actor.dead=actor.gone=true;objects_[i].colliderEnabled=false;
                killed(s,actor.position,actor.scale.x);requestKillFreeze(s.owner);
            }
        }else if(s.kind==SceneEnemyKind::FungoonBaby){
            auto& actor=fungoonBabies_[s.actor];
            if(objects_[i].health.dead&&actor.phase!=FungoonBaby::Phase::Dead){
                actor.phase=FungoonBaby::Phase::Dead;objects_[i].colliderEnabled=false;
                actor.animation.play(banks_[12].require("Death"),0,true);
                killed(s,actor.position,actor.scaleX);requestKillFreeze(s.owner);
            }
        }else if(isJellyfish(s.kind)&&!isFsmBodyKind(s.kind)){
            auto& actor=jellyfish_[s.actor];
            if(objects_[i].health.dead){
                switch(actor.phase){
                case Jellyfish::Phase::Sleep: case Jellyfish::Phase::Idle: case Jellyfish::Phase::Jump:
                    killed(s,actor.position,actor.scaleX);actor.die(objects_[i],banks_[11],random_);requestKillFreeze(s.owner);break;
                case Jellyfish::Phase::Startle: case Jellyfish::Phase::Chase:
                    actor.phase=Jellyfish::Phase::Dead;actor.animation={};objects_[i].colliderEnabled=false;
                    if(room_)room_->playEnemyDeath(s.owner,actor.position.x,actor.position.y);
                    requestKillFreeze(s.owner);break;
                default: break;
                }
            }
        }else if(s.kind==SceneEnemyKind::Crawler){auto& a=crawlers_[s.actor];if(!frozen)a.update(dt,dt,terrain);
            if(a.killFreezeRequested){killed(s,a.position,a.scaleX);requestKillFreeze(s.owner);a.killFreezeRequested=false;}}
        else if(s.kind<=SceneEnemyKind::Hatchling){auto& a=a_[s.actor];if(!frozen)a.update(dt,hero,terrain);
            if(a.killFreezeRequested){killed(s,a.geoPosition,a.scaleX,-a.geoRotation);requestKillFreeze(s.owner);}
            a.geoReleased=0;a.killFreezeRequested=false;}
        else if(usesEnemyB(s.kind)){auto& a=b_[s.actor];a.takeSmallGeo();
            if(!frozen)a.updateWalker(dt,camera,audioDepths_[i].value(audioSeconds_),random_,terrain);
            if(a.killFreezeRequested){killed(s,a.geoPosition,a.scaleX);requestKillFreeze(s.owner);}
            a.killFreezeRequested=false;}
    }
    c_.update(frozen?0:dt,hero,terrain);for(unsigned i=0;i<c_.dropCount;++i){const auto& d=c_.drops[i];
        if(d.kind==EnemyCKind::BroodingMawlek){geo_+=d.count;continue;}
        const auto kind=d.kind==EnemyCKind::HuskBully?SceneEnemyKind::Bully:
            d.kind==EnemyCKind::Baldur?SceneEnemyKind::Baldur:
            d.kind==EnemyCKind::AspidMother?SceneEnemyKind::Mother:
            d.kind==EnemyCKind::MushroomBrawler?SceneEnemyKind::Brawler:
            d.kind==EnemyCKind::HeavySentry?SceneEnemyKind::HeavySentry:
            d.kind==EnemyCKind::FlyingSentry?SceneEnemyKind::FlyingSentry:SceneEnemyKind::Unsupported;
        bool found=false;
        for(unsigned j=0;j<count_;++j)if(slots_[j].active&&slots_[j].kind==kind&&slots_[j].actor==d.actor){
            killed(slots_[j],d.position,c_.actors[d.actor].scaleX);found=true;break;}
        if(!found&&d.kind==EnemyCKind::Hatchling)rewards_.push(EnemyRewardKind::Hatchling,d.position);
    }c_.dropCount=0;
    if(boss_&&boss_->active()){
        if(!frozen)boss_->update(dt);
        flags_|=boss_->savedFlags();
        Vec2 origin;
        if(boss_->takeGruzGeo(origin))rewards_.push({0,0,2},origin);
    }
    if(!frozen)updateGateFsms(dt);
    if(mawlek_<c_.capacity){
        const auto& a=c_.actors[mawlek_];
        // Mawlek Control Wake sends START to the Battle Scene (Alert Range New entered).
        if(a.alive()&&c_.mawlek.body!=0)mawlekStarted_=true;
        if(!a.alive())flags_|=TutorialSave::mawlekFlag;
    }
}
void SceneEnemies::activateMovementAudio(unsigned i){
    const auto& s=slots_[i];
    const bool husk=s.kind>=SceneEnemyKind::Wandering&&s.kind<=SceneEnemyKind::Leaping;
    const bool flying=s.kind==SceneEnemyKind::Vengefly||s.kind==SceneEnemyKind::Hatchling;
    if(s.kind!=SceneEnemyKind::Crawler&&s.kind!=SceneEnemyKind::Tiktik&&s.kind!=SceneEnemyKind::Gruzzer&&!husk&&!flying){audioSerials_[i]=0;return;}
    // All 32 route placements resolved through their complete Transform ancestry.
    // Crossroads_04's seven Fly roots start at world Z=.01; all others at zero.
    float initial=s.kind==SceneEnemyKind::Gruzzer&&!std::strcmp(scene_,"Crossroads_04")?.01f:0;
    // Complete Transform ancestry of the eleven route Crawler placements.
    if(s.kind==SceneEnemyKind::Crawler){
        if(!std::strcmp(scene_,"Crossroads_03")||!std::strcmp(scene_,"Crossroads_07"))
            initial=.008999999612569809f;
        else if(!std::strcmp(scene_,"Tutorial_01"))
            initial=s.owner==200||s.owner==1490?.009999999776482582f:.008999999612569809f;
    }
    // All 23 placed Vengeflies and the native Hatcher Baby prefab start at Z=0.
    // Full ancestry of all 39 husk placements; preserve serialized float offsets.
    if(s.kind==SceneEnemyKind::Wandering){
        if(!std::strcmp(scene_,"Ruins1_28")||!std::strcmp(scene_,"Deepnest_03")||
           !std::strcmp(scene_,"Deepnest_34")||!std::strcmp(scene_,"Crossroads_21")||
           !std::strcmp(scene_,"Crossroads_ShamanTemple")||
           (!std::strcmp(scene_,"Crossroads_01")&&s.owner==975))initial=.0010000000474974513f;
        else if((!std::strcmp(scene_,"Crossroads_01")&&s.owner==1029)||
                (!std::strcmp(scene_,"Crossroads_04")&&s.owner==970))initial=.0009999275207519531f;
        else if(!std::strcmp(scene_,"Crossroads_05")&&s.owner==792)initial=.00099945068359375f;
    }
    if(!++nextAudioSerial_)++nextAudioSerial_;
    audioSerials_[i]=nextAudioSerial_;
    audioDepths_[i].activate(initial,.006f,audioSeconds_,s.owner^nextAudioSerial_);
}
SceneEnemyMovementAudio SceneEnemies::movementAudio(unsigned i)const{
    // Encounter actors include births without a SceneSpawn/Slot. Enumerate the
    // native actor pool directly so reused slots retain independent lifetimes.
    if(i>=capacity){
        if(i>=movementCapacity)return {};
        const auto& a=c_.actors[i-capacity];
        if(!a.alive()||(a.kind!=EnemyCKind::Hatchling&&a.kind!=EnemyCKind::AspidMother))return {};
        const bool mother=a.kind==EnemyCKind::AspidMother;
        return {a.audioSerial,mother?EnemyClip::Hatcher:EnemyClip::Hatchling,a.position,
            a.audioDepth.value(a.audioSeconds),mother&&a.motherAlerted?1.2000000476837158f:1.f};
    }
    if(i>=count_||!slots_[i].active||!audioSerials_[i])return {};
    const auto& s=slots_[i];
    if(s.kind==SceneEnemyKind::Crawler){
        const auto& actor=crawlers_[s.actor];
        if(!actor.alive())return {};
        const auto profile=!std::strcmp(scene_,"Crossroads_01")&&s.owner==967?
            EnemyLoopProfile::CrawlerCrossroads01:EnemyLoopProfile::Default;
        return {audioSerials_[i],EnemyClip::Crawler,actor.position,
            audioDepths_[i].value(audioSeconds_),1,0,profile};
    }
    if(s.kind>=SceneEnemyKind::Wandering&&s.kind<=SceneEnemyKind::Leaping){
        if(isFsmBodyKind(s.kind)){
            const auto& actor=fsmBodies_[s.actor];
            if(actor.gone||objects_[i].health.dead||!actor.walking)return {};
            return {audioSerials_[i],EnemyClip::HuskFootstep,actor.position,audioDepths_[i].value(audioSeconds_)};
        }
        const auto& actor=b_[s.actor];
        // Walker.BeginWalking plays; BeginStopped stops. BeginTurning keeps phase.
        // The attack FSM stops Walker before Anticipate and starts it in Reset.
        if(!actor.alive()||(actor.state!=EnemyBState::Patrol&&actor.state!=EnemyBState::Turn))return {};
        float pitch=.9973541498184204f;
        if(actor.anticipationSerial){
            // AudioPlayRandom overwrites SetAudioPitch and retains that source pitch.
            // Unity's global RNG sequence is not reproduced; use audio-only entropy.
            const auto random=(s.owner^audioSerials_[i]^actor.anticipationSerial)*2654435761u;
            pitch=s.kind==SceneEnemyKind::Leaping?1.f:
                .8500000238418579f+float(random&0xffffffu)/16777215.f*(1.149999976158142f-.8500000238418579f);
        }
        return {audioSerials_[i],EnemyClip::HuskFootstep,actor.position,audioDepths_[i].value(audioSeconds_),pitch,
            actor.walkingPlaySerial()};
    }
    const auto& actor=a_[s.actor];
    if(!actor.alive())return {};
    if(s.kind==SceneEnemyKind::Vengefly)
        return {audioSerials_[i],EnemyClip::Buzzer,actor.position,audioDepths_[i].value(audioSeconds_),
            actor.audioState(0,{}).chasePitch?1.25f:1.f};
    if(s.kind==SceneEnemyKind::Hatchling)
        return {audioSerials_[i],EnemyClip::Hatchling,actor.position,audioDepths_[i].value(audioSeconds_)};
    return {audioSerials_[i],s.kind==SceneEnemyKind::Tiktik?EnemyClip::Tiktik:EnemyClip::Gruzzer,
        actor.position,audioDepths_[i].value(audioSeconds_)};
}
void SceneEnemies::killed(const Slot& s,Vec2 position,float scaleX,float rotation){
    if(room_)room_->playEnemyDeath(s.owner,position.x,position.y);
    // A persistent payout requires a recorded death, including at the ledger limit.
    if(life_&&!life_->killed(scene_,s.owner,s.reward))return;
    rewards_.push(s.reward,position,scaleX,s.scaleY,rotation);
}
FsmBodyDiagnostic SceneEnemies::fsmBodyDiagnostic(std::uint32_t owner)const{
    FsmBodyDiagnostic result;
    for(unsigned i=0;i<count_;++i){
        const auto& slot=slots_[i];
        if(!slot.active||slot.owner!=owner||!isFsmBodyKind(slot.kind))continue;
        const auto& body=fsmBodies_[slot.actor];
        result.found=true;result.visible=body.show;result.gone=body.gone;result.position=body.position;
        if(body.animation.clip){
            result.clip=body.animation.clip->name;result.frame=body.animation.frame;
            if(body.bank){if(const auto* sprite=body.animation.current(*body.bank))result.page=int(sprite->page);}
        }
        return result;
    }
    return result;
}
void SceneEnemies::capture(SceneEnemyRenderState& out,PresentationTime time)const{
    out.count=0;
    out.mantisTitleAlpha=mantis.titleAlpha();
    out.mantisGateOffset=mantis.gateOffset();
    out.mantisHeroAnimation=mantis.heroAnimation();
    out.locked=locked();out.watcherBattle=watchers.active()||mantis.active()||brokenVessel.active();out.arena=mantis.locked()?MantisLords::arena():watchers.locked()?watchers.arena():mawlekArena_;
    out.c.capture(c_,time);
    for(unsigned index=0;index<c_.capacity;++index)out.cOwners[index]=c_.actors[index].cageOwner;
    for(const auto& e:poolEffects_)if(e.show&&out.count<out.actors.size()){
        SceneEnemyDraw d;d.bank=e.bank;d.owner=e.owner;d.animation=e.animation;d.position=e.position;
        d.scaleX=e.scaleX;d.scaleY=e.scaleY;d.rotation=e.rotation;d.alpha=e.alpha;d.tint=e.tint;d.over=e.over;out.actors[out.count++]=d;}
    for(unsigned i=0;i<count_;++i){const auto& s=slots_[i];if(!s.active)continue;SceneEnemyDraw d;d.bank=s.bank;d.scaleY=s.scaleY;d.owner=s.owner;
        if(s.kind==SceneEnemyKind::ElderBaldur){const auto& elder=elders_[s.actor];if(!elder.alive())continue;
            d.animation=elder.animation;d.position=elder.position;d.scaleX=elder.artScale();d.depth=.01f;}
        else if(s.kind==SceneEnemyKind::ZombieGuard&&!isFsmBodyKind(s.kind)){
            if(guard_.phase==ZombieGuard::Phase::Dead)continue;
            d.animation=guard_.animation;d.position=guard_.presentation.sample(guard_.position,time);d.scaleX=guard_.scaleX;
        }
        else if(s.kind==SceneEnemyKind::Spitter){
            const auto& actor=spitters_[s.actor];
            for(const auto& shot:actor.shots)if(shot.animation.clip&&!shot.animation.complete&&out.count+1<out.actors.size()){
                SceneEnemyDraw effect;effect.bank=s.bank;effect.animation=shot.animation;
                effect.position=shot.presentation.sample(shot.position,time);
                effect.rotation=std::atan2(shot.velocity.y,shot.velocity.x);
                out.actors[out.count++]=effect;
            }
            if(actor.phase==Spitter::Phase::Dead&&actor.animation.complete)continue;
            d.animation=actor.animation;d.position=actor.presentation.sample(actor.position,time);d.scaleX=actor.scaleX;
        }
        else if(s.kind==SceneEnemyKind::FungusFlyer){
            const auto& actor=flyers_[s.actor];
            for(const auto& puff:actor.gas)if(puff.active&&puff.age<.45f&&out.count+1<out.actors.size()){
                SceneEnemyDraw smoke;smoke.bank=s.bank;
                smoke.animation.play(banks_[10].require("Gas"));
                smoke.position=puff.presentation.sample(puff.position,time);
                smoke.scaleX=smoke.scaleY=.65f+1.85f*puff.age;
                out.actors[out.count++]=smoke;
            }
            if(actor.phase==FungusFlyer::Phase::Dead&&actor.animation.complete)continue;
            d.animation=actor.animation;d.position=actor.presentation.sample(actor.position,time);d.scaleX=actor.scaleX;
            if(actor.effect.clip&&!actor.effect.complete&&out.count+1<out.actors.size()){
                SceneEnemyDraw effect;effect.bank=s.bank;effect.animation=actor.effect;effect.scaleX=actor.scaleX;
                effect.position={d.position.x-.823061f*actor.scaleX,d.position.y-3.81357f};
                out.actors[out.count++]=effect;
            }
        }
        else if(isJellyfish(s.kind)&&!isFsmBodyKind(s.kind)){
            const auto& actor=jellyfish_[s.actor];
            if(!actor.animation.clip)continue;
            d.animation=actor.animation;d.position=actor.presentation.sample(actor.position,time);d.scaleX=actor.scaleX;
        }
        else if(s.kind==SceneEnemyKind::FungoonBaby){
            const auto& actor=fungoonBabies_[s.actor];
            if(!actor.animation.clip)continue;
            d.animation=actor.animation;d.position=actor.presentation.sample(actor.position,time);d.scaleX=actor.scaleX;
        }
        else if(isFsmBodyKind(s.kind)){
            const auto& actor=fsmBodies_[s.actor];
            if(actor.gone)continue;
            d.animation=actor.animation;d.position=actor.presentation.sample(actor.position,time);
            d.scaleX=actor.scale.x;d.scaleY=actor.scale.y;d.rotation=actor.angle*.017453293f;
            d.flash=actor.flashCurrent;d.flashRgb=actor.flashRgb;
            // Child parts (False Knight Head): drawn at the child's table position, in front of or behind the body by
            // their local z (Unity draws the nearer tk2d mesh last).
            // Parts behind the body (local z > 0) go first; the nearer ones follow the body (below).
            out.appendBody(d,actor.show,actor.parts);
            continue;
        }
        else if(s.kind==SceneEnemyKind::Crawler){const auto& a=crawlers_[s.actor];if(!a.visible())continue;
            if(a.alive()){d.flash=a.flash.flashCurrent;d.flashRgb=a.flash.flashRgb;}
            d.animation=a.animation;d.position=a.renderPosition(time);d.scaleX=a.alive()?a.artScale():a.corpseScaleX;}
        else if(s.kind<=SceneEnemyKind::Hatchling){const auto& a=a_[s.actor];if(!a.visible())continue;
            d.animation=a.animation();d.position=a.renderPosition(time);d.scaleX=a.artScale();d.rotation=a.rotation;}
        else if(usesEnemyB(s.kind)){const auto& a=b_[s.actor];if(!a.visible())continue;
            d.animation=a.animation;d.position=a.renderPosition(time);d.scaleX=a.artScale();
            if(s.kind==SceneEnemyKind::Goam)d.rotation=s.goamRotation;}
        else{
            if(out.c.actors[s.actor].visible&&c_.actors[s.actor].audioSerial==s.cSerial)
                out.cOwners[s.actor]=s.owner;
            continue;
        }
        if(out.count<out.actors.size())out.actors[out.count++]=d;
    }
    if(!isFsmBodyKind(SceneEnemyKind::ZombieGuard)&&guard_.phase!=ZombieGuard::Phase::Dead&&guard_.swipe.clip&&!guard_.swipe.complete&&out.count<out.actors.size()){
        SceneEnemyDraw effect;
        effect.bank=9;effect.animation=guard_.swipe;effect.scaleX=guard_.scaleX;
        effect.position=guard_.presentation.sample(guard_.position,time);
        out.actors[out.count++]=effect;
    }
    if(!isFsmBodyKind(SceneEnemyKind::ZombieGuard)&&guard_.phase!=ZombieGuard::Phase::Dead)for(unsigned index=0;index<guard_.spurts.size();++index){
        for(const auto& spurt:guard_.spurts[index]){
            if(!spurt.animation.clip||out.count==out.actors.size())continue;
            SceneEnemyDraw effect;
            effect.bank=9;effect.animation=spurt.animation;effect.position=spurt.position;
            effect.scaleX=index==0?-1.f:1.f;
            out.actors[out.count++]=effect;
        }
    }
    for(unsigned ei=0;ei<elderCount_;++ei){const auto& elder=elders_[ei];
        for(const auto& b:elder.bullets)if(b.active){
            SceneEnemyDraw d;d.bank=8;d.position=b.presentation.sample(b.position,time);d.animation=b.animation;
            d.scaleX=b.sx;d.scaleY=b.sy;d.rotation=b.rotation;out.actors[out.count++]=d;
        }
        const auto& r=elder.roller;
        if(r.phase!=ElderBaldur::RollerPhase::Gone){
            SceneEnemyDraw d;d.bank=8;d.position=r.presentation.sample(r.position,time);d.animation=r.animation;
            d.scaleX=r.artScale();out.actors[out.count++]=d;
        }
    }
    if(watchers.active())for(const auto& k:watchers.knights)if(k.alive()){
        SceneEnemyDraw d;d.bank=7;d.position=k.renderPosition(time);d.scaleX=k.artScale();d.animation=k.animation;
        out.actors[out.count++]=d;
    }
    if(mantis.active()){
        // level180 Floor GO10/23 extend independently after Hero Check clears.
        for(unsigned side=0;side<2;++side){
            if(const auto* floorClip=mantis.floorClip(side)){
                SceneEnemyDraw d;d.bank=7;
                d.position={side?40.9687214f:18.9812794f,4.9160786f};
                d.scaleX=side?.99211586f:-.99211586f;
                // level180 floor depth -0.06 puts it over the spike TileMap.
                d.foreground=true;
                d.animation.play(banks_[6].require(floorClip));
                d.animation.advance(mantis.floorAnimationAge(side));
                if(d.animation.clip)out.actors[out.count++]=d;
            }
        }
        if(!mantis.completed()){
            // level179 GO975 / Transform3841, including the parent transform.
            SceneEnemyDraw d;d.bank=7;d.position={9.674f,11.001f};
            d.scaleX=1.3929787f;d.scaleY=1.3929788f;
            d.animation.play(banks_[6].require("Gate/Closed"));
            if(d.animation.clip)out.actors[out.count++]=d;
        }
        for(const auto& k:mantis.lords){
            if(!k.visible())continue;
            SceneEnemyDraw d;d.bank=7;d.position=k.presentation.sample(k.position,time);d.scaleX=k.artScale();d.animation=k.animation;
            d.depth=k.renderDepth();
            out.actors[out.count++]=d;
        }
        for(const auto& p:mantis.lances)if(p.active){
            SceneEnemyDraw d;d.bank=7;d.position=p.presentation.sample(p.position,time);d.animation=p.animation;
            d.scaleX=d.scaleY=1.5f; // level180 Shot Mantis Lord Transform139.
            out.actors[out.count++]=d;
        }
    }
}
const SceneSpawn* SceneEnemies::bossSpawn()const{
    for(const auto& e:spawns_)if(enabled(e)&&sceneEnemyKind(e.prefab)>=SceneEnemyKind::GruzMother&&!isFsmBodyKind(sceneEnemyKind(e.prefab)))return &e;
    return nullptr;
}
Rect SceneEnemies::arenaFor(const SceneSpawn& e,const World& terrain)const{
    if(bossRoom_.authored)return bossRoom_.arena;
    float floor=0;const Vec2 origin{e.position.x,e.position.y+.5f};
    if(!rayTerrain(origin,{0,-1},100,terrain,floor))floor=2.5f;
    const float bottom=origin.y-floor;
    float left=18,right=18;rayTerrain({e.position.x,bottom+2},{-1,0},18,terrain,left);
    rayTerrain({e.position.x,bottom+2},{1,0},18,terrain,right);
    return {e.position.x-std::max(6.f,left),bottom,e.position.x+std::max(6.f,right),bottom+13};
}
World SceneEnemies::world(const World& terrain,const CrossroadsBoss& boss){
    // Terrain shapes that follow a room FSM body moved: refresh the copied vertices the lock shapes index.
    if(lockVertexCount_&&terrain.vertexRevision!=lockVertexRevision_&&lockVertices_.size()>=lockVertexCount_){
        std::copy(terrain.vertices,terrain.vertices+lockVertexCount_,lockVertices_.begin());lockVertexRevision_=terrain.vertexRevision;
    }
    World result=terrain;
    if(brokenRoom_){
        using namespace broken_vessel_data;
        solids_.clear();if(terrain.count)solids_.insert(solids_.end(),terrain.solids,terrain.solids+terrain.count);
        solids_.push_back({BrokenVesselEncounter::gate()});
        result.solids=solids_.data();result.count=terrain.count+(brokenVesselLocked()?1:0);
        if(terrain.shapeCount){
            std::copy(terrain.shapes,terrain.shapes+terrain.shapeCount,lockShapes_.begin());
            for(unsigned i=0;i<terrain.shapeCount;++i){
                auto& shape=lockShapes_[i];
                if(contains(gateColliders,shape.id))shape.enabled=false;
                if(contains(doorColliders,shape.id)&&brokenVesselExitOpen())shape.enabled=false;
            }
            auto& shape=lockShapes_[terrain.shapeCount];shape.bounds=BrokenVesselEncounter::gate();shape.enabled=brokenVesselLocked();
            const auto r=shape.bounds;auto* v=lockVertices_.data()+shape.first;
            v[0]={r.left,r.bottom};v[1]={r.right,r.bottom};v[2]={r.right,r.top};v[3]={r.left,r.top};
            result.shapes=lockShapes_.data();result.shapeCount=terrain.shapeCount+1;result.vertices=lockVertices_.data();
        }
        return result;
    }
    const bool lock=boss.locked()&&boss.phase!=BossPhase::Dormant;
    const auto block=boss.terrainBlock();
    if(!bossRoom_.authored&&!lock&&!locked()&&!block.enabled){
        if((!battle.empty()||elderPlacement_)&&terrain.shapeCount){
            std::copy(terrain.shapes,terrain.shapes+terrain.shapeCount,lockShapes_.begin());
            for(unsigned i=0;i<terrain.shapeCount;++i){bool fsm=false;if(gateFsmCollider(lockShapes_[i].id,fsm))lockShapes_[i].enabled=fsm;else if(battle.owns(lockShapes_[i].id)&&!roomFsmCollider(lockShapes_[i].id))lockShapes_[i].enabled=battle.closed();}
            for(unsigned ei=0;ei<elderCount_;++ei)if(const auto collider=elderPlacements(scene_).at[ei].collider;collider&&elderDefeated(ei))
                for(unsigned i=0;i<terrain.shapeCount;++i)if(lockShapes_[i].id==collider)lockShapes_[i].enabled=false;
            result.shapes=lockShapes_.data();
        }
        return result;
    }
    const auto r=mantis.locked()?MantisLords::arena():lock?boss.arena():mawlekArena_;
    solids_.clear();if(terrain.count)solids_.insert(solids_.end(),terrain.solids,terrain.solids+terrain.count);
    solids_.push_back({{r.left-2,r.bottom-30,r.left,r.top+10}});
    solids_.push_back({{r.right,r.bottom-30,r.right+2,r.top+10}});
    if(watchers.locked())for(unsigned i=0;i<2;++i)solids_[terrain.count+i].bounds=WatcherEncounter::gate(i);
    else if(bossRoom_.authored)for(unsigned i=0;i<bossRoom_.gates.size();++i)solids_[terrain.count+i].bounds=bossRoom_.gates[i].bounds;
    result.count=solids_.size();
    if(bossRoom_.authored&&!watchers.locked())result.count=terrain.count+(lock?bossRoom_.gates.size():0);
    if(block.enabled){
        // Keep active solids contiguous even in authored rooms with fewer gates.
        if(result.count<solids_.size())solids_[result.count]={block.bounds};
        else solids_.push_back({block.bounds});
        ++result.count;
    }
    result.solids=solids_.data();
    // Contour worlds do not consume legacy AABB solids. Extend their geometry
    // too, retaining the original terrain and the contact solver settings.
    if(terrain.shapeCount){
        // Keep runtime terrain activation, then apply only source encounter objects.
        std::copy(terrain.shapes,terrain.shapes+terrain.shapeCount,lockShapes_.begin());
        for(unsigned i=0;i<terrain.shapeCount;++i){bool fsm=false;if(gateFsmCollider(lockShapes_[i].id,fsm))lockShapes_[i].enabled=fsm;else if(battle.owns(lockShapes_[i].id)&&!roomFsmCollider(lockShapes_[i].id))lockShapes_[i].enabled=battle.closed();}
        if(bossRoom_.authored)for(unsigned i=0;i<terrain.shapeCount;++i){
            auto& s=lockShapes_[i];
            // The native boss replaces the authored gates and floor with its own shapes. A collider a room FSM drives
            // (BG Control SetCollider, FK Floor Break) stays the FSM's: the False Knight on its FSMs left both gates
            // open, and the hero walked out of the arena past the stunned boss (PPSSPP 2026-12-11).
            const bool fsmOwned=roomFsmCollider(s.id);
            {bool fsm=false;if(!fsmOwned&&!gateFsmCollider(s.id,fsm))for(const auto& g:bossRoom_.gates)if(s.id==g.collider)s.enabled=false;}
            if(!fsmOwned&&boss.floorCollapsed()&&std::find(bossRoom_.floorColliders.begin(),bossRoom_.floorColliders.end(),s.id)!=bossRoom_.floorColliders.end())s.enabled=false;
        }
        for(unsigned i=0;i<3;++i){
            auto& s=lockShapes_[terrain.shapeCount+i];
            if(i==2){
                const auto id=s.id,first=s.first;s=block;s.id=id;s.first=first;
            }else{
                s.bounds=solids_[terrain.count+i].bounds;s.enabled=true;
                if(bossRoom_.authored&&!watchers.locked()){
                    s.enabled=lock&&i<bossRoom_.gates.size();
                    if(i<bossRoom_.gates.size())s.bounds=bossRoom_.gates[i].bounds;
                }
            }
            auto* v=lockVertices_.data()+s.first;const auto b=s.bounds;
            v[0]={b.left,b.bottom};v[1]={b.right,b.bottom};v[2]={b.right,b.top};v[3]={b.left,b.top};
        }
        result.shapes=lockShapes_.data();result.shapeCount=terrain.shapeCount+2+unsigned(block.enabled);result.vertices=lockVertices_.data();
    }
    return result;
}
void SceneEnemies::updateGateFsms(float dt){
    if(gateFsms_.empty())return;
    // Battle Scene / Battle Control: BG CLOSE when the boss fight starts, BG OPEN after End Wait (2 s) once won.
    bool gruzAlive=false,gruzDead=false;
    for(unsigned i=0;i<count_;++i)if(slots_[i].kind==SceneEnemyKind::GruzMother){gruzAlive=!objects_[i].health.dead;gruzDead=objects_[i].health.dead;break;}
    if(boss_&&boss_->active()){
        if(gateFsmStage_==0&&boss_->phase!=BossPhase::Dormant&&boss_->locked()){gateFsmStage_=1;gateFsms_.event("BG CLOSE");}
        if(gateFsmStage_==1&&boss_->phase==BossPhase::Defeated){gateFsmStage_=2;gateFsmOpenWait_=2;}
    }else if(gruzAlive&&gateFsmStage_==0){gateFsmStage_=1;gateFsms_.event("BG CLOSE");}
    if(gruzDead&&gateFsmStage_==1){gateFsmStage_=2;gateFsmOpenWait_=2;}
    if(gateFsmStage_==2&&dt>0){gateFsmOpenWait_-=dt;if(gateFsmOpenWait_<=0){gateFsmStage_=3;gateFsms_.event("BG OPEN");}}
    if(dt>0)gateFsms_.update(dt);
    gateFsmBits_=0;
    for(unsigned i=0;i<gateFsmOwners_.size()&&i<16;++i)if(const auto* g=gateFsms_.gate(gateFsmOwners_[i])){
        if(g->collider)gateFsmBits_|=1u<<(2*i);
        if(g->destroyed)gateFsmBits_|=2u<<(2*i);
    }
}
bool SceneEnemies::gateFsmCollider(unsigned collider,bool& enabled)const{
    for(unsigned i=0;i<gateFsmColliders_.size();++i)if(gateFsmColliders_[i]==collider){
        const auto* g=gateFsms_.gate(gateFsmOwners_[i]);enabled=g&&g->collider&&!g->destroyed;return true;
    }
    return false;
}
int SceneEnemies::elderIndex(std::uint32_t owner)const{
    const auto p=elderPlacements(scene_);
    for(unsigned i=0;i<p.count;++i)if(p.at[i].owner==owner)return int(i);
    return 0;
}
bool SceneEnemies::elderDefeated(unsigned index)const{
    if(index>=elderCount_)return false;
    const auto at=elderPlacements(scene_).at[index];
    const auto& elder=elders_[index];
    return (elder.bound()&&!elder.alive())||(life_&&life_->dead(scene_,at.owner))||
        (at.terrainOwner&&sceneBools_&&sceneBools_->get(SceneBoolSave::key(scene_,"Battle Scene")));
}
bool SceneEnemies::hides(unsigned owner,const CrossroadsBoss& boss)const{
    // Mantis additive opening floors and descending battle cages.
    if(mantis.active()&&MantisLords::sceneryOwner(owner)){
        const unsigned source=owner&0x00ffffffu;
        const bool openingFloor=source==7||source==8||source==19||source==20;
        return openingFloor?mantis.floorRetracted(source>=19?1:0):!mantis.sceneryVisible();
    }
    if(brokenRoom_){
        using namespace broken_vessel_data;
        return contains(bossOwners,owner)||(contains(gateOwners,owner)&&!brokenVessel.locked())||
               (contains(doorOwners,owner)&&brokenVesselExitOpen());
    }
    for(unsigned ei=0;ei<elderCount_;++ei){
        const auto at=elderPlacements(scene_).at[ei];
        if((owner==at.owner||(at.terrainOwner&&owner==at.terrainOwner))&&elderDefeated(ei))return true;
    }
    for(unsigned i=0;i<gateFsmOwners_.size();++i)if(gateFsmOwners_[i]==owner){
        // Gate art plays no tk2d clips yet: an open or destroyed gate is hidden, a shut one is shown.
        const auto* g=gateFsms_.gate(owner);return !g||g->destroyed||!g->collider;
    }
    if(!watchers.locked()&&battle.hides(owner))return true;
    if(!bossRoom_.authored)return false;
    if(boss.phase==BossPhase::Dormant||!boss.locked())for(const auto& g:bossRoom_.gates)
        if(std::find(g.owners.begin(),g.owners.end(),owner)!=g.owners.end())return true;
    if(std::find(bossRoom_.brokenFloorOwners.begin(),bossRoom_.brokenFloorOwners.end(),owner)!=
       bossRoom_.brokenFloorOwners.end())return !boss.floorCollapsed();
    return boss.floorCollapsed()&&std::find(bossRoom_.floorOwners.begin(),bossRoom_.floorOwners.end(),owner)!=bossRoom_.floorOwners.end();
}
}
