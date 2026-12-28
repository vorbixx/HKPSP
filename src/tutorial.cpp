#include "shade_marker_data.hpp"
#include "inactive_art_data.hpp"
#include "waterways_pump.hpp"
#include "animation_colliders_data.hpp"
#include "contact_damage.hpp"
#include "object_damage.hpp"
#include "event_registers.hpp"
#include "shade_gates.hpp"
#include "tutorial.hpp"
#include "broken_vessel_data.hpp"
#include "text_pack.hpp"
#include "world_stag_unlock.hpp"
#include "npc_shaman.hpp"
#include "graphics_profile.hpp"
#include "map_view.hpp"
#include "performance_sections.hpp"
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
namespace hk3ds
{
namespace {
constexpr unsigned cityCrestOwner=1466, waterwaysMachineOwner=238, waterwaysManholeOwner=147;
constexpr unsigned crossroadsSwitchOwners[]={611,809,1180};
constexpr unsigned crossroadsStagTollOwners[]={206,209,205,17};
// Mines Lever, Mines Exit Lift, Cage Closed / Open and the Jiji door: the native lift and door own them.
constexpr unsigned townMechanismOwners[]={316,703,712,687,818};
}
bool TutorialSession::checkNativeRoomOwners(const unsigned* first,const unsigned* end)
{
    bool exclusive=true;
    roomFsms.visitNativeOwnerConflicts(first,end,[&](unsigned target,unsigned writer,const char* fsm,const char* action){
        exclusive=false;
        std::fprintf(stderr,"Room load: dual_enemy_owners=%u scene=%s owner=%u writer=%u fsm=%s action=%s\n",
                     ++dualEnemyOwners,sceneName(),target,writer,fsm,action);
    });
    return exclusive;
}
bool TutorialSession::bindSavedCityCrest(const char* directory)
{
    CityCrestRoomData data;return data.load(directory)&&bindSavedCityCrest(data)&&cityCrestDust.load(directory);
}
bool TutorialSession::bindSavedCityCrest(const CityCrestRoomData& data)
{
    if(!terrain_||std::strcmp(sceneName(),"Fungus2_21"))return false;
    if(!checkNativeRoomOwner(data.owner))return false;
    const CityCrestSaveHooks hooks{this,
        [](void* p){auto& s=*static_cast<TutorialSession*>(p);return !s.playerData_.get("openedCityGate")&&
            (s.playerData_.get("hasCityKey")||(s.bossFlags_&TutorialSave::cityCrestFlag));},
        [](void* p){return static_cast<TutorialSession*>(p)->playerData_.get("openedCityGate")!=0;},
        [](void* p){return static_cast<TutorialSession*>(p)->playerData_.get("cityGateClosed")!=0;},
        [](void* p){
            auto& s=*static_cast<TutorialSession*>(p);
            if(s.playerData_.get("openedCityGate")||(!s.playerData_.get("hasCityKey")&&!(s.bossFlags_&TutorialSave::cityCrestFlag)))return false;
            auto next=s.playerData_;
            return next.set("hasCityKey",0)&&next.set("openedCityGate",1)&&s.commitPlayerData(next);
        },
        [](void* p){
            auto& s=*static_cast<TutorialSession*>(p);if(s.playerData_.get("cityGateClosed"))return false;
            auto next=s.playerData_;
            if(!next.set("cityGateClosed",1)||!next.set("mapZone",int(s.cityCrest.data().mapZone))||!s.commitPlayerData(next))return false;
            const auto point=s.cityCrest.data().respawn;
            std::snprintf(s.resting.saved.benchScene,sizeof(s.resting.saved.benchScene),"%s",s.sceneName());
            s.resting.saved.benchX=point.x;s.resting.saved.benchY=point.y;return true;
        }};
    if(!cityCrest.bind(data,hooks,*terrain_,simulation.hero))return false;
    if(!std::strcmp(sceneSave_.gate,"bench")&&resting.saved.benchX==data.respawn.x&&resting.saved.benchY==data.respawn.y)
        simulation.hero.facingRight=true;
    return true;
}
bool TutorialSession::bindSavedCityToll(const char* directory,const CityLiftArtAssets* presentation)
{
    CityTollData data;CityLiftData lift;CityTransportData travel;
    const bool lower=!std::strcmp(sceneName(),"Crossroads_49b");
    if(!rules_||!terrain_||(!lower&&std::strcmp(sceneName(),"Crossroads_49"))||!lift.load(directory)||
       !travel.load(directory))return false;
    if(presentation)cityLiftArt_=*presentation;
    else if(!cityLiftArt_.load(directory))return false;
    const auto save=worldTollSaveHooks();
    if(lower&&(!data.load(directory)||!cityToll.bind(data,save)))return false;
    std::array<unsigned,97> owners{};
    auto end=std::copy_n(lift.owners.begin(),lift.ownerCount,owners.begin());
    if(lower)*end++=data.owner;
    if(!checkNativeRoomOwners(owners.begin(),end)){cityToll.clear();return false;}
    if(!cityLift.bind(lift,*terrain_,save.opened(save.context,"cityLift1"),simulation.hero)||!cityLift.bindArt(cityLiftArt_)||
       !cityTransport.bind(travel)){
        cityToll.clear();cityLift.clear();cityTransport.clear();return false;}
    cityLeverAttack_=0;
    if(playerData_.get("liftArrival")){
        // Consume the arrival marker only after the in-memory transport and
        // lift are ready. A failed bind must leave the retry marker intact.
        auto staged=playerData_;
        if(!staged.set(SavedPlayerData::key("liftArrival"),0)||!cityTransport.arrive())return false;
        const float previousLiftY=cityLift.y();
        auto& h=simulation.hero;
        if(!cityLift.travelY(cityTransport.y(),h,false)){
            cityTransport.cancelArrival();
            return false;
        }
        cityLift.travelDoors(true);
        if(!commitPlayerData(staged)){
            cityLift.travelDoors(false);cityLift.travelY(previousLiftY,h,false);cityTransport.cancelArrival();
            return false;
        }
        h.position={travel.x()+travel.heroOffset().x,cityTransport.y()+travel.heroOffset().y};
        h.velocity={};h.gravityEnabled=h.controlEnabled=false;h.presentation.reset(h.position);
    }
    return true;
}
bool TutorialSession::bindSavedStagStation(const char* directory)
{
    if(!rules_||!terrain_||std::strcmp(sceneName(),"Crossroads_47"))return false;
    if(!checkNativeRoomOwners(std::begin(crossroadsStagTollOwners),std::end(crossroadsStagTollOwners)))return false;
    if(!stagToll.bind(worldTollSaveHooks(),&resting.saved)||!stagToll.loadArt(directory)){
        stagToll.clear();return false;
    }
    return true;
}
StagBellHooks TutorialSession::stagLeverSaveHooks()
{
    return {this,
        [](void* p){return static_cast<TutorialSession*>(p)->playerData_.get("openedRestingGrounds")!=0;},
        [](void* p){
            auto& session=*static_cast<TutorialSession*>(p);
            if(session.playerData_.get("openedRestingGrounds"))return true;
            auto next=session.playerData_;
            return stageStagStationUnlock(next,"openedRestingGrounds")&&session.commitPlayerData(next);
        }};
}
bool TutorialSession::bindSavedStagLever(const char* directory)
{
    return rules_&&terrain_&&!std::strcmp(sceneName(),StagStationLever::scene)&&
        stagLever.load(directory,worldSceneBoolSaveHooks(),stagLeverSaveHooks(),&resting.saved);
}
ShamanPillarHooks TutorialSession::shamanPillarSaveHooks()
{
    return {this,
        [](void* p,unsigned which){
            const auto& s=*static_cast<TutorialSession*>(p);
            if(which==2)return s.playerData_.get("crossroadsInfected")!=0;
            return s.sceneSave_.sceneBools.get(SceneBoolSave::key(ShamanPillar::scene,which?"Raising Pillar":"Gate Switch"))||
                (!which&&s.playerData_.get("shamanPillar")!=0);
        },
        [](void* p,unsigned which){
            auto& s=*static_cast<TutorialSession*>(p);
            auto scenes=s.sceneSave_.sceneBools;auto player=s.playerData_;
            if(!stageShamanPillarSave(scenes,player,which)||(!which&&!s.commitPlayerData(player)))return false;
            s.sceneSave_.sceneBools=scenes;++s.saveRevision;return true;
        }};
}
bool TutorialSession::bindSavedShamanPillar(const char* directory)
{
    // With the room's own FSMs running (Switch Control, Pillar Control own the switch, the pillar art, its collider
    // and its saved state), the hand-made ShamanPillar stays unbound so the two never drive the same objects.
    for(const unsigned owner:{512u,120u})if(owner<roomFsmOwnerBits_.size()&&roomFsmOwnerBits_[owner])return true;
    return terrain_&&rules_&&!std::strcmp(sceneName(),ShamanPillar::scene)&&
        shamanPillar.load(directory,*terrain_,shamanPillarSaveHooks());
}
bool TutorialSession::bindSavedMantisGates(const char* directory)
{
    if(!terrain_||!rules_||std::strcmp(sceneName(),MantisGates::scene))return false;
    // The room's own Switch Control / Mantis Gate FSMs run the levers and doors once Fungus2_04 is on room FSMs
    // (docs/tasks/fsm-spawned-prefabs.md, ownership): the native copy stays unbound so the gates are not run twice.
    if(roomFsms.hasFsmNamed("Mantis Gate")){mantisGates.clear();return true;}
    constexpr unsigned owners[]={143,149,215,1157};
    if(!checkNativeRoomOwners(std::begin(owners),std::end(owners)))return false;
    return mantisGates.load(directory,*terrain_,worldSceneBoolSaveHooks());
}
void TutorialSession::cityLiftPhysics(float seconds)
{
    auto& h=simulation.hero;cityLift.fixedUpdate(seconds,h);
    const bool was=cityTransport.locked();cityTransport.update(seconds);
    if(was||cityTransport.locked()){
        cityLift.travelY(cityTransport.y(),h,true);
        if(cityTransport.locked()){h.gravityEnabled=false;h.controlEnabled=false;h.velocity={};}
        else {cityLift.travelDoors(false);h.gravityEnabled=true;}
    }
}
bool TutorialSession::bindWorldSwitch(const WorldSwitchRoomData& data,const AnimationBank& artwork,SceneBoolHooks save)
{
    if(!terrain_||!data.valid()||std::strcmp(data.scene,sceneName()))return false;
    std::vector<unsigned> owners;
    owners.reserve(data.draws.size());
    for(const auto& draw:data.draws)owners.push_back(draw.owner);
    if(!owners.empty()&&!checkNativeRoomOwners(owners.data(),owners.data()+owners.size()))return false;
    WorldSwitchVisuals visuals;
    if(!visuals.prepare(data,artwork)||!worldSwitch.bind(data.binding(),save,*terrain_,artwork))return false;
    worldSwitchVisuals=std::move(visuals);worldSwitchVisuals.update(worldSwitch);return true;
}
bool TutorialSession::bindSavedTownLift(const TownLiftRoomData& data,const AnimationBank& art)
{
    if(!terrain_||!sceneActive_||std::strcmp(data.scene,sceneName())||!data.valid())return false;
    std::array<unsigned,68> owners{};
    auto end=std::copy_n(data.owners.begin(),data.ownerCount,owners.begin());
    for(const auto& draw:data.draws)*end++=draw.owner;
    *end++=data.closedOwner;*end++=data.openOwner;
    return checkNativeRoomOwners(owners.begin(),end)&&townLift.bind(data,art,*terrain_,worldLiftSaveHooks(),
                                   worldSceneBoolSaveHooks(),simulation.hero.position.y);
}
bool TutorialSession::bindSavedWaterways(const char* directory)
{
    WaterwaysRoomData data;
    return data.load(directory)&&waterwaysArt_.load(directory)&&bindSavedWaterways(data)&&waterways.bindArt(waterwaysArt_);
}
bool TutorialSession::bindSavedWaterways(const WaterwaysRoomData& data)
{
    if(!terrain_||!rules_||std::strcmp(sceneName(),"Ruins1_05b"))return false;
    const unsigned owners[]={data.machineOwner,data.manholeOwner};
    return checkNativeRoomOwners(std::begin(owners),std::end(owners))&&waterways.bind(data,worldKeyDoorSaveHooks(),*terrain_);
}
bool TutorialSession::bindSavedJijiDoor(const char* directory)
{
    JijiDoorRoomData data;
    return data.load(directory)&&bindSavedJijiDoor(data);
}
bool TutorialSession::bindSavedJijiDoor(const JijiDoorRoomData& data)
{
    if(!rules_||std::strcmp(sceneName(),"Town")||!data.valid())return false;
    if(!checkNativeRoomOwner(data.owner))return false;
    bool gateFound=false;
    for(const auto& gate:rules_->gates)if(!std::strcmp(gate.name,data.gate))gateFound=true;
    if(!gateFound||!jijiDoor.bind(data,worldKeyDoorSaveHooks()))return false;
    flow.setGateFilter(this,[](const void* context,unsigned index){
        const auto& session=*static_cast<const TutorialSession*>(context);
        return session.rules_&&index<session.rules_->gates.size()&&session.jijiDoor.gateEnabled(session.rules_->gates[index]);
    });
    return true;
}
static_assert(TutorialSave::hornetFlag==GreenpathEncounter::hornetDefeatedFlag,"Hornet save identity");
constexpr unsigned furySaveFlags=FuryChest::openedFlag|FuryChest::gotCharm6Flag|FuryChest::hasCharmFlag;
constexpr unsigned promptSaveFlags=TutorialPrompts::seenFocusFlag|TutorialPrompts::focusPromptedFlag|TutorialPrompts::interactFlag;
static_assert((furySaveFlags&promptSaveFlags)==0,"Fury and tutorial saves must be independent");
static_assert(((7u|furySaveFlags|promptSaveFlags)&OpeningCredits::playedFlag)==0,"opening credits save is independent");
static_assert(((7u|furySaveFlags|promptSaveFlags|OpeningCredits::playedFlag)&AreaTitle::visitedCrossroadsFlag)==0,"area and room save flags must be independent");
static_assert((7u|furySaveFlags|promptSaveFlags|OpeningCredits::playedFlag|AreaTitle::visitedCrossroadsFlag|TutorialSave::secretFlags|TutorialSave::bossFlags|TutorialSave::abilityFlags)==TutorialSave::validFlags,"save flag admission matches all producers");
static_assert(((7u|furySaveFlags|promptSaveFlags|OpeningCredits::playedFlag|AreaTitle::visitedCrossroadsFlag|TutorialSave::secretFlags)&TutorialSave::bossFlags)==0,"boss save flags must be independent");
static_assert((TutorialSave::bossFlags&TutorialSave::abilityFlags)==0,"boss defeats and abilities must save independently");
bool TutorialSession::bind(const RoomConfig& rules,TerrainBank& terrain,const AnimationBank& heroBank,
                           const AnimationBank& crawlerBank,const CrawlerConfig& crawlerConfig,
                           const NailBank& nails,const RoomEntityBank& entities,EnemyRandom random,const GreatDoorConfig* greatDoorConfig,const GeoConfig* geoConfig,const AnimationBank* buzzerBank,const DecorBank* decorBank,float viewportAspect,bool visitedDirtmouth,const PlantBank* plantBank,const ShadeConfig* shadeConfig,const AnimationBank* shadeBank)
{
    worldSwitch.clear();worldSwitchVisuals.clear();shamanPillar.clear();mantisGates.clear();townLift.clear();jijiDoor.clear();cityCrest.clear();cityCrestDust.clear();waterways.clear();cityToll.clear();stagToll.clear();stagLever.clear();cityLift.clear();cityTransport.clear();flow.setGateFilter(nullptr,nullptr);
    if(!enemyLife.bindPersistent(sceneSave_.sceneBools))return false;
    sceneActive_=false;roomBreakables.clear();sceneWalls.clear();roomMasks.clear();archiveShortcut={};flow.setCameraLockFilter(nullptr,nullptr);
    abilityPickup={};
    if(!std::isfinite(viewportAspect)||viewportAspect<=0)return false;
    if(rules.crawlers.size()>crawlers.size()||rules.doors.size()>doors.size()||rules.reveals.size()>revealFade_.size()||rules.remasks.size()>remaskFade_.size()||rules.enemyMessages.size()>messageContacts_.size()||rules.secrets.size()>secretCues.size())return false;
    for(const auto& source:rules.crawlers){auto config=crawlerConfig;config.colliderCount=source.count;
        if(!Crawler::canBind(config,crawlerBank,random,source.scale))return false;}
    rules_=&rules;terrain_=&terrain;heroBank_=&heroBank;crawlerBank_=&crawlerBank;
    nails_=&nails;entities_=&entities;crawlerConfig_=crawlerConfig;random_=random;greatDoorConfig_=greatDoorConfig;
    greenpath.setRandom(random);
    geoConfig_=geoConfig;buzzerBank_=buzzerBank;decorBank_=decorBank;
    plantBank_=plantBank;
    shadeConfig_=shadeConfig;shadeBank_=shadeBank;
    viewportAspect_=viewportAspect;visitedDirtmouth_=visitedDirtmouth;
    if(decorBank_ && decorBank_->count>decor.size())return false;
    if(plantBank_ && plantBank_->count>plantBreaks.size())return false;
    journal={};journal[1].remaining=45;
    floorConfig_=rules.breakFloor;floorRange_=rules.breakFloorRange;
    if(greatDoorConfig_)
    {
        if(std::strlen(greatDoorConfig_->transition.scene)>=sizeof(greatDoorExit_.scene)||
           std::strlen(greatDoorConfig_->transition.gate)>=sizeof(greatDoorExit_.entry))return false;
        std::snprintf(greatDoorExit_.name,sizeof(greatDoorExit_.name),"Great Door");
        std::memcpy(greatDoorExit_.scene,greatDoorConfig_->transition.scene,std::strlen(greatDoorConfig_->transition.scene)+1);
        std::memcpy(greatDoorExit_.entry,greatDoorConfig_->transition.gate,std::strlen(greatDoorConfig_->transition.gate)+1);
        greatDoorExit_.delay=greatDoorConfig_->transition.entryDelay;
    }
    return restart();
}
void TutorialSession::applySceneActivation()
{
    if(!rules_)return;
    // These original PlayerData fields have dedicated versioned save storage.
    // Feed their authoritative values to the same predicates as ordinary PD.
    const auto& conditional=conditionalEvents.saved();
    const SavedPlayerData::Entry overrides[]={
        {SavedPlayerData::key("falseKnightDefeated"),((bossFlags_|sceneSave_.flags)&TutorialSave::falseKnightFlag)!=0||playerData_.get("falseKnightDefeated")!=0},
        {SavedPlayerData::key("hornet1Defeated"),(bossFlags_&TutorialSave::hornetFlag)!=0||playerData_.get("hornet1Defeated")!=0},
        {SavedPlayerData::key("hasCityKey"),(playerData_.get("hasCityKey")!=0||
            (bossFlags_&TutorialSave::cityCrestFlag)!=0)&&!playerData_.get("openedCityGate")},
        {SavedPlayerData::key("hasDash"),hasAbility(AbilityReward::MothwingCloak)},
        {SavedPlayerData::key("hasWalljump"),hasAbility(AbilityReward::MantisClaw)},
        {SavedPlayerData::key("hasDoubleJump"),hasAbility(AbilityReward::MonarchWings)},
        {SavedPlayerData::key("hasSuperDash"),hasAbility(AbilityReward::CrystalHeart)},
        {SavedPlayerData::key("hasAcidArmour"),hasAbility(AbilityReward::IsmasTear)},
        {SavedPlayerData::key("hasShadowDash"),hasAbility(AbilityReward::ShadeCloak)},
        {SavedPlayerData::key("hasDreamNail"),hasAbility(AbilityReward::DreamNail)},
        {SavedPlayerData::key("fireballLevel"),hasAbility(AbilityReward::ShadeSoul)?2:hasAbility(AbilityReward::VengefulSpirit)?1:0},
        {SavedPlayerData::key("mrMushroomState"),static_cast<std::int32_t>(conditional.mrMushroomState)},
        {SavedPlayerData::key("grimmChildLevel"),static_cast<std::int32_t>(conditional.grimmChildLevel)},
        {SavedPlayerData::key("flamesCollected"),static_cast<std::int32_t>(conditional.flamesCollected)},
        {SavedPlayerData::key("flamesRequired"),static_cast<std::int32_t>(conditional.flamesRequired)},
        {SavedPlayerData::key("nailSmithUpgrades"),static_cast<std::int32_t>(conditional.nailSmithUpgrades)}};
    activation_.reset(rules_->activation,playerData_,overrides,sizeof(overrides)/sizeof(overrides[0]),&sceneSave_.sceneBools);
    if(terrain_)for(const auto& target:rules_->activation.targets)
        if(target.kind==SceneActivationTarget::Collider)
            terrain_->setEnabled(target.id,activation_.enabled(target.kind,target.id));
    flow.setActivation(&activation_);
    if(terrain_&&!std::strcmp(sceneName(),"Ruins1_05b"))
        terrain_->setEnabled(1807,playerData_.get("openedWaterwaysManhole")==0);
    applyRoomFsmObjects();
    sceneWalls.applyCollision();
    cityLift.applyCollision();cityCrest.applyCollision();
    if(terrain_)terrain_->applyLeverCollision();
    if(terrain_)archiveShortcut.applyCollision(*terrain_);
    // Mines_31 mine_break_bridge Control6543: SUPERDASH BLAST disables its
    // BoxCollider2D4354; an owned Heart destroys the bridge on scene entry.
    if(terrain_&&!std::strcmp(sceneName(),"Mines_31")&&
       (hasAbility(AbilityReward::CrystalHeart)||abilityPickup.heartBlasted))
        terrain_->setEnabled(4354,false);
    abilityPickup.available=abilityPickup.kind!=AbilityPickup::Kind::Cloak||cloakPickupUnlocked();
    if(abilityPickup.kind==AbilityPickup::Kind::SimpleKey)
        abilityPickup.collected=sceneSave_.sceneBools.get(SceneBoolSave::key("Ruins1_17","level97-222"));
    if(abilityPickup.kind==AbilityPickup::Kind::CityCrest){
        abilityPickup.available=((bossFlags_|sceneSave_.flags)&TutorialSave::falseKnightFlag)||playerData_.get("falseKnightDefeated");
        abilityPickup.collected=(bossFlags_&TutorialSave::cityCrestFlag)||playerData_.get("hasCityKey")||playerData_.get("openedCityGate");
    }
}
bool TutorialSession::cloakPickupUnlocked() const
{
    // Fungus1_04, level132-5165: the cloak group opens after Hornet.
    return ((bossFlags_&TutorialSave::hornetFlag)!=0||playerData_.get("hornet1Defeated")!=0)&&
           !sceneSave_.sceneBools.get(SceneBoolSave::key("Fungus1_04","Shiny Item"));
}
void TutorialSession::enterAbilityPickup()
{
    abilityPickup.enter(sceneName(),hasAbility(AbilityReward::VengefulSpirit),
                        hasAbility(AbilityReward::MothwingCloak),collectibles.saved());
    abilityPickup.available=abilityPickup.kind!=AbilityPickup::Kind::Cloak||cloakPickupUnlocked();
    if(abilityPickup.kind==AbilityPickup::Kind::SimpleKey)
        abilityPickup.collected=sceneSave_.sceneBools.get(SceneBoolSave::key("Ruins1_17","level97-222"));
    if(abilityPickup.kind==AbilityPickup::Kind::CityCrest){
        abilityPickup.available=((bossFlags_|sceneSave_.flags)&TutorialSave::falseKnightFlag)||playerData_.get("falseKnightDefeated");
        abilityPickup.collected=(bossFlags_&TutorialSave::cityCrestFlag)||playerData_.get("hasCityKey")||playerData_.get("openedCityGate");
    }
    enterDreamNail();
}
bool TutorialSession::setPlayerData(const char* field,std::int32_t value)
{
    if(!field||!field[0])return false;
    return setPlayerData(SavedPlayerData::key(field),value);
}
bool TutorialSession::slyStockVisible(unsigned index) const
{
    if(index>=slyItems.size()||std::strcmp(sceneName(),"Room_shop")||!playerData_.get("slyRescued"))return false;
    const auto& item=slyItems[index];
    if(playerData_.get(item.flag)||(item.prerequisite[0]&&!playerData_.get(item.prerequisite)))return false;
    if(!std::strcmp(item.flag,"gotCharm_1")&&charmInventory.has(1))return false;
    if(!std::strcmp(item.flag,"gotCharm_4")&&charmInventory.has(4))return false;
    return true;
}
bool TutorialSession::buySlyItem(unsigned index)
{
    if(!slyStockVisible(index))return false;
    const auto& item=slyItems[index];
    if(geo<item.price)return false;
    auto nextData=playerData_;
    auto nextProgress=collectibles.saved();
    if(!nextData.set(item.flag,1))return false;
    switch(item.reward){
    case 0:case 2:break;
    case 1:++nextProgress.maskShards;break;
    case 3:++nextProgress.vesselFragments;break;
    case 10:{const auto keys=nextData.get("simpleKeys");
        if(keys<0||keys>=999||!nextData.set("simpleKeys",keys+1))return false;
        break;}
    case 11:++nextProgress.rancidEggs;break;
    default:return false;
    }
    if(!nextProgress.valid())return false;
    const auto previousData=playerData_;
    playerData_=nextData;applySceneActivation();
    if(terrain_&&!sceneEnemies.updateActivation(activation_,terrain_->world())){
        playerData_=previousData;applySceneActivation();
        sceneEnemies.updateActivation(activation_,terrain_->world());return false;
    }
    collectibles.restore(nextProgress,simulation.hero.vitals);
    if(!std::strcmp(item.flag,"gotCharm_1"))charmInventory.owned|=charmBit(1);
    if(!std::strcmp(item.flag,"gotCharm_4"))charmInventory.owned|=charmBit(4);
    geo-=item.price;++saveRevision;return true;
}
bool TutorialSession::buyCharm()
{
    if(!charmStockAvailable())return false;
    if(charmsPage.selected>=charmDefinitions.size())return false;
    const auto id=charmDefinitions[charmsPage.selected].id;
    if(id==1||id==4)return buySlyItem(id==1?4:5);
    const bool changed=charmInventory.buy(charmsPage.selected,geo,sceneName());
    if(changed)++saveRevision;
    return changed;
}
void TutorialSession::updateSlyShop(const Input& input)
{
    auto& shop=slyShop;auto& hero=simulation.hero;
    if(std::strcmp(sceneName(),"Room_shop")||!playerData_.get("slyRescued")){shop.reset();return;}
    shop.count=0;
    for(unsigned i=0;i<slyItems.size();++i)if(slyStockVisible(i))shop.stock[shop.count++]=i;
    if(shop.selected>=shop.count)shop.selected=0;
    const int y=vertical(input.y),x=horizontal(input.x);
    const bool interact=(y&&y!=shop.heldY)||input.isPressed(Down);
    // Original Sly Shop owner 13 and Shop Region owner 114, level17.
    shop.prompt=!shop.open&&boxSensorOverlap(bodyBounds(hero.position),shop.region)&&hero.contacts.ground;
    if(shop.open){
        hero.velocity={};
        if(input.isPressed(Attack)||input.isPressed(Dash)){
            if(shop.confirm)shop.confirm=false;
            else {shop.open=false;hero.inputEnabled=hero.controlEnabled=true;}
        }else if(shop.confirm){
            if(y&&y!=shop.heldY)shop.yes=y>0;
            else if(x&&x!=shop.heldX)shop.yes=x<0;
            if(input.isPressed(Jump)){
                if(shop.yes)shop.message=buySlyItem(shop.item())?"Purchased":"Not enough Geo or inventory full";
                shop.confirm=false;
            }
        }else{
            if(y&&y!=shop.heldY&&shop.count){shop.selected=unsigned((int(shop.selected)-y+int(shop.count))%int(shop.count));shop.message="";shop.textPage=0;shop.textPages=1;}
            if(x&&x!=shop.heldX){if(x>0&&shop.textPage+1<shop.textPages)++shop.textPage;else if(x<0&&shop.textPage)--shop.textPage;}
            if(input.isPressed(Jump)&&shop.count&&slyItems[shop.item()].price<=geo){
                shop.confirm=true;shop.yes=true;shop.message="";
            }
        }
    }else if(shop.prompt&&interact){
        shop.open=true;shop.prompt=false;shop.message="";shop.confirm=false;
        hero.velocity={};hero.inputEnabled=hero.controlEnabled=false;
    }
    shop.heldY=y;shop.heldX=x;
}
bool TutorialSession::openCityGate()
{
    if(!cityGate.active||cityGate.opened||playerData_.get("openedCityGate")||
       (!playerData_.get("hasCityKey")&&!(bossFlags_&TutorialSave::cityCrestFlag)))return false;
    auto next=playerData_;
    if(!next.set("hasCityKey",0)||!next.set("openedCityGate",1))return false;
    playerData_=next;bossFlags_&=~TutorialSave::cityCrestFlag;sceneSave_.flags&=~TutorialSave::cityCrestFlag;
    greenpath.removeSavedFlags(TutorialSave::cityCrestFlag);
    cityGate.activate();applySceneActivation();++saveRevision;return true;
}
void TutorialSession::updateCityGate(const Input& input)
{
    auto& gate=cityGate;auto& menu=gate.menu;auto& hero=simulation.hero;
    if(!gate.active)return;
    const int y=vertical(input.y),x=horizontal(input.x);
    menu.prompt=!gate.opened&&!menu.open&&hero.contacts.ground&&boxSensorOverlap(bodyBounds(hero.position),gate.inspect);
    if(menu.open){
        hero.velocity={};
        if(x&&x!=menu.heldX)menu.yes=x<0;
        bool close=input.isPressed(Attack)||input.isPressed(Dash);
        if(input.isPressed(Jump))close=menu.refusal||!menu.yes||openCityGate();
        if(close){menu.open=false;hero.inputEnabled=hero.controlEnabled=gate.phase!=CityGate::Phase::Insert;}
    }else if(menu.prompt&&((y&&y!=menu.heldY)||input.isPressed(Down))){
        menu.open=true;menu.crest=true;
        menu.refusal=!playerData_.get("hasCityKey")&&!(bossFlags_&TutorialSave::cityCrestFlag);menu.yes=true;
        menu.question=menu.refusal?gate.noKey:gate.withKey;hero.velocity={};hero.inputEnabled=hero.controlEnabled=false;
    }
    menu.heldX=x;menu.heldY=y;
}
bool TutorialSession::buyRouteToll()
{
    auto& toll=routeTolls;
    if(!toll.active()||!toll.awaitingPayment()||geo<toll.price||
       (toll.kind==2&&!playerData_.get("hasLantern")))return false;
    if(toll.kind==1){
        if(!playerData_.set("cityLift1",1))return false;
    }else if(!collectibles.recordSourceEvent(toll.paymentSource()))return false;
    geo-=toll.price;toll.activate(*terrain_);++saveRevision;return true;
}
void TutorialSession::updateRouteToll(const Input& input)
{
    auto& toll=routeTolls;auto& menu=toll.menu;auto& hero=simulation.hero;
    if(!toll.active()||(toll.kind==1&&cityToll.bound()))return;
    // Original Call Lever FSM847: nail damage + Hero Check -> Lift Move/MOVE.
    if(nails_&&toll.departureHit(hero,*nails_)&&setPlayerData("liftArrival",1)){
        requestRestTransition("Crossroads_49","elev_entrance");
        std::snprintf(restTransition_.name,sizeof(restTransition_.name),"elev_entrance");
        hero.controlEnabled=false;return;
    }
    const int y=vertical(input.y),x=horizontal(input.x);
    toll.selectMachine(bodyBounds(hero.position));
    menu.prompt=toll.awaitingPayment()&&!menu.open&&hero.contacts.ground&&toll.inRange(bodyBounds(hero.position))&&
                (toll.kind!=2||playerData_.get("hasLantern"));
    if(menu.open){
        hero.velocity={};
        if(x&&x!=menu.heldX)menu.yes=x<0;
        bool close=input.isPressed(Attack)||input.isPressed(Dash);
        if(input.isPressed(Jump)){
            close=!menu.yes||buyRouteToll();
            if(!close)menu.message="Not enough Geo or inventory full";
        }
        if(close){menu.open=false;hero.inputEnabled=hero.controlEnabled=true;}
    }else if(menu.prompt&&((y&&y!=menu.heldY)||input.isPressed(Down))){
        menu.open=true;menu.yes=true;menu.message="";hero.velocity={};hero.inputEnabled=hero.controlEnabled=false;
    }
    menu.heldX=x;menu.heldY=y;
}
bool TutorialSession::updateCartographer(float seconds,const Input& input)
{
    const bool owned=cartographer.progress.ownsCrossroads();
    const bool changed=cartographer.update(seconds,input,simulation.hero,geo);
    if(!owned&&cartographer.progress.ownsCrossroads()&&!playerData_.get("openedMapperShop"))
        return setPlayerData("openedMapperShop",1);
    if(changed)++saveRevision;
    return changed;
}
bool TutorialSession::setPlayerData(std::uint32_t field,std::int32_t value)
{
    if(!field)return false;
    if(playerData_.get(field)==value)return true;
    auto next=playerData_;
    return next.set(field,value)&&commitPlayerData(next);
}
bool TutorialSession::commitPlayerData(const SavedPlayerData& next)
{
    if(!next.valid())return false;
    if(next==playerData_)return true;
    const auto previousPlayerData=playerData_;
    playerData_=next;
    applySceneActivation();
    if(terrain_&&!sceneEnemies.updateActivation(activation_,terrain_->world())){
        playerData_=previousPlayerData;applySceneActivation();
        sceneEnemies.updateActivation(activation_,terrain_->world());
        return false;
    }
    if(next.get(SavedPlayerData::key("openedMapperShop"))!=previousPlayerData.get(SavedPlayerData::key("openedMapperShop"))){
        const bool wasLocked=cartographer.locked();
        cartographer.enter(sceneName(),next.get("openedMapperShop")!=0);
        if(wasLocked)simulation.hero.inputEnabled=simulation.hero.controlEnabled=true;
    }
    ++saveRevision;return true;
}
SceneBoolHooks TutorialSession::worldSceneBoolSaveHooks()
{
    return {this,
        [](void* p,const char* scene,const char* id){
            auto hooks=WorldSwitchSavedState<TutorialSave>::hooks(static_cast<TutorialSession*>(p)->sceneSave_);
            return hooks.read&&hooks.read(hooks.context,scene,id);
        },
        [](void* p,const char* scene,const char* id,bool value){
            auto& session=*static_cast<TutorialSession*>(p);
            auto hooks=WorldSwitchSavedState<TutorialSave>::hooks(session.sceneSave_);
            if(!hooks.read||!hooks.write)return false;
            const bool before=hooks.read(hooks.context,scene,id);
            if(!hooks.write(hooks.context,scene,id,value))return false;
            // Publish the durable lever hit immediately, including the .75s
            // before the lift's separate PlayerData unlock can be committed.
            if(before!=value)++session.saveRevision;
            return true;
        }};
}
LiftPlayerBoolHooks TutorialSession::worldLiftSaveHooks()
{
    return {this,
        [](void* p,const char* key){
            return static_cast<TutorialSession*>(p)->playerData_.get(key)!=0;
        },
        [](void* p,const char* key,bool value){
            auto& session=*static_cast<TutorialSession*>(p);
            auto next=session.playerData_;
            auto hooks=hk3ds::mineExitLiftSaveHooks(next);
            return hooks.write&&hooks.write(hooks.context,key,value)&&
                session.commitPlayerData(next);
        }};
}
JijiKeyDoorSaveHooks TutorialSession::worldKeyDoorSaveHooks()
{
    return {this,
        [](void* p,const char* key)->int{
            return static_cast<TutorialSession*>(p)->playerData_.get(key);
        },
        [](void* p,const char* key){
            return static_cast<TutorialSession*>(p)->playerData_.get(key)!=0;
        },
        [](void* p,const char* key,int delta,const char* flag){
            auto& session=*static_cast<TutorialSession*>(p);
            auto next=session.playerData_;
            auto hooks=hk3ds::jijiKeyDoorSaveHooks(next);
            return hooks.commitUnlock&&hooks.commitUnlock(hooks.context,key,delta,flag)&&
                session.commitPlayerData(next);
        }};
}
TollSaveHooks TutorialSession::worldTollSaveHooks()
{
    return {this,
        [](void* p,const char* key){return static_cast<TutorialSession*>(p)->playerData_.get(key)!=0;},
        [](void* p){return static_cast<TutorialSession*>(p)->geo;},
        [](void* p,unsigned price,const char* flag){
            auto& s=*static_cast<TutorialSession*>(p);
            if(!price||price>s.geo||!flag||!*flag||s.playerData_.get(flag))return false;
            auto next=s.playerData_;
            // FSM1077 increments stationsOpened in the same YES transaction.
            // Keep the bounded PlayerData copy atomic so a full ledger cannot
            // charge Geo or publish only half of the station unlock.
            if(!std::strcmp(flag,"openedCrossroads")){
                if(!stageStagStationUnlock(next,flag))return false;
            } else if(!next.set(flag,1))return false;
            if(!s.commitPlayerData(next))return false;
            s.geo-=price;return true;
        }};
}
bool TutorialSession::restart(bool retry)
{
    if(!rules_)return false;
    if(!retry){worldSwitch.clear();worldSwitchVisuals.clear();shamanPillar.clear();mantisGates.clear();townLift.clear();jijiDoor.clear();cityCrest.clear();cityCrestDust.clear();waterways.clear();cityToll.clear();stagToll.clear();stagLever.clear();cityLift.clear();cityTransport.clear();flow.setGateFilter(nullptr,nullptr);}
    slyShop.reset();
    doorPromptPresentation.reset();arrowPrompt.reset();
    enemyCRewards_.clear();
    if(!retry){enemyLife.clear();sceneSave_.sceneBools={};}
    if(!retry)playerData_={};
    if(!retry)collectibles.restore({},simulation.hero.vitals);
    resetWorldQuest();
    focusEffects.reset();
    if(!retry){abilityFlags_=0;watcherProgress={};uumuuProgress={};conditionalEvents.setDreamNailOwned(false);resting.saved={};}
    if(!retry)cartographer.progress={};
    cartographer.progress.visitRoom(savedMapRoomIndex(sceneName()));
    cartographer.enter(sceneName(),playerData_.get("openedMapperShop")!=0);
    decorEffects.reset();
    if(sceneActive_){
        resetRemasks();
        for(unsigned i=0;i<rules_->remasks.size();++i)
            if(rules_->remasks[i].startupHeroPositioned)remaskFade_[i].pause=0;
        sceneWalls.restore(playerData_);
        archiveShortcut.bind(sceneName(),*terrain_,playerData_.get(SavedPlayerData::key(archive_shortcut_data::playerData))!=0);
        if(geoConfig_&&!coins.bindRoom(*geoConfig_,random_,sceneName()))return false;
        geoVisuals.reset();
        applySceneActivation();
        enterAbilityPickup();
        flow.begin(*rules_,simulation,terrain_->world(),false,areaTitle.visitedCrossroads());flow.phase=RoomPhase::Playing;
        flow.finishedEnteringScene();
        flow.enteredThrough(sceneSave_.gate);
        // Retry uses the same door FindGroundPoint step as first arrival.
        // Otherwise an authored marker inside a floor starts below its top.
        flow.groundDoorArrival(simulation.hero,terrain_->world());
        placeBenchRespawn();
        flow.startHazardCheckpoint(simulation.hero);
        sceneWalls.enter(simulation.hero.position.x);
        sceneEnemies.restoreWatcherProgress(watcherProgress);
        sceneEnemies.restoreBrokenVesselProgress(BrokenVesselProgress::read(playerData_));
        // Restore/new-game activation must refresh the cached spawn flags too.
        if(!sceneEnemies.updateActivation(activation_,terrain_->world())||
           !sceneEnemies.restart(terrain_->world(),sceneSave_.flags))return false;
        if(!greenpath.restartScene(sceneSave_.flags)||!checkGreenpathOwnership())return false;
        if(!uumuu.enter(sceneAssetRoot_,sceneName(),*nails_,random_,uumuuProgress))return false;
        if(!monomon.enter(sceneAssetRoot_,sceneName(),*nails_,playerData_))return false;
        if(!roomBreakables.bind(roomBreakables.bank(),*terrain_,objects.data()+1,unsigned(objects.size()-1),this,roomBreakableHit,roomBreakableLanding))return false;
        const unsigned hazardOffset=1+roomBreakables.count();
        for(unsigned index=0;index<stalactiteCount;++index)
            if(!stalactites[index].restart(objects[hazardOffset+index]))return false;
        if(!combat.bind(objects.data(),hazardOffset+stalactiteCount,nails_))return false;
        decorEffects.reset();
        if(crossroadsBoss.active())crossroadsBoss.bindArt(bossBank_);
        collectibles.restore(collectibles.saved(),simulation.hero.vitals);
        resetWorldQuest();
        applyAbilities();
        if(retry){
            simulation.hero.vitals.maxSoul=shadePresent_?66:99;
            resting.applyCharms(simulation.hero);charmInventory.apply(simulation.hero);
        }
        simulation.hero.inputEnabled=simulation.hero.controlEnabled=simulation.hero.gravityEnabled=true;
        if(retry&&!reloadWorldTransport())return false;
        accumulator_=0;++audioEpoch;return true;
    }
    if(!retry){charmInventory={};shadePresent_=false;shadeGeo_=shadeHealth_=0;shadeSpawn_={};}
    deathRecorded_=false;
    shade.clear();
    conditionalEvents.reset(retry?conditionalEvents.saved():ConditionalSave{});
    ++audioEpoch;
    prompts.reset(retry?prompts.savedFlags():0);
    areaTitle.reset(retry&&areaTitle.visitedCrossroads());
    if(!retry)credits={};
    credits.begin();
    initialFall.reset();
    inspection.reset();
    decorEffects.reset();
    contactEffects.reset();
    nailInteractions.reset();
    ambientParticles.reset();
    geoVisuals.reset();
    stalactiteVisuals.reset();
    healthCocoon.reset();
    healthCocoonFx.reset();
    healthScuttlers.reset();
    roomAmbient.reset();
    darkness.reset(lightingConfig_,hasLantern());
    heroLight.reset(lightingConfig_);
    lightDamageSerial_=0;
    if(geoConfig_&&!coins.bindRoom(*geoConfig_,random_,sceneName()))return false;
    for(auto& shape:terrain_->shapes)shape.enabled=true;
    furyChest.reset(retry);
    enemyC.clear();
    crawlerCount=rules_->crawlers.size();doorCount=rules_->doors.size();
    buzzerCount=entities_->buzzerCount;stalactiteCount=entities_->stalactiteCount;
    const bool savedFloor=retry&&floorBroken;
    floorBroken=savedFloor;floorHits=savedFloor?3:0;floorWait_=0;
    const unsigned decorOffset=crawlerCount+doorCount+buzzerCount+stalactiteCount+(greatDoorConfig_?1:0);
    const unsigned plantOffset=decorOffset+(decorBank_?decorBank_->count:0);
    floorIndex_=plantOffset+(plantBank_?plantBank_->count:0);
    objectCount_=floorIndex_+(floorConfig_.count?1:0)+(shadeConfig_?1:0);
    if(objectCount_>objects.size())return false;
    const auto world=terrain_->world();objects={};
    crawlerRecorded_={};buzzerRecorded_={};crawlers={};crawlerSourceDepth_={};messageContacts_={};
    crossroadsBoss.reset();if(!retry)bossFlags_=0;greenpath.clear(bossFlags_);
    for(unsigned i=0;i<crawlerCount;++i)
    {
        const auto& source=rules_->crawlers[i];objects[i].colliderEnabled=false;
        if(source.disableIfVisitedDirtmouth&&visitedDirtmouth_)continue;
        if(source.initialActive||(source.ultrawideThreshold>0&&viewportAspect_-1.7777778f>=source.ultrawideThreshold))
            if(!activateCrawler(i,0))return false;
    }
    for(unsigned i=0;i<doorCount;++i)
        if(!doors[i].bind(rules_->doors[i].collision,*terrain_,objects[crawlerCount+i],
                         retry&&(flow.progress.broken&(1u<<i))&&rules_->doors[i].persistent))return false;
    for(unsigned i=0;i<doorCount;++i)doorFade_[i]=doors[i].broken()?rules_->doors[i].fadeSeconds:0;
    revealFade_.fill(-1);
    if(!retry)secretFlags=0;
    secretCues={};
    secretActivate_.fill(-1);
    secretReload_.fill(false);
    for(unsigned i=0;i<rules_->secrets.size();++i)
        if(secretFlags&rules_->secrets[i].saveFlag){secretActivate_[i]=0;secretReload_[i]=true;}
    resetRemasks();
    for(unsigned i=0;i<buzzerCount;++i){
        if(!buzzers[i].bind(entities_->buzzers[i],objects[crawlerCount+doorCount+i],random_,buzzerBank_))return false;
        // level6 8401/8436/8444: initial world Z=0, SetZ z=.006, delay=.5.
        // restart resets the scaled room clock below, including on retry.
        buzzerSourceDepth_[i].activate(0,.006f,0,(audioEpoch<<5)^(17+i));
    }
    for(unsigned i=0;i<stalactiteCount;++i)
        if(!stalactites[i].bind(entities_->stalactites[i],objects[crawlerCount+doorCount+buzzerCount+i]))return false;
    if(greatDoorConfig_&&!greatDoor.bind(*greatDoorConfig_,*terrain_,objects[crawlerCount+doorCount+buzzerCount+stalactiteCount]))return false;
    if(!sceneActive_&&decorBank_)for(unsigned i=0;i<decorBank_->count;++i)
        if(!decor[i].bind(decorBank_->items[i],objects[decorOffset+i],this,decorHit))return false;
    if(plantBank_)for(unsigned i=0;i<plantBank_->count;++i)
        if(!plantBreaks[i].bind(plantBank_->plants[i],objects[plantOffset+i],random_,this,plantHit))return false;
    if(floorConfig_.count)
    {
        auto& object=objects[floorIndex_];object.name="Break Floor 1";object.layer=floorConfig_.layer;
        const TerrainShape* shape=nullptr;for(const auto& s:terrain_->shapes)if(s.id==floorConfig_.trigger)shape=&s;
        if(!shape)return false;
        object.bounds=shape->bounds;object.receiver=this;object.onHit=floorHit;object.colliderEnabled=!floorBroken;
        if(floorBroken)for(unsigned i=0;i<floorConfig_.count;++i)terrain_->setEnabled(floorConfig_.disabledShapes[i],false);
    }
    if(shadeConfig_){auto& object=objects[objectCount_-1];object.colliderEnabled=false;
        if(shadePresent_&&!std::strcmp(resting.saved.shadeScene,"Tutorial_01"))shade.bind(*shadeConfig_,shadeBank_,object,shadeSpawn_,int(shadeHealth_)*simulation.hero.nailDamage,random_);}
    if(!combat.bind(objects.data(),objectCount_,nails_))return false;
    combat.traceContext=this;combat.trace=combatTrace;
    if(!retry)flow={};
    // Room setup restores every terrain shape and flow reset drops the
    // activation pointer. Reapply both before begin() can ground a retry
    // against save-gated collision shapes.
    applySceneActivation();
    flow.begin(*rules_,simulation,world,retry,areaTitle.visitedCrossroads());
    // Started-on-scene / respawn paths notify GameManager before hero recovery.
    flow.finishedEnteringScene();
    death.reset();heroEffects.reset();focusEffects.reset();accumulator_=0;
    collectibles.restore(collectibles.saved(),simulation.hero.vitals);
    applyAbilities();
    if(retry){resting.applyCharms(simulation.hero);charmInventory.apply(simulation.hero);}
    // New-game placement precedes these FSM listeners. WaitForHeroInPosition
    // finishes without sending its event when the hero is already positioned,
    // leaving the concurrent authored Wait to finish Pause. Keep the existing
    // loaded-room respawn placement delivery.
    if(retry)for(unsigned i=0;i<rules_->remasks.size();++i)
        if(rules_->remasks[i].startupHeroPositioned)remaskFade_[i].pause=0;
    simulation.hero.vitals.maxSoul=shadePresent_?66:99;
    if(ambientParticles.ready())ambientParticles.prewarm({flow.camera.x,flow.camera.y});
    plants.restart();grass.restart();roomDynamics.restart();plantSeconds_=0;levelSeconds_=0;
    return !retry||reloadWorldTransport();
}
bool TutorialSession::reloadWorldTransport()
{
    if(!worldSwitch.reload()||!shamanPillar.reload(shamanPillarSaveHooks())||!mantisGates.reload()||!stagToll.reload(worldTollSaveHooks(),&resting.saved)||
       !stagLever.reload(worldSceneBoolSaveHooks(),stagLeverSaveHooks(),&resting.saved)||
       !townLift.reload(worldLiftSaveHooks(),worldSceneBoolSaveHooks(),simulation.hero)||
       !jijiDoor.reload(worldKeyDoorSaveHooks())||!cityCrest.reload(simulation.hero)||!waterways.reload(worldKeyDoorSaveHooks())||
       !cityToll.reload(worldTollSaveHooks())||
       !cityLift.reload(playerData_.get("cityLift1")!=0,simulation.hero))return false;
    if(cityTransport.bound()){const auto data=cityTransport.data();cityTransport.bind(data);cityLeverAttack_=0;}
    worldSwitchVisuals.update(worldSwitch);cityCrestDust.reset(cityCrest.sounds(),1,true);return true;
}
bool TutorialSession::activateCrawler(unsigned i,double audioSeconds)
{
    const auto& source=rules_->crawlers[i];
    if(crawlers[i].active()||(source.disableIfVisitedDirtmouth&&visitedDirtmouth_))return true;
    auto config=crawlerConfig_;config.colliderCount=source.count;
    if(!crawlers[i].bind(config,*crawlerBank_,objects[i],source.spawn,terrain_->world(),random_,source.scale))return false;
    if(fsmCrawlerOwner(i))crawlers[i].fsmDrive(true);
    if(source.audioInitialDepth!=0||source.audioMinimumDepth!=0)
        crawlerSourceDepth_[i].activate(source.audioInitialDepth,source.audioMinimumDepth,audioSeconds,(audioEpoch<<5)^(1+i));
    return true;
}
void TutorialSession::setViewportAspect(float aspect)
{
    if(!std::isfinite(aspect)||aspect<=0)return;
    viewportAspect_=aspect;
    if(!rules_)return;
    for(unsigned i=0;i<crawlerCount;++i)
        if(rules_->crawlers[i].ultrawideThreshold>0&&aspect-1.7777778f>=rules_->crawlers[i].ultrawideThreshold)activateCrawler(i,levelSeconds_);
}
bool TutorialSession::startGreenpathArena(unsigned kind)
{
    if(kind>9)return false;
    if(kind==9){greenpath.clear(bossFlags_);return true;}
    if(kind==8){if(!greenpath.beginHornet({28,0,52,13},bossFlags_))return false;greenpath.fixture=true;
        auto& h=simulation.hero;h.position={33,1.4f};h.velocity={};h.presentation.reset(h.position);
        h.controlEnabled=h.inputEnabled=h.gravityEnabled=true;flow.phase=RoomPhase::Playing;flow.transition=nullptr;flow.camera={40,6};
    }else{greenpath.clear(bossFlags_);const auto h=simulation.hero.position;
        const auto k=static_cast<GreenpathKind>(kind);
        const float y=greenpathProfile(k).gravity?bodyBounds(h).bottom-greenpathProfile(k).body.bottom:h.y+2;
        return greenpath.spawn(k,{h.x+4,y},-1);}
    return true;
}
bool TutorialSession::startBossArena(unsigned kind)
{
    if(kind<1||kind>2||!nails_||objectCount_+CrossroadsBoss::objectCapacity>objects.size())return false;
    // Standalone arena adapter until Crossroads room spawn data is integrated.
    // It owns only the appended combat slots; Tutorial object indices stay stable.
    for(unsigned i=0;i<objectCount_;++i)objects[i].colliderEnabled=false;
    if(!crossroadsBoss.bind(kind==1?CrossroadsBossKind::GruzMother:CrossroadsBossKind::FalseKnight,
                           {28,0,52,13},objects.data()+objectCount_,CrossroadsBoss::objectCapacity,bossBank_,bossFlags_))return false;
    if(!combat.bind(objects.data(),objectCount_+CrossroadsBoss::objectCapacity,nails_))return false;
    testFreezeEnemies=true;flow.phase=RoomPhase::Playing;flow.transition=nullptr;
    flow.presentation={};
    auto& h=simulation.hero;h.position={33,1.4f};h.velocity={};h.damageVelocity={};h.contacts={};
    h.presentation.reset(h.position);h.controlEnabled=true;h.gravityEnabled=true;
    simulation.animator.overrideClip=nullptr;flow.camera={40,6};
    return true;
}
void TutorialSession::activateContacts()
{
    const auto body=bodyBounds(simulation.hero.position);
    for(unsigned i=0;i<crawlerCount;++i)
        if(rules_->crawlers[i].contactActivation&&boxSensorOverlap(body,rules_->crawlers[i].activationTrigger))activateCrawler(i,levelSeconds_);
}
void TutorialSession::decorHit(void* context,unsigned owner,const NailHit& hit)
{
    auto& session=*static_cast<TutorialSession*>(context);
    session.decorEffects.hit(owner,hit,session.simulation.hero.position,session.terrain_->world());
}
void TutorialSession::plantHit(void* context,unsigned owner,const NailHit& hit)
{
    auto& session=*static_cast<TutorialSession*>(context);
    if(!session.plantBank_)return;
    for(unsigned i=0;i<session.plantBank_->count;++i)if(session.plantBank_->plants[i].owner==owner){
        const auto& poses=session.plantBreaks[i].state().debris();
        const std::array<float,2> z{poses[0].z,poses[1].z};
        session.decorEffects.hit(owner,hit,session.simulation.hero.position,session.terrain_->world(),true,&z);
        break;
    }
}
void TutorialSession::greenpathPhysics(void* context)
{
    auto& s=*static_cast<TutorialSession*>(context);
    const auto world=s.greenpath.fixture?s.greenpath.arenaWorld():s.terrain_->world();
    s.greenpath.fixedUpdate(float(tuning::physicsStep),s.simulation.hero,world);
}
void TutorialSession::presentationPhysics(void* context)
{
    auto& session=*static_cast<TutorialSession*>(context);
    greenpathPhysics(context);
    if(!session.testFreezeEnemies)session.enemyC.fixedUpdate(float(tuning::physicsStep),session.simulation.hero,session.terrain_->world());
    // SceneEnemies owns its boss physics callback. The isolated fixture uses
    // this callback directly; dispatching both advances room bosses twice.
    if(!session.sceneActive_&&session.crossroadsBoss.active())session.crossroadsBoss.fixedUpdate(float(tuning::physicsStep),session.simulation.hero);
    session.decorEffects.fixedUpdate(float(tuning::physicsStep),session.terrain_->world());
    const Rect heroBox=boxBounds(session.simulation.hero.position,session.rules_->heroHurtbox);
    if(session.healthCocoonFx.activeCount()){
        std::array<RoomFsmGame::EnemyBody,HealthCocoonFx::maxEnemyContacts> bodies{};
        std::array<HealthCocoonFx::EnemyContact,HealthCocoonFx::maxEnemyContacts> enemies{};
        const unsigned count=session.roomFsmBridge_.enemyBodies(bodies.data(),unsigned(bodies.size()));
        unsigned contacts=0;
        for(unsigned index=0;index<count;++index){
            const auto& body=bodies[index];
            if(session.roomFsms.isEnemyLayer(body.owner))
                enemies[contacts++]={body.owner,{body.box.left,body.box.bottom,body.box.right,body.box.top}};
        }
        session.healthCocoonFx.fixedUpdate(float(tuning::physicsStep),session.terrain_->world(),
            &heroBox,&session.simulation.hero,session.nails_,enemies.data(),contacts,
            [](void* context,unsigned slot,Vec2 position,float pitch){
                auto& room=*static_cast<TutorialSession*>(context);
                room.roomFsms.globBreakBlood(position.x,position.y);
                fsmAudio().play({"resources.assets",1359},0xfe000000u+slot,.85f,pitch,
                                false,true,position.x,position.y,true);
            },&session);
    }
    session.death.fixedUpdate(float(tuning::physicsStep),session.terrain_->world());
    session.shade.presentationFixedUpdate(float(tuning::physicsStep));
    session.healthScuttlers.fixedUpdate(float(tuning::physicsStep),session.terrain_->world());
    if(!session.sceneActive_)session.contactEffects.fixedUpdate(float(tuning::physicsStep),session.terrain_->world());
    session.roomDynamics.fixedUpdate(float(tuning::physicsStep),session.terrain_->world(),
        heroBox,session.objects.data(),session.crawlerCount+session.doorCount+session.buzzerCount+session.stalactiteCount);
    session.roomAmbient.fixedUpdate(float(tuning::physicsStep),session.simulation.hero.position);
    if(!session.testFreezeEnemies)activationPhysics(context);
}
void TutorialSession::activationPhysics(void* context)
{
    auto& session=*static_cast<TutorialSession*>(context);
    // OnTriggerStay sends once per rigidbody per zone per fixed step, even if
    // both crawler colliders overlap. State acceptance belongs to the receiver.
    for(unsigned z=0;z<session.rules_->enemyMessages.size();++z)
    {
        const auto& zone=session.rules_->enemyMessages[z];
        std::uint16_t contacts=0;
        for(unsigned i=0;i<session.crawlerCount;++i)
            if(zone.event<2&&session.crawlers[i].alive()&&
               (zone.layers&(1u<<session.objects[i].layer))&&
               boxSensorOverlap(zone.trigger,session.crawlers[i].bounds()))
            {
                contacts|=static_cast<std::uint16_t>(1u<<i);
                // Enter has no sender callback; Stay begins on the next step.
                if(session.messageContacts_[z]&(1u<<i)){
                    // enemy_message SendEventByName GO RIGHT / GO LEFT reaches the Crawler FSM (Walk/Maintain).
                    if(session.crawlers[i].fsmDriven())session.roomFsms.sendTo(session.fsmCrawlerOwner(i),zone.event==1?"GO RIGHT":"GO LEFT");
                    else session.crawlers[i].command(zone.event==1,session.terrain_->world());
                }
            }
        session.messageContacts_[z]=contacts;
    }
    // Activation runs in a collider callback. The new Rigidbody joins sensor
    // pairs on the next physics step; it cannot Enter a message zone in this
    // callback batch, nor receive that zone's Stay on the following step.
    if(!session.testHeroPinned_)session.activateContacts();
}
bool TutorialSession::testBreakDecor(unsigned owner,AttackType type)
{
    if(sceneActive_){
        if(type==AttackType::Nail)for(unsigned i=0;i<terrain_->walls.size();++i)
            if(terrain_->walls[i].root==owner)return sceneWalls.wallBreaker(i);
        NailHit hit{simulation.hero.facingRight?Strike::Right:Strike::Left,5};hit.type=type;
        return roomBreakables.testBreak(owner,hit);
    }
    if(type!=AttackType::Nail)return false;
    if(owner==2421&&floorConfig_.count){
        const unsigned before=floorHits;
        floorHit(this,{Strike::Down,5},HitOutcome::Ignored);
        return floorHits!=before;
    }
    const unsigned offset=crawlerCount+doorCount+buzzerCount+stalactiteCount+(greatDoorConfig_?1:0);
    if(!sceneActive_&&decorBank_)for(unsigned i=0;i<decorBank_->count;++i)if(decorBank_->items[i].whole==owner)
    {
        if(decor[i].broken())return false;
        auto& object=objects[offset+i];
        object.onHit(object.receiver,{simulation.hero.facingRight?Strike::Right:Strike::Left,5},HitOutcome::Damaged);
        return decor[i].broken();
    }
    if(plantBank_)for(unsigned i=0;i<plantBank_->count;++i)if(plantBank_->plants[i].owner==owner)
    {
        if(plantBreaks[i].broken())return false;
        auto& object=objects[offset+(decorBank_?decorBank_->count:0)+i];
        object.onHit(object.receiver,{simulation.hero.facingRight?Strike::Right:Strike::Left,5},HitOutcome::Damaged);
        return plantBreaks[i].broken();
    }
    return grass.cut(owner,simulation.hero,decorEffects,terrain_->world());
}
unsigned TutorialSession::testDecorBreaks() const
{
    if(sceneActive_){
        unsigned count=roomBreakables.brokenCount();
        for(const auto& wall:terrain_->walls)count+=sceneWalls.alpha(wall.root)==0;
        return count;
    }
    unsigned count=grass.cuts();
    if(!sceneActive_&&decorBank_)for(unsigned i=0;i<decorBank_->count;++i)count+=decor[i].broken();
    if(plantBank_)for(unsigned i=0;i<plantBank_->count;++i)count+=plantBreaks[i].broken();
    if(!sceneActive_&&floorConfig_.count&&floorBroken)++count;
    return count;
}
void TutorialSession::updateLighting()
{
    // Shared by Tutorial and loaded rooms. StartRecoil's damage event is
    // separate from hazard death, which must not start the HeroLight tween.
    const bool lightDamage=simulation.hero.lightDamageSerial!=lightDamageSerial_;
    lightDamageSerial_=simulation.hero.lightDamageSerial;
    heroLight.step(simulation.scaledSeconds,lightDamage,simulation.hero.actor==Actor::Dead);
    darkness.step(bodyBounds(simulation.hero.position),float(tuning::controlStep)*simulation.clock.scale,lightDamage,hasLantern());
}
void TutorialSession::advance(double seconds,InputLatch& input,const Vec2* emitterCamera,float coroutineDelta)
{
    SimulationScope sessionTiming(PerformanceSection::SimSession);
    // HealthManager checks equipped and unbroken Greed before its lethal-hit payout.
    // Set this before combat: Greenpath queues from the hit callback itself.
    const bool greed=charmInventory.wears(24)&&!playerData_.get(SavedPlayerData::key("brokenCharm_24"));
    sceneEnemies.setGreed(greed);greenpath.setGreed(greed);enemyCRewards_.setGreed(greed);

    if(!rules_||!std::isfinite(seconds)||charmsPage.open)return;
    if(geo&&!playerData_.get("firstGeo")&&playerData_.set(SavedPlayerData::key("firstGeo"),1))++saveRevision;
    if(dialogueQuest().talking()&&!worldQuestCallbackAllowed()){
        worldQuestInteraction(WorldQuestInteraction::Cancel);
    }
    if(furyChest.gotCharm6())charmInventory.owned|=charmBit(6);
    syncRestCharms();
    charmInventory.apply(simulation.hero);
    if(sceneActive_){
        accumulator_+=std::clamp(seconds,0.0,tuning::controlStep*5);
        for(unsigned n=0;n<5&&accumulator_+1e-12>=tuning::controlStep;++n){
            sessionTiming.next(PerformanceSection::SimSession);
            accumulator_-=tuning::controlStep;levelSeconds_+=tuning::controlStep;updateAreaTitle(float(tuning::controlStep));
            roomMasks.advance(float(tuning::controlStep)*simulation.clock.scale);
            // Scaled clock of the room-FSM tk2d clips (presentRoomFsmAnimation). The tutorial loop adds it below; the
            // scene loop never did, so every scene room's FSM clips stood on frame 0 (user 2026-12-02: "no animations").
            plantSeconds_+=float(tuning::controlStep)*simulation.clock.scale;
            // Run on every room tick so dialog waits also fade the previous prompt.
            arrowPrompt.update(float(tuning::controlStep)*simulation.clock.scale,gameplayPrompt());
            const auto updateAmbient=[&](float seconds){
                if(ambientEnabled()){
                    PerformanceScope timing(PerformanceSection::AmbientUpdate);
                    ambientParticles.update(seconds,emitterCamera?*emitterCamera:Vec2{flow.camera.x,flow.camera.y});
                }
            };
            // Normal ticks update below using scaled time; waits skip that path.
            const bool waiting=flow.transition||monomon.locked()||cartographer.locked()||
                (abilityPickup.locked()&&!abilityPickup.authoredSequence());
            if(waiting&&graphicsProfile().ambientParticles)updateAmbient(float(tuning::controlStep));
            if(flow.transition){flow.advanceTransition(float(tuning::controlStep),simulation);input.consume();continue;}
            if(monomon.locked()){
                // CameraFade continues during the control-locked mask scene.
                flow.advanceArrivalFade(float(tuning::controlStep)*simulation.clock.scale);
                if(monomon.update(float(tuning::controlStep),simulation.hero,input.consume(),playerData_,hasAbility(AbilityReward::DreamNail)))++saveRevision;
                if(monomon.guardian()){
                    // Source Dream Focus keeps the Focus presentation running while
                    // control is locked. Keep its soul/healing rules out of this path.
                    auto presentation=simulation.hero;
                    const auto phase=monomon.dreamer().phase();
                    presentation.focus=phase>=MonomonPhase::SuckPause&&phase<MonomonPhase::Ending?
                        FocusPhase::Draining:FocusPhase::None;
                    simulation.animator.update(presentation,*heroBank_,float(tuning::controlStep),nails_);
                    {PerformanceScope timing(PerformanceSection::SimParticles);focusEffects.update(float(tuning::controlStep),presentation);}
                }
                if(const auto* gate=monomon.transition()){flow.transition=gate;flow.phase=RoomPhase::Transition;}
                continue;
            }
            const bool inserting=cityGate.phase==CityGate::Phase::Insert;
            if(cityGate.step(float(tuning::controlStep),*terrain_,simulation.hero)){
                setPlayerData("cityGateClosed",1);
                std::snprintf(resting.saved.benchScene,32,"Fungus2_21");
                resting.saved.benchX=cityGate.respawn.x;resting.saved.benchY=cityGate.respawn.y;
                ++saveRevision;
            }
            if(cityGate.menu.open){updateCityGate(input.consume());continue;}
            if(inserting){
                if(cityGate.phase!=CityGate::Phase::Insert)simulation.hero.inputEnabled=simulation.hero.controlEnabled=true;
                else continue;
            }
            if(slyShop.open){updateSlyShop(input.consume());continue;}
            if(routeTolls.menu.open){updateRouteToll(input.consume());continue;}
            if(routeTolls.kind==1&&cityToll.bound()&&!routeTolls.paid&&playerData_.get("cityLift1")){
                routeTolls.paid=true;routeTolls.updateArt();
            }
            if(!roomFsmsDriveDialogue()){
                routeTolls.step(float(tuning::controlStep),*terrain_);
                if(routeTolls.kind==1&&cityToll.bound()&&routeTolls.paid&&!routeTolls.art.visible)
                    routeTolls.opened=true;
            }
            if(cartographer.locked()){
                updateCartographer(float(tuning::controlStep),input.consume());
                continue;
            }
            if(abilityPickup.locked()&&!abilityPickup.authoredSequence()){
                updateAbilityPickup(float(tuning::controlStep),input.consume());
                continue;
            }
            if(greenpath.introActive()){
                const auto dialogueInput=input.consume();
                if(dialogueInput.isPressed(Jump)||dialogueInput.isPressed(Attack))greenpath.advanceIntro(simulation.hero);
            }
            simulation.hero.testInvulnerable=testInvulnerable;
            if(worldQuestDialogue.locked()||jijiDoor.controlsHero()||cityCrest.controlsHero()||waterways.controlsHero()||cityToll.controlsHero()||cityLift.controlsHero()||cityTransport.locked()){simulation.hero.controlEnabled=false;simulation.hero.velocity={worldQuestDialogue.velocity(),0};}
            const unsigned beforeGeo=geo;
            const auto beforeSceneBools=sceneSave_.sceneBools;
            const auto beforeRoomFlags=sceneSave_.flags;
            const unsigned collected=coins.collectedValue;
            SimulationScope worldTiming(PerformanceSection::SimWorld);
            const auto world=uumuu.world(sceneEnemies.world(terrain_->world(),crossroadsBoss));
            worldTiming.finish();
            RoomActors actors;actors.shade=&shade;actors.contactContext=this;
            actors.geo=geoConfig_?&coins:nullptr;actors.heroBox=rules_->heroHurtbox;
            actors.spellTargets=&sceneEnemies.combat();actors.encounterCombat=monomon.guardian()?&monomon.combat():(uumuu.active()?&uumuu.combat():&greenpath.combat());
            actors.heroSimulated=!testHeroPinned_;
            actors.stalactites=stalactites.data();actors.stalactiteCount=testFreezeEnemies?0:stalactiteCount;
            actors.beforePhysics=[](void* context){auto& s=*static_cast<TutorialSession*>(context);
                if(!s.testHeroPinned_)s.terrain_->fixedMotion(float(tuning::physicsStep),s.simulation.hero,s.nails_);
                // Pinning the capture body leaves autonomous gate clocks running.
                else s.terrain_->fixedLeverMotion(float(tuning::physicsStep),s.simulation.hero);
                if(!s.testHeroPinned_)s.townLift.beforePhysics(float(tuning::physicsStep),s.simulation.hero,s.rules_->heroHurtbox);
                s.cityLiftPhysics(float(tuning::physicsStep));
                for(unsigned i=0;i<s.shadeGateCount_;++i)if(s.shadeGates_[i]<s.terrain_->shapes.size()&&(s.terrain_->shapes[s.shadeGates_[i]].id>>16)==0x5347u)
                    s.terrain_->shapes[s.shadeGates_[i]].enabled=!(s.simulation.hero.abilities.shadeDash&&s.simulation.hero.dashing);
                // A pinned capture body must not stop the wall's delayed break or mask fade.
                s.sceneWalls.update(float(tuning::physicsStep),s.simulation.hero,s.testHeroPinned_?nullptr:s.nails_);
                s.roomMasks.update(float(tuning::physicsStep),bodyBounds(s.simulation.hero.position),
                    !s.testHeroPinned_||s.testPinnedHeroTriggers);
                s.archiveShortcut.update(float(tuning::physicsStep),s.simulation.hero,s.testHeroPinned_?nullptr:s.nails_,
                    boxBounds(s.simulation.hero.position,s.rules_->heroHurtbox));};
            actors.spellGeometry=[](void* context,Rect swept,const SpiritProjectile& spell){auto& s=*static_cast<TutorialSession*>(context);s.sceneWalls.spell(swept);s.roomFsmSpellHit(swept,spell);};
            actors.afterPhysics=[](void* context){auto& s=*static_cast<TutorialSession*>(context);
                if(!s.testHeroPinned_)s.terrain_->shroomContacts(s.simulation.hero);
                if(!s.testHeroPinned_&&s.simulation.hero.superDash.flying())
                    s.roomBreakables.superDashContact(boxBounds(s.simulation.hero.position,s.rules_->heroHurtbox),s.simulation.hero.facingRight);
                s.roomBreakables.fixedUpdate(float(tuning::physicsStep),s.terrain_->world());
                if(!s.testHeroPinned_)s.rules_->supportWater(s.simulation.hero,&s.activation_);
                s.townLift.afterPhysics(s.simulation.hero);
                ++s.physicsSteps_;greenpathPhysics(context);s.sceneEnemies.fixedUpdate(float(tuning::physicsStep),s.simulation.hero,s.terrain_->world(),s.testFreezeEnemies);s.uumuu.fixedUpdate(float(tuning::physicsStep),s.simulation.hero,s.testFreezeEnemies);
                s.monomon.fixedUpdate(s.simulation.hero);s.decorEffects.fixedUpdate(float(tuning::physicsStep),s.terrain_->world());};
            simulation.updateFrame(tuning::controlStep,input,world,*heroBank_,&combat,nullptr,0,actors,coroutineDelta);
            sessionTiming.next(PerformanceSection::SimInteractions);
            if(nails_){worldSwitch.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock);if(shamanPillar.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock))decorEffects.enemyKillShake();
            if(mantisGates.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock))decorEffects.enemyKillShake();}
            if(nails_&&stagLever.update(simulation.scaledSeconds,simulation.hero,*nails_))simulation.clock.enemyKill();
            if(stagLever.takeRouteChanged())++saveRevision;
            worldSwitchVisuals.update(worldSwitch);
            if(nails_){
                townLift.update(simulation.scaledSeconds,simulation.hero,rules_->heroHurtbox,*nails_,simulation.clock);
                const auto feedback=townLift.takeLeverEvents();
                for(unsigned i=0;i<feedback.count;++i){
                    if(feedback.actions[i].kind==MineLiftLeverActionKind::ShakeCamera)
                        decorEffects.enemyKillShake();
                    if(feedback.actions[i].kind==MineLiftLeverActionKind::Hit)
                        decorEffects.nailHit(townLift.hitOrigin(),townLift.hitDepth());
                }
            }
            rules_->supportWater(simulation.hero,&activation_);
            // updateLighting below advances Lantern reveals and region tweens
            // once, using accepted hero hits rather than retained combat totals.
            // Settle this physics tick before a shop or dialogue can pause the session.
            const unsigned collectedGeo=coins.collectedValue-collected;
            if(collectedGeo){geo=std::min(9999999u,geo+collectedGeo);++saveRevision;}
            decorEffects.setView({flow.camera.x,flow.camera.y},viewportAspect_);
            {PerformanceScope timing(PerformanceSection::DecorUpdate);decorEffects.visualUpdate(simulation.scaledSeconds,world);
                roomBreakables.visualUpdate(simulation.scaledSeconds,{flow.camera.x,flow.camera.y},viewportAspect_);}
            if(sceneWalls.takeChanged()){++saveRevision;applySceneActivation();}
            if(roomMasks.takeChanged())++saveRevision;
            if(sceneActive_&&terrain_&&terrain_->takeLeverChanged()){++saveRevision;applySceneActivation();}
            if(const auto field=sceneWalls.takePlayerData())setPlayerData(field,1);
            // The source lever has no Dung Defender flag test: access is physical.
            if(!std::strcmp(sceneName(),"Waterways_05")&&!playerData_.get("waterwaysAcidDrained")&&
               nails_&&waterwaysPumpHit(simulation.hero,*nails_))
                setPlayerData("waterwaysAcidDrained",1);
            if(archiveShortcut.ready()&&setPlayerData(archive_shortcut_data::playerData,1))archiveShortcut.open(*terrain_);
            updateLighting();
            {PerformanceScope timing(PerformanceSection::SimParticles);focusEffects.update(simulation.scaledSeconds,simulation.hero);}
            {PerformanceScope timing(PerformanceSection::SimEnemies);greenpath.update(simulation.scaledSeconds,simulation.hero);}
            {PerformanceScope timing(PerformanceSection::SimParticles);heroEffects.update(simulation.scaledSeconds,simulation.hero);}
            updateWorldQuest(simulation.scaledSeconds);
        cityCrestDust.update(simulation.scaledSeconds,cityCrest.sounds(),cityCrest.y());
            const bool roomFsmOwnsServices=!roomFsms.empty()&&!enemyOnlyFsms_;
            if(!roomFsmOwnsServices){
                updateSlyShop(simulation.hero.input);
                updateRouteToll(simulation.hero.input);
            }
            updateCityGate(simulation.hero.input);
            if(cityGate.menu.open||cityGate.phase==CityGate::Phase::Insert)continue;
            if(routeTolls.menu.open)continue;
            if(slyShop.open)continue;
            if(!roomFsmOwnsServices)updateCartographer(float(tuning::controlStep),simulation.hero.input);
            if(cartographer.locked()){updateAmbient(simulation.scaledSeconds);continue;}
            geo=std::min(9999999u,geo+greenpath.geoReleased);greenpath.geoReleased=0;
            if((bossFlags_|greenpath.savedFlags())!=bossFlags_){
                ++saveRevision;bossFlags_|=greenpath.savedFlags();applySceneActivation();
            }
            {PerformanceScope timing(PerformanceSection::SimEnemies);sceneEnemies.update(simulation.scaledSeconds,simulation.hero,world,testFreezeEnemies,flow.camera);}
            if(sceneEnemies.mantis.victoryEarned())setPlayerData("defeatedMantisLords",1);
            if(sceneEnemies.brokenVessel.active()){
                const auto progress=sceneEnemies.brokenVessel.progress();
                const auto previous=BrokenVesselProgress::read(playerData_);
                if(progress.encountered!=previous.encountered||progress.killed!=previous.killed||progress.corniferLeft!=previous.corniferLeft){
                    if(progress.write(playerData_)){++saveRevision;applySceneActivation();}
                }
            }
            const auto previousUumuu=uumuuProgress;
            {PerformanceScope timing(PerformanceSection::SimEnemies);uumuu.update(simulation.scaledSeconds,simulation.hero,testFreezeEnemies);}
            if(uumuu.takeTitleRequest())areaTitle.resetUumuu();
            if(monomon.update(simulation.scaledSeconds,simulation.hero,simulation.hero.input,playerData_,hasAbility(AbilityReward::DreamNail)))++saveRevision;
            if(previousUumuu.encounteredMegaJelly!=uumuuProgress.encounteredMegaJelly||previousUumuu.defeatedMegaJelly!=uumuuProgress.defeatedMegaJelly)++saveRevision;
            if(sceneEnemies.watchers.active()){
                const auto progress=sceneEnemies.watchers.progress();
                if(progress.battleActivated!=watcherProgress.battleActivated||progress.watcherChandelier!=watcherProgress.watcherChandelier)++saveRevision;
                watcherProgress=progress;
            }
            if(geoConfig_){sceneEnemies.releaseRewards(coins);greenpath.releaseRewards(coins);}
            geo=std::min(9999999u,geo+sceneEnemies.takeGeo());
            if(nails_){PerformanceScope timing(PerformanceSection::SimParticles);geoVisuals.update(simulation.scaledSeconds,coins,simulation.hero,*nails_,nullptr,world);}
            if(sceneEnemies.takeFreeze())simulation.clock.enemyKill();
            sceneSave_.flags|=sceneEnemies.savedFlags()|greenpath.savedFlags();
            if(((beforeRoomFlags^sceneSave_.flags)&TutorialSave::falseKnightFlag)!=0)applySceneActivation();
            if(beforeRoomFlags!=sceneSave_.flags||beforeGeo!=geo||
               std::memcmp(&beforeSceneBools,&sceneSave_.sceneBools,sizeof(SceneBoolSave)))++saveRevision;
            if(nails_&&collectibles.update(simulation.hero,*nails_,geo))++saveRevision;
            // RelinquishControl ignores hero input, while message FSM listeners
            // still consume the original edges. World clocks remain scaled.
            updateAbilityPickup(simulation.scaledSeconds,abilityPickup.authoredSequence()?input.lastConsumed():simulation.hero.input);
            updateWaterways(float(tuning::controlStep),simulation.hero.input);
            // level180 CamLocks/CameraLockArea (2): source max-priority intro lock.
            flow.setEncounterCamera(sceneEnemies.mantis.locked(),MantisLords::cameraLimits(simulation.hero.position));
            // Gate admission disables hero control. Check every encounter lock
            // first so rejecting an exit never leaves the hero immobilized.
            const bool canLeave=!abilityPickup.locked()&&!greenpath.locked()&&!uumuu.locked()&&!sceneEnemies.locked()&&
                (!crossroadsBoss.locked()||crossroadsBoss.phase==BossPhase::Dormant)&&!monomon.locked();
            {PerformanceScope timing(PerformanceSection::SimFlow);flow.update(float(tuning::controlStep),simulation,world,terrain_,simulation.scaledSeconds,canLeave,heroBank_);}
            if(flow.transition&&jijiDoor.matchesGate(*flow.transition)&&playerData_.get("permadeathMode")){
                restTransition_=*flow.transition;
                std::strcpy(restTransition_.scene,"Room_Jinn");
                flow.transition=&restTransition_;
            }
            updateAmbient(simulation.scaledSeconds);
            updateRemasks();
            static const RoomGate challengePrompt=[] {
                RoomGate gate{};
                // Original level180/100; approximation: bubble offset follows the room reference.
                gate.promptPosition={30.198439f,11.3723025f};
                std::strcpy(gate.prompt,"CHALLENGE");return gate;
            }();
            doorPromptPresentation.update(simulation.scaledSeconds,
                sceneEnemies.mantis.challengeAvailable(simulation.hero.position)?&challengePrompt:flow.doorPrompt());
            arrowPrompt.update(simulation.scaledSeconds,gameplayPrompt());
            {   // The reminder belongs to the HUD, not to King's Pass: carried into another room it still ends (it froze there).
                // The places that raise reminders are Tutorial_01's only, so the hero is kept out of them here.
                PromptObservation seen;const auto& h=simulation.hero;constexpr float away=-1e6f;
                seen.hero={away,away,away+1,away+1};seen.health=h.vitals.health;seen.maxHealth=h.vitals.maxHealth;seen.soul=h.vitals.soul;
                seen.attackPressed=h.input.isPressed(Attack);seen.focusStarted=h.focus==FocusPhase::Draining;
                seen.attackDoorActive=seen.jumpDoorActive=false;seen.visitedDirtmouth=visitedDirtmouth_;
                prompts.step(float(tuning::controlStep)*simulation.clock.scale,seen);
            }
            if((monomon.locked()||uumuu.locked()||sceneEnemies.locked()||(crossroadsBoss.locked()&&crossroadsBoss.phase!=BossPhase::Dormant))&&flow.transition){
                flow.transition=nullptr;flow.phase=RoomPhase::Playing;
            }
            if(const auto* gate=monomon.transition()){flow.transition=gate;flow.phase=RoomPhase::Transition;}
            {PerformanceScope timing(PerformanceSection::SimEnemies);shade.update(simulation.scaledSeconds,simulation.hero,world);}
            if(shadePresent_&&shade.state==ShadeState::Recover){shadePresent_=false;geo=std::min(9999999u,geo+shadeGeo_);shadeGeo_=shadeHealth_=0;
                simulation.hero.vitals.maxSoul=99;++saveRevision;}
            auto& hero=simulation.hero;
            if(hero.position.y<rules_->cameraLimits.bottom-40){hero.actor=Actor::Dead;hero.vitals.health=0;flow.retryRequested=true;}
            if(hero.actor==Actor::Dead&&!deathRecorded_){
                enemyLife.resetSemiPersistent();
                deathRecorded_=true;shadePresent_=true;shadeGeo_=geo;geo=0;shadeHealth_=unsigned(std::max(1,hero.vitals.maxHealth/2));
                // Hero Death Anim (Set Shade): the Shade waits at the room's closest Shade Marker; the place of death
                // counts only in a room without one. A Colosseum or Black Egg death puts it outside.
                shadeSpawn_=hero.position;
                const char* zone=mapZoneName(sceneName());const char* shadeRoom=sceneName();
                if(zone&&!std::strcmp(zone,"COLOSSEUM")){shadeRoom="Room_Colosseum_02";shadeSpawn_={27.2f,45.6f};}
                else if(zone&&!std::strcmp(zone,"FINAL_BOSS")){shadeRoom="Room_Final_Boss_Atrium";shadeSpawn_={219,10};}
                else shade_markers::place(shadeRoom,shadeSpawn_.x,shadeSpawn_.y);
                std::snprintf(resting.saved.shadeScene,32,"%s",shadeRoom);shade.clear();++saveRevision;
            }
            if(!abilityPickup.locked())updateResting(input.lastConsumed());
            if(flow.retryRequested){
                if(resting.saved.benchScene[0])requestRestTransition(resting.saved.benchScene,"bench");
                else {restart(true);
                    hero.vitals.maxSoul=shadePresent_?66:99;flow.phase=RoomPhase::Playing;deathRecorded_=false;bindSceneShade();}
            }
        }syncEnemyLifeSave();return;
    }
    if(seconds<0||seconds>tuning::controlStep*5)++simulation.overloads;
    accumulator_+=std::clamp(seconds,0.0,tuning::controlStep*5);
    for(unsigned step=0;step<5&&accumulator_+1e-12>=tuning::controlStep;++step)
    {
        sessionTiming.next(PerformanceSection::SimSession);
        accumulator_-=tuning::controlStep;
        levelSeconds_+=tuning::controlStep*simulation.clock.scale;
        credits.advance(float(tuning::controlStep)*simulation.clock.scale);
        if(flow.phase==RoomPhase::Transition){flow.advanceTransition(float(tuning::controlStep),simulation);input.consume();continue;}
        const auto before=saved();
        std::array<bool,16> wasBroken{};
        for(unsigned i=0;i<doorCount;++i)wasBroken[i]=doors[i].broken();
        const unsigned collected=coins.collectedValue,doorHits=greatDoor.hits(),doorStage=greatDoor.stage();
        SimulationScope worldTiming(PerformanceSection::SimWorld);
        auto world=greenpath.fixture?greenpath.arenaWorld():(!sceneActive_&&crossroadsBoss.active()?crossroadsBoss.arenaWorld():terrain_->world());
        worldTiming.finish();
        floorWait_=std::max(0.0f,floorWait_-float(tuning::controlStep)*simulation.hero.scale);
        // Same latched scale consumed by Simulation::frameTime this control tick.
        plantSeconds_+=float(tuning::controlStep)*simulation.clock.scale;
        simulation.hero.testInvulnerable=testInvulnerable;
        simulation.lastDamageSource=0;
        const bool wasCollecting=furyChest.collecting();
        const bool wasInspecting=inspection.locked();
        if(worldQuestDialogue.locked()||jijiDoor.controlsHero()||cityCrest.controlsHero()||waterways.controlsHero()||cityToll.controlsHero()||cityLift.controlsHero()||cityTransport.locked()){simulation.hero.controlEnabled=false;simulation.hero.velocity={worldQuestDialogue.velocity(),0};}
        if(wasInspecting){auto& h=simulation.hero;h.controlEnabled=false;h.velocity={};}
        const float charmX=furyChest.shinyPosition().x;
        const float collectX=charmX+(simulation.hero.facingRight?-.25f:.25f);
        if(wasCollecting){
            auto& h=simulation.hero;h.controlEnabled=false;h.gravityEnabled=false;h.velocity={};
            if(furyChest.pickup()==FuryPickupPhase::Aligning)
                h.velocity.x=std::clamp((collectX-h.position.x)/float(tuning::controlStep),-6.f,6.f);
        }
        const auto previousSoulGain=simulation.hero.vitals.soulGainSerial;
        simulation.updateFrame(tuning::controlStep,input,world,*heroBank_,&combat,crawlers.data(),testFreezeEnemies?0:crawlerCount,
                               {buzzers.data(),testFreezeEnemies?0:buzzerCount,stalactites.data(),testFreezeEnemies?0:stalactiteCount,geoConfig_?&coins:nullptr,rules_->heroHurtbox,this,presentationPhysics,testFreezeEnemies?nullptr:&shade,!testHeroPinned_,&greenpath.combat()},coroutineDelta);
        sessionTiming.next(PerformanceSection::SimInteractions);
        if(nails_){
            if(worldSwitch.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock))++saveRevision;
            if(shamanPillar.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock))decorEffects.enemyKillShake();
            if(mantisGates.update(simulation.scaledSeconds,simulation.hero,*nails_,simulation.clock))decorEffects.enemyKillShake();
        }
        if(nails_&&stagLever.update(simulation.scaledSeconds,simulation.hero,*nails_))simulation.clock.enemyKill();
        if(stagLever.takeRouteChanged())++saveRevision;
        worldSwitchVisuals.update(worldSwitch);
        if(nails_&&collectibles.update(simulation.hero,*nails_,geo))++saveRevision;
        if(crossroadsBoss.active()){
            {PerformanceScope timing(PerformanceSection::SimEnemies);crossroadsBoss.update(simulation.scaledSeconds);}
            const auto previousBossFlags=bossFlags_;
            bossFlags_=crossroadsBoss.savedFlags();
            if(previousBossFlags!=bossFlags_)applySceneActivation();
            Vec2 origin;
            if(geoConfig_&&crossroadsBoss.takeGruzGeo(origin))coins.spawnReward(0,0,2,origin);
        }
        if(greatDoor.hits()>doorHits)
        {
            // Scene Transform 5674 through parents 5677/6759 (source build 22529139).
            constexpr Vec2 self{190.48000015f,68.42000008f};
            constexpr float depth=.61f;
            // Approximation: use the hero anchor for the FSM's nail Damager
            // transform. The source spawn action adds its own +1 X offset.
            decorEffects.greatDoorHit(self,simulation.hero.position,depth,simulation.hero.nail.direction,world);
            if(greatDoor.stage()>doorStage)
                decorEffects.greatDoorBreak(self,depth,greatDoor.stage()==1?GreatDoorBreakStage::Break1:GreatDoorBreakStage::Break2,world);
            else if(greatDoor.activated())
                decorEffects.greatDoorBreak(self,depth,GreatDoorBreakStage::Final,world);
        }
        for(unsigned i=0;i<doorCount;++i)if(!wasBroken[i]&&doors[i].broken())
            decorEffects.ownerBreak(rules_->doors[i].owner,simulation.hero.nail.direction,world);

        {PerformanceScope timing(PerformanceSection::SimEnemies);greenpath.update(simulation.scaledSeconds,simulation.hero);}
        if((bossFlags_|greenpath.savedFlags())!=bossFlags_){
            ++saveRevision;bossFlags_|=greenpath.savedFlags();applySceneActivation();
        }
        geo=std::min(9999999u,geo+greenpath.geoReleased);greenpath.geoReleased=0;
        if(geoConfig_)greenpath.releaseRewards(coins);
        {PerformanceScope timing(PerformanceSection::SimEnemies);enemyC.update(simulation.scaledSeconds,simulation.hero,world);}
        for(unsigned i=0;i<enemyC.dropCount;++i)if(geoConfig_){const auto& d=enemyC.drops[i];
            if(d.kind==EnemyCKind::BroodingMawlek){coins.spawn(d.count,JournalEnemy::Crawler,d.position);continue;}
            const auto kind=d.kind==EnemyCKind::Hatchling?EnemyRewardKind::Hatchling:
                d.kind<=EnemyCKind::AspidMother?EnemyRewardKind(unsigned(EnemyRewardKind::Bully)+unsigned(d.kind)):EnemyRewardKind::Count;
            enemyCRewards_.push(kind,d.position,enemyC.actors[d.actor].scaleX);
        }
        enemyC.dropCount=0;
        if(geoConfig_)enemyCRewards_.release(coins);
        {PerformanceScope timing(PerformanceSection::SimParticles);heroEffects.update(simulation.scaledSeconds,simulation.hero);}
        {PerformanceScope timing(PerformanceSection::SimParticles);focusEffects.update(simulation.scaledSeconds,simulation.hero);}
        grass.update(simulation.scaledSeconds,simulation.hero,*nails_,decorEffects,world);
        if(!sceneActive_){PerformanceScope timing(PerformanceSection::SimParticles);contactEffects.update(simulation.scaledSeconds,simulation.hero.contacts,decorEffects,world);}
        {PerformanceScope timing(PerformanceSection::SimParticles);stalactiteVisuals.advance(simulation.scaledSeconds,stalactites.data(),stalactiteCount,&decorEffects,world,presentationTime());}
        decorEffects.setView({flow.camera.x,flow.camera.y},viewportAspect_);
        {PerformanceScope timing(PerformanceSection::DecorUpdate);decorEffects.visualUpdate(simulation.scaledSeconds,world);}
        const Vec2 chipCamera=emitterCamera?*emitterCamera:Vec2{flow.camera.x,flow.camera.y};
        {PerformanceScope timing(PerformanceSection::SimParticles);geoVisuals.update(simulation.scaledSeconds,coins,simulation.hero,*nails_,&decorEffects,world,&chipCamera);}
        healthCocoon.update(simulation.scaledSeconds,simulation.hero,*nails_,
                            healthCocoonBreakEffect,healthCocoonEffectContext);
        if(healthCocoon.broken()&&!healthScuttlers.spawned()){
            for(const auto id:healthCocoon.disabledColliders())terrain_->setEnabled(id,false);
            healthScuttlers.spawn(healthCocoon.visual().position,healthCocoon.visual().depth);
        }
        healthScuttlers.update(simulation.scaledSeconds,simulation.hero,*nails_,&decorEffects);
        {
            auto& h=simulation.hero;const auto& c=furyChest.config();
            const auto overlaps=[](Rect a,Rect b){return a.left<b.right&&a.right>b.left&&a.bottom<b.top&&a.top>b.bottom;};
            const Rect hero=bodyBounds(h.position);
            FuryChestInput request;
            request.nailHit=h.nail.hitbox&&nailOverlaps(h,nails_->shapes[nailVariant(h.nail)],c.nailBounds);
            if(furyChest.phase()==FuryChestPhase::Opened){
                request.nailHit=false;
                for(unsigned side=0;side<2;++side)if(h.nail.hitbox&&nailOverlaps(h,nails_->shapes[nailVariant(h.nail)],c.openedSides[side])){
                    request.nailHit=true;request.openedSide=side;break;
                }
            }
            request.heroPosition=request.nailPosition=h.position;request.direction=h.nail.direction;
            request.heroRange=overlaps(hero,c.heroRange);request.inspectRange=overlaps(hero,furyChest.inspectRange());
            request.grounded=h.contacts.ground;request.inspect=std::abs(h.input.y)>.5f;
            request.button=(h.input.pressed&(Jump|Attack|Focus|Dash))!=0;
            request.damaged=combat.events.tookDamage!=0||h.actor==Actor::Dead;
            request.aligned=std::abs(h.position.x-collectX)<.05f;
            const auto tinks=furyChest.tinkSerial(),opens=furyChest.openSerial();
            furyChest.update(simulation.scaledSeconds,request);
            if(furyChest.tinkSerial()!=tinks&&request.direction!=Strike::Down)h.reactToNailContact(request.direction);
            if(furyChest.openSerial()!=opens){
                decorEffects.enemyKillShake();
                const auto& chest=furyChest.config().parts[static_cast<unsigned>(FuryPart::Chest)];
                decorEffects.nailHit(chest.position,chest.depth);
            }
            if(furyChest.collecting()){
                h.controlEnabled=false;h.gravityEnabled=false;h.velocity={};h.focus=FocusPhase::None;h.nail={};
                const char* clip=furyChest.pickup()==FuryPickupPhase::Aligning?"Run":furyChest.pickup()==FuryPickupPhase::Lowering?"Collect Normal 1":
                    furyChest.pickup()==FuryPickupPhase::Raising?"Collect Normal 3":"Collect Normal 2";
                simulation.animator.overrideClip=heroBank_->find(clip);
                simulation.animator.player.play(simulation.animator.overrideClip);
            }else {simulation.animator.overrideClip=nullptr;
                if(wasCollecting&&!request.damaged){h.controlEnabled=true;h.gravityEnabled=true;}
            }
        }
        {
            auto& h=simulation.hero;
            const unsigned serial=inspection.serial();
            const bool can=h.controlEnabled&&h.inputEnabled&&h.contacts.ground&&!h.nail.active&&!h.dashing&&
                h.actor!=Actor::Dead&&h.actor!=Actor::Damage&&h.actor!=Actor::HardLanding&&!furyChest.collecting();
            inspection.step(simulation.scaledSeconds,{bodyBounds(h.position),can,h.input.y>.6f,h.input.isPressed(Down),
                (h.input.pressed&(Jump|Attack|Focus))!=0,combat.events.tookDamage!=0||h.actor==Actor::Dead},prompts);
            if(inspection.serial()!=serial)roomAmbient.inspect(inspection.owner());
            if(inspection.locked()){
                h.controlEnabled=false;h.velocity={};h.focus=FocusPhase::None;h.nail={};
                h.jumpQueued=h.dashQueued=h.attackQueued=-1;h.lookTime=0;
                const auto* clip=heroBank_->find(inspection.phase()==InspectionPhase::TurnBack?"TurnFromBG":"TurnToBG");
                simulation.animator.overrideClip=clip;
                simulation.animator.player.play(clip);
            }else if(wasInspecting){
                simulation.animator.overrideClip=nullptr;
                if(h.actor!=Actor::Dead)h.controlEnabled=true;
            }
        }
        updateWorldQuest(simulation.scaledSeconds);
        cityCrestDust.update(simulation.scaledSeconds,cityCrest.sounds(),cityCrest.y());
        nailInteractions.update(simulation.scaledSeconds,simulation.hero,*nails_,
            furyChest.prompt()?2550:inspection.promptOwner(),&decorEffects);
        if(geoConfig_)
        {
            geo=std::min(9999999u,geo+coins.collectedValue-collected);
        }
        updateLighting();
        updateAreaTitle(float(tuning::controlStep)*simulation.clock.scale);
        const auto b=bodyBounds(simulation.hero.position);
        const auto& h=simulation.hero;
        // Source reminder FSMs are children of Tute Door 1 and Tute Door 5.
        // Converted door order also defines save bits, not source ownership.
        const auto reminderDoorActive=[&](unsigned owner){
            for(unsigned i=0;i<doorCount;++i)
                if(rules_->doors[i].owner==owner)return !doors[i].broken();
            return false;
        };
        prompts.step(float(tuning::controlStep)*simulation.clock.scale,
            {{b.left,b.bottom,b.right,b.top},h.position.x,h.vitals.health,h.vitals.maxHealth,h.vitals.soul,
             combat.events.tookDamage!=0,h.vitals.soulGainSerial!=previousSoulGain,h.input.isPressed(Attack),
             // The Knight's Spell Control FSM sets the phase outside this step: an edge would be missed (the hint stayed).
             h.focus==FocusPhase::Draining,
             reminderDoorActive(2208),reminderDoorActive(3359),visitedDirtmouth_});
        flow.progress.hits+=combat.events.tookDamage;flow.progress.kills+=combat.events.zeroHP;combat.events={};
        for(unsigned i=0;i<doorCount;++i)if(doors[i].broken())flow.progress.broken |= 1u<<i;
        const bool wasCollapsed=flow.progress.collapsed;
        {PerformanceScope timing(PerformanceSection::SimFlow);flow.update(tuning::controlStep,simulation,world,terrain_,simulation.scaledSeconds,
                    !greenpath.locked()&&!crossroadsBoss.active(),heroBank_);}
        doorPromptPresentation.update(simulation.scaledSeconds,flow.doorPrompt());
        arrowPrompt.update(simulation.scaledSeconds,gameplayPrompt());
        if(crossroadsBoss.active()){
            flow.camera={40,crossroadsBoss.floorCollapsed()?0.f:6.f};
            if(simulation.hero.actor!=Actor::Dead){flow.phase=RoomPhase::Playing;flow.transition=nullptr;}
        }
        roomDynamics.observeCrumble(flow.crumbling(),flow.progress.collapsed);
        if(!wasCollapsed&&flow.progress.collapsed)decorEffects.ownerBreak(318,Strike::Down,terrain_->world());
        const auto oldFallCues=initialFall.cues();
        initialFall.update(flow.phase,float(tuning::controlStep)*simulation.clock.scale);
        if(initialFall.cues()[0]!=oldFallCues[0])decorEffects.initialFall(false,simulation.hero.position,world);
        if(initialFall.cues()[1]!=oldFallCues[1])decorEffects.initialFall(true,simulation.hero.position,world);
        if(flow.phase==RoomPhase::Dead){
            if(!death.active()){
                enemyLife.resetSemiPersistent();
                death.begin(simulation.hero,*heroBank_);decorEffects.enemyKillShake();
                // Native Animators/ParticleSystems sample the activation frame
                // before FreezeMoment takes effect. Its physics callback has
                // already run, so give the newly active presentation that sample.
                death.fixedUpdate(simulation.scaledSeconds,world);
            }
            death.update(simulation.scaledSeconds);
        }
        if(shadeConfig_){
            if(!testFreezeEnemies){PerformanceScope timing(PerformanceSection::SimEnemies);shade.update(simulation.scaledSeconds,simulation.hero,world);}
            if(shadePresent_&&shade.state==ShadeState::Recover){
                shadePresent_=false;geo=std::min(9999999u,geo+shadeGeo_);shadeGeo_=shadeHealth_=0;
                simulation.hero.vitals.maxSoul=99;
            }
            if(simulation.hero.actor==Actor::Dead&&!deathRecorded_){
                deathRecorded_=true;shadePresent_=true;shadeGeo_=geo;geo=0;
                shadeHealth_=unsigned(std::max(1,simulation.hero.vitals.maxHealth/2));
                shadeSpawn_=shadeConfig_->spawnPosition(simulation.hero.position);
                std::strcpy(resting.saved.shadeScene,"Tutorial_01");
                simulation.hero.vitals.maxSoul=66;simulation.hero.vitals.soul=simulation.hero.vitals.reserve=0;
                shade.clear();
            }
        }
        if(graphicsProfile().ambientParticles){PerformanceScope timing(PerformanceSection::AmbientUpdate);
            ambientParticles.update(simulation.scaledSeconds,emitterCamera?*emitterCamera:Vec2{flow.camera.x,flow.camera.y});}
        for(unsigned i=0;i<doorCount;++i)if(wasBroken[i])
            doorFade_[i]=std::min(rules_->doors[i].fadeSeconds,doorFade_[i]+float(tuning::controlStep)*simulation.hero.scale);
        for(unsigned i=0;i<rules_->reveals.size();++i)
        {
            const auto& reveal=rules_->reveals[i];auto& elapsed=revealFade_[i];
            if(elapsed>=0)elapsed=std::min(reveal.seconds,elapsed+float(tuning::controlStep)*simulation.hero.scale);
            else if(!testHeroPinned_||testPinnedHeroTriggers)for(const auto trigger:reveal.triggers)
                if(roomOverlap(bodyBounds(simulation.hero.position),trigger)){elapsed=0;break;}
        }
        for(unsigned i=0;i<rules_->secrets.size();++i)
        {
            const auto& secret=rules_->secrets[i];
            if(secretActivate_[i]>=0)secretActivate_[i]=std::min(secretReload_[i]?secret.reloadSeconds:secret.discoverySeconds,
                secretActivate_[i]+float(tuning::controlStep)*simulation.hero.scale);
            if(!(secretFlags&secret.saveFlag)&&(!testHeroPinned_||testPinnedHeroTriggers)&&
               roomOverlap(bodyBounds(simulation.hero.position),secret.trigger))
            {secretFlags|=secret.saveFlag;++secretCues[i];secretActivate_[i]=0;}
        }
        updateRemasks();
        const char* forced=flow.phase==RoomPhase::InitialLand||flow.phase==RoomPhase::InitialFlock?"Super Hard Land":
                           flow.phase==RoomPhase::InitialGetUp?"Collect Normal 3":
                           flow.phase==RoomPhase::Waking?"Wake Up Ground":flow.phase==RoomPhase::HazardWake?"Hazard Respawn":nullptr;
        if(forced){flow.presentation.play(heroBank_->find(forced));flow.presentation.advance(tuning::controlStep*simulation.hero.scale);}
        else flow.presentation={};
        if(greatDoorConfig_)
        {
            greatDoor.update(tuning::controlStep*simulation.hero.scale);
            if(greatDoor.transitionRequested())
            {flow.transition=&greatDoorExit_;flow.phase=RoomPhase::Transition;simulation.hero.controlEnabled=false;}
        }
        const auto mushroomHits=conditionalEvents.mushroomHitSerial;
        const auto grimmkinHits=conditionalEvents.health.hits;
        const bool conditionalWasLocked=conditionalEvents.locked();
        const auto conditionalBefore=conditionalEvents.saved();
        conditionalEvents.update(simulation.scaledSeconds,simulation.hero,*nails_,testFreezeEnemies);
        const auto& conditionalAfter=conditionalEvents.saved();
        if(conditionalBefore.mrMushroomState!=conditionalAfter.mrMushroomState||
           conditionalBefore.flags!=conditionalAfter.flags||
           conditionalBefore.grimmChildLevel!=conditionalAfter.grimmChildLevel||
           conditionalBefore.flamesCollected!=conditionalAfter.flamesCollected||
           conditionalBefore.flamesRequired!=conditionalAfter.flamesRequired||
           conditionalBefore.nailSmithUpgrades!=conditionalAfter.nailSmithUpgrades)applySceneActivation();
        if(conditionalEvents.mushroomHitSerial!=mushroomHits){
            auto origin=conditionalEvents.mushroomPosition;origin.y-=.5f;
            decorEffects.nailHit(origin);
        }
        if(conditionalEvents.health.hits!=grimmkinHits){
            const auto& h=simulation.hero;const auto nail=nailPoint(h,nails_->shapes[nailVariant(h.nail)],{});
            const auto origin=conditionalEvents.grimmkinPosition;
            decorEffects.enemyNailHit({(origin.x+nail.x)*.5f,(origin.y+nail.y)*.5f},h.nail.direction);
        }
        if(conditionalEvents.locked())simulation.animator.overrideClip=heroBank_->find("LookUp");
        else if(conditionalWasLocked)simulation.animator.overrideClip=nullptr;
        if(flow.transition)healthScuttlers.unload(simulation.hero.vitals);
        const auto after=saved();
        if(before.broken!=after.broken||before.flags!=after.flags||before.geo!=after.geo||
           before.crawlerKills!=after.crawlerKills||before.buzzerKills!=after.buzzerKills||
           before.shadePresent!=after.shadePresent||before.shadeGeo!=after.shadeGeo||
           before.shadeX!=after.shadeX||before.shadeY!=after.shadeY||before.shadeHealth!=after.shadeHealth||before.conditional!=after.conditional)++saveRevision;
        if(flow.retryRequested){
            if(resting.saved.benchScene[0])requestRestTransition(resting.saved.benchScene,"bench");
            else restart(true);
            input.clear();break;}
    }
    syncEnemyLifeSave();
}
void TutorialSession::syncEnemyLifeSave()
{
    if(enemyLifeRevision_!=enemyLife.revision()){
        enemyLifeRevision_=enemyLife.revision();++saveRevision;
    }
}
void TutorialSession::presentPlants()
{
    plants.present(plantSeconds_,flow.camera.x,flow.camera.y);
    roomDynamics.present(plantSeconds_,flow.camera.x,flow.camera.y,presentationTime());
    roomFsmAnimation.present(plantSeconds_,roomFsms);plantSeconds_=0;
}
TutorialSave TutorialSession::saved() const
{
    SimulationScope timing(PerformanceSection::SimSnapshot);
    if(sceneActive_){auto s=sceneSave_;std::memcpy(s.dreamReturnScene,dreamReturnScene_,32);s.enemyDeaths=enemyLife.snapshot();s.playerData=playerData_;s.cartography=cartographer.progress;s.watcherProgress=watcherProgress;s.uumuuProgress=uumuuProgress;s.geo=geo;s.charms=charmInventory;s.resting=resting.saved;s.collectibles=collectibles.saved();s.conditional=conditionalEvents.saved();s.shadePresent=shadePresent_;s.shadeGeo=shadeGeo_;s.shadeX=shadeSpawn_.x;s.shadeY=shadeSpawn_.y;s.shadeHealth=shadeHealth_;s.flags=(s.flags&~TutorialSave::abilityFlags)|abilityFlags_|bossFlags_|greenpath.savedFlags();if(s.playerData.get("openedCityGate"))s.flags&=~TutorialSave::cityCrestFlag;return s;}
    TutorialSave save{flow.progress.broken,(floorBroken?1u:0u)|(flow.progress.collapsed?2u:0u)|(greatDoor.activated()?4u:0u)|furyChest.flags()|prompts.savedFlags()|credits.savedFlags()|(areaTitle.visitedCrossroads()?AreaTitle::visitedCrossroadsFlag:0u)|secretFlags|bossFlags_,geo,crawlerJournalKills,buzzerJournalKills,shadePresent_?1u:0u,shadeGeo_,shadeSpawn_.x,shadeSpawn_.y,shadeHealth_,conditionalEvents.saved()};
    std::memcpy(save.dreamReturnScene,dreamReturnScene_,32);
    save.enemyDeaths=enemyLife.snapshot();save.sceneBools=sceneSave_.sceneBools;save.playerData=playerData_;save.cartography=cartographer.progress;save.watcherProgress=watcherProgress;save.uumuuProgress=uumuuProgress;save.charms=charmInventory;save.collectibles=collectibles.saved();save.flags|=abilityFlags_;std::memcpy(save.gate,sceneSave_.gate,32);save.resting=resting.saved;if(save.playerData.get("openedCityGate"))save.flags&=~TutorialSave::cityCrestFlag;return save;
}
void TutorialSession::requestRestTransition(const char* scene,const char* entry){
    restTransition_={};std::snprintf(restTransition_.scene,32,"%s",scene);std::snprintf(restTransition_.entry,32,"%s",entry);
    flow.transition=&restTransition_;flow.phase=RoomPhase::Transition;
}
void TutorialSession::bindSceneShade(){
    shade.clear();objects[0]={};objects[0].colliderEnabled=false;
    if(shadePresent_&&shadeConfig_&&!std::strcmp(resting.saved.shadeScene,sceneName()))
        shade.bind(*shadeConfig_,shadeBank_,objects[0],shadeSpawn_,int(shadeHealth_)*simulation.hero.nailDamage,random_);
    roomBreakables.bind(roomBreakables.bank(),*terrain_,objects.data()+1,unsigned(objects.size()-1),this,roomBreakableHit,roomBreakableLanding);
    combat.bind(objects.data(),1+roomBreakables.count()+stalactiteCount,nails_);
}
bool TutorialSession::bindSceneBreakables(const char* root)
{
    char path[384];std::snprintf(path,sizeof(path),"%s/scenes/%s/breakables.bin",root,sceneName());
    RoomBreakableBank bank;
    // Older packages predate HKB2. New room regeneration always writes a bank,
    // including an empty one; a present but corrupt bank must fail admission.
    if(auto* file=std::fopen(path,"rb")){std::fclose(file);if(!bank.load(path))return false;}
    if(!roomBreakables.bind(bank,*terrain_,objects.data()+1,unsigned(objects.size()-1),this,roomBreakableHit,roomBreakableLanding))return false;
    decorEffects.clearRoomEffects();
    std::snprintf(path,sizeof(path),"%s/scenes/%s/room-breakable-fx.bin",root,sceneName());
    if(decorEffects.ready())if(auto* effects=std::fopen(path,"rb")){
        std::fclose(effects);
        char artwork[384];std::snprintf(artwork,sizeof(artwork),"%s/scenes/%s/%svisual.bin",root,sceneName(),graphicsProfile().roomPrefix);
        auto* visual=std::fopen(artwork,"rb");if(!visual)return false;
        char magic[4]{};unsigned header[4]{};
        const bool valid=std::fread(magic,1,4,visual)==4&&!std::memcmp(magic,"HKR",3)&&
            std::fread(header,4,4,visual)==4;
        std::fclose(visual);
        if(!valid||!decorEffects.loadRoomEffects(path,header[1]))return false;
    }
    return combat.bind(objects.data(),1+roomBreakables.count(),nails_);
}
bool TutorialSession::bindGreenpathStalactites(const char* path)
{
    RoomEntityBank bank;
    if(std::strcmp(sceneName(),"Fungus1_28")||!bank.load(path)||bank.buzzerCount||
       bank.stalactiteCount!=greenpathStalactiteOwners.size())return false;
    if(!checkNativeRoomOwners(greenpathStalactiteOwners.begin(),greenpathStalactiteOwners.end()))return false;
    const unsigned offset=1+roomBreakables.count();
    if(offset+bank.stalactiteCount>objects.size())return false;
    for(unsigned index=0;index<bank.stalactiteCount;++index)
        if(!stalactites[index].bind(bank.stalactites[index],objects[offset+index]))return false;
    stalactiteCount=bank.stalactiteCount;
    return combat.bind(objects.data(),offset+stalactiteCount,nails_);
}
void TutorialSession::roomBreakableHit(void* context,const RoomBreakableConfig& config,unsigned slot,const NailHit& hit)
{
    auto& session=*static_cast<TutorialSession*>(context);
    for (auto owner : config.disable) session.roomFsms.setActive(owner, false);
    if(config.infectedBurst){
        for(auto owner:config.activate)session.roomFsms.setActive(owner,true);
        if(config.animator)session.roomFsms.setAnimatorEnabled(config.animator,false);
        auto spatter=[&](Vec2 origin){session.roomFsms.infectedBreakBlood(origin.x,origin.y,config.spatterCount,config.spatterRange);};
        if(config.spatterOrigins.empty())spatter(config.origin);
        else for(auto origin:config.spatterOrigins)spatter(origin);
        return;
    }
    session.decorEffects.roomHit(config,slot,hit,session.simulation.hero.position,session.terrain_->world());
}
void TutorialSession::roomBreakableLanding(void* context,unsigned owner,Vec2 point)
{
    static_cast<TutorialSession*>(context)->decorEffects.roomLanding(owner,point);
}
void TutorialSession::updateResting(const Input& command){
    // FSM1077 owns the Crossroads bell until its toll completes. Do not let
    // the generic Resting adapter open the travel menu on the same UP press.
    if(stagToll.bound()&&!std::strcmp(sceneName(),"Crossroads_47")&&stagToll.blocksResting())return;
    const bool roomFsmBench=roomFsms.hasNamedBench();
    const auto equipped=resting.saved.equippedCharms;
    const bool wasSitting=resting.sitting;
    unsigned blockedStations=stagToll.bound()&&!std::strcmp(sceneName(),"Crossroads_47")&&
        stagToll.phase()!=StagStationToll::Phase::Open?1u<<StagStationToll::station:0;
    if(stagLever.blocksResting())blockedStations|=1u<<StagStationLever::station;
    if(roomFsmsDriveStag())blockedStations=~0u;
    if(resting.update(command,simulation.hero,rules_->restPoints,sceneName(),simulation.scaledSeconds,&geo,&playerData_,blockedStations,roomFsmBench))++saveRevision;
    if(!wasSitting&&resting.sitting){
        enemyLife.resetSemiPersistent();
        if(cartographer.progress.mapVisited())++saveRevision;
    }
    if(equipped!=resting.saved.equippedCharms){syncRestCharms(true);charmInventory.apply(simulation.hero);}
    // Release only the seated pose; other interactions own their overrides.
    if(resting.sitting){
        // Bench FSM: "Sit" plays once on arrival, then the seated loop "Sit Idle".
        // Older hero packages without these clips keep the standing idle pose.
        const Clip* intro=heroBank_->find("Sit");
        const Clip* seated=heroBank_->find("Sit Idle");
        if(!seated)seated=heroBank_->find("Idle");
        const Clip* current=simulation.animator.overrideClip;
        const bool introPlaying=intro&&(!wasSitting||(current==intro&&!simulation.animator.player.complete));
        const Clip* next=introPlaying?intro:seated;
        simulation.animator.overrideClip=next;
        if(next)simulation.animator.player.play(next,0,next!=current);
        simulation.hero.velocity={};
    }else if(wasSitting||simulation.animator.overrideClip){
        // Stand-up: the bench FSM plays "Get Off" once, then control returns to the hero.
        // Older hero packages without the clip return to the standing pose at once.
        const Clip* getOff=heroBank_->find("Get Off");
        const Clip* current=simulation.animator.overrideClip;
        if(wasSitting&&getOff){simulation.animator.overrideClip=getOff;simulation.animator.player.play(getOff,0,true);}
        else if(current==getOff&&simulation.animator.player.complete)simulation.animator.overrideClip=nullptr;
        else if(wasSitting)simulation.animator.overrideClip=nullptr;
    }
    if(const int station=resting.takeTravel();station>=0)requestRestTransition(stagStations[station].scene,"stag");
}
void TutorialSession::applyAbilities()
{
    simulation.hero.abilities.vengefulSpirit=hasAbility(AbilityReward::VengefulSpirit);
    simulation.hero.abilities.shadeSoul=hasAbility(AbilityReward::ShadeSoul);
    simulation.hero.abilities.dash=hasAbility(AbilityReward::MothwingCloak);
    simulation.hero.abilities.wallJump=hasAbility(AbilityReward::MantisClaw);
    simulation.hero.abilities.doubleJump=hasAbility(AbilityReward::MonarchWings);
    simulation.hero.abilities.superDash=hasAbility(AbilityReward::CrystalHeart);
    simulation.hero.abilities.acidArmour=hasAbility(AbilityReward::IsmasTear);
    simulation.hero.abilities.shadeDash=hasAbility(AbilityReward::ShadeCloak);
    if(abilityPickup.kind!=AbilityPickup::Kind::None&&!abilityPickup.trinketSequence())
        abilityPickup.collected=hasAbility(abilityPickup.reward());
}
void TutorialSession::syncRestCharms(bool fromRest)
{
    auto next=charmInventory;
    if(fromRest){
        for(unsigned i=0;i<13;++i)if(const auto id=legacyCharmIds[i]){
            const auto bit=charmBit(id);
            if(resting.saved.ownedCharms&(1u<<i))next.owned|=bit;
            if(resting.saved.equippedCharms&(1u<<i))next.equipped|=bit;else next.equipped&=~bit;
        }
        if(next.valid())charmInventory=next;
    }
    for(unsigned i=0;i<13;++i)if(const auto id=legacyCharmIds[i]){
        const auto bit=1u<<i;
        resting.saved.ownedCharms=(resting.saved.ownedCharms&~bit)|(charmInventory.has(id)?bit:0);
        resting.saved.equippedCharms=(resting.saved.equippedCharms&~bit)|(charmInventory.wears(id)?bit:0);
    }
}
bool TutorialSession::hasAbility(AbilityReward reward) const
{
    if(reward==AbilityReward::DreamNail)return (conditionalEvents.saved().flags&ConditionalSave::DreamNail)!=0;
    if(const auto* source=traversalReward(reward))return collectibles.saved().contains(source->sourceId);
    if(reward==AbilityReward::VengefulSpirit)return (abilityFlags_&TutorialSave::vengefulSpiritFlag)!=0||hasAbility(AbilityReward::ShadeSoul);
    if(reward==AbilityReward::MothwingCloak)return (abilityFlags_&TutorialSave::mothwingCloakFlag)!=0;
    return false;
}
bool TutorialSession::collectAbility(AbilityReward reward)
{
    if(hasAbility(reward))return false;
    // The original Shiny Item is disabled until Hornet's saved defeat.  Keep
    // the same invariant for direct callers as for the room pickup flow;
    // otherwise a test or scripted caller could grant dash before the fight.
    if(reward==AbilityReward::MothwingCloak&&
       !(bossFlags_&TutorialSave::hornetFlag)&&!playerData_.get("hornet1Defeated"))return false;
    const auto previousPlayerData=playerData_;
    // Shiny Control Dash / Walljump and Mines_31 Prompt also update Cornifer
    // progression and the separate permission flags. Ownership itself stays
    // in the existing ability ledger, exposed through applySceneActivation.
    auto pickupPlayerData=playerData_;
    const char* permission=nullptr;const char* cornifer=nullptr;
    switch(reward){
    case AbilityReward::MothwingCloak:permission="canDash";cornifer="corn_greenpathLeft";break;
    case AbilityReward::MantisClaw:permission="canWallJump";cornifer="corn_fungalWastesLeft";break;
    case AbilityReward::CrystalHeart:cornifer="corn_minesLeft";break;
    default:break;
    }
    if(reward==AbilityReward::CrystalHeart){
        const int bretta=pickupPlayerData.get("brettaState");
        if(bretta==std::numeric_limits<int>::max()||!pickupPlayerData.set("brettaState",bretta+1))return false;
    }
    if((permission&&!pickupPlayerData.set(permission,1))||
       (cornifer&&!pickupPlayerData.set(cornifer,1)))return false;
    const auto refresh=[&](){
        applyAbilities();applySceneActivation();
        return !terrain_||sceneEnemies.updateActivation(activation_,terrain_->world());
    };
    const auto rollbackActivation=[&](){playerData_=previousPlayerData;refresh();};
    if(reward==AbilityReward::DreamNail){
        conditionalEvents.setDreamNailOwned(true);
        if(!refresh()){
            conditionalEvents.setDreamNailOwned(false);rollbackActivation();return false;
        }
        ++saveRevision;return true;
    }
    if(const auto* source=traversalReward(reward)){
        if(!collectibles.remember(source->sourceId))return false;
        playerData_=pickupPlayerData;
        if(!refresh()){
            collectibles.undoRemember(source->sourceId);rollbackActivation();return false;
        }
        if(const auto* checkpoint=source->checkpoint){
            std::snprintf(resting.saved.benchScene,sizeof(resting.saved.benchScene),"%s",source->scene);
            resting.saved.benchX=checkpoint->position.x;resting.saved.benchY=checkpoint->position.y;
        }
        ++saveRevision;return true;
    }
    if(reward!=AbilityReward::VengefulSpirit&&reward!=AbilityReward::MothwingCloak)return false;
    const unsigned flag=reward==AbilityReward::VengefulSpirit?TutorialSave::vengefulSpiritFlag:TutorialSave::mothwingCloakFlag;
    if(abilityFlags_&flag)return false;
    const auto previousSceneBools=sceneSave_.sceneBools;
    // PersistentBoolItem level132-5439 uses this identity when Shiny Item
    // finishes its pickup. Keep exported artwork and the native reward in sync.
    if(reward==AbilityReward::MothwingCloak&&
       !sceneSave_.sceneBools.set(SceneBoolSave::key("Fungus1_04","Shiny Item")))return false;
    if(reward==AbilityReward::MothwingCloak)playerData_=pickupPlayerData;
    if(reward==AbilityReward::VengefulSpirit){
        // Crossroads_ShamanTemple level76-14190 / Set Respawns. Publish both
        // named fields with the ability; a full table must not grant half a reward.
        auto next=playerData_;
        if(!next.set("hasSpell",1)||!next.set("fireballLevel",1))return false;
        playerData_=next;
    }
    abilityFlags_|=flag;
    if(!refresh()){
        sceneSave_.sceneBools=previousSceneBools;abilityFlags_&=~flag;rollbackActivation();
        return false;
    }
    if(reward==AbilityReward::VengefulSpirit&&!std::strcmp(sceneName(),shamanquest::scene)){
        // Fall14190 / Set Respawns sets both markers before SaveGame. Publish
        // only after the inventory/activation transaction has succeeded. A
        // generic ability fixture outside this room is not this source callback.
        std::snprintf(resting.saved.benchScene,sizeof(resting.saved.benchScene),"%s",shamanquest::scene);
        resting.saved.benchX=shamanquest::checkpoint.x;resting.saved.benchY=shamanquest::checkpoint.y;
        flow.hazardMarker=shamanquest::hazard;flow.hazardRight=shamanquest::facingRight;
    }
    ++saveRevision;
    return true;
}
// Mosquito Summon (Room_Fungus_Shaman arena waves) creates the Mosquito prefab, sharedassets27 GameObject 718.
std::uint32_t TutorialSession::RoomFsmBridge::createEnemy(const char* asset,std::uint32_t path,float x,float y)
{
    if(!asset||std::strcmp(asset,"sharedassets27.assets")||(path!=718&&path!=795))return 0;
    const std::uint32_t h=0x40000000u+unsigned(summoned.size());
    summoned.push_back({h,unsigned(GreenpathKind::Squit),x,y,false});
    return h;
}
bool TutorialSession::RoomFsmBridge::enemyActive(std::uint32_t handle,bool on)
{
    for(auto& e:summoned)if(e.handle==handle){
        if(on&&!e.spawned)e.spawned=s->greenpath.spawnOwned(GreenpathKind(e.kind),{e.x,e.y},handle);
        return true;}
    // Scene enemy bodies follow the object, but the authored action still activates the room object itself.
    if(s->terrain_){
        auto* object=s->roomFsms.sharedObject(handle);
        const auto owner=object?object->owner:handle;
        const bool admitted=s->sceneEnemies.setRoomEnemyActive(owner,on,s->terrain_->world());
        if(on&&object&&object->hasHealth()&&!admitted&&s->sceneEnemies.addRoomEnemy(owner,object->name,{object->x,object->y},{object->scaleX,object->scaleY},s->terrain_->world()))
            if(std::none_of(s->fsmEnemies_.begin(),s->fsmEnemies_.end(),[owner](const FsmEnemy& e){return e.owner==owner;}))
                s->bindSpawnedEnemy(owner);
    }
    return false;
}
bool TutorialSession::RoomFsmBridge::enemyPrefab(const char* name){return isFsmBodyKind(sceneEnemyKind(name));}
bool TutorialSession::RoomFsmBridge::enemyDead(std::uint32_t handle)
{
    if(s->terrain_){ bool found=false; return s->sceneEnemies.ownerDead(handle,found) && found; }
    return false;
}
bool TutorialSession::RoomFsmBridge::placeEnemy(std::uint32_t handle,float x,float y)
{
    for(auto& e:summoned)if(e.handle==handle){
        e.x=x;e.y=y;if(e.spawned)s->greenpath.placeOwned(handle,{x,y});
        return true;}
    return false;
}
// Live enemy bodies for room trigger listeners: scene enemies (native and FSM bodies) and Greenpath actors.
unsigned TutorialSession::RoomFsmBridge::enemyBodies(EnemyBody* out,unsigned max)
{
    unsigned n=0;
    s->sceneEnemies.eachLiveBody([&](std::uint32_t owner,const Rect& b){
        if(n<max)out[n++]={owner,{b.left,b.bottom,b.right,b.top}};});
    auto& gp=s->greenpath;
    for(unsigned i=0;i<gp.capacity&&n<max;++i){
        const auto& o=gp.objects[i];
        if(gp.owner(i)&&gp.actors[i].alive()&&o.colliderEnabled&&!o.health.dead)
            out[n++]={gp.owner(i),{o.bounds.left,o.bounds.bottom,o.bounds.right,o.bounds.top}};
    }
    return n;
}
// HitTaker / HealthManager.Hit (decompiled) on an enemy the game runs: the same CombatObject.hit and onHit (recoil,
// death) as a nail hit, with the trap's attack type, direction, damage, multiplier and magnitude. DEALT DAMAGE and
// HIT LANDED go to the source, HIT (BLOCKED HIT when blocked) to the target; TOOK DAMAGE reaches an FSM-run scene
// enemy through its injury serial (syncFsmEnemiesIn), and is sent here to Greenpath actors, which have none.
void TutorialSession::RoomFsmBridge::nailImpact(Vec2 target,Vec2 offset,Strike direction)
{
    if(!s->nails_)return;
    const auto& hero=s->simulation.hero;
    const auto nail=nailPoint(hero,s->nails_->shapes[nailVariant(hero.nail)],{});
    s->decorEffects.enemyNailHit({(target.x+nail.x)*.5f+offset.x,(target.y+nail.y)*.5f+offset.y},direction);
}

bool TutorialSession::RoomFsmBridge::hitObject(std::uint32_t target,const Hit& h)
{
    CombatObject* o=s->sceneEnemies.combatObject(target);
    if(!o)o=s->sceneEnemies.fsmBodyObject(target);
    if(!o){const int i=s->greenpath.slotOf(target);if(i>=0)o=&s->greenpath.objects[unsigned(i)];}
    if(!o||!o->hasHealth)return false;
    if(o->health.dead||o->health.evasion>0||h.damage<=0)return true;  // Hit's entry guard: nothing happens
    static constexpr Strike cardinal[4]={Strike::Right,Strike::Up,Strike::Left,Strike::Down};
    NailHit hit{cardinal[h.cardinal&3],h.damage,h.multiplier,h.ignoreInvulnerable,AttackType(h.attackType),h.magnitude};
    auto& hero=s->simulation.hero;
    const HitOutcome result=o->hit(hit,hero.vitals,hero.charms);
    if(o->onHit)o->onHit(o->receiver,hit,result);
    s->roomFsms.sendTo(h.source,"DEALT DAMAGE");
    if(result==HitOutcome::Ignored)return true;
    if(result==HitOutcome::Blocked){for(auto& enemy:s->fsmEnemies_)if(enemy.owner==target)enemy.blocksSeen=int(o->health.blocks);
        s->roomFsms.sendTo(target,"BLOCKED HIT");s->roomFsms.sendTo(h.source,"HIT LANDED");return true;}
    s->roomFsms.sendTo(target,"HIT");s->roomFsms.sendTo(h.source,"HIT LANDED");
    if(auto* roomObject=s->roomFsms.sharedObject(target))roomObject->hp=o->health.hp;
    for(auto& enemy:s->fsmEnemies_)if(enemy.owner==target){enemy.hpSeen=o->health.hp;break;}
    s->roomFsms.sendTo(target,"TOOK DAMAGE");
    if(result==HitOutcome::Killed||result==HitOutcome::SpecialDeath)s->roomFsms.sendTo(target,"ZERO HP");
    return true;
}
int* TutorialSession::RoomFsmBridge::sharedEnemyHp(std::uint32_t owner)
{
    auto* body=s->sceneEnemies.fsmBodyObject(owner);
    return body&&body->hasHealth?&body->health.hp:nullptr;
}
bool TutorialSession::RoomFsmBridge::sharedEnemyPosition(std::uint32_t owner,Vec2& position)
{
    const auto* body=s->sceneEnemies.fsmBody(owner);
    if(!body||body->gone)return false;
    position=body->position;
    return true;
}
// PreventInvincibleEffect on an enemy the game runs: its HealthManager flag, read by the blocked-hit clink
// (CombatScene::hitResponders).
void TutorialSession::RoomFsmBridge::healthManagerDeathEvent(std::uint32_t owner)
{
    if (const auto* object=s->roomFsms.object(owner); object&&object->specialDeath)
        s->roomFsms.enemyKilled(owner);
    s->sceneEnemies.fsmBodyEnd(owner);
}
void TutorialSession::RoomFsmBridge::preventInvincibleEffect(std::uint32_t owner,bool set)
{
    CombatObject* o=s->sceneEnemies.combatObject(owner);
    if(!o){const int i=s->greenpath.slotOf(owner);if(i>=0)o=&s->greenpath.objects[unsigned(i)];}
    if(o&&o->hasHealth)o->health.preventInvincibleEffect=set;
}
// SendMessage / SendMessageV2 from a room FSM to the hero (decompiled HeroController): SoulGain adds 11 (6 when full),
// with Soul Catcher / Soul Eater, through PlayerData.AddMPCharge (Vitals::gainSoul); AddMPCharge(amount) adds amount
// the same way, the overflow into the reserve vessels. Both raise the soul-gain serial (MP GAIN to the soul orb).
void TutorialSession::RoomFsmBridge::contactDamage(int damage,unsigned hazard,float originX,bool shadow)
{
    auto& hero=s->simulation.hero;
    if(shadow&&hero.shadeDashing)return;
#ifndef __PSP__
    static const bool report=std::getenv("HKPSP_OBJECT_DAMAGE")!=nullptr;
    if(report)std::printf("object hits: %s type %u amount %d from x %.2f hero %.2f,%.2f\n",s->sceneName(),hazard,damage,double(originX),
        double(hero.position.x),double(hero.position.y));
#endif
    s->flow.damageHero(hero,s->simulation,damage,hazard,originX<hero.position.x?1:-1,
                       hazard==3&&hero.abilities.acidArmour);
}
// A literal argument of CallMethodProper (FsmVar): its type says which field holds it (0 float, 1 int, 2 bool).
template<class Fsm,class Value> static float callNumber(Fsm& fsm,const Value& a)
{
    if(a.get("var").valid())return fsm.num(a);
    const int type=int(a.get("type").number());
    return float(a.get(type==1?"i":type==2?"b":"f").number());
}
static bool applyHeroMessageCommon(TutorialSession* session, Hero& h, const char* function, float value, bool* result=nullptr)
{
    if(!function)return false;
    // HeroController.SetDarkness and SetWieldingLantern only write wieldingLantern, which no script and no FSM of the game
    // reads; the light follows PlayerData.hasLantern and the darkness regions (DarknessState).
    if(!std::strcmp(function,"SetDarkness")||!std::strcmp(function,"SetWieldingLantern"))return true;
    if(!std::strcmp(function,"NailParry")){h.invulnerableTime=std::max(h.invulnerableTime,0.25f);return true;}
    if(!std::strcmp(function,"NailParryRecover")){h.nail.cooldown=0;h.stopAttack();return true;}
    if(!std::strcmp(function,"AcceptInput")){h.inputEnabled=true;return true;}
    if(!std::strcmp(function,"AffectedByGravity")){h.gravityEnabled=value!=0;return true;}
    if(!std::strcmp(function,"StartAnimationControl")){h.animationControl=true;return true;}
    if(!std::strcmp(function,"StopAnimationControl")){h.animationControl=false;return true;}
    if(!std::strcmp(function,"RecoilLeft")||!std::strcmp(function,"RecoilLeftLong")){h.reactToNailContact(Strike::Right,!std::strcmp(function,"RecoilLeftLong"),false);return true;}
    if(!std::strcmp(function,"RecoilRight")||!std::strcmp(function,"RecoilRightLong")){h.reactToNailContact(Strike::Left,!std::strcmp(function,"RecoilRightLong"),false);return true;}
    if(!std::strcmp(function,"RecoilDown")){h.reactToNailContact(Strike::Up,false,false);return true;}
    if(!std::strcmp(function,"Bounce")){h.reactToNailContact(Strike::Down,false,false);return true;}
    if(!std::strcmp(function,"CancelHeroJump")){h.stopJump();if(h.velocity.y>0)h.velocity.y=0;return true;}
    if(!std::strcmp(function,"MaxHealth")){h.vitals.health=h.vitals.maxHealth;h.vitals.blueHealth=charmBlueHealth(h.charms);h.shellHits=4;return true;}
    if(!std::strcmp(function,"MaxHealthKeepBlue")){h.vitals.health=h.vitals.maxHealth;return true;}
    if(!std::strcmp(function,"AddHealth")){h.vitals.heal(int(value));return true;}
    if(!std::strcmp(function,"TryAddMPChargeSpa")){
        auto& v=h.vitals;
        const int soul=v.soul;
        const int reserve=v.reserve;
        const int amount=std::max(0,int(value));
        const int overflow=std::max(0,v.soul+amount-v.maxSoul);
        v.soul=std::min(v.maxSoul,v.soul+amount);
        v.reserve=std::min(v.reserveMax,v.reserve+overflow);
        const bool changed=v.soul!=soul||v.reserve!=reserve;
        if(changed)++v.soulGainSerial;
        if(result)*result=changed;
        return true;
    }
    if(!std::strcmp(function,"SoulGain")){h.vitals.gainSoul(h.charms);return true;}
    if(!std::strcmp(function,"AddGeo")){
        const auto amount=std::isfinite(value)&&value>0?static_cast<unsigned>(value):0u;
        if(amount){const auto before=session->geo;session->geo=std::min(9999999u,session->geo+amount);if(session->geo!=before)++session->saveRevision;}
        return true;
    }
    if(!std::strcmp(function,"AddMPCharge")){
        auto& v=h.vitals;++v.soulGainSerial;const int amount=int(value);
        if(v.soul+amount>v.maxSoul){if(v.reserve<v.reserveMax)v.reserve=std::min(v.reserveMax,v.reserve+amount-(v.maxSoul-v.soul));v.soul=v.maxSoul;}
        else v.soul+=amount;
        return true;
    }
    if(!std::strcmp(function,"TakeMP")){h.vitals.soul=std::max(0,h.vitals.soul-int(value));return true;}
    if(!std::strcmp(function,"SetMPCharge")){h.vitals.soul=std::clamp(int(value),0,h.vitals.maxSoul);return true;}
    if(!std::strcmp(function,"FlipSprite")){h.facingRight=!h.facingRight;h.wallSliding=false;return true;}
    return false;
}
bool TutorialSession::RoomFsmBridge::heroMessage(const char* function,float value)
{
    auto& h=s->simulation.hero;
    if(applyHeroMessageCommon(s,h,function,value))return true;
    if(!function)return false;
    if(!std::strcmp(function,"RelinquishControl")){heroControl(false);return true;}
    if(!std::strcmp(function,"RegainControl")){heroControl(true);return true;}
    if(!std::strcmp(function,"FaceLeft")){setHeroFacing(false);return true;}
    if(!std::strcmp(function,"FaceRight")){setHeroFacing(true);return true;}
    if(!std::strcmp(function,"TakeGeo")){
        const auto amount=std::isfinite(value)&&value>0?static_cast<unsigned>(value):0u;
        s->geo-=std::min(s->geo,amount);
        return true;
    }
    return false;
}
bool TutorialSession::RoomFsmBridge::heroState(const char* name)
{
    const auto& h=s->simulation.hero;if(!name)return false;
    if(!std::strcmp(name,"lookingDown"))return h.lookDown;
    if(!std::strcmp(name,"onGround"))return h.contacts.ground;
    if(!std::strcmp(name,"shadowDashing"))return h.shadeDashing;
    if(!std::strcmp(name,"dashing"))return h.dashing;
    if(!std::strcmp(name,"willHardLand"))return h.willHardLand;
    if(!std::strcmp(name,"wallSliding"))return h.wallSliding;
    if(!std::strcmp(name,"attacking"))return h.nail.active;
    if(!std::strcmp(name,"upAttacking"))return h.nail.active&&h.nail.direction==Strike::Up;
    if(!std::strcmp(name,"downAttacking"))return h.nail.active&&h.nail.direction==Strike::Down;
    if(!std::strcmp(name,"bouncing"))return h.bouncing;
    return false;
}
void TutorialSession::RoomFsmBridge::setHeroWalkZone(bool inside)
{
    s->simulation.hero.walkZone=inside;
}
void TutorialSession::RoomFsmBridge::setHeroConveyorZone(bool inside,float speed)
{
    s->simulation.hero.inConveyorZone=inside;
    s->simulation.hero.conveyorSpeed=speed;
}
bool TutorialSession::RoomFsmBridge::cameraCenter(float& x,float& y)
{
    x=s->flow.camera.x;y=s->flow.camera.y;return true;
}
RoomFsmGame::Box TutorialSession::RoomFsmBridge::heroBox()
{
    const auto r=bodyBounds(s->simulation.hero.position);return {r.left,r.bottom,r.right,r.top};
}
RoomFsmGame::Box TutorialSession::RoomFsmBridge::heroTriggerBox()
{
    if(!s->rules_)return heroBox();
    const auto bounds=boxBounds(s->simulation.hero.position,s->rules_->heroHurtbox);
    return {bounds.left,bounds.bottom,bounds.right,bounds.top};
}
void TutorialSession::RoomFsmBridge::setHeroConveyorBelt(bool onBelt)
{
    s->simulation.hero.onConveyorBelt=onBelt;
}
void TutorialSession::RoomFsmBridge::stepTouchShakes(float seconds)
{
    s->roomFsmAnimation.stepTouchShakes(seconds,s->roomFsms);
}
bool TutorialSession::RoomFsmBridge::heroTouchesTerrain(std::uint32_t collider)
{
    if(!collider)return false;
    const auto& contacts=s->simulation.hero.contacts;
    for(std::size_t contact=0;contact<contacts.count;++contact)
        if(contacts.surfaces[contact].id==collider)return true;
    return false;
}
bool TutorialSession::RoomFsmBridge::heroOnTerrain(std::uint32_t collider)
{
    const auto& contacts=s->simulation.hero.contacts;
    for(std::size_t contact=0;contact<contacts.count;++contact)
        if(contacts.surfaces[contact].id==collider&&contacts.surfaces[contact].normal.y>.5f)return true;
    return false;
}
bool TutorialSession::RoomFsmBridge::heroHitsLift(std::uint32_t collider)
{
    const auto& contacts=s->simulation.hero.contacts;
    for(std::size_t contact=0;contact<contacts.count;++contact)
        if(contacts.surfaces[contact].id==collider&&contacts.surfaces[contact].normal.y>-.1f)return true;
    return false;
}
std::uint32_t TutorialSession::RoomFsmBridge::nailOverlapSerial(const Box& box)
{
    const auto& hero=s->simulation.hero;
    return s->nails_&&hero.nail.hitbox&&nailOverlaps(hero,s->nails_->shapes[nailVariant(hero.nail)],
        Rect{box.left,box.bottom,box.right,box.top}) ? hero.nail.serial : 0;
}
std::uint32_t TutorialSession::RoomFsmBridge::downwardNailOverlapSerial(const Box& box)
{
    return s->simulation.hero.nail.direction==Strike::Down?nailOverlapSerial(box):0;
}
void TutorialSession::roomFsmSpellHit(Rect swept,const SpiritProjectile& spell)
{
    const auto slot=std::size_t(&spell-simulation.spirits.actors.data());
    for(auto& target:roomFsmTargets_){
        if(!roomFsmGoverned(target.owner)||target.spellSerials[slot]==spell.castSerial)continue;
        const auto* object=roomFsms.object(target.owner);
        if(!object||!(object->flags&16)||!object->active||object->destroyed)continue;
        const auto bounds=RoomFsms::colliderBounds(*object);
        if(!overlaps(swept,Rect{bounds.left,bounds.bottom,bounds.right,bounds.top})||
           !roomFsms.activeNow(target.owner))continue;
        target.spellSerials[slot]=spell.castSerial;
        roomFsms.nailHit(target.owner,int(AttackType::Spell),spell.direction>0?0.f:180.f,spell.damage);
    }
}
void TutorialSession::RoomFsmBridge::highNailBounce()
{
    s->simulation.hero.nailContact(true,true);
}
void TutorialSession::RoomFsmBridge::setHeroVerticalConveyor(float speed)
{
    s->simulation.hero.verticalConveyorSpeed=speed;
}
int TutorialSession::RoomFsmBridge::bindSlopeCollider(std::uint32_t collider)
{
    if(!s->terrain_)return -1;
    const auto& shapes=s->terrain_->shapes;
    const auto shape=std::find_if(shapes.begin(),shapes.end(),[collider](const TerrainShape& entry){return entry.id==collider;});
    return shape==shapes.end()?-1:int(shape-shapes.begin());
}
void TutorialSession::RoomFsmBridge::moveSlopeCollider(unsigned fixture,float delta)
{
    auto& terrain=*s->terrain_;
    auto& shape=terrain.shapes[fixture];
    shape.bounds.bottom+=delta;shape.bounds.top+=delta;
    for(unsigned vertex=shape.first;vertex<shape.first+shape.count;++vertex)terrain.vertices[vertex].y+=delta;
    auto& hero=s->simulation.hero;
    for(std::size_t contact=0;contact<hero.contacts.count;++contact)
        if(hero.contacts.surfaces[contact].id==shape.id&&hero.contacts.surfaces[contact].normal.y>.5f){
            hero.platformDisplacement+=delta;
            break;
        }
}
float TutorialSession::RoomFsmBridge::clipCompletionSeconds(std::uint32_t object,const char* clip,std::uint32_t frame){
    return s->roomFsmAnimation.completionSeconds(object,clip,frame);
}
// Clip lengths of baked FSM animations (room-fsm-anims.bin); 0.5 s for clips the table does not have.
float TutorialSession::RoomFsmBridge::clipSeconds(std::uint32_t object,const char* name){
    // An enemy on its FSM plays its clips on the native actor's bank (WalkLeftRight waits out the turn clip).
    for(const auto& e:s->fsmEnemies_){if(e.owner!=object)continue;
        if(const auto* c=s->fsmCrawler(e);c&&c->fsmDriven()){const float t=c->clipSeconds(name);if(t>=0)return t;}
        if(const auto* v=s->fsmBuzzer(e);v&&v->fsmDriven()){const float t=v->clipSeconds(name);if(t>=0)return t;}
        if(const auto* gz=s->fsmGruzzer(e);gz&&gz->fsmDriven()){const float t=gz->clipSeconds(name);if(t>=0)return t;}
        if(const auto* hk=s->fsmHusk(e);hk&&hk->fsmDriven()){const float t=hk->clipSeconds(name);if(t>=0)return t;}
        if(e.body){const float t=s->sceneEnemies.fsmBodyClipSeconds(object,name);if(t>=0)return t;}
        if(e.sentry){const int k=s->sceneEnemies.sentryIndex(e.owner);
            if(k>=0){const float t=s->sceneEnemies.encounterC().clipSeconds(unsigned(k),name);if(t>=0)return t;}}
        if(e.spitter){const float t=s->sceneEnemies.spitterClipSeconds(name);if(t>=0)return t;}
        if(e.flyer){const float t=s->sceneEnemies.flyerClipSeconds(name);if(t>=0)return t;}
        if(e.fungoon){const float t=s->sceneEnemies.fungoonClipSeconds(name);if(t>=0)return t;}
        if(e.jelly){const float t=s->sceneEnemies.jellyBabyClipSeconds(name);if(t>=0)return t;}
        if(e.elder){const float t=s->sceneEnemies.elderClipSeconds(name);if(t>=0)return t;}
        if(e.gp){const int gs=s->greenpath.slotOf(e.owner);if(gs>=0){const float t=s->greenpath.clipSeconds(unsigned(gs),name);if(t>=0)return t;}}}
    for(const auto& e:s->fsmEnemies_){if(!e.elder||!e.slash1||e.slash1!=object)continue;
        if(auto* eb=s->sceneEnemies.elderFsm(e.owner)){const float t=eb->rollerClipSeconds(name);if(t>=0)return t;}}
    if(const auto* bank=s->sceneEnemies.poolEffectBank(object)){
        const float duration=bank->clipSeconds(name);if(duration>=0)return duration;}
    const float t=s->roomFsmAnimation.clipSeconds(object,name);return t>=0?t:.5f;}
// Where a start frame (Tk2dPlayFrame) falls in the clip the body or room object draws: frame / fps.
float TutorialSession::RoomFsmBridge::clipFrameSeconds(std::uint32_t object,const char* name,std::uint32_t frame){
    for(const auto& e:s->fsmEnemies_){if(e.owner!=object)continue;
        if(e.body){const float t=s->sceneEnemies.fsmBodyFrameSeconds(object,name,frame);if(t>=0)return t;}
        if(e.jelly){const float t=s->sceneEnemies.jellyBabyFrameSeconds(name,frame);if(t>=0)return t;}
        if(e.sentry){const int k=s->sceneEnemies.sentryIndex(e.owner);
            if(k>=0){const float t=s->sceneEnemies.encounterC().frameSeconds(unsigned(k),name,frame);if(t>=0)return t;}}}
    const float t=s->roomFsmAnimation.clipFrameSeconds(object,name,frame);return t>=0?t:0.f;}
// tk2d frame triggers of an FSM-run enemy's clip (animationTriggerEvent); -1: no trigger data here.
float TutorialSession::RoomFsmBridge::clipTriggerSeconds(std::uint32_t object,const char* name,float after){
    for(const auto& enemy:s->fsmEnemies_)if(enemy.owner==object&&enemy.spitter)
        return s->sceneEnemies.spitterTriggerSeconds(name,after);
    for(const auto& e:s->fsmEnemies_)if(e.owner==object&&e.body)return s->sceneEnemies.fsmBodyTriggerSeconds(object,name,after);
    for(const auto& e:s->fsmEnemies_)if(e.owner==object&&e.sentry){const int k=s->sceneEnemies.sentryIndex(object);
        if(k>=0)return s->sceneEnemies.encounterC().triggerSeconds(unsigned(k),name,after);}
    for(const auto& e:s->fsmEnemies_)if(e.owner==object){
        if(e.gp){const int slot=s->greenpath.slotOf(object);if(slot>=0)return s->greenpath.triggerSeconds(unsigned(slot),name,after);}
        if(e.flyer)return s->sceneEnemies.nativeTriggerSeconds(10,name,after);
        if(e.jelly)return s->sceneEnemies.nativeTriggerSeconds(11,name,after);
        if(e.fungoon)return s->sceneEnemies.nativeTriggerSeconds(12,name,after);
        if(e.elder)return s->sceneEnemies.nativeTriggerSeconds(7,name,after);
        break;
    }
    if(const auto* bank=s->sceneEnemies.poolEffectBank(object))return bank->triggerSeconds(name,after);
    return -1;}
SceneEnemies::WalkerDrive* TutorialSession::enemyWalker(std::uint32_t owner)
{
    for(auto& enemy:fsmEnemies_)if(enemy.owner==owner){
        auto* walker=enemy.walkerIndex>=0?&fsmWalkers_[std::size_t(enemy.walkerIndex)]:nullptr;
        if(!walker&&enemy.body)if(auto* body=sceneEnemies.fsmBody(owner);body&&body->walker)walker=body;
        if(walker)syncWalkerClip(enemy);
        return walker;
    }
    return nullptr;
}
void TutorialSession::syncWalkerClip(FsmEnemy& enemy)
{
    const auto* object=roomFsms.object(enemy.owner);
    if(!object||object->clipPlays==enemy.clipPlays)return;
    enemy.clipPlays=object->clipPlays;
    if(object->clip.empty())return;
    if(enemy.body)sceneEnemies.fsmBodyClip(enemy.owner,object->clip.c_str(),object->clipFrame);
    else if(enemy.sentry){
        const int index=sceneEnemies.sentryIndex(enemy.owner);
        if(index>=0&&sceneEnemies.encounterC().actors[unsigned(index)].alive())
            sceneEnemies.encounterC().fsmPlay(unsigned(index),object->clip.c_str(),object->clipFrame);
    }else if(enemy.gp){
        const int slot=greenpath.slotOf(enemy.owner);
        if(slot>=0)greenpath.playOriginal(unsigned(slot),object->clip.c_str(),object->clipFrame);
    }else if(auto* husk=sceneEnemies.husk(enemy.owner)){
        husk->fsmPlay(object->clip.c_str(),object->clipFrame);
    }
}
void TutorialSession::RoomFsmBridge::walkerStart(std::uint32_t owner,int facing)
{// StartWalker (decompiled): StartMoving with walkRight none, else Go(facing); then ClearTurnCooldown.
 if(auto* fb=s->enemyWalker(owner)){if(facing)fb->go(facing);else fb->startMoving();fb->turnCooldown=-1e-6f;return;}
 if(s->sceneEnemies.fsmBody(owner)){s->sceneEnemies.fsmBodyWalker(owner,true,facing);return;}
}
void TutorialSession::RoomFsmBridge::walkerStop(std::uint32_t owner)
{if(auto* fb=s->enemyWalker(owner)){fb->beginStopped(true);return;}  // Stop(Controlled)
 if(s->sceneEnemies.fsmBody(owner)){s->sceneEnemies.fsmBodyWalker(owner,false,0);return;}
}
void TutorialSession::RoomFsmBridge::walkerFacing(std::uint32_t owner,int facing)
{if(auto* fb=s->enemyWalker(owner)){if(facing)fb->changeFacing(facing);return;}  // ChangeFacing
 if(auto* fb=s->sceneEnemies.fsmBody(owner)){if(facing)fb->scale.x=facing>0?std::fabs(fb->scale.x):-std::fabs(fb->scale.x);return;}
}
// Walker.RecieveGoMessage on an FSM-run walker (SendEnemyMessage / SendEnemyMessageTrigger GO LEFT / GO RIGHT).
void TutorialSession::RoomFsmBridge::forceFootstepSound(int sound)
{s->forcedFootstep=std::uint8_t(sound>=0&&sound<=2?sound:0);}
void TutorialSession::RoomFsmBridge::walkerGo(std::uint32_t owner,int facing)
{if(auto* fb=s->enemyWalker(owner))fb->recieveGo(facing);}
bool TutorialSession::RoomFsmBridge::terrainRay(float x,float y,float dx,float dy,float length,float& distance)
{return s->terrain_&&rayTerrain(Vec2{x,y},Vec2{dx,dy},length,s->terrain_->world(),distance);}
float TutorialSession::RoomFsmBridge::nativePositionOffsetY(std::uint32_t owner)
{
    if(s->terrain_)for(const auto& lift:s->terrain_->lifts)
        if(std::find(lift.fsmChains.begin(),lift.fsmChains.end(),owner)!=lift.fsmChains.end())
            return lift.position.y-lift.initial;
    return 0;
}
bool TutorialSession::RoomFsmBridge::heroFacingRight(){return s->simulation.hero.facingRight;}
void TutorialSession::RoomFsmBridge::setHeroFacing(bool right){s->simulation.hero.facingRight=right;}
void TutorialSession::RoomFsmBridge::setHeroPosition(float x,float y)
{
    auto& h=s->simulation.hero;const auto r=bodyBounds(h.position);
    h.position.x+=x-(r.left+r.right)*.5f;h.position.y+=y-r.bottom;
}
// The hero's stick: Unity's Horizontal / Vertical axes (Room_shop, Abyss_03 read them through GetAxis).
float TutorialSession::RoomFsmBridge::axis(const char* name)
{
    const auto& in=s->simulation.hero.input;
    if(!std::strcmp(name,"Horizontal"))return std::clamp(in.x,-1.f,1.f);
    if(!std::strcmp(name,"Vertical"))return std::clamp(in.y,-1.f,1.f);
    return 0;
}
unsigned TutorialSession::RoomFsmBridge::pressed()
{
    if(gathered)return presses;
    const auto& in=s->simulation.hero.input;
    const bool up=in.y>.5f,left=in.x<-.5f,right=in.x>.5f;
    unsigned b=0;
    if(up&&!upHeld)b|=Up;
    if(left&&!leftHeld)b|=Left;
    if(right&&!rightHeld)b|=Right;
    upHeld=up;leftHeld=left;rightHeld=right;
    if(in.pressed&hk3ds::Down)b|=RoomFsmGame::Down;
    if(in.pressed&hk3ds::Jump)b|=RoomFsmGame::Jump;
    if(in.pressed&hk3ds::Attack)b|=RoomFsmGame::Attack;
    if(in.pressed&(hk3ds::Spell|hk3ds::Focus))b|=Cast;
    return b;
}
// Buttons held this frame, in RoomFsmGame bits (ListenFor* isPressed / isNotPressed / wasReleased).
static unsigned fsmHeld(const hk3ds::Input& in)
{
    unsigned b=0;
    if(in.y>.5f)b|=RoomFsmGame::Up;
    if(in.y<-.5f||(in.held&hk3ds::Down))b|=RoomFsmGame::Down;
    if(in.x<-.5f)b|=RoomFsmGame::Left;
    if(in.x>.5f)b|=RoomFsmGame::Right;
    if(in.held&hk3ds::Jump)b|=RoomFsmGame::Jump;
    if(in.held&hk3ds::Attack)b|=RoomFsmGame::Attack;
    if(in.held&(hk3ds::Spell|hk3ds::Focus))b|=RoomFsmGame::Cast;
    return b;
}
bool TutorialSession::RoomFsmBridge::heldButtons(unsigned& buttons){buttons=fsmHeld(s->simulation.hero.input);return true;}
bool TutorialSession::KnightFsmBridge::heldButtons(unsigned& buttons){buttons=fsmHeld(s->simulation.hero.input);return true;}
unsigned TutorialSession::KnightFsmBridge::pressed()
{
    const auto& in=s->simulation.hero.input;unsigned b=0;
    if(in.pressed&hk3ds::Down)b|=Down;
    if(in.pressed&hk3ds::Jump)b|=Jump;
    if(in.pressed&hk3ds::Attack)b|=Attack;
    if(in.pressed&(hk3ds::Spell|hk3ds::Focus))b|=Cast;
    return b;
}
// PlayerData the Knight FSMs read and write, from the hero (owner ids: tools/psp/export_knight_fsms_table.py).
int TutorialSession::KnightFsmBridge::playerInt(const char* name)
{
    const auto& h=s->simulation.hero;
    if(!std::strcmp(name,"equippedCharm_5"))return h.charms.baldurShell;
    if(!std::strcmp(name,"equippedCharm_12"))return h.charms.thorns;
    if(!std::strcmp(name,"blockerHits"))return int(h.shellHits);
    if(!std::strcmp(name,"health"))return h.vitals.health;
    if(!std::strcmp(name,"healthBlue"))return h.vitals.blueHealth;
    if(!std::strcmp(name,"equippedCharm_6"))return h.charms.fury;
    if(!std::strcmp(name,"equippedCharm_10"))return h.charms.defendersCrest;
    if(!std::strcmp(name,"equippedCharm_22"))return h.charms.glowingWomb;
    if(!std::strcmp(name,"equippedCharm_19"))return h.charms.shamanStone;
    if(!std::strcmp(name,"MPCharge"))return h.vitals.soul;
    // Spell Control reads these (user 2026-12-10: Vengeful Spirit never cast, focus healed one mask per press).
    // At 0, Has Fireball? cancels every cast and Focus Heal took health >= maxHealth as full after one mask.
    if(!std::strcmp(name,"fireballLevel"))
        return s->hasAbility(AbilityReward::ShadeSoul)?2:s->hasAbility(AbilityReward::VengefulSpirit)?1:0;
    if(!std::strcmp(name,"maxHealth"))return h.vitals.maxHealth;
    if(!std::strcmp(name,"focusMP_amount"))return tuning::focusCost;
    if(!std::strcmp(name,"equippedCharm_7"))return h.charms.quickFocus;
    if(!std::strcmp(name,"equippedCharm_34"))return h.charms.deepFocus;
    return 0;  // equippedCharm_27 (Joni's Blessing) is not in the port
}
void TutorialSession::KnightFsmBridge::setPlayerInt(const char* name,int value)
{
    if(!std::strcmp(name,"blockerHits")){
        auto& hits=s->simulation.hero.shellHits;const unsigned next=unsigned(value<0?0:value);
        if(next<hits)s->knightShellSpent+=hits-next;
        hits=next;
    }
}
bool TutorialSession::loadKnightFsms(std::vector<std::uint8_t> bytes,std::vector<std::uint8_t> objects)
{
    knightFsmBytes_=std::move(bytes);knightObjectBytes_=std::move(objects);
    // knight-objects.bin: the Knight prefab's GameObjects, so FindChild in Charm Effects / Fury reaches Attacks/Slash.
    if(!knightFsms.loadBytes(knightFsmBytes_,knightObjectBytes_)){knightFsmBytes_.clear();knightObjectBytes_.clear();return false;}
    // RoomFsms keeps its own table and object copies: free the file bytes (PSP-1000 heap, 2026-12-05).
    std::vector<std::uint8_t>().swap(knightFsmBytes_);std::vector<std::uint8_t>().swap(knightObjectBytes_);
    // The spell prefabs' FSMs (Fireball, Fireball2 Spiral) belong to projectiles the game spawns and moves itself: held,
    // and only their Set Damage entry is run (knightSpellDamage, RoomFsms::runEntry).
    for(const auto& o:knightFsms.loadedObjects())
        if(!std::strcmp(o.name,"Fireball")||!std::strcmp(o.name,"Fireball2 Spiral"))knightFsms.disable(o.owner);
    knightSpellFsm_=false;knightOwner_=0;
    for(const auto& o:knightFsms.loadedObjects())
        if(!o.parent&&!std::strcmp(o.name,"Knight")&&knightFsms.fsm(o.owner,"Spell Control")){knightSpellFsm_=true;knightOwner_=o.owner;}
    knightStarted_=false;  // started on the first frame, once the save's charms are on the hero
    return true;
}
bool TutorialSession::loadGlobalFsms(std::vector<std::uint8_t> bytes,std::vector<std::uint8_t> objects)
{
    globalFsmBytes_=std::move(bytes);globalObjectBytes_=std::move(objects);cameraParent_=0;
    if(!globalFsms.loadBytes(globalFsmBytes_,globalObjectBytes_)){globalFsmBytes_.clear();globalObjectBytes_.clear();return false;}
    // RoomFsms keeps its own table and object copies: free the file bytes (PSP-1000 heap, 2026-12-05).
    std::vector<std::uint8_t>().swap(globalFsmBytes_);std::vector<std::uint8_t>().swap(globalObjectBytes_);
    hudBlanker_=hudBlankerWhite_=0;healthMasks_={};globalFsmBridge_.s=this;
    for(const auto& o:globalFsms.loadedObjects()){
        for(unsigned i=0;i<healthMasks_.size();++i)
            if(o.name==std::string("Health ")+std::to_string(i+1)&&globalFsms.fsm(o.owner,"health_display"))healthMasks_[i]=o.owner;
        if(!std::strcmp(o.name,"CameraParent"))cameraParent_=o.owner;
        if(!std::strcmp(o.name,"Blanker")&&globalFsms.fsm(o.owner,"Blanker Control"))hudBlanker_=o.owner;
        if(!std::strcmp(o.name,"Blanker White")&&globalFsms.fsm(o.owner,"Blanker Control"))hudBlankerWhite_=o.owner;
    }
    // GameCameras persists from the title screen in the original: its FSMs run from boot.
    globalFsms.start(globalFsmBridge_);
    // GameCameras.StartScene (decompiled): every room the port loads is a gameplay scene, so HudCamera is on.
    for(const auto& o:globalFsms.loadedObjects())if(!std::strcmp(o.name,"HudCamera"))globalFsms.setActive(o.owner,true);
    return true;
}
Vec2 TutorialSession::cameraShake() const
{
    const auto* o=cameraParent_?globalFsms.object(cameraParent_):nullptr;
    return o?Vec2{o->x-o->initialX,o->y-o->initialY}:Vec2{};
}
void TutorialSession::sendCameraParent(const char* event)
{
    if(cameraParent_)globalFsms.sendToFsm(cameraParent_,"CameraShake",event);
}
void TutorialSession::RoomFsmBridge::cameraParentEvent(const char* event){s->sendCameraParent(event);}
void TutorialSession::RoomFsmBridge::componentNailStrike(float x, float y, float z)
{
    s->decorEffects.nailHit({x, y}, z);
}
void TutorialSession::RoomFsmBridge::bridgeRumble(bool enabled)
{
    if(!s->cameraParent_)return;
    s->globalFsms.setFsmFloat(s->cameraParent_,"CameraShake","RumblingMed",enabled?1.f:0.f);
    if(!enabled)s->sendCameraParent("StopRumble");
}
void TutorialSession::RoomFsmBridge::enemyDeathFreeze(){s->simulation.clock.enemyKill();}
void TutorialSession::RoomFsmBridge::cameraToHero(){s->flow.snapCameraToHero(s->simulation.hero);}
void TutorialSession::RoomFsmBridge::hudBlankerEvent(const char* event)
{
    if(s->hudBlanker_)s->globalFsms.sendToFsm(s->hudBlanker_,"Blanker Control",event);
}
void TutorialSession::RoomFsmBridge::hudBlankerFloat(const char* variable,float value)
{
    if(s->hudBlanker_)s->globalFsms.setFsmFloat(s->hudBlanker_,"Blanker Control",variable,value);
}
void TutorialSession::RoomFsmBridge::hudBlankerWhiteEvent(const char* event)
{
    if(s->hudBlankerWhite_)s->globalFsms.sendToFsm(s->hudBlankerWhite_,"Blanker Control",event);
}
void TutorialSession::RoomFsmBridge::hudBlankerWhiteFloat(const char* variable,float value)
{
    if(s->hudBlankerWhite_)s->globalFsms.setFsmFloat(s->hudBlankerWhite_,"Blanker Control",variable,value);
}
int TutorialSession::GlobalFsmBridge::playerInt(const char* name)
{
    const auto& h=s->simulation.hero;
    if(!std::strcmp(name,"health"))return h.vitals.health;
    if(!std::strcmp(name,"maxHealth"))return h.vitals.maxHealth;
    if(!std::strcmp(name,"healthBlue"))return h.vitals.blueHealth;
    return s->playerData_.get(name);  // equippedCharm_27/29 (not in the port): 0
}
bool TutorialSession::GlobalFsmBridge::playerBool(const char* name)
{
    // The port starts past the first-game intro (health_display First Pause would wait 9.75 s).
    if(!std::strcmp(name,"enteredTutorialFirstTime"))return true;
    if(!std::strcmp(name,"isFirstGame"))return false;
    return playerInt(name)!=0;
}
bool TutorialSession::GlobalFsmBridge::heroRespawning(){return s->simulation.hero.actor==Actor::Dead;}
int TutorialSession::hudMaskFromFsm(unsigned i) const
{
    if(i>=healthMasks_.size()||!healthMasks_[i])return -1;
    const char* st=globalFsms.stateOf(healthMasks_[i],"health_display");
    if(!st)return -1;
    if(!std::strcmp(st,"Idle")||!std::strcmp(st,"Heal?")||!std::strcmp(st,"Max Heal Anim")||!std::strcmp(st,"Max Up Appear")||
       !std::strcmp(st,"Max Up Flash"))return 2;
    if(!std::strcmp(st,"Empty")||!std::strcmp(st,"Break?")||!std::strcmp(st,"Pause")||!std::strcmp(st,"Pause Frame"))return 1;
    if(!std::strcmp(st,"Inactive"))return 0;
    return -1;
}
float TutorialSession::hudBlankerWhite() const
{
    const auto* o=hudBlankerWhite_?globalFsms.object(hudBlankerWhite_):nullptr;
    return o&&o->visible&&o->active?std::clamp(o->alpha,0.f,1.f):0.f;
}
float TutorialSession::hudBlanker() const
{
    const auto* o=hudBlanker_?globalFsms.object(hudBlanker_):nullptr;
    return o&&o->visible&&o->active?std::clamp(o->alpha,0.f,1.f):0.f;
}
void TutorialSession::KnightFsmBridge::cameraParentEvent(const char* event){s->sendCameraParent(event);}
void TutorialSession::KnightFsmBridge::cameraToHero(){s->flow.snapCameraToHero(s->simulation.hero);}
static bool applyHeroGeo(unsigned& geo,const char* method,FsmInstance& fsm,FsmTable::Value params)
{
    const bool take=!std::strcmp(method,"TakeGeo");
    if(!take&&std::strcmp(method,"AddGeo"))return false;
    const auto arg=params.get("parameters").at(0);
    const int value=arg.get("var").valid()?fsm.integer(arg):int(arg.get("i").valid()?arg.get("i").number():arg.get("f").number());
    const unsigned amount=unsigned(std::max(0,value));
    geo=take?geo-std::min(geo,amount):std::min(9999999u,geo+amount);
    return true;
}
bool TutorialSession::KnightFsmBridge::call(const char* behaviour,const char* method,FsmInstance& fsm,FsmTable::Value params)
{
    // GameManager.IsGameplayScene: every room the port loads is a gameplay scene (Dung / Control Charms Allowed?).
    if(!std::strcmp(behaviour,"GameManager")&&!std::strcmp(method,"IsGameplayScene")){fsm.store(params.get("storeResult"),1.f);return true;}
    if(std::strcmp(behaviour,"HeroController"))return false;
    if(!std::strcmp(method,"SetBenchRespawn")){
        const auto args=params.get("parameters");
        const auto text=[&](unsigned index){
            const auto arg=args.at(index);
            const char* value=arg.get("s").string();
            return value&&*value?value:fsm.text(arg);
        };
        const char* marker=text(0);const char* scene=text(1);
        const auto type=args.at(2);
        if(!marker||!*marker||!scene||std::strcmp(scene,s->sceneName())||
           (type.get("i").valid()?fsm.integer(type.get("i")):fsm.integer(type))!=0)return false;
        Vec2 point{};bool facingRight=false;
        if(!s->roomFsms.respawnMarker(marker,point.x,point.y,facingRight))return false;
        auto& saved=s->resting.saved;
        if(!std::strcmp(saved.benchScene,scene)&&saved.benchX==point.x&&saved.benchY==point.y)return true;
        std::snprintf(saved.benchScene,sizeof(saved.benchScene),"%s",scene);
        saved.benchX=point.x;saved.benchY=point.y;++s->saveRevision;
        return true;
    }
    // HeroController methods Spell Control calls (decompiled 2026-12-05).
    auto& h=s->simulation.hero;
    const auto arg=[&]{return callNumber(fsm,params.get("parameters").at(0));};
    if(applyHeroGeo(s->geo,method,fsm,params))return true;
    if(!std::strcmp(method,"CanFocus")){fsm.store(params.get("storeResult"),h.canFocus()?1.f:0.f);return true;}
    if(!std::strcmp(method,"CanCast")){fsm.store(params.get("storeResult"),h.canCast()?1.f:0.f);return true;}
    // GetState(name): HeroControllerStates field. Spell Control reads wallSliding (Wallside?: a cast from a wall flips the
    // sprite so the spell leaves away from the wall) and onGround (On Ground?: Desolate Dive, not in the port).
    if(!std::strcmp(method,"GetState")){
        const char* name=params.get("parameters").at(0).get("s").string();if(!name)name="";
        const bool v=!std::strcmp(name,"wallSliding")?h.wallSliding:!std::strcmp(name,"onGround")?h.contacts.ground:!std::strcmp(name,"shadowDashing")?h.shadeDashing:!std::strcmp(name,"dashing")?h.dashing:!std::strcmp(name,"willHardLand")?h.willHardLand:!std::strcmp(name,"attacking")?h.nail.active:false;
        fsm.store(params.get("storeResult"),v?1.f:0.f);return true;
    }
    // StartMPDrain(time): drain 1 MP every time seconds; StopMPDrain stops it.
    if(!std::strcmp(method,"StartMPDrain")){s->knightDrain_=true;s->knightDrainTimer_=0;s->knightDrained_=0;s->knightDrainTime_=arg();return true;}
    if(!std::strcmp(method,"StopMPDrain")){s->knightDrain_=false;return true;}
    // AddHealth(n): PlayerData.AddHealth.
    if(!std::strcmp(method,"AddHealth")){h.vitals.heal(int(arg()));return true;}
    return false;
}
// Spell Control waits on Knight clips (Fireball Antic, Fireball1 Cast, Focus End ...): their real length from the hero
// bank. The RoomFsmGame default of .5 s held every cast five times the .1 s antic (user 2026-12-10: "spell has a big delay").
float TutorialSession::KnightFsmBridge::clipSeconds(std::uint32_t,const char* clip)
{
    if(!std::strcmp(clip,"Fireball Antic"))return tuning::spiritAntic;  // 3 frames at 30 fps; not in the hero bank
    if(s->heroBank_)if(const Clip* c=s->heroBank_->find(clip);c&&c->fps>0&&c->count)return float(c->count)/c->fps;
    return .5f;
}
bool TutorialSession::KnightFsmBridge::spawnPrefab(int prefab,std::uint32_t)
{
    // Knight Dung Trail (Dung / Control Equipped, SpawnObjectFromGlobalPoolOverTime at "Particle 1": Dung local (0, -.55)).
    // Spell Control Fireball 1 / Fireball 2 (Fireball Top 5396, Fireball2 Top 7224): the native spirit projectile; the FSM
    // already took the Soul (TakeMP).
    if(prefab==5396||prefab==7224){auto& h=s->simulation.hero;h.castTime=tuning::spiritRecovery;++h.spellSerial;return true;}
    if(prefab==5568){const auto& h=s->simulation.hero;s->combat.spawnDungTrail({h.position.x,h.position.y-.55f});return true;}
    // Knight Hatchling (Hatchling Spawn Hatch: SpawnObjectFromGlobalPool at Hero Pos).
    if(prefab==4832){s->combat.spawnHatchling(s->simulation.hero.position);return true;}
    return false;
}
int TutorialSession::KnightFsmBridge::tagCount(const char* tag)
{
    return !std::strcmp(tag,"Knight Hatchling")?int(s->combat.hatchlingCount()):-1;
}
bool TutorialSession::KnightFsmBridge::heroMessage(const char* function,float value)
{
    auto& h=s->simulation.hero;
    if(applyHeroMessageCommon(s,h,function,value))return true;
    if(!function)return false;
    if(!std::strcmp(function,"RelinquishControl")){h.controlEnabled=false;h.velocity.x=0;return true;}
    if(!std::strcmp(function,"RegainControl")){h.controlEnabled=true;return true;}
    if(!std::strcmp(function,"FaceLeft")){h.facingRight=false;return true;}
    if(!std::strcmp(function,"FaceRight")){h.facingRight=true;return true;}
    if(!std::strcmp(function,"TakeGeo")){
        const auto amount=std::isfinite(value)&&value>0?static_cast<unsigned>(value):0u;
        s->geo-=std::min(s->geo,amount);
        return true;
    }
    return false;
}
void TutorialSession::knightSpellPhase()
{
    // Spell Control's state as the hero's focus phase: the hero animation, Baldur Shell (focusStartSerial) and the HUD
    // read it. Entering Focus Start counts a focus start as the native path did.
    if(!knightSpellFsm_)return;
    auto& h=simulation.hero;
    const char* st=knightFsms.stateOf(knightOwner_,"Spell Control");
    if(!st)return;
    const auto in=[&](std::initializer_list<const char*> names){for(auto n:names)if(!std::strcmp(st,n))return true;return false;};
    FocusPhase phase=FocusPhase::None;
    if(in({"Button Down","Can Focus?","Slug?","Start Slug Anim"}))phase=FocusPhase::ButtonHeld;
    else if(in({"Focus Start","Focus Start D"}))phase=FocusPhase::Starting;
    else if(in({"Focus","Focus S","Focus D","Focus Left","Focus Right","Start MP Drain","Set Focus Speed","Deep Focus Speed",
               "Speedup?","Slug Speed","Anim Check","Normal","Turn Anim L?","Turn Anim R?","Keep Focus","Grace Check",
               "First Grace Check","Grace Check 2","First Grace Check 2"}))phase=FocusPhase::Draining;
    else if(in({"Focus Heal","Focus Heal 2","Full HP?","Full HP? 2","Spore Cloud","Spore Cloud 2","Dung Cloud","Dung Cloud 2",
               "Set HP Amount","Set HP Amount 2","Set Full","Set Full 2"}))phase=FocusPhase::Healing;
    else if(in({"Focus Get Finish","Focus Get Finish 2"}))phase=FocusPhase::Finishing;
    else if(in({"Focus Cancel","Focus Cancel 2","Focus Cancel D"}))phase=FocusPhase::Cancelling;
    // Each entry of Focus Start / Focus Start D counts, also one left within the step (FsmInstance::entries).
    const unsigned starts=knightFsms.entries(knightOwner_,"Spell Control","Focus Start")+knightFsms.entries(knightOwner_,"Spell Control","Focus Start D");
    h.focusStartSerial+=starts-knightFocusSeen_;knightFocusSeen_=starts;
    h.focus=phase;std::snprintf(knightSpellState_,sizeof(knightSpellState_),"%s",st);
}
void TutorialSession::knightSpellDamage()
{
    // Fireball / Fireball2 Spiral: Fireball Control's Set Damage, run on the Knight table (it depends only on
    // equippedCharm_19), gives each cast's damages_enemy damageDealt and scale.
    auto& spirits=simulation.spirits;
    const char* names[2]={"Fireball","Fireball2 Spiral"};
    for(int i=0;i<2;++i){
        auto& out=spirits.fsm[std::size_t(i)];out.valid=false;
        for(const auto& o:knightFsms.loadedObjects()){
            if(std::strcmp(o.name,names[i])||!knightFsms.fsm(o.owner,"Fireball Control"))continue;
            if(!knightFsms.runEntry(o.owner,"Fireball Control"))break;
            const auto* damage=knightFsms.fsm(o.owner,"damages_enemy");
            const auto* v=damage?damage->variable("damageDealt"):nullptr;
            const auto* obj=knightFsms.object(o.owner);
            if(v&&obj){out.valid=true;out.damage=v->i;out.scaleX=obj->scaleX;out.scaleY=obj->scaleY;}
            break;
        }
    }
}
void TutorialSession::updateKnightFsms(float seconds)
{
    if(!globalFsms.empty())globalFsms.update(seconds);
    auto& h=simulation.hero;
    h.charmFsms=!knightFsms.empty();
    h.spellFsm=h.charmFsms&&knightSpellFsm_;
    if(!h.charmFsms)return;
    knightFsmBridge_.s=this;
    constexpr std::uint32_t charmEffects=4333,blockerShield=4472;
    if(!knightStarted_){
        // The Knight's FSMs have run since boot in the original (the Knight persists from the title screen): start
        // them with the loaded charms and settle their start-up waits (Blocker Control: Pause .25 s, Icon Pause
        // .25 s), so the first focus of the session is seen.
        knightStarted_=true;knightFsms.start(knightFsmBridge_);
        for(int i=0;i<60;++i)knightFsms.update(1.f/60);
        knightCharm5_=h.charms.baldurShell;knightCharm12_=h.charms.thorns;knightCharm10_=h.charms.defendersCrest;knightCharm19_=h.charms.shamanStone;knightFocusSerial_=h.focusStartSerial;
        knightSpellDamage();
        knightHealth_=h.vitals.health;knightBlue_=h.vitals.blueHealth;
    }
    // HeroController.TakeDamage / AddHealth / AddBlueHealth -> HERO DAMAGED, HERO HEALED (FULL), ADD BLUE HEALTH:
    // Charm Effects / Fury checks HP on these (Fury of the Fallen).
    if(h.vitals.health<knightHealth_){knightFsms.sendToFsm(charmEffects,"Fury","HERO DAMAGED");
        if(knightSpellFsm_)knightFsms.sendToFsm(knightOwner_,"Spell Control","HERO DAMAGED");}
    else if(h.vitals.health>knightHealth_)
        knightFsms.sendToFsm(charmEffects,"Fury",h.vitals.health>=h.vitals.maxHealth?"HERO HEALED FULL":"HERO HEALED");
    if(h.vitals.blueHealth>knightBlue_)knightFsms.sendToFsm(charmEffects,"Fury","ADD BLUE HEALTH");
    // The same HeroController events reach the global FSMs (health_display masks).
    if(!globalFsms.empty()){
        if(h.vitals.health<knightHealth_)globalFsms.broadcast("HERO DAMAGED");
        else if(h.vitals.health>knightHealth_)
            globalFsms.broadcast(h.vitals.health>=h.vitals.maxHealth?"HERO HEALED FULL":"HERO HEALED");
    }
    knightHealth_=h.vitals.health;knightBlue_=h.vitals.blueHealth;
    // HeroController.CharmUpdate -> CHARM EQUIP CHECK (Blocker Control's global transition to Init).
    // The game broadcasts it to every FSM (Blocker Control, Dung / Control and Hatchling Spawn take it globally).
    if(knightCharm5_!=h.charms.baldurShell||knightCharm12_!=h.charms.thorns||knightCharm10_!=h.charms.defendersCrest||
       knightCharm19_!=h.charms.shamanStone){
        knightCharm5_=h.charms.baldurShell;knightCharm12_=h.charms.thorns;knightCharm10_=h.charms.defendersCrest;
        knightCharm19_=h.charms.shamanStone;
        knightFsms.broadcast("CHARM EQUIP CHECK");
        knightSpellDamage();
    }
    // Spell Control sends FOCUS START / FOCUS END to the Blocker Shield; HeroController -> ProxyFSM -> BLOCKER HIT.
    // FOCUS START in Focus Start, FOCUS END only when the focus ends (not between heals).
    const bool focusing=h.focus==FocusPhase::Starting||h.focus==FocusPhase::Draining||h.focus==FocusPhase::Healing;
    // Event order inside one frame: FOCUS START (Focus Start), then BLOCKER HIT (TakeDamage), then FOCUS END.
    if(h.focusStartSerial!=knightFocusSerial_){
        knightFocusSerial_=h.focusStartSerial;
        if(!knightFocus_){knightFocus_=true;knightFsms.sendToFsm(blockerShield,"Control","FOCUS START");}
    }
    if(h.blockerHitSerial!=knightBlockSerial_){knightBlockSerial_=h.blockerHitSerial;++knightBlockerHits;
        if(const char* st=knightFsms.stateOf(blockerShield,"Control");st&&!std::strcmp(st,"Focusing"))++knightBlocksWhileShelled;
        knightFsms.sendToFsm(blockerShield,"Control","BLOCKER HIT");}
    // After BLOCKER HIT: HeroController.TakeDamage sends HeroCtrl-TookBlockerHit at once, before the hit cancels the
    // focus (FOCUS END), so the shell still takes the hit in Focusing.
    if(focusing!=knightFocus_){knightFocus_=focusing;knightFsms.sendToFsm(blockerShield,"Control",focusing?"FOCUS START":"FOCUS END");}
    // HeroController: THORN COUNTER when the damage recoil ends (the hero starts holding: thornsCounterTime >= 0).
    if(h.thornsCounterTime>=0&&!knightThorns_){knightThorns_=true;++knightThornCounters;knightFsms.sendToFsm(charmEffects,"Thorn Counter","THORN COUNTER");}
    knightFsms.update(seconds);
    knightSpellPhase();
    // HeroController.Update drain loop (decompiled): 1 MP per drainMP_time; once focusMP_amount is drained the Knight
    // ProxyFSM turns HeroCtrl-FocusCompleted into Spell Control's FOCUS COMPLETED.
    if(knightDrain_&&knightDrainTime_>0){
        if(!knightOwner_)for(const auto& o:knightFsms.loadedObjects())
            if(!o.parent&&!std::strcmp(o.name,"Knight")&&knightFsms.fsm(o.owner,"Spell Control"))knightOwner_=o.owner;
        knightDrainTimer_+=seconds;
        while(knightDrainTimer_>=knightDrainTime_){
            knightDrainTimer_-=knightDrainTime_;h.vitals.soul=std::max(0,h.vitals.soul-1);
            if(++knightDrained_==tuning::focusCost){knightDrained_=0;if(knightOwner_)knightFsms.sendToFsm(knightOwner_,"Spell Control","FOCUS COMPLETED");}
        }
    }
    {   // Nail damage reads the Slash's damages_enemy Multiplier the Fury FSM sets (all five slashes get the same).
        constexpr std::uint32_t slash=4883;
        const auto* f=knightFsms.fsm(slash,"damages_enemy");
        h.nailMultiplier=f&&knightFsms.fsm(charmEffects,"Fury")?f->floatVar("Multiplier"):-1.f;
    }
    if(knightThorns_){
        const char* st=knightFsms.stateOf(charmEffects,"Thorn Counter");
        const bool active=st&&!std::strcmp(st,"Counter");
        // A Counter entry is a thorns hit even if the FSM left Counter within the step (FsmInstance::entries).
        const unsigned counters=knightFsms.entries(charmEffects,"Thorn Counter","Counter");
        h.thornsSerial+=counters-knightThornSeen_;knightThornSeen_=counters;
        h.thornsHitActive=active;knightThornFrames+=active;
        // Counter End: RegainControl, AffectedByGravity(true), Thorn Hit off; then Idle.
        if(!st||!std::strcmp(st,"Idle")){h.thornsCounterTime=-1;h.thornsHitActive=false;h.gravityEnabled=true;knightThorns_=false;}
    }
}
int TutorialSession::RoomFsmBridge::playerInt(const char* name)
{
    if(!std::strcmp(name,"hasDreamNail")&&s->hasAbility(AbilityReward::DreamNail))return 1;
    // Saves from before the spell wrote PlayerData carry Vengeful Spirit only as an ability flag. Shaman Meeting
    // reads fireballLevel: at 0 it falls into Check Summoned and resets shaman to 2 (temple session test).
    const int value=s->playerData_.get(name);
    // PlayerData starts it at 2 (Hunter's Journal kills left) and each Crystal Guardian's death takes one. The rematch's
    // Battle Scene reads 0 as "already won" and then never opens the gates.
    if(!value&&!std::strcmp(name,"killsMegaBeamMiner"))
        return 2-(s->playerData_.get("defeatedMegaBeamMiner")?1:0)-(s->playerData_.get("defeatedMegaBeamMiner2")?1:0);
    if((!std::strcmp(name,"fireballLevel")||!std::strcmp(name,"hasSpell"))&&s->hasAbility(AbilityReward::VengefulSpirit))
        return value>0?value:1;
    return value;
}
void TutorialSession::RoomFsmBridge::setPlayerBool(const char* name,bool value)
{
    if(s->playerData_.get(name)!=int(value))s->setPlayerData(name,int(value));
}
bool TutorialSession::loadMapZones(std::vector<std::uint8_t> bytes)
{
    if(bytes.size()<8||std::memcmp(bytes.data(),"HMZ1",4))return false;
    std::uint32_t n=0;std::memcpy(&n,bytes.data()+4,4);
    if(bytes.size()!=8+36*std::size_t(n))return false;
    mapZones_=std::move(bytes);return true;
}
void TutorialSession::RoomFsmBridge::managerMessage(ManagerMessage message)
{
    switch(message){
    case ManagerMessage::Save: ++s->saveRevision; break;
    case ManagerMessage::ResetSemiPersistent:
        s->enemyLife.resetSemiPersistent();
        ++s->saveRevision;
        break;
    case ManagerMessage::AddDreamPlant: {
        const auto key=SceneBoolSave::key(s->sceneName(),"scenesEncounteredDreamPlant");
        auto& ledger=s->sceneSave_.sceneBools;
        if(!ledger.get(key)&&ledger.set(key))++s->saveRevision;
        break;
    }
    case ManagerMessage::SetRespawnZone: {
        const int zone=s->mapZoneId(s->sceneName());
        if(zone>=0)s->setPlayerData("mapZone",zone);
        break;
    }
    case ManagerMessage::TimePasses: {
        auto next=s->playerData_;
        bool valid=next.set("bankerTheftCheck",1);
        const auto set=[&](const char* field,int value=1){valid=next.set(field,value)&&valid;};
        const auto get=[&](const char* field){return next.get(field)!=0;};
        if(get("defeatedDungDefender")&&!get("dungDefenderEncounterReady"))set("dungDefenderEncounterReady");
        if(get("nailsmithCliff")&&!get("nailsmithKilled"))set("nailsmithSpared");
        if(get("hasDashSlash")&&get("nailsmithSpared"))set("nailsmithSheo");
        const char* zone=s->mapZoneName(s->sceneName());
        if(zone&&std::strcmp(zone,"TOWN")){
            if(get("brettaRescued")){
                set("brettaPosition",s->random_.range(0.f,1.f)>=.5f?0:1);
                if(get("brettaSeenBench"))set("brettaSeenBenchDiary");
                if(get("brettaSeenBed"))set("brettaSeenBedDiary");
            }
            if(get("legEaterLeft")&&get("defeatedNightmareGrimm")&&get("divineFinalConvo"))set("divineInTown",0);
        }
        if(get("zoteSpokenCity"))set("zoteLeftCity");
        if(get("finalGrubRewardCollected"))set("fatGrubKing");
        if(get("dungDefenderAwoken"))set("dungDefenderLeft");
        if(get("scaredFlukeHermitEncountered"))set("scaredFlukeHermitReturned");
        if(get("xunFlowerGiven"))set("extraFlowerAppear");
        if(get("nailsmithKilled")&&get("godseekerSpokenAwake"))set("nailsmithCorpseAppeared");
        if(valid)s->commitPlayerData(next);
        break;
    }
    }
}
int TutorialSession::mapZoneId(const char* scene,const char** canonical) const
{
    if(!scene||mapZones_.size()<8)return -1;
    std::uint32_t count=0;std::memcpy(&count,mapZones_.data()+4,4);
    for(std::uint32_t i=0;i<count;++i){
        const char* row=reinterpret_cast<const char*>(mapZones_.data()+8+36*std::size_t(i));
        bool match=true;
        for(std::size_t j=0;j<32;++j){
            const unsigned char a=static_cast<unsigned char>(row[j]);
            const unsigned char b=static_cast<unsigned char>(scene[j]);
            if(!b){ if(a)match=false; break; }
            if(std::tolower(a)!=std::tolower(b)){match=false;break;}
        }
        if(!match)continue;
        if(canonical)*canonical=row;
        std::uint32_t zone=0;std::memcpy(&zone,row+32,4);
        return zone<=0x7fffffffu?int(zone):-1;
    }
    return -1;
}
const char* TutorialSession::mapZoneName(const char* scene) const
{
    // GlobalEnums.MapZone (decompiled from the original assembly), in enum order.
    static constexpr const char* names[]={"NONE","TEST_AREA","KINGS_PASS","CLIFFS","TOWN","CROSSROADS","GREEN_PATH",
        "ROYAL_GARDENS","FOG_CANYON","WASTES","DEEPNEST","HIVE","BONE_FOREST","PALACE_GROUNDS","MINES","RESTING_GROUNDS",
        "CITY","DREAM_WORLD","COLOSSEUM","ABYSS","ROYAL_QUARTER","WHITE_PALACE","SHAMAN_TEMPLE","WATERWAYS",
        "QUEENS_STATION","OUTSKIRTS","KINGS_STATION","MAGE_TOWER","TRAM_UPPER","TRAM_LOWER","FINAL_BOSS","SOUL_SOCIETY",
        "ACID_LAKE","NOEYES_TEMPLE","MONOMON_ARCHIVE","MANTIS_VILLAGE","RUINED_TRAMWAY","DISTANT_VILLAGE","ABYSS_DEEP",
        "ISMAS_GROVE","WYRMSKIN","LURIENS_TOWER","LOVE_TOWER","GLADE","BLUE_LAKE","PEAK","JONI_GRAVE","OVERGROWN_MOUND",
        "CRYSTAL_MOUND","BEASTS_DEN","GODS_GLORY","GODSEEKER_WASTE"};
    const int zone=mapZoneId(scene);
    return zone>=0&&std::size_t(zone)<sizeof(names)/sizeof(names[0])?names[zone]:nullptr;
}
// PlayerData.shadeScene: the room of the hero's shade, "None" without one (Jiji's Has Shade? / Shade Present?).
// shadeMapZone: the GlobalEnums.MapZone name of that room's zone (map-zones.bin; Jiji's Check Location, Shade
// Control Special Type). dreamReturnScene: the room the hero left for the current dream (enterScene keeps it).
const char* TutorialSession::RoomFsmBridge::playerString(const char* name)
{
    if(!std::strcmp(name,"shadeScene"))return s->shadePresent_?s->resting.saved.shadeScene:"None";
    if(!std::strcmp(name,"shadeMapZone"))return s->shadePresent_?s->mapZoneName(s->resting.saved.shadeScene):nullptr;
    if(!std::strcmp(name,"dreamReturnScene"))return s->dreamReturnScene_[0]?s->dreamReturnScene_:nullptr;
    for(const auto& value:strings)if(value.name[0]&&!std::strcmp(value.name,name))return value.value;
    return nullptr;
}
void TutorialSession::RoomFsmBridge::setPlayerInt(const char* name,int value)
{
    if(s->playerData_.get(name)!=value)s->setPlayerData(name,value);
}
void TutorialSession::RoomFsmBridge::setPlayerString(const char* name,const char* value)
{
    if(!name||!*name)return;
    if(!std::strcmp(name,"dreamReturnScene")){
        if(!validSceneIdentifier(value?value:"",true))return;
        wroteDreamReturn=true;
        std::snprintf(s->dreamReturnScene_,sizeof(s->dreamReturnScene_),"%s",value?value:"");
        return;
    }
    if(!std::strcmp(name,"respawnScene")&&value&&*value)
        std::snprintf(s->resting.saved.benchScene,sizeof(s->resting.saved.benchScene),"%s",value);
    if(!std::strcmp(name,"respawnMarkerName")&&value&&*value)
        for(const auto& object:s->roomFsms.loadedObjects())if(!std::strcmp(object.name,value)){
            s->resting.saved.benchX=object.x;s->resting.saved.benchY=object.y;break;
        }
    for(auto& entry:strings)if(!entry.name[0]||!std::strcmp(entry.name,name)){
        std::snprintf(entry.name,sizeof(entry.name),"%s",name);
        std::snprintf(entry.value,sizeof(entry.value),"%s",value?value:"");
        return;
    }
}
void TutorialSession::RoomFsmBridge::conversation(const char* sheet,const char* key)
{
    std::snprintf(pending,sizeof(pending),"@%s/%s",sheet,key);std::snprintf(last,sizeof(last),"%s",pending);
    if(!s->worldQuestDialogue.opened())s->worldQuestDialogue.open();
}
void TutorialSession::RoomFsmBridge::conversationYN(const char* sheet,const char* key)
{
    conversation(sheet,key);yn=true;ynDirection=0;ynRepeat=0;
    auto& ui=s->worldQuestDialogue;ui.choiceYes=true;ui.choiceVisible=false;
    std::snprintf(ui.yesLabel,sizeof(ui.yesLabel),"%s",text::resolve("@Prompts/YES"));
    std::snprintf(ui.noLabel,sizeof(ui.noLabel),"%s",text::resolve("@Prompts/NO"));
}
void TutorialSession::RoomFsmBridge::dialogueBox(bool up)
{
    auto& ui=s->worldQuestDialogue;
    if(!up&&ui.visible()&&ui.phase()!=WorldQuestDialogue::Phase::Closing)ui.close();
}
// LoadLevel: a single-scene load of a room the data holds (map-zones.bin) goes through the same transition as
// GameManager.ChangeToScene, entering at door1 (LoadScene names no gate). Additive loads and rooms the port lacks
// (Cinematic_Stag_travel) cannot be loaded. A transition already running keeps going; the load is accepted.
bool TutorialSession::RoomFsmBridge::loadLevel(const char* scene,bool additive){
    if(additive){
        if(!scene||!*scene)return false;
        s->roomFsms.setAdditiveOverlayActive(true);
        s->bossLoadResult_=1;
        return true;
    }
    if(!scene||!*scene||!s->mapZoneName(scene))return false;
    if(s->flow.phase==RoomPhase::Transition)return true;
    s->requestRestTransition(scene,"door1");
    s->simulation.hero.controlEnabled=false;s->simulation.hero.velocity={};
    return true;
}
int TutorialSession::RoomFsmBridge::bossLoadResult() const { return s ? s->bossLoadResult_ : -1; }
bool TutorialSession::RoomFsmBridge::bossFirstScene() const { return s && s->bossSceneFirst_; }
bool TutorialSession::RoomFsmBridge::bossTransitionIn() const { return s && s->bossSceneTransitionWait_<0 && s->flow.phase == RoomPhase::Transition && (s->roomFsms.hasBossScene() || s->dreamReturnScene_[0] || (s->sceneName()[0] && (!std::strncmp(s->sceneName(),"Dream_",6) || !std::strncmp(s->sceneName(),"GG_",3)))); }
void TutorialSession::RoomFsmBridge::bossTransitionInComplete() { if (s) s->bossSceneFirst_=false; }
bool TutorialSession::RoomFsmBridge::bossScene() const {
    // BossSceneController.IsBossScene: only Godhome's rooms have the controller (HBG1 table; by name without it).
    // A dream is a regular scene there: the White Defender sleeps until the Knight enters his arena.
    return s && (s->roomFsms.hasBossScene() || !std::strncmp(s->sceneName(),"GG_",3));
}
void TutorialSession::RoomFsmBridge::endBossScene() {
    if((bossScene() || s->dreamReturnScene_[0] || !std::strncmp(s->sceneName(),"Dream_",6)) && s->bossSceneDeathWait_<0 && !s->bossSceneTransitionOut_)
        s->bossSceneDeathWait_=s->roomFsms.hasBossScene()?s->roomFsms.bossSceneWait():5.f;
}
bool TutorialSession::RoomFsmBridge::call(const char* behaviour,const char* method,FsmInstance& fsm,FsmTable::Value params)
{
    if(!std::strcmp(behaviour,"ShopMenuStock")&&!std::strcmp(s->sceneName(),"Room_shop")){
        const bool stockLeft=!std::strcmp(method,"StockLeft");
        if(stockLeft||!std::strcmp(method,"GetItemCount")){
            unsigned count=0;
            for(unsigned index=0;index<slyItems.size();++index)if(s->slyStockVisible(index))++count;
            fsm.storeInt(params.get("storeResult"),stockLeft?int(count!=0):int(count));
            return true;
        }
        if(!std::strcmp(method,"GetYDistance")){fsm.storeInt(params.get("storeResult"),1);return true;}
        const auto arguments=params.get("parameters");
        if(!arguments.valid()||arguments.size()<1)return false;
        const int index=fsm.integer(arguments.at(0));
        if(index<0||unsigned(index)>=slyItems.size())return false;
        const auto& item=slyItems[unsigned(index)];
        if(!std::strcmp(method,"GetNameConvo")){fsm.storeString(params.get("storeResult"),item.name);return true;}
        if(!std::strcmp(method,"GetDescConvo")){fsm.storeString(params.get("storeResult"),item.description);return true;}
        if(!std::strcmp(method,"GetPlayerDataBoolName")){fsm.storeString(params.get("storeResult"),item.flag);return true;}
        if(!std::strcmp(method,"GetCost")){fsm.storeInt(params.get("storeResult"),int(item.price));return true;}
        if(!std::strcmp(method,"GetItemSprite")){fsm.storeObject(params.get("storeResult"),0);return true;}
        if(!std::strcmp(method,"GetItemSpriteScale")){fsm.storeInt(params.get("storeResult"),1);return true;}
        if(!std::strcmp(method,"GetSpecialType")){fsm.storeInt(params.get("storeResult"),int(item.reward));return true;}
        if(!std::strcmp(method,"GetRelicNumber")||!std::strcmp(method,"GetNotchCost")||
           !std::strcmp(method,"GetCharmsRequired")){fsm.storeInt(params.get("storeResult"),0);return true;}
        if(!std::strcmp(method,"CanBuy")){fsm.storeInt(params.get("storeResult"),s->geo>=item.price);return true;}
    }
    if(!std::strcmp(behaviour,"RuinsLift")&&!std::strcmp(method,"GetPositionY")){
        const auto owner=fsm.owner();
        for(const auto& lift:s->terrain_->lifts){
            if(std::find(lift.owners.begin(),lift.owners.end(),owner)==lift.owners.end()&&
               std::find(lift.chains.begin(),lift.chains.end(),owner)==lift.chains.end())continue;
            const auto args=params.get("parameters");
            const char* position=fsm.text(args.at(0));
            float value=lift.position.y;
            if(position&&(!std::strcmp(position,"Next Position")||!std::strcmp(position,"Destination Y"))&&!lift.stops.empty()){
                unsigned current=0;
                for(unsigned i=1;i<lift.stops.size();++i)
                    if(std::fabs(lift.stops[i]-lift.position.y)<std::fabs(lift.stops[current]-lift.position.y))current=i;
                const int next=int(current)+(lift.goingDown?1:-1);
                value=lift.stops[std::clamp(next,0,int(lift.stops.size())-1)];
            }
            fsm.store(params.get("storeResult"),value);
            return true;
        }
        return true;
    }
    // GameManager.ChangeToScene(scene, gate, pause): the room's transition to another room (dream returns, dream
    // entries, cutscene rooms). Door Control and Stag Control are left to the game's own doors and stag stations,
    // which already change the room. Only a room the data holds is entered (map-zones.bin lists them), and never
    // while another transition runs.
    if(!std::strcmp(behaviour,"GameManager")&&!std::strcmp(method,"ChangeToScene")){
        const char* owner=fsm.name();
        if(owner&&(!std::strcmp(owner,"Door Control")||!std::strcmp(owner,"Stag Control")))return true;
        const auto args=params.get("parameters");
        auto text=[&](unsigned i)->const char*{
            const auto a=args.at(i);
            if(const char* v=a.get("s").string();v&&*v)return v;
            return fsm.text(a);
        };
        const char* scene=text(0);const char* gate=text(1);
        if(!scene||!*scene||!s->mapZoneName(scene)||s->flow.phase==RoomPhase::Transition)return true;
        s->requestRestTransition(scene,gate&&*gate?gate:"door1");
        s->simulation.hero.controlEnabled=false;s->simulation.hero.velocity={};
        return true;
    }
    if((!std::strcmp(behaviour,"GameManager")||!std::strcmp(behaviour,"HeroController"))&&!std::strcmp(method,"GetEntryGateName")){
        const auto* gate=s->flow.entryGate();fsm.storeString(params.get("storeResult"),gate?gate->name:s->sceneSave_.gate);return true;
    }
    if(!std::strcmp(behaviour,"GameManager")&&!std::strcmp(method,"GetCurrentMapZone")){
        const char* zone=s->mapZoneName(s->sceneName());fsm.storeString(params.get("storeResult"),zone?zone:"NONE");return true;
    }
    if(!std::strcmp(behaviour,"GameManager")&&!std::strcmp(method,"GetSceneNameString")){fsm.storeString(params.get("storeResult"),s->sceneName());return true;}
    if(!std::strcmp(behaviour,"RuinsLift")&&!std::strcmp(method,"IsCurrentPositionTerminus")){
        const auto owner=fsm.owner();for(const auto& lift:s->terrain_->lifts){if(std::find(lift.owners.begin(),lift.owners.end(),owner)==lift.owners.end())continue;const float y=lift.position.y;const bool at=!lift.stops.empty()&&(std::fabs(y-lift.stops.front())<.01f||std::fabs(y-lift.stops.back())<.01f);fsm.storeInt(params.get("storeResult"),at);return true;}fsm.storeInt(params.get("storeResult"),0);return true;
    }
    if(!std::strcmp(behaviour,"RuinsLift")&&!std::strcmp(method,"KeepInBounds")){
        const auto owner=fsm.owner();
        for(const auto& lift:s->terrain_->lifts){
            if(std::find(lift.owners.begin(),lift.owners.end(),owner)==lift.owners.end())continue;
            const int position=fsm.integer(params.get("parameters").at(0));
            fsm.storeInt(params.get("storeResult"),(position<1||position>int(lift.stops.size()))?1:position);
            return true;
        }
        return false;
    }
    if(std::strcmp(behaviour,"HeroController"))return false;
    const auto heroArg=params.get("parameters").at(0);
    const float heroValue=callNumber(fsm,heroArg);
    if(!std::strcmp(method,"SetHazardRespawn")){
        const auto args=params.get("parameters");
        float x=0,y=0,z=0;
        if(!fsm.vec(heroArg,x,y,z)){
            if(const char* marker=fsm.text(heroArg))for(const auto& object:s->roomFsms.loadedObjects()){
                if(std::strcmp(object.name,marker))continue;
                x=object.x;
                y=object.y;
                break;
            }
        }
        s->flow.hazardMarker={x,y};
        s->flow.hazardRight=fsm.integer(args.at(1))!=0;
        return true;
    }
    bool heroResult=false;
    if(applyHeroMessageCommon(s,s->simulation.hero,method,heroValue,&heroResult)){
        if(!std::strcmp(method,"TryAddMPChargeSpa"))fsm.storeInt(params.get("storeResult"),heroResult);
        return true;
    }
    if(!std::strcmp(method,"TakeGeo")){const auto amount=unsigned(std::max(0,int(heroValue)));s->geo-=std::min(s->geo,amount);return true;}
    if(!std::strcmp(method,"FaceLeft")){s->simulation.hero.facingRight=false;return true;}
    if(!std::strcmp(method,"FaceRight")){s->simulation.hero.facingRight=true;return true;}
    if(!std::strcmp(method,"SetBenchRespawn")){const auto a=params.get("parameters");const char* marker=fsm.text(a.at(0));const char* scene=fsm.text(a.at(1));if(!marker||!scene||std::strcmp(scene,s->sceneName()))return false;Vec2 point{};bool right=false;if(!s->roomFsms.respawnMarker(marker,point.x,point.y,right))return false;std::snprintf(s->resting.saved.benchScene,sizeof(s->resting.saved.benchScene),"%s",scene);s->resting.saved.benchX=point.x;s->resting.saved.benchY=point.y;++s->saveRevision;return true;}
    if(applyHeroGeo(s->geo,method,fsm,params))return true;
    // HeroController.FindGroundPoint (decompiled): ray down on the terrain layer from the hero, result y = hit point
    // + collider half height - collider offset + .01, in transform space (the hero position). The spell cutscenes
    // (Knight Cutscene Animator: SetPosition, FindGroundPoint -> Hero New Pos, SetPosition) left it at 0,0 and
    // the hero fell out of the room after Vengeful Spirit.
    if(!std::strcmp(method,"FindGroundPoint")){
        const Vec2 start=s->simulation.hero.position;
        float distance=0,y=start.y;
        if(s->terrain_&&rayTerrain(start,Vec2{0,-1},std::numeric_limits<float>::max(),s->terrain_->world(),distance,TerrainShape::terrainQueryExcluded))
            y=start.y-distance+tuning::bodyHeight/2-tuning::bodyOffsetY+.01f;
        fsm.storeVec(params.get("storeResult"),start.x,y,0);
        return true;
    }
    if(!std::strcmp(method,"CanInteract")){fsm.storeInt(params.get("storeResult"),heroCanInteract(s->simulation.hero));return true;}
    // CanInspect (inspect FSM, Shiny Item pickup: Can Inspect? cancelled every Up press while it was unknown, so no
    // item could be picked up on room FSMs). Decompiled HeroController.CanInspect (2026-12-04): not paused, not
    // dashing/back-dashing, input allowed, not attacking within ATTACK_RECOVERY_TIME, not recoiling, transitioning or
    // in a hazard death/respawn, on the ground, CanInput(). Here: control and input on, grounded, no dash, no live nail
    // swing; the PSP hero has no separate recoil/hazard flags while control is off [A].
    if(!std::strcmp(method,"CanTalk")||!std::strcmp(method,"CanInput")||!std::strcmp(method,"CanInspect")){
        const auto& h=s->simulation.hero;
        fsm.storeInt(params.get("storeResult"),h.controlEnabled&&h.inputEnabled&&h.contacts.ground&&!h.dashing&&
            !h.nail.active&&!s->inspection.locked()&&!s->abilityPickup.locked());
        return true;
    }
    return false;
}
float TutorialSession::RoomFsmBridge::playerFloat(const char* name)
{
    for(const auto& f:floats)if(name&&f.name[0]&&!std::strcmp(f.name,name))return f.value;
    return 0;
}
void TutorialSession::RoomFsmBridge::setPlayerFloat(const char* name,float value)
{
    if(!name||!*name)return;
    for(auto& f:floats)if(!f.name[0]||!std::strcmp(f.name,name)){std::snprintf(f.name,sizeof(f.name),"%s",name);f.value=value;return;}
}
void TutorialSession::RoomFsmBridge::cameraFade(std::uint32_t owner,bool out)
{
    const int gate=s->fsmDoorGate(owner);
    if(out&&gate>=0)s->flow.fsmDoorFadeOut(unsigned(gate));
}
// Door Control / Change Scene. Gates to rooms the port does not have keep their FSM off (bindRoomFsms).
void TutorialSession::RoomFsmBridge::sceneTransition(std::uint32_t owner,const char* scene,const char* gate,float entryDelay)
{
    if(!scene||!*scene)return;
    s->mapZoneId(scene,&scene);
    const int index=s->fsmDoorGate(owner);
    if(index>=0)s->flow.beginFsmDoor(unsigned(index),scene,gate,entryDelay,s->simulation.hero);
    else s->requestRestTransition(scene,gate&&*gate?gate:"door1");
    s->simulation.hero.controlEnabled=false;s->simulation.hero.velocity={};
}
void TutorialSession::RoomFsmBridge::eventRegister(const char* event)
{
    if (event && !std::strcmp(event,"GG TRANSITION END")) s->bossSceneTransitionOut_=true;
}
int TutorialSession::RoomFsmBridge::sceneInt(const char* object,int fallback)
{
    if(sceneBool(object))return 0;
    const auto scene=SavedPlayerData::key(s->sceneName()),key=SavedPlayerData::key(object);
    for(const auto& r:s->roomInts_)if(r.scene==scene&&r.object==key)return r.value;
    return fallback;
}
void TutorialSession::RoomFsmBridge::setSceneInt(const char* object,int value)
{
    const auto scene=SavedPlayerData::key(s->sceneName()),key=SavedPlayerData::key(object);
    bool found=false;
    for(auto& r:s->roomInts_)if(r.scene==scene&&r.object==key){r.value=value;found=true;}
    if(!found)s->roomInts_.push_back({scene,key,value});
    if(value<=0)setSceneBool(object,true);
}
void TutorialSession::RoomFsmBridge::fling(const char* asset,int prefab,float x,float y,int count,float speedMin,float speedMax,
                                           float angleMin,float angleMax,float variationX,float variationY)
{
    if(std::strcmp(asset,"resources.assets")||count<=0)return;
    // Pooled prefabs by their resources.assets object id (Steam build): 5736 Geo Small, 4328 Particle Rock Small.
    if(prefab==5736)s->coins.fling(unsigned(count),{x,y},speedMin,speedMax,angleMin,angleMax,variationX,variationY);
    else if(prefab==4328)s->geoVisuals.flingChips({x,y},unsigned(count),speedMin,speedMax,angleMin,angleMax,variationX,variationY);
}
int TutorialSession::fsmDoorGate(std::uint32_t owner) const
{
    for(std::size_t i=0;i<fsmDoorOwners_.size();++i)if(owner&&fsmDoorOwners_[i]==owner)return int(i);
    return -1;
}
bool TutorialSession::RoomFsmBridge::sceneBool(const char* object)
{
    return s->sceneSave_.sceneBools.get(SceneBoolSave::key(s->sceneName(),object));
}
void TutorialSession::RoomFsmBridge::setSceneBool(const char* object,bool value)
{
    if(value&&s->sceneSave_.sceneBools.set(SceneBoolSave::key(s->sceneName(),object)))++s->saveRevision;
}
bool TutorialSession::RoomFsmBridge::sceneBoolIn(const char* scene,const char* object)
{
    return scene&&object&&s->sceneSave_.sceneBools.get(SceneBoolSave::key(scene,object));
}
void TutorialSession::RoomFsmBridge::setSceneBoolIn(const char* scene,const char* object)
{
    if(s->sceneSave_.sceneBools.set(SceneBoolSave::key(scene,object)))++s->saveRevision;
}
bool TutorialSession::RoomFsmBridge::enteredBy(const char* gate)
{
    const auto* entry=s->flow.entryGate();
    return s->bossLoadForced_==s->sceneName()||!std::strcmp(entry?entry->name:s->sceneSave_.gate,"dreamGate")||!std::strcmp(s->flow.lastEnteredGate(),gate);
}
// CreateUIMsgGetItem (Knight Cutscene Animator Spawn Msg): the shared spell board shows the item; the room FSM waits
// for GET ITEM MSG END. Without it the hero stayed frozen after taking Vengeful Spirit (PSP 2026-11-29).
void TutorialSession::RoomFsmBridge::itemMessage(std::uint32_t owner)
{
    const auto* msg=s->roomFsms.fsm(owner,"Msg Control");
    const auto* item=msg?msg->variable("Item"):nullptr;
    const char* name=msg&&item&&item->type=='s'?msg->stringOf(item->i):nullptr;
    auto& p=s->abilityPickup;
    if(!name||!*name){s->roomFsms.itemMessageFinished();return;}
    if(!std::strcmp(name,"Quake")){p.kind=AbilityPickup::Kind::Quake;}
    else if(!std::strcmp(name,"Quake 2")){p.kind=AbilityPickup::Kind::DescendingDark;}
    else if(!std::strcmp(name,"Scream")){p.kind=AbilityPickup::Kind::Scream;}
    else if(!std::strcmp(name,"Fireball")){
        if(!s->collectAbility(AbilityReward::VengefulSpirit)){s->roomFsms.itemMessageFinished();return;}
        p.kind=AbilityPickup::Kind::Spirit;
    }else{s->roomFsms.itemMessageFinished();return;}
    p.phase=AbilityPickup::Phase::Item;p.age=0;this->item=true;
}
Crawler* TutorialSession::fsmCrawler(const FsmEnemy& e)
{
    if(e.kind==0)return sceneEnemies.crawler(e.owner);
    return e.kind==1&&e.index<crawlerCount&&crawlers[e.index].active()?&crawlers[e.index]:nullptr;
}
Buzzer* TutorialSession::fsmBuzzer(const FsmEnemy& e)
{
    if(e.kind==0)return sceneEnemies.vengefly(e.owner);
    return e.kind==2&&e.index<buzzerCount?&buzzers[e.index]:nullptr;
}
std::uint32_t TutorialSession::fsmCrawlerOwner(unsigned index)const
{
    for(const auto& e:fsmEnemies_)if(e.kind==1&&e.index==index)return e.owner;
    return 0;
}
bool TutorialSession::bindEnemyOnlyFsms(const std::vector<std::uint8_t>& fsms,const std::vector<std::uint8_t>& objectBytes)
{
    dualEnemyOwners=0;
    for(unsigned i=0;i<crawlerCount;++i)crawlers[i].fsmDrive(false);
    for(unsigned i=0;i<buzzerCount;++i)buzzers[i].fsmDrive(false);
    roomFsms.unbindHitReceivers([&](std::uint32_t owner){return fsmEnemyCombatObject(owner);});
    roomFsmBridge_=RoomFsmBridge{};roomFsmBridge_.s=this;fsmEnemies_.clear();enemyOnlyFsms_=false;
    if(fsms.empty()||!rules_||!entities_){roomFsms.clear();return true;}
    if(!roomFsms.loadBytes(fsms,objectBytes)){roomFsms.clear();return false;}
    enemyOnlyFsms_=true;
    // Match each FSM to the native actor spawned where its object stands (the table keeps the authored owners;
    // the native King's Pass banks keep spawn points only). An FSM without a native actor stays off.
    const auto near=[](Vec2 a,float x,float y){return (a.x-x)*(a.x-x)+(a.y-y)*(a.y-y)<=1.5f*1.5f;};
    for(const auto& o:roomFsms.loadedObjects()){
        FsmEnemy e{};e.owner=o.owner;bool found=false;
        if(roomFsms.fsm(o.owner,"Crawler")){
            for(unsigned i=0;i<crawlerCount&&!found;++i)if(near(rules_->crawlers[i].spawn,o.x,o.y)){e.kind=1;e.index=i;found=true;}
        }else if(roomFsms.fsm(o.owner,"chaser")){
            for(unsigned i=0;i<buzzerCount&&!found;++i)if(near(entities_->buzzers[i].spawn,o.x,o.y)){e.kind=2;e.index=i;found=true;}
        }else continue;
        if(found){e.startX=o.x;fsmEnemies_.push_back(e);}else roomFsms.disable(o.owner);
    }
    roomFsmBridge_.positioned=false;
    forcedFootstep=0;roomFsmBridge_.summoned.clear();roomFsmBridge_.mawlekStart=roomFsmBridge_.mawlekEnd=false;
    roomFsms.start(roomFsmBridge_,[this]{bindFsmEnemies();});
    if(dualEnemyOwners)return false;
    syncFsmEnemiesOut();
    return true;
}
// RespawnTrigger (decompiled): the hero entering the box stores the marker as the place he returns to after a death. A
// single-use trigger does it once per save (its FSM bool "Activated"). These are all the triggers of the original scenes.
void TutorialSession::stepRespawnTriggers()
{
    struct Trigger {const char* scene;std::uint32_t owner,marker;bool singleUse;};
    static constexpr Trigger triggers[]={{"Town",31,944,true},{"Town",748,361,true},{"Crossroads_ShamanTemple",1906,1350,true},
        {"RestingGrounds_12",407,56,false},{"Room_Final_Boss_Atrium",330,430,false}};
    const auto& hero=simulation.hero;
    if(flow.phase!=RoomPhase::Playing||hero.actor==Actor::Dead||hero.vitals.health<=0)return;
    const char* scene=sceneName();
    std::uint32_t inside=0;
    for(const auto& trigger:triggers){
        if(std::strcmp(trigger.scene,scene)||!roomFsms.heroTouches(trigger.owner))continue;
        inside=trigger.owner;
        if(respawnTriggerInside_==trigger.owner)continue;
        const auto* source=roomFsms.object(trigger.owner);const auto* marker=roomFsms.object(trigger.marker);
        if(!source||!marker)continue;
        if(trigger.singleUse){
            if(roomFsmBridge_.sceneBool(source->name))continue;
            roomFsmBridge_.setSceneBool(source->name,true);
        }
        auto& saved=resting.saved;
        std::snprintf(saved.benchScene,sizeof(saved.benchScene),"%s",scene);
        saved.benchX=marker->x;saved.benchY=marker->y;++saveRevision;
    }
    respawnTriggerInside_=inside;
}
void TutorialSession::stepEnemyOnlyFsms(float seconds)
{
    roomFsmBridge_.positioned=true;
    syncFsmEnemiesIn(seconds);
    if(flow.phase==RoomPhase::Playing)roomFsms.update(seconds);
    syncFsmEnemiesOut();
}
void TutorialSession::bindFsmEnemyChildren()
{
    fsmEnemyChildren_.clear();
    for(const auto& e:fsmEnemies_)bindFsmEnemyChildren(e.owner);
    bindObjectDamage();
    for(const auto& r:authoredEventRegisters)if(!std::strcmp(r.scene,sceneName()))roomFsms.addEventRegister(r.owner,r.event);
}
// The length of a name without its copy number: "Beam (3)" and "Beam 3" are "Beam".
static std::size_t copyNameLength(const char* name)
{
    std::size_t length=std::strlen(name);
    for(;;){
        std::size_t end=length;
        const bool bracket=end&&name[end-1]==')';if(bracket)--end;
        const std::size_t digits=end;while(end&&name[end-1]>='0'&&name[end-1]<='9')--end;
        if(end==digits||!end)return length;
        if(bracket){if(name[end-1]=='-')--end;if(!end||name[end-1]!='(')return length;--end;}
        else if(name[end-1]!=' ')return length;
        while(end&&name[end-1]==' ')--end;
        if(!end)return length;
        length=end;
    }
}
void TutorialSession::bindObjectDamage()
{
    roomFsms.clearObjectDamage();
#ifndef __PSP__
    // HKPSP_OBJECT_DAMAGE=1: every spike, pit and acid of the room rules, and every object bound here.
    if(std::getenv("HKPSP_OBJECT_DAMAGE")&&rules_)for(const auto& h:rules_->hazards)
        std::printf("room hazard: %s %u %.2f %.2f %.2f %.2f\n",sceneName(),h.hazardType(),double(h.trigger.left),double(h.trigger.bottom),double(h.trigger.right),double(h.trigger.top));
#endif
    const auto& objects=roomFsms.loadedObjects();
    for(const auto& o:objects){
        if(!(o.collider||(o.flags&48))||!o.name[0])continue;  // a spawned copy names no collider, only its flags
        const std::size_t length=copyNameLength(o.name);int amount=0;unsigned type=1;bool shadow=false;
        for(const char* row=objectDamageTable;*row&&!amount;row=std::strchr(row,'\n')+1){
            const char* value=std::strchr(row,'=');const char* at=row;
            if(const char* colon=static_cast<const char*>(std::memchr(at,':',std::size_t(value-at)));colon){
                if(std::strlen(sceneName())!=std::size_t(colon-at)||std::strncmp(at,sceneName(),std::size_t(colon-at)))continue;
                at=colon+1;}
            if(const char* slash=static_cast<const char*>(std::memchr(at,'/',std::size_t(value-at)));slash){
                if(o.parentIndex<0)continue;
                const char* parent=objects[std::size_t(o.parentIndex)].name;
                if(copyNameLength(parent)!=std::size_t(slash-at)||std::strncmp(at,parent,std::size_t(slash-at)))continue;
                at=slash+1;}
            if(std::size_t(value-at)==length&&!std::strncmp(at,o.name,length)){amount=value[1]-'0';if(value[2]=='#'){type=unsigned(value[3]-'0');shadow=value[4]=='s';}}
        }
        if(!amount)continue;
        bool body=o.hasHealth();  // an enemy's own colliders hurt through its body
        for(int up=o.parentIndex;up>=0&&!body;up=objects[std::size_t(up)].parentIndex)body=objects[std::size_t(up)].hasHealth();
        if(body)continue;
        roomFsms.addObjectDamage(o,amount,type,shadow);
#ifndef __PSP__
        static const bool report=std::getenv("HKPSP_OBJECT_DAMAGE")!=nullptr;
        if(report)std::printf("object damage: %s %u %s %d type %u\n",sceneName(),unsigned(o.owner),o.name,amount,type);
#endif
    }
}
void TutorialSession::bindFsmEnemyChildren(std::uint32_t enemy)
{
    const auto& objs=roomFsms.loadedObjects();
    const auto found=std::find_if(fsmEnemies_.begin(),fsmEnemies_.end(),[&](const auto& e){return e.owner==enemy;});
    if(found==fsmEnemies_.end())return;
    auto& e=*found;
    e.childBegin=e.childEnd=unsigned(fsmEnemyChildren_.size());
    e.wakeRegion=0;
    const auto* root=roomFsms.object(e.owner);if(!root)return;
    const char* row=contactDamageRow(root->name);
    e.contact=contactDamageOf(row);
    for(const auto& o:objs){
        if(!e.wakeRegion&&o.parent==e.owner&&!std::strcmp(o.name,"Wake Region"))e.wakeRegion=o.owner;
        if(o.owner==e.owner)continue;
        bool under=false;
        for(int k=o.parentIndex;k>=0&&!under;k=objs[std::size_t(k)].parentIndex)under=objs[std::size_t(k)].owner==e.owner;
        if(!under)continue;
        auto& child=fsmEnemyChildren_.emplace_back();
        child.enemy=e.owner;child.owner=o.owner;child.x=o.x-root->initialX;child.y=o.y-root->initialY;child.scaleX0=root->scaleX;
        child.ownX=std::fabs(o.scaleX);child.ownY=std::fabs(o.scaleY);
        child.box={o.box.left-root->initialX,o.box.bottom-root->initialY,o.box.right-root->initialX,o.box.top-root->initialY};
        fsmEnemyChildren_.back().damage=childContactDamage(row,o.name);
    }
    e.childEnd=unsigned(fsmEnemyChildren_.size());
}
bool TutorialSession::checkGreenpathOwnership()
{
    bool exclusive=true;
    for(const auto& enemy:fsmEnemies_)if(enemy.gp){
        const int slot=greenpath.slotOf(enemy.owner);
        if(slot<0||greenpath.actors[unsigned(slot)].fsmDriven)continue;
        std::fprintf(stderr,"Room load: dual_enemy_owners=%u scene=%s owner=%u\n",
                     ++dualEnemyOwners,sceneName(),unsigned(enemy.owner));
        exclusive=false;
    }
    return exclusive;
}
void TutorialSession::bindFsmEnemyBody(FsmEnemy& e)
{
    auto* o=roomFsms.sharedObject(e.owner);auto* fb=sceneEnemies.fsmBody(e.owner);
    roomFsms.setExternal(e.owner);e.body=true;
    // No collider box exported (Jellyfish, Plant Trap); later steps write the body's own box into the object.
    if(const auto* o=roomFsms.object(e.owner)){e.boxless=!o->colliderOn&&!(o->box.right>o->box.left);e.colliderAuthored=o->colliderOn;}

    if(!fb)return;
    for(const auto& spawn:sceneEnemies.spawns())if(spawn.owner==e.owner){
        if(const auto* placement=findGreenpathEnemy(spawn.prefab)){
            greenpath.replacePlacement(placement->kind);
            fb->config.authoredWakeTrigger=true;
        }
        break;
    }
    // A split FSM actor can keep the authored animator on a renderer child (Hollow Knight owner 470).
    // Seed the shared body from that clip before the first sync, while authored defaults cover actors
    // whose root starts without a Tk2d play (Mushroom Roller/Turret).
    const char* initialClip=o->clip.empty()?nullptr:o->clip.c_str();
    unsigned initialFrame=o->clipFrame;
    for(const auto& child:roomFsms.loadedObjects()){
        bool descendant=false;
        for(auto up=child.parent;up;){
            if(up==e.owner){descendant=true;break;}
            const auto* parent=roomFsms.object(up);if(!parent)break;up=parent->parent;
        }
        const auto* live=!initialClip&&descendant&&child.renderer?roomFsms.object(child.owner):nullptr;
        if(live&&!live->clip.empty()){initialClip=live->clip.c_str();initialFrame=live->clipFrame;}
    }
    if(initialClip)sceneEnemies.fsmBodyClip(e.owner,initialClip,initialFrame);
    if(!roomFsms.hasFall(e.owner))o->gravity=fb->config.gravity;
    // The room table carries no transform scale (every object starts at +1); the placement does. The body's
    // object takes the placement's localScale: GetScale reads it (False Knight New -1.3, mirrored), its
    // children's offsets mirror with it (bindFsmEnemyChildren runs after this) and local SetPosition on a
    // child scales by it (Head hidden at local y 150, shown at -3.27).
    o->scaleX=fb->scale.x;o->scaleY=fb->scale.y;
    // A pooled copy (export flag 128) keeps its box around its own origin, not around its place in the room.
    if(o->box.right>o->box.left&&o->box.top>o->box.bottom){
        const float ox=(o->flags&128)?0.f:o->x,oy=(o->flags&128)?0.f:o->y;
        fb->local={o->box.left-ox,o->box.bottom-oy,o->box.right-ox,o->box.top-oy};
    }
    if(auto* co=sceneEnemies.fsmBodyObject(e.owner)){
        // Bind from the serialized HealthManager row, not the live FSM object: a room-entry reset can already
        // have replaced the live one when this attaches the shared body (bosses read hp 1 from it).
        const RoomFsms::Authored* h=roomFsms.loadedObject(e.owner);if(!h)h=o;
        if(h->hasHealth()){
            co->health.ignoreAcid|=h->ignoreAcid;
            co->health.hp=h->hp;co->health.specialDeath=h->specialDeath;
        }else if(sceneEnemies.fsmBodyWithoutHealth(e.owner))co->hasHealth=false;
    }
    e.startX=fb->position.x;e.injury=fb->injurySerial;
}
// An enemy its FSM creates during play (the Grub Mimic inside a Colosseum bottle) is not in the list bindFsmEnemies
// went through at room start: bind its shared body here, or it is neither drawn nor killed at 0 hp.
void TutorialSession::bindSpawnedEnemy(std::uint32_t owner)
{
    fsmEnemies_.push_back({owner,0});
    if(!roomFsms.sharedObject(owner)||!sceneEnemies.pendingFsmBody(owner))return;
    bindFsmEnemyBody(fsmEnemies_.back());
    bindFsmEnemyChildren(owner);
}
void TutorialSession::bindFsmEnemies()
{
    fsmWalkers_.clear();
    static constexpr WalkerConfig wandering{"idle","turn","walk",0,false,false,2.5f,1.5f,4,1.5f,true,-1,false,0,1,false,0,-1.5f,1.5f,false,false,false,true};
    static constexpr WalkerConfig inactiveWandering{"idle","turn","walk",0,false,false,2.5f,1.5f,4,1.5f,true,-1,true,0,1,false,0,-1.5f,1.5f,false,false,false,true};
    static constexpr WalkerConfig hornhead{"idle","turn","walk",0,false,false,2.5f,1.5f,4.5f,2,true,-1,false,0,1,false,0,-2.5f,2.5f,false,false,false,true};
    const auto bindWalker=[&](FsmEnemy& enemy,const WalkerConfig& config,const char* prefix){
        const auto* object=roomFsms.object(enemy.owner);
        enemy.walkerIndex=int(fsmWalkers_.size());
        auto& walker=fsmWalkers_.emplace_back();
        walker.position={object->x,object->y};walker.scale.x=object->scaleX;
        walker.clipPrefix=prefix;walker.walkerInit(&config);
    };
    // A table FSM without its native crawler (not bound, other kind) stays off, as every enemy FSM did before.
    for(std::size_t i=0;i<fsmEnemies_.size();){
        auto& e=fsmEnemies_[i];auto* c=e.kind==1?&crawlers[e.index]:fsmCrawler(e);auto* v=fsmBuzzer(e);
        auto* gz=e.kind==0?sceneEnemies.gruzzer(e.owner):nullptr;
        auto* hk=e.kind==0?sceneEnemies.husk(e.owner):nullptr;
        // The Greenpath bank loads after the room FSM starts; reserve ownership on its placed identity first.
        // Massive Moss Charger shares the script name but has a shared body: without one here it froze in its first leap.
        if(e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)&&!sceneEnemies.pendingFsmBody(e.owner)&&
           (roomFsms.fsm(e.owner,"Moss Walker")||roomFsms.fsm(e.owner,"Pigeon")||roomFsms.fsm(e.owner,"Mozzie")||
            roomFsms.fsm(e.owner,"Acid Walker")||roomFsms.fsm(e.owner,"Mossy Control")||roomFsms.fsm(e.owner,"Moss Knight Control"))){
            roomFsms.setExternal(e.owner);e.gp=true;greenpath.bindFsmOwner(e.owner);
            // The Moss Knight walks by its Walker (3.5, no pauses, turns to a seen hero); its FSM only starts and stops it.
            if(roomFsms.fsm(e.owner,"Moss Knight Control")){
                static constexpr WalkerConfig knight{"Idle","Turn","Walk",0,false,false,2.5f,1.5f,4,1.5f,false,-1,false,0,1,false,0,-3.5f,3.5f,false,false,false,true};
                bindWalker(e,knight,greenpathProfile(GreenpathKind::MossKnight).prefix);
            }
            ++i;continue;}
        // Blocker (Elder Baldur): its Blocker Control FSM drives the native body (clip, invincibility, when to shoot); the
        // native code keeps health, the goop shots and the roller.
        if(e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)&&roomFsms.fsm(e.owner,"Blocker Control")&&sceneEnemies.elderFsm(e.owner)){
            auto* eb=sceneEnemies.elderFsm(e.owner);roomFsms.setExternal(e.owner);e.elder=true;eb->fsmDriven=true;
            e.startX=eb->position.x;e.injury=eb->injurySerial;++i;continue;}
        // A Ruins Sentry: its "Ruins Sentry" FSM drives the native C-encounter body (Walker, velocity, Slash1 / Slash2).
        // An enemy with no native code (Ceiling Dropper): the shared FsmBody carries it. Its collider is the FSM object's
        // table box around the placement; its HP the room's HealthManager HP.
        if(e.kind==0&&!c&&!v&&!gz&&(!hk||hk->kind()==EnemyBKind::HuskHornhead)&&roomFsms.sharedObject(e.owner)&&sceneEnemies.pendingFsmBody(e.owner)){
            bindFsmEnemyBody(e);++i;continue;}
        // A sentry the scene activates later (Ruins1_05 Fat B) has no body yet: it is found by owner every frame
        // (syncFsmEnemiesIn), as the Greenpath kinds are.
        if(e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)&&(roomFsms.fsm(e.owner,"Ruins Sentry Fat")||roomFsms.fsm(e.owner,"Flying Sentry Nail"))){
            roomFsms.setExternal(e.owner);e.sentry=true;
            // The Flying Sentry has no Walker: its FSM sets both velocity axes.
            sceneEnemies.bindSentryFsmOwner(e.owner);
            if(auto* st=sceneEnemies.sentry(e.owner)){st->fsmSlash=0;
                e.startX=st->position.x;e.injury=st->injurySerial;
            }
            if(roomFsms.fsm(e.owner,"Ruins Sentry Fat"))bindWalker(e,sentryWalker,enemyCProfile(EnemyCKind::HeavySentry).prefix);
            const auto& objs=roomFsms.loadedObjects();
            for(const auto& o:objs){
                bool under=false;
                for(int k=o.parentIndex;k>=0&&!under;k=objs[std::size_t(k)].parentIndex)under=objs[std::size_t(k)].owner==e.owner;
                if(!under)continue;
                if(!std::strncmp(o.name,"Slash1",7))e.slash1=o.owner;
                else if(!std::strncmp(o.name,"Slash2",7))e.slash2=o.owner;
                // Ruins Sentry Fat: Ground Slash and Charge Hit take the same two hitbox bits.
                else if(!std::strncmp(o.name,"Ground Slash",13))e.slash1=o.owner;
                else if(!std::strncmp(o.name,"Charge Hit",11))e.slash2=o.owner;
                else if(!std::strncmp(o.name,"Slash Hit",10))e.slash1=o.owner;  // Flying Sentry
            }
            ++i;continue;}
        if(e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)&&sceneEnemies.spitterDrive(e.owner,true)){
            roomFsms.setExternal(e.owner);e.spitter=true;Vec2 p{},vel{};Rect b{};bool alive=false;
            sceneEnemies.spitterBody(e.owner,p,vel,b,alive);e.startX=p.x;++i;continue;}
        if(auto* jb=e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)?sceneEnemies.jellyBaby(e.owner):nullptr){
            roomFsms.setExternal(e.owner);e.jelly=true;jb->fsmDriven=true;e.startX=jb->position.x;++i;continue;}
        if(auto* fb=e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)?sceneEnemies.fungoon(e.owner):nullptr){
            roomFsms.setExternal(e.owner);e.fungoon=true;fb->fsmDriven=true;e.startX=fb->position.x;++i;continue;}
        if(e.kind==0&&!c&&!v&&!gz&&!hk&&roomFsms.sharedObject(e.owner)&&sceneEnemies.flyerDrive(e.owner,true)){
            roomFsms.setExternal(e.owner);e.flyer=true;Vec2 p{},vel{};Rect b{};bool alive=false;
            sceneEnemies.flyerBody(e.owner,p,vel,b,alive);e.startX=p.x;++i;continue;}
        if(roomFsms.sharedObject(e.owner)&&(c||v||gz||hk)){
            roomFsms.setExternal(e.owner);
            if(c){c->fsmDrive(true);e.startX=c->position.x;e.injury=c->injurySerial;}
            else if(v){v->fsmDrive(true);e.startX=v->position.x;e.injury=v->injurySerial;}
            else if(gz){gz->fsmDrive(true);e.startX=gz->position.x;e.injury=gz->injurySerial;}
            else{hk->fsmDrive(true);e.startX=hk->position.x;e.injury=hk->injurySerial;
                const bool inactive=!std::strcmp(sceneName(),"Crossroads_ShamanTemple")&&
                    !std::strcmp(roomFsms.object(e.owner)->name,"Zombie Runner");
                bindWalker(e,hk->kind()==EnemyBKind::HuskHornhead?hornhead:inactive?inactiveWandering:wandering,
                           enemyBRegistry[unsigned(hk->kind())].prefix);}
            ++i;continue;}
        roomFsms.disable(fsmEnemies_[i].owner);fsmEnemies_.erase(fsmEnemies_.begin()+std::ptrdiff_t(i));
    }
    for(const auto& object:roomFsms.loadedObjects())
        if((object.flags&128)&&roomFsms.fsm(object.owner,"Roller")&&
           !std::strcmp(object.name,"Spawn Roller v2"))roomFsms.setExternal(object.owner);
    bindFsmEnemyChildren();
    // Pooled instances drawn from a converted tk2d library (room-spawns.bin HRPV): their banks load with the room.
    poolEffectMisses=0;poolRows_.clear();
    // An empty bank: a particle prefab that only recycles itself (Dust Hit Plume R), nothing to draw.
    for(const auto& v:roomFsms.poolVisuals())if(v.bank[0]&&!sceneEnemies.bindPoolEffect(sceneAssetRoot_,v.owner,v.bank,v.clip))++poolEffectMisses;
    syncFsmEnemiesIn();
    for(const auto& enemy:fsmEnemies_){
        const auto* object=roomFsms.object(enemy.owner);
        const auto* husk=fsmHusk(enemy);
        const auto* sentry=enemy.sentry?sceneEnemies.sentry(enemy.owner):nullptr;
        const auto* crawler=fsmCrawler(enemy);
        const auto* buzzer=fsmBuzzer(enemy);
        const auto* gruzzer=fsmGruzzer(enemy);
        const auto* elder=enemy.elder?sceneEnemies.elderFsm(enemy.owner):nullptr;
        const auto* jelly=enemy.jelly?sceneEnemies.jellyBaby(enemy.owner):nullptr;
        const auto* fungoon=enemy.fungoon?sceneEnemies.fungoon(enemy.owner):nullptr;
        if(!object||!object->external||(husk&&!husk->fsmDriven())||
           (sentry&&!sentry->fsmDriven)||(crawler&&!crawler->fsmDriven())||
           (buzzer&&!buzzer->fsmDriven())||(gruzzer&&!gruzzer->fsmDriven())||
           (elder&&!elder->fsmDriven)||(jelly&&!jelly->fsmDriven)||(fungoon&&!fungoon->fsmDriven)||
           ((enemy.spitter||enemy.flyer)&&!sceneEnemies.projectileBodyFsmDriven(enemy.owner))){
            ++dualEnemyOwners;
            std::fprintf(stderr,"Room load: dual_enemy_owners=%u scene=%s owner=%u\n",
                         dualEnemyOwners,sceneName(),unsigned(enemy.owner));
        }
    }
}
// Pooled instances with a tk2d presentation follow their table object: shown while active, the default clip replays on
// each spawn, RecycleAfter2dtkAnimation recycles the copy once its Once clip ends, and DamageHero (damageDealt as an FSM
// set it, SetDamageHeroAmount) hurts the hero while the collider is on. Hazard types other than 1 (spikes, acid, pits) respawn
// the hero instead. The room flow owns the shared HeroController hazard contract.
void TutorialSession::syncPoolEffects()
{
    // Most copies of the pools wait inactive (False Knight's room: 228 copies): nothing changes for them, so only their
    // table row is read. The row is found once and checked by its owner.
    const auto& visuals=roomFsms.poolVisuals();
    const auto& table=roomFsms.objects();
    if(poolRows_.size()!=visuals.size())poolRows_.assign(visuals.size(),PoolRow{});
    for(std::size_t index=0;index<visuals.size();++index){
        const auto& v=visuals[index];auto& row=poolRows_[index];
        if(row.at>=table.size()||table[row.at].owner!=v.owner){
            const auto* found=roomFsms.object(v.owner);if(!found)continue;
            for(row.at=0;row.at<table.size()&&&table[row.at]!=found;)++row.at;
            if(row.at>=table.size())continue;
        }
        const auto* o=&table[row.at];
        // Live while active; drawn while its renderer is on too (SetSpriteRenderer / SetMeshRenderer; Falling Barrel Break).
        const bool active=o->active&&!o->destroyed;
        if(!active&&!row.live)continue;
        row.live=active;
        // SetRotation y 180 (Shockwave Spurt L y rotate) mirrors the sprite in x; x 180 mirrors it in y.
        const auto flip=[](float a){a=std::fmod(std::fabs(a),360.f);return a>90.f&&a<270.f?-1.f:1.f;};
        const float sx=o->scaleX*v.spriteScaleX*flip(o->angleY),sy=o->scaleY*v.spriteScaleY*flip(o->angleX);
        const auto bounds=RoomFsms::colliderBounds(*o);
        const Rect box{bounds.left,bounds.bottom,bounds.right,bounds.top};
        const bool hurts=active&&(v.flags&8)&&o->colliderOn;
        if(!v.bank[0]){
            if(hurts&&overlaps(box,bodyBounds(simulation.hero.position)))
                flow.damageHero(simulation.hero,simulation,o->damageHero>=0?o->damageHero:v.damage,v.hazard,
                                o->x<simulation.hero.position.x?1:-1,v.hazard==3&&simulation.hero.abilities.acidArmour);
            continue;
        }
        const int damage=hurts&&v.hazard==1?(o->damageHero>=0?o->damageHero:v.damage):0;
        // DebrisParticle: the sprite and colour (white / black) its OnEnable chose.
        if(sceneEnemies.poolEffect(v.owner,active,o->visible,v.serial,{o->x,o->y},sx,sy,o->angle*.017453293f,box,damage,
                                   std::clamp(o->alpha,0.f,1.f),!o->clip.empty()?o->clip.c_str():
                                   (v.body>=0?v.spriteName(roomFsms.debrisBodies()):nullptr),v.tint,
                                   (v.flags&32768)!=0,o->clipPlays,o->clipFrame)&&(v.flags&2))
            roomFsms.recycle(v.owner);
        if(hurts&&v.hazard!=1&&overlaps(box,bodyBounds(simulation.hero.position)))
            flow.damageHero(simulation.hero,simulation, o->damageHero>=0?o->damageHero:v.damage,v.hazard,
                            o->x<simulation.hero.position.x?1:-1, v.hazard==3&&simulation.hero.abilities.acidArmour);
    }
}
CombatObject* TutorialSession::fsmEnemyCombatObject(std::uint32_t owner)
{
    if(auto* object=sceneEnemies.combatObject(owner))return object;
    if(const int index=greenpath.slotOf(owner);index>=0)return &greenpath.objects[unsigned(index)];
    for(const auto& enemy:fsmEnemies_)if(enemy.owner==owner&&enemy.kind!=0)
        return &objects[enemy.kind==1?enemy.index:crawlerCount+doorCount+enemy.index];
    return nullptr;
}
void TutorialSession::syncFsmEnemiesIn(float seconds)
{
    roomFsms.bindHitReceivers([&](std::uint32_t owner){return fsmEnemyCombatObject(owner);});
    // WalkLeftRight probes the terrain from the object's box: give it the body's position before the FSMs step.
    for(auto& e:fsmEnemies_){
        auto* o=roomFsms.sharedObject(e.owner);if(!o)continue;
        Vec2 p{},vel{};Rect b{};std::uint32_t injury=0;
        // A King's Pass actor rebinds (activation, retry) with its native walk: hand it back to the FSM.
        if(auto* c=fsmCrawler(e)){if(!c->alive())continue;if(!c->fsmDriven())c->fsmDrive(true);c->flash.hitFlash=o->hitFlash;
            p=c->position;vel=c->velocity;b=c->bounds();injury=c->injurySerial;}
        else if(auto* v=fsmBuzzer(e)){if(!v->alive())continue;if(!v->fsmDriven())v->fsmDrive(true);p=v->position;vel=v->velocity;b=v->bounds();injury=v->injurySerial;}
        else if(e.body){auto* fb=sceneEnemies.fsmBody(e.owner);if(!fb)continue;
            if(fb->gone){
                // A hit dealt by an FSM (Battle Control Kill Zombies: TakeDamage 9999) or outside this sync takes the body
                // away first: its room object dies here, or its FSMs would run on without a corpse.
                if(const auto* co=sceneEnemies.fsmBodyObject(e.owner);co&&co->health.dead&&!o->dead&&!sceneEnemies.fsmBodyDeathManaged(e.owner)){
                    if(e.hpSeen>0&&co->health.hp<=0)roomFsms.sendTo(e.owner,"ZERO HP");
                    e.hpSeen=co->health.hp;roomFsms.killExternal(e.owner);
                }
                continue;
            }
            fb->hitFlash=o->hitFlash;
            p=fb->position;vel=fb->velocity;injury=fb->injurySerial;e.inX=p.x;e.inY=p.y;
            // Walker inputs (main camera, hero sight) and the TURN RIGHT / TURN LEFT events it sent.
            fb->camera=flow.camera;fb->seesHero=fb->walker&&fb->walker->sight&&roomFsms.seesHero(e.owner);
            if(fb->walkerEvents&1u)roomFsms.sendTo(e.owner,"TURN RIGHT");
            if(fb->walkerEvents&2u)roomFsms.sendTo(e.owner,"TURN LEFT");
            fb->walkerEvents=0;
            // While the Walker runs, the FSM reads its facing (GetScale, FaceObject start from it).
            if(fb->ownsHorizontal())o->scaleX=fb->scale.x;
            b=fb->bounds();
            // The body's contacts: CheckCollisionSide / Collision2dEventLayer (Ceiling Dropper Dive -> Explode).
            {const unsigned bonks=fb->bonks;fb->bonks=0;roomFsms.sidesTouched(e.owner,bonks);}}
        else if(e.sentry){auto* st=sceneEnemies.sentry(e.owner);
            if(!st||!st->alive())continue;
            p=st->position;vel=st->velocity;b=st->bounds();injury=st->injurySerial;
            // Off the Walker the FSM owns the x velocity: hand it back what it last set. Copying the body's velocity
            // undid a one-shot SetVelocity2d whenever no physics step ran between two FSM frames (Single Recover's
            // x 0 was lost and the sentry dashed on at 23, Ruins1_17 2026-12-07).
            if(st->kind!=EnemyCKind::FlyingSentry)vel.x=st->fsmVx;
            // The body's contacts: CheckCollisionSide events (Fat In Air: bottom -> LAND).
            {const unsigned bonks=st->fsmBonks;st->fsmBonks=0;roomFsms.sidesTouched(e.owner,bonks);}
        }
        else if(e.spitter){bool alive=false;if(!sceneEnemies.spitterBody(e.owner,p,vel,b,alive)||!alive)continue;}
        else if(e.gp){
            const int gs=greenpath.slotOf(e.owner);if(gs<0)continue;
            auto& a=greenpath.actors[unsigned(gs)];if(!a.alive())continue;
            p=a.position;vel=a.velocity;b=a.bounds();e.inX=p.x;e.inY=p.y;
            if(!e.awake){e.awake=true;e.startX=p.x;}  // start X for the FSM readout
            const unsigned bonks=a.fsmBonks;a.fsmBonks=0;roomFsms.sidesTouched(e.owner,bonks);
        }
        else if(e.jelly){auto* jb=sceneEnemies.jellyBaby(e.owner);if(!jb||!sceneEnemies.jellyBabyAlive(e.owner,b))continue;p=jb->position;vel=jb->velocity;}
        else if(e.fungoon){
            auto* fb=sceneEnemies.fungoon(e.owner);if(!fb||!sceneEnemies.fungoonAlive(e.owner,b))continue;
            p=fb->position;vel=fb->velocity;
            // The C# Wake Region (56 x 32 on the baby) sends WAKE / SLEEP; bumped sides go to CheckCollisionSideEnter.
            const bool wake=overlaps(boxBounds(fb->position,{-28,-16,28,16}),bodyBounds(simulation.hero.position));
            if(wake!=e.awake&&roomFsms.acceptsEvents(e.owner)){e.awake=wake;roomFsms.sendTo(e.owner,wake?"WAKE":"SLEEP");}
            const unsigned bonks=fb->fsmBonks;fb->fsmBonks=0;
            roomFsms.sidesTouched(e.owner,bonks&10u);
        }
        else if(e.flyer){bool alive=false;if(!sceneEnemies.flyerBody(e.owner,p,vel,b,alive)||!alive)continue;
            bool wake=false,right=false,left=false;
            if(sceneEnemies.flyerSenses(e.owner,bodyBounds(simulation.hero.position),wake,right,left)&&
               (wake!=e.awake||right!=e.attackR||left!=e.attackL)&&roomFsms.acceptsEvents(e.owner)){
                if(wake!=e.awake){e.awake=wake;roomFsms.sendTo(e.owner,wake?"WAKE":"SLEEP");}
                if(right&&!e.attackR)roomFsms.sendTo(e.owner,"HERO ENTER R");
                if(left&&!e.attackL)roomFsms.sendTo(e.owner,"HERO ENTER L");
                e.attackR=right;e.attackL=left;
            }}
        else if(e.elder){auto* eb=sceneEnemies.elderFsm(e.owner);if(!eb)continue;
            // Its spawned roller (slash1: the pooled Spawn Roller v2 its Roller FSM runs on) follows the native body;
            // a dead or gone roller frees its pooled copy (Can Roller? then finds none).
            if(e.slash1){
                auto* ro=roomFsms.sharedObject(e.slash1);const auto& r=eb->roller;
                if(!ro||r.phase==ElderBaldur::RollerPhase::Gone||r.phase==ElderBaldur::RollerPhase::Dead){
                    if(ro){roomFsms.despawn(e.slash1);}e.slash1=0;eb->rollerFsm=false;}
                else{
                    ro->x=r.position.x;ro->y=r.position.y;
                    if(physicsSteps_!=e.physicsAtOut){ro->vx=r.velocity.x;ro->vy=r.velocity.y;}
                    e.inY=ro->vy;
                    const Rect rb=eb->rollerBounds();ro->box={rb.left,rb.bottom,rb.right,rb.top};
                    const unsigned bonks=eb->rollerBonks;eb->rollerBonks=0;roomFsms.sidesTouched(e.slash1,bonks);
                    if(eb->rollerHits!=e.slash2){e.slash2=eb->rollerHits;roomFsms.sendTo(e.slash1,"RECOIL HORIZONTAL");}
                }
            }
            if(!eb->alive())continue;
            p=eb->position;b=eb->bounds();injury=eb->injurySerial;
        }
        else if(auto* hk=e.kind==0?sceneEnemies.husk(e.owner):nullptr){if(!hk->alive())continue;
            hk->fsmDrive(true);p=hk->position;vel=hk->velocity;b=hk->bounds();injury=hk->injurySerial;}
        else if(auto* gz=e.kind==0?sceneEnemies.gruzzer(e.owner):nullptr){if(!gz->alive())continue;p=gz->position;vel=gz->velocity;b=gz->bounds();injury=gz->injurySerial;
            // The body's contacts this step: CheckCollisionSide events (BONK UP / RIGHT / DOWN / LEFT).
            const unsigned bonks=gz->takeFsmBonks();roomFsms.sidesTouched(e.owner,bonks);}
        else{
            if(auto* nativeHealth=sceneEnemies.combatObject(e.owner)){
                const int previousHp=e.hpSeen;
                const int hp=nativeHealth->health.hp;
                if(hp!=previousHp){
                    o->hp=hp;e.hpSeen=hp;
                    if(previousHp>=0&&hp<previousHp)roomFsms.sendTo(e.owner,"TOOK DAMAGE");
                    if(previousHp>0&&hp<=0)roomFsms.sendTo(e.owner,"ZERO HP");
                }
            }
            continue;
        }
        o->x=p.x;o->y=p.y;e.inX=p.x;e.inY=p.y;
        roomFsms.syncRecoilBounds(e.owner,p.x,p.y);
        // The body's velocity is news only after a physics step: with none since the FSM last set it, copying it back
        // undid a one-shot SetVelocity2d (the frame and physics clocks drift, about one FSM frame in six has no step).
        if(physicsSteps_!=e.physicsAtOut){o->vx=vel.x;o->vy=vel.y;}
        e.vyIn=o->vy;
        // RoomFsms::worldBox gives a non-pooled object its table box: the probes need the moving body's bounds.
        o->box={b.left,b.bottom,b.right,b.top};
        if(e.walkerIndex>=0){
            auto& walker=fsmWalkers_[std::size_t(e.walkerIndex)];
            if(e.sentry){walker.bank=sceneEnemies.encounterC().bank();walker.carriedAnimation=&sceneEnemies.sentry(e.owner)->animation;}
            else if(e.gp){
                const int gs=greenpath.slotOf(e.owner);
                if(gs>=0){walker.bank=greenpath.bank();walker.carriedAnimation=&greenpath.actors[unsigned(gs)].animation;}
            }
            else if(auto* hk=sceneEnemies.husk(e.owner)){walker.bank=hk->animationBank();walker.carriedAnimation=&hk->animation;}
            syncWalkerClip(e);
            walker.position=p;walker.local={b.left-p.x,b.bottom-p.y,b.right-p.x,b.top-p.y};
            walker.scale.x=o->scaleX;walker.velocity={o->vx,o->vy};walker.camera=flow.camera;walker.heroPos=simulation.hero.position;
            walker.seesHero=walker.walker->sight&&roomFsms.seesHero(e.owner);
            if(terrain_){walker.world=terrain_->world();walker.hasWorld=true;}
            if(seconds>0&&!testFreezeEnemies)walker.walkerUpdate(seconds);
            if(walker.drives()){o->vx=walker.velocity.x;o->scaleX=walker.scale.x;}
            const auto events=walker.walkerEvents;walker.walkerEvents=0;
            if(events&1u)roomFsms.sendTo(e.owner,"TURN RIGHT");
            if(events&2u)roomFsms.sendTo(e.owner,"TURN LEFT");
        }
        // HealthManager.TakeDamage sends TOOK DAMAGE to the enemy's FSMs (chaser: Idle -> Startles?).
        const bool injured=injury!=e.injury;
        if(injured){e.injury=injury;roomFsms.sendTo(e.owner,"TOOK DAMAGE");}
        // HealthManager.Invincible (decompiled): a blocked hit sends BLOCKED HIT to the enemy (wakes the sleeping Crystal
        // Guardian, starts shield counters).
        if(const auto* co=fsmEnemyCombatObject(e.owner)){
            const int blocks=int(co->health.blocks);
            const bool blocked=blocks>e.blocksSeen;e.blocksSeen=blocks;
            if(blocked)roomFsms.sendTo(e.owner,"BLOCKED HIT");}
        // The shared body keeps the HealthManager hp the FSM reads (GetHP / Check Health) and writes (SetHP).
        // HealthManager.Die (decompiled IL): ZERO HP to the object's FSMs, then with hasSpecialDeath a NonFatalHit
        // instead of dying.
        if(e.body){
            if(auto* co=sceneEnemies.fsmBodyObject(e.owner)){
                const int previousHp=e.hpSeen;
                if(co->health.hp!=e.hpSeen){o->hp=co->health.hp;e.hpSeen=co->health.hp;}
                if(previousHp>0&&co->health.hp<=0)roomFsms.sendTo(e.owner,"ZERO HP");
                // Scene-owned HealthManager.Die marks the combat body dead, while the external room object has no
                // native HealthManager to perform the matching RoomFsms::kill transition.
                if(co->health.dead&&!o->dead)roomFsms.killExternal(e.owner);
            }
        }
    }
    for(auto& c:fsmEnemyChildren_){
        const auto* root=roomFsms.object(c.enemy);auto* o=roomFsms.sharedObject(c.owner);
        if(!root||!o)continue;
        // A child the FSM set free (Crystal Guardian's Beam) stays where it was put, but its frames still decide its hit area.
        if(!roomFsms.isChildOf(c.owner,c.enemy))c.placed=false;
        else{
        // A child follows its root's mirror (FlipScale / SetScale): Moss Walker Wall / Edge Range Obj stay in front.
        const float k=(root->scaleX<0)!=(c.scaleX0<0)?-1.f:1.f;
        // An FSM moved the child since the last follow (SetPosition: False Knight Head to local y 150 / -3.27): its
        // offset from the root is the new one from here on, instead of snapping back to the bind-time offset.
        if(c.placed&&(o->x!=c.setX||o->y!=c.setY)){
            const float dx=o->x-c.setX,dy=o->y-c.setY;
            c.x+=k*dx;c.y+=dy;c.box.left+=k*dx;c.box.right+=k*dx;c.box.bottom+=dy;c.box.top+=dy;
        }
        o->x=root->x+k*c.x;o->y=root->y+c.y;c.setX=o->x;c.setY=o->y;c.placed=true;
        const float l=root->x+k*c.box.left,r=root->x+k*c.box.right;
        o->box={std::min(l,r),root->y+c.box.bottom,std::max(l,r),root->y+c.box.top};
        // A child its FSM resizes (SetScale, iTweenScaleTo: the gas of Volatile Mosskin and Fungified Husk grows) takes its
        // hit area along, about its own pivot.
        const float gx=c.ownX>1e-4f?std::fabs(o->scaleX)/c.ownX:1.f,gy=c.ownY>1e-4f?std::fabs(o->scaleY)/c.ownY:1.f;
        if(std::fabs(gx-1)>1e-3f||std::fabs(gy-1)>1e-3f)
            o->box={o->x+(o->box.left-o->x)*gx,o->y+(o->box.bottom-o->y)*gy,o->x+(o->box.right-o->x)*gx,o->y+(o->box.top-o->y)*gy};
        }
        c.frameType=0;
        if(c.damage<=0&&o->damageHero<=0)continue;
        const bool started=!c.shapeOn;c.shapeOn=o->active;
        if(!o->active)continue;
        if(started||c.shapeClip!=o->clip||(!c.shapes&&o->clip.empty()&&o->clipPlays!=c.shapePlays)){c.shapeClip=o->clip;c.shapePlays=o->clipPlays;
            const char* clip=o->clip.empty()?fsmAnimation().defaultClip(c.owner,o->clipPlays!=0):o->clip.c_str();
            if(!clip)clip=animationColliderStartClip(o->name);
            c.shapes=clip?animationColliderClip(o->name,clip):nullptr;}
        if(!c.shapes)continue;
        const auto& frame=animationColliderFrame(*c.shapes,started?0.f:roomFsms.clipElapsed(*o));
        const float* v=animationColliderValueData+frame.first;
        float sx=1,sy=1;roomFsms.worldScale(*o,sx,sy);
        const float turn=o->angle*.017453293f;const bool turned=std::fabs(std::sin(turn))>.01f||std::cos(turn)<0;
        if(frame.type==2&&frame.count>=4&&!turned){c.frameType=2;
            o->box={o->x+std::min(v[0]*sx,v[2]*sx),o->y+std::min(v[1]*sy,v[3]*sy),o->x+std::max(v[0]*sx,v[2]*sx),o->y+std::max(v[1]*sy,v[3]*sy)};
        }else if((frame.type==2&&frame.count>=4)||(frame.type==3&&frame.count>=3)){c.frameType=3;c.outline.clear();
            // Scaled, then turned with the object: an aimed beam hurts along its line, not in a level box.
            const float cs=turned?std::cos(turn):1.f,sn=turned?std::sin(turn):0.f;
            const auto corner=[&](float x,float y){x*=sx;y*=sy;c.outline.push_back({o->x+x*cs-y*sn,o->y+x*sn+y*cs});};
            if(frame.type==2){corner(v[0],v[1]);corner(v[2],v[1]);corner(v[2],v[3]);corner(v[0],v[3]);}
            else for(unsigned i=0;i<frame.count;++i)corner(v[i*2],v[i*2+1]);
            auto& b=o->box;b={c.outline[0].x,c.outline[0].y,c.outline[0].x,c.outline[0].y};
            for(const auto& p:c.outline){b.left=std::min(b.left,p.x);b.right=std::max(b.right,p.x);b.bottom=std::min(b.bottom,p.y);b.top=std::max(b.top,p.y);}
        }else c.frameType=1;
    }
}
void TutorialSession::syncFsmEnemiesOut()
{
    syncPoolEffects();
    for(const auto& run:roomFsms.corpseRuns()){
        const auto* o=roomFsms.object(run.owner);if(!o)continue;
        if(sceneEnemies.poolEffectBank(run.owner)){sceneEnemies.corpseCovers(run.enemy,run.owner);continue;}
        sceneEnemies.corpseView(run.enemy,run.owner,o->active&&!o->destroyed&&o->visible,run.landed,{o->x,o->y},o->scaleX,o->scaleY,o->angle*.017453293f);
    }
    // Attack children with a DamageHero hurt the hero while the FSM keeps them and their collider on; their table boxes
    // follow the body (syncFsmEnemiesIn). For every body an FSM drives: the Moss Knight's slashes hurt nobody before.
    const auto hurtByChildren=[&](const FsmEnemy& e,const auto& body,float bodyX){
        for(unsigned ci=e.childBegin;ci<e.childEnd;++ci){
            const auto& c=fsmEnemyChildren_[ci];
            const auto* ch=roomFsms.object(c.owner);if(!ch)continue;
            const int damage=ch->damageHero>=0?ch->damageHero:c.damage;
#ifndef __PSP__
            // HKPSP_STRIKES=<file>: every attack child of an enemy while it is on, and whether it can hurt now.
            static std::FILE* const strikes=[]{const char* path=std::getenv("HKPSP_STRIKES");return path?std::fopen(path,"a"):nullptr;}();
            if(strikes&&damage>0&&!ch->destroyed&&roomFsms.objectActive(*ch))
                std::fprintf(strikes,"%s\t%u\t%s\t%u\t%s\t%u\t%d\t%.2f\t%.2f\t%.2f\t%.2f\t%d\t%s\t%.1f\n",sceneName(),unsigned(e.owner),body.name,unsigned(c.owner),ch->name,
                    c.frameType,int(c.frameType?c.frameType>1:ch->colliderOn),double(ch->box.left),double(ch->box.bottom),double(ch->box.right),double(ch->box.top),damage,ch->clip.c_str(),double(ch->angle));
#endif
            if(damage<=0||!ch->active||ch->destroyed||c.frameType==1||(!c.frameType&&!ch->colliderOn)||!roomFsms.objectActive(*ch))continue;
            const Rect hero=bodyBounds(simulation.hero.position);
            if(overlaps(Rect{ch->box.left,ch->box.bottom,ch->box.right,ch->box.top},hero)&&
               (c.frameType!=3||polygonOverlapsBox(c.outline.data(),c.outline.size(),hero)))
                simulation.hero.takeDamage(damage,simulation.hero.position.x<bodyX?-1:1);}
    };
    for(auto& e:fsmEnemies_){
        e.physicsAtOut=physicsSteps_;
        auto* o=roomFsms.sharedObject(e.owner);if(!o)continue;
        if(e.walkerIndex>=0)syncWalkerClip(e);
        const bool replay=o->clipPlays!=e.clipPlays;e.clipPlays=o->clipPlays;
        const char* clip=o->clip.empty()?nullptr:o->clip.c_str();
        const Vec2 position{o->x,o->y};
        const bool moved=o->x!=e.inX||o->y!=e.inY;
        if(auto* c=fsmCrawler(e)){
            if(moved&&c->alive())c->position=position;
            if(c->alive()&&(o->scaleX<0)!=(c->scaleX<0))++e.turns;
            c->fsmStep(o->vx,o->scaleX,clip,replay);
        }else if(auto* v=fsmBuzzer(e)){
            if(moved&&v->alive())v->position=position;
            if(v->alive()&&(o->scaleX<0)!=(v->scaleX<0))++e.turns;
            v->fsmStep(o->vx,o->vy,o->scaleX,clip,replay);
        }else if(e.gp){
            const int gs=greenpath.slotOf(e.owner);
            if(gs>=0){auto& a=greenpath.actors[unsigned(gs)];
                if(!a.alive())continue;
                if(o->destroyed)a.fsmGone=true;
                a.velocity={o->vx,o->vy};a.fsmGravity=roomFsms.bodyGravity(*o);a.fsmDamage=o->damageHero;
                // Translate / SetPosition moved the object this step: the body follows.
                if(o->x!=e.inX||o->y!=e.inY){a.position={o->x,o->y};}
                // The body's mirror is -facing (GreenpathActor::bounds).
                const float f=o->scaleX*o->spriteScaleX<0?1.f:-1.f;if(f!=a.facing){a.facing=f;++e.turns;}
                a.size={std::fabs(o->scaleX*o->spriteScaleX),std::fabs(o->scaleY*o->spriteScaleY)};
                a.rotation=o->angle*.017453293f;
                if(replay&&clip)greenpath.playOriginal(unsigned(gs),clip,o->clipFrame);
                hurtByChildren(e,*o,a.position.x);
            }
        }else if(e.jelly){
            if(auto* jb=sceneEnemies.jellyBaby(e.owner)){
                if(moved)jb->position=position;
                jb->fsmVelocity={o->vx,o->vy};
                if((o->scaleX<0)!=(jb->scaleX<0)){jb->scaleX=-jb->scaleX;++e.turns;}
                if(replay)sceneEnemies.jellyBabyClip(e.owner,clip,o->clipFrame);
            }
        }else if(e.fungoon){
            if(auto* fb=sceneEnemies.fungoon(e.owner)){
                const char* st=roomFsms.state(e.owner);if(!st)st="";
                fb->fsmAwake=std::strcmp(st,"Sleep")!=0&&std::strcmp(st,"Init")!=0;
                if(moved)fb->position=position;
                fb->fsmVelocity={o->vx,o->vy};
                if((o->scaleX<0)!=(fb->scaleX<0)){fb->scaleX=-fb->scaleX;++e.turns;}
                if(replay&&clip)sceneEnemies.fungoonClip(e.owner,clip);
            }
        }else if(e.flyer){
            const char* st=roomFsms.state(e.owner);if(!st)st="";
            if(std::strncmp(st,e.state,sizeof(e.state))){std::snprintf(e.state,sizeof(e.state),"%s",st);++e.turns;}
            const unsigned spits=roomFsms.entries(e.owner,nullptr,"Spit");const bool spitPassed=spits!=e.spitSeen;e.spitSeen=spits;
            sceneEnemies.flyerStep(e.owner,o->vx,o->vy,o->scaleX,clip,replay,spitPassed||!std::strcmp(st,"Spit"),std::strcmp(st,"Sleep")!=0&&std::strcmp(st,"Init")!=0,moved?&position:nullptr);
        }else if(e.body){
            if(auto* fb=sceneEnemies.fsmBody(e.owner);fb&&!fb->gone){
                    fb->show=o->visible;  // False Knight's renderer is off until SetMeshRenderer in Start Fall
                    bool hasWakeRegion=false, wake=false;
                if(e.wakeRegion){
                    hasWakeRegion=true;
                    if(const auto* child=roomFsms.loadedObject(e.wakeRegion))
                        wake=child->active&&child->colliderOn&&overlaps(Rect{child->box.left,child->box.bottom,child->box.right,child->box.top},
                            bodyBounds(simulation.hero.position));
                }
                // WAKE / SLEEP are the Wake Region child's messages; a body without one is woken by its own FSMs.
                if(!hasWakeRegion)e.awake=wake=o->active;
                if(fb->config.authoredWakeTrigger)e.awake=o->active;
                else if(wake!=e.awake&&roomFsms.acceptsEvents(e.owner)){
                    e.awake=wake;
                    roomFsms.sendTo(e.owner,wake?"WAKE":"SLEEP");
                }
                // InstaDeath, a deactivated or destroyed object (Ceiling Dropper Explode): the body dies.
                const char* bodyState=roomFsms.state(e.owner);
                const bool initializing=!bodyState||!std::strcmp(bodyState,"Init")||!std::strcmp(bodyState,"Dormant");
                bool initialZeroHealth=false;
                if(initializing)if(auto* co=sceneEnemies.fsmBodyObject(e.owner))
                    initialZeroHealth=co->health.hp<=0&&co->health.hits==0&&!co->health.dead;
                if(initialZeroHealth)if(auto* co=sceneEnemies.fsmBodyObject(e.owner))co->health.hp=1;
                if(!initialZeroHealth&&(o->dead||o->destroyed||(e.awake&&!o->active)))sceneEnemies.fsmBodyEnd(e.owner);
                else{
                    const bool walkerOwnsHorizontal=fb->ownsHorizontal();
                    if(!walkerOwnsHorizontal)fb->velocity.x=o->vx;
                    fb->velocity.y=o->vy;fb->angle=o->angle;
                    // SetDamageHeroAmount, else the serialized amount; the children hurt with their own boxes below.
                    fb->contactDamage=o->damageHero>=0?o->damageHero:e.contact;fb->fsmGravity=roomFsms.bodyGravity(*o,&fb->kinematic);
                    if(auto* co=sceneEnemies.fsmBodyObject(e.owner);co&&o->hp!=e.hpSeen){co->health.hp=o->hp;e.hpSeen=o->hp;}
                    // SetInvincible reaches the body's HealthManager: False Knight Stun Start blocks hits on the armour
                    // (only the Head takes them) until Idle Pause / Stun Fail; a hit at hp <= 0 re-stunned it before.
                    if(auto* co=sceneEnemies.fsmBodyObject(e.owner)){co->health.invincible=o->invincible;
                        // Without an exported box (Jellyfish, Plant Trap) the body keeps its own.
                        co->colliderEnabled=(e.boxless||o->colliderOn)&&roomFsms.objectActive(*o);
                        // Bodies whose hit areas are children (Hollow Knight Boss / Colliders): with the own collider
                        // off, the active child collider on the enemy layer takes nail hits and touches the hero.
                        // HitTaker looks at the hit object and two parents; a child with its own health is another target.
                        fb->childHitOn=false;
                        if(!co->colliderEnabled&&!e.colliderAuthored&&roomFsms.objectActive(*o))for(unsigned ci=e.childBegin;ci<e.childEnd;++ci){
                            const auto& c=fsmEnemyChildren_[ci];
                            const auto* child=roomFsms.object(c.owner);
                            if(!child||!child->colliderOn||child->destroyed||child->hasHealth()||
                               !roomFsms.isEnemyLayer(c.owner)||!roomFsms.objectActive(*child))continue;
                            const auto* parent=child->parent==e.owner?nullptr:roomFsms.object(child->parent);
                            if(child->parent!=e.owner&&(!parent||parent->parent!=e.owner))continue;
                            const Rect box{child->box.left-o->x,child->box.bottom-o->y,child->box.right-o->x,child->box.top-o->y};
                            if(box.right<=box.left||box.top<=box.bottom)continue;
                            fb->childHit=fb->childHitOn?Rect{std::min(fb->childHit.left,box.left),std::min(fb->childHit.bottom,box.bottom),
                                                             std::max(fb->childHit.right,box.right),std::max(fb->childHit.top,box.top)}:box;
                            fb->childHitOn=co->colliderEnabled=true;
                        }
                        co->health.invincibleFromDirection=roomFsms.invincibleFrom(e.owner);}
                    // Translate / SetPosition / ObjectJitter moved the object this step: the body follows.
                    if(o->x!=e.inX||o->y!=e.inY)fb->position={o->x,o->y};
                    if(!walkerOwnsHorizontal&&(o->scaleX<0)!=(fb->scale.x<0)){fb->scale.x=-fb->scale.x;++e.turns;}
                    hurtByChildren(e,*o,fb->position.x);
                    // Child parts from the body's library (False Knight Head): shown while the child and its renderer
                    // are on; the clip is the one the FSM last played on the child.
                    for(unsigned ci=e.childBegin;ci<e.childEnd;++ci){
                        const auto& c=fsmEnemyChildren_[ci];
                        const auto* ch=roomFsms.object(c.owner);if(!ch||ch->clip.empty())continue;
                        const auto shape=fsmBodyPartShape(o->name,ch->name);
                        const float sx=std::fabs(fb->scale.x)*shape.scale*(fb->scale.x<0?-1.f:1.f);
                        bool on=ch->active&&ch->visible&&!ch->destroyed;  // activeInHierarchy up to the body
                        for(auto up=ch->parent;on&&up&&up!=e.owner;){const auto* q=roomFsms.object(up);if(!q)break;on=q->active;up=q->parent;}
                        sceneEnemies.fsmBodyPart(e.owner,c.owner,on,ch->clip.c_str(),
                                                 ch->clipPlays,ch->clipFrame,{ch->x,ch->y},sx,shape.z);}
                    if(replay&&clip)sceneEnemies.fsmBodyClip(e.owner,clip,o->clipFrame);
                }
            }
        }else if(e.sentry){
            if(auto* st=sceneEnemies.sentry(e.owner);st&&st->alive()){
                if(moved)st->position=position;
                auto* walker=e.walkerIndex>=0?&fsmWalkers_[std::size_t(e.walkerIndex)]:nullptr;
                const bool walking=walker&&walker->drives();
                st->fsmVx=walking?walker->velocity.x:o->vx;
                // A y velocity the FSM set this frame (Ruins Sentry Fat Launch at 30) reaches the body once.
                if(st->kind==EnemyCKind::FlyingSentry)st->fsmVy=o->vy;  // flies: both axes every frame
                else if(o->vy!=e.vyIn){st->fsmVy=o->vy;st->fsmVySet=true;}
                // FlipScale / FaceObject on the FSM object turn the body (the Walker keeps its own facing).
                const float scale=walking?walker->scale.x:o->scaleX;
                if((scale<0)!=(st->scaleX<0)){st->scaleX=-st->scaleX;++e.turns;}
                const auto* s1=e.slash1?roomFsms.object(e.slash1):nullptr;const auto* s2=e.slash2?roomFsms.object(e.slash2):nullptr;
                st->fsmSlash=std::uint8_t((s1&&s1->active?1u:0u)|(s2&&s2->active?2u:0u));
                const int k=sceneEnemies.sentryIndex(e.owner);
                if(replay&&clip&&k>=0)sceneEnemies.encounterC().fsmPlay(unsigned(k),clip,o->clipFrame);
            }
        }else if(e.spitter){
            // Entering Fire / Fire Dribble fires the native shots (the FSM's SpawnObjectFromGlobalPool + FireAtTarget,
            // FlingObjectsFromGlobalPool).
            const char* st=roomFsms.state(e.owner);if(!st)st="";
            // Entries, not the state after the step: Fire / Fire Dribble may finish within the step (FsmInstance::entries).
            const unsigned fires=roomFsms.entries(e.owner,nullptr,"Fire"),dribbles=roomFsms.entries(e.owner,nullptr,"Fire Dribble");
            const bool fire=fires!=e.fireSeen,dribble=dribbles!=e.dribbleSeen;e.fireSeen=fires;e.dribbleSeen=dribbles;
            std::snprintf(e.state,sizeof(e.state),"%s",st);
            if((o->scaleX<0)!=(e.turns&1u))++e.turns;
            sceneEnemies.spitterStep(e.owner,o->vx,o->vy,o->scaleX,clip,replay,fire,dribble,moved?&position:nullptr);
        }else if(e.elder){
            // Entering Fire shoots: Rollering picks the roller, Chooser the x speed, Shot Y Speed the y, Facing Right
            // the Shot Origin side (Right / Left states).
            const char* st=roomFsms.state(e.owner,"Blocker Control");if(!st)st="";
            // Fire runs its actions and FINISHes to Roller Assign in the same step: the state read after the step is
            // never Fire (2026-12-09 card: the Baldur spat nothing), so the entry count tells.
            const unsigned fires=roomFsms.entries(e.owner,"Blocker Control","Fire");
            const bool fire=fires!=e.fireSeen;e.fireSeen=fires;
            std::snprintf(e.state,sizeof(e.state),"%s",st);
            if(auto* eb=sceneEnemies.elderFsm(e.owner)){
                float vx=0,vy=20,rollering=0,right=1;
                roomFsms.fsmNumber(e.owner,"Blocker Control","Chooser",vx);roomFsms.fsmNumber(e.owner,"Blocker Control","Shot Y Speed",vy);
                roomFsms.fsmNumber(e.owner,"Blocker Control","Rollering",rollering);roomFsms.fsmNumber(e.owner,"Blocker Control","Facing Right",right);
                const bool hadRoller=eb->roller.phase!=ElderBaldur::RollerPhase::Gone;
                eb->fsmStep({o->x,o->y},o->invincible,clip,replay,fire,rollering!=0,right!=0?1.f:-1.f,vx,vy);
                // Fire spawned the pooled roller (Shot Instance) and the native one: the Roller FSM drives it from here.
                float shot=0;
                if(fire&&!hadRoller&&eb->roller.phase!=ElderBaldur::RollerPhase::Gone&&
                   roomFsms.fsmObject(e.owner,"Blocker Control","Shot Instance",shot)&&roomFsms.sharedObject(std::uint32_t(shot))){
                    if(e.slash1&&e.slash1!=std::uint32_t(shot))roomFsms.despawn(e.slash1);
                    e.slash1=std::uint32_t(shot);e.slash2=eb->rollerHits;
                    roomFsms.setExternal(e.slash1);eb->rollerFsm=true;
                    if(auto* ro=roomFsms.sharedObject(e.slash1)){e.inY=ro->vy;e.rollerPlays=ro->clipPlays;}
                }
                if(e.slash1)if(auto* ro=roomFsms.sharedObject(e.slash1)){
                    const bool rReplay=ro->clipPlays!=e.rollerPlays;e.rollerPlays=ro->clipPlays;
                    eb->fsmRoller(ro->vx,ro->vy,ro->vy!=e.inY,ro->scaleX,ro->clip.empty()?nullptr:ro->clip.c_str(),rReplay);
                }
            }
        }else if(auto* hk=e.kind==0?sceneEnemies.husk(e.owner):nullptr){
            if(!hk->alive())continue;
            if(moved)hk->position=position;
            auto& walker=fsmWalkers_[std::size_t(e.walkerIndex)];
            const bool walking=walker.drives();
            const float scale=walking?walker.scale.x:o->scaleX;
            if((scale<0)!=(hk->scaleX<0))++e.turns;
            hk->fsmStep(walking?walker.velocity.x:o->vx,scale,nullptr,false);
        }else if(auto* gz=e.kind==0?sceneEnemies.gruzzer(e.owner):nullptr){
            if(moved&&gz->alive())gz->position=position;
            if(gz->alive()&&(o->scaleX<0)!=(gz->scaleX<0))++e.turns;
            gz->fsmStep(o->vx,o->vy,o->scaleX,clip,replay);
        }
    }
}
void TutorialSession::unbindRoomFsms()
{
    roomFsms.unbindHitReceivers([&](std::uint32_t owner){return fsmEnemyCombatObject(owner);});
    enemyOnlyFsms_=false;fsmEnemies_.clear();
    if(roomFsms.bridgeRoarLocked())roomFsmBridge_.bridgeRumble(false);
}
void TutorialSession::releaseRoomFsms()
{
    unbindRoomFsms();
    roomFsms.clear();
}
bool TutorialSession::bindRoomFsms(const SceneBank& scene)
{
    bossSceneDeathWait_=bossSceneTransitionWait_=-1.f;
    bossSceneTransitionOut_=false;
    simulation.hero.animationControl=true;  // a scene change that interrupts a cut-scene must not leave the pose frozen
    const bool bossSequence = sceneName()[0] && !std::strncmp(sceneName(),"GG_",3);
    bossSceneFirst_=bossSequence&&!bossSequenceStarted_;
    bossSequenceStarted_=bossSequence;
    unbindRoomFsms();
    // GameManager LEVEL LOADED reaches the global FSMs too (Blanker Control: Scene Reset hides the sheet).
    if(!globalFsms.empty())globalFsms.broadcast("LEVEL LOADED");
    simulation.hero.walkZone=false;
    simulation.hero.inConveyorZone=false;
    simulation.hero.onConveyorBelt=false;
    simulation.hero.verticalConveyorSpeed=0;
    simulation.hero.conveyorSpeed=0;
    roomFsmBridge_=RoomFsmBridge{};roomFsmBridge_.s=this;bossLoadResult_=-1;
    roomFsmHidden_.clear();roomFsmHiddenBits_.clear();roomFsmArtHiddenBits_.clear();roomFsmRevision_=0;roomFsmOwnerBits_.clear();roomFsmTableBits_.clear();roomFsmAlphaBits_.clear();roomFsmFadeBits_.clear();roomFsmFadeValues_.clear();roomFsmFaded_.clear();roomFsmTinted_.clear();roomFsmGovernedBits_.clear();
    // Art the scene keeps inactive without any object of the table to say so (inactive_art_data.hpp).
    inactive_art::visit(sceneName(),[&](unsigned owner){
        roomFsmHiddenBits_.set(owner);});
    if(!roomFsmAnimation.load(scene.roomFsmAnims))roomFsmAnimation.clear();
    fsmDoorOwners_.clear();flow.setFsmDoors({});roomFsmTargets_.clear();roomFsmTargetSerial_=0;
    if(terrain_)for(auto& lift:terrain_->lifts)lift.fsmChains.clear();
    if(scene.roomFsms.empty()){
        if(scene.roomObjects.empty()){roomFsms.clear();return true;}
        std::vector<std::uint8_t> emptyFsms(40);
        std::memcpy(emptyFsms.data(),"HRF1",4);
        std::memcpy(emptyFsms.data()+8,"HFT1",4);
        emptyFsms[12]=1;
        if(!roomFsms.loadBytes(std::move(emptyFsms),scene.roomObjects,scene.roomObjectSections)||!roomFsms.loadHealth(scene.roomHealth)){
            roomFsmLoadError_=roomFsms.loadError();return false;
        }
        roomFsmStartActivation_=activation_;
        roomFsms.start(roomFsmBridge_);
        roomFsms.update(0);
        applyRoomFsmObjects();
        return true;
    }
    // The scene's room-fsms.bin bytes move into the table (the platform frees them after binding anyway; bug 28).
    if(!roomFsms.loadBytes(std::move(const_cast<SceneBank&>(scene).roomFsms),scene.roomObjects,scene.roomObjectSections)||!roomFsms.loadSpawns(scene.roomSpawns)||
       !roomFsms.loadHealth(scene.roomHealth)){roomFsmLoadError_=roomFsms.loadError();return false;}
    // SceneAdditiveLoadConditional of the original rooms: the boss scene joins only while this field is false.
    static constexpr struct {const char* scene;const char* defeated;const char* event=nullptr;} bossLoaders[]={
        {"Crossroads_10","falseKnightDefeated","BG QUICK OPEN"},
        {"Deepnest_East_Hornet","hornetOutskirtsDefeated"},
        {"Fungus1_04","hornet1Defeated"},{"Fungus3_23","killedTraitorLord"},{"Fungus3_archive_02","defeatedMegaJelly"},
        {"Mines_18","defeatedMegaBeamMiner"},{"Ruins1_24","mageLordDefeated"},{"Ruins2_11","collectorDefeated"},
        {"Waterways_05","defeatedDungDefender"},{"Waterways_12","flukeMotherDefeated"}};
    roomFsms.additiveOverlayDefeated(nullptr);
    for(const auto& loader:bossLoaders)if(!std::strcmp(sceneName(),loader.scene))roomFsms.additiveOverlayDefeated(loader.defeated,loader.event);
    roomFsms.setAdditiveOverlayActive(false);
    bossLoadResult_=roomFsms.hasAdditiveOverlay()?0:-1;
    dreamPlatformsAuthored_=abilityPickup.kind==AbilityPickup::Kind::DreamNail&&roomFsms.fsm(546,"Control");
    bool exclusive=true;
    if(abilityPickup.kind==AbilityPickup::Kind::DreamNail&&!dreamPlatformsAuthored_){
        constexpr unsigned owners[]={763,538,646,765,539,648};
        if(!checkNativeRoomOwners(std::begin(owners),std::end(owners)))exclusive=false;
    }
    if(!std::strcmp(sceneName(),"Town")&&tiso.definition().owner){
        const auto& definition=tiso.definition();
        if(!checkNativeRoomOwner(definition.owner))exclusive=false;
        for(unsigned index=0;index<definition.ownerCount;++index)
            if(definition.owners[index]!=definition.owner&&!checkNativeRoomOwner(definition.owners[index]))exclusive=false;
    }
    if(!exclusive){roomFsmLoadError_="dual room ownership";return false;}
    // Broken Vessel, its gate and the way on run their own room FSMs; the native owners stay for data without them.
    const bool nativeBasinGate=sceneEnemies.nativeBrokenVessel();
    if(nativeBasinGate)for(const auto owner:broken_vessel_data::gateOwners)roomFsms.disable(owner);
    if(nativeBasinGate)for(const auto owner:broken_vessel_data::bossOwners)roomFsms.disable(owner);
    if(nativeBasinGate)for(const auto owner:broken_vessel_data::doorOwners)roomFsms.disable(owner);
    if(!std::strcmp(sceneName(),archive_shortcut_data::scene))roomFsms.disable(106);
    if(!std::strcmp(sceneName(),"Cutscene_Boss_Door"))roomFsms.disable(6);
    if(!std::strcmp(sceneName(),"Fungus3_archive_02")){
        for(const auto owner:{1107u,1607u,1608u,1610u,1613u}){
            roomFsms.disable(owner);
            roomFsms.deactivateAtStart(owner);
        }
    }
    if(!std::strcmp(sceneName(),"Dream_Guardian_Monomon")){
        roomFsms.disable(84);
        roomFsms.disable(39);
    }
    if(!std::strcmp(sceneName(),"Crossroads_03"))
        for(const auto owner:crossroadsSwitchOwners)roomFsms.disable(owner);
    if(!std::strcmp(sceneName(),"Crossroads_47"))
        for(const auto owner:crossroadsStagTollOwners)roomFsms.disable(owner);
    if(!std::strcmp(sceneName(),"Town"))
        for(const auto owner:townMechanismOwners)roomFsms.disable(owner);
    const bool nativeDungGates=!std::strcmp(sceneName(),"Waterways_05");
    if(nativeDungGates)
        for(const auto& gate:scene.bossRoom.gates)
            for(const auto owner:gate.owners)roomFsms.disable(owner);
    const bool nativeCrestGate=!std::strcmp(sceneName(),"Fungus2_21");
    const bool nativeWaterwaysGate=!std::strcmp(sceneName(),"Ruins1_05b");
    if(nativeCrestGate)roomFsms.disable(cityCrestOwner);
    if(nativeWaterwaysGate){roomFsms.disable(waterwaysMachineOwner);roomFsms.disable(waterwaysManholeOwner);}
    // The temple's own FSMs hand over Vengeful Spirit (orb, cutscene, item board); the native pickup stays off.
    if(abilityPickup.kind==AbilityPickup::Kind::Spirit)abilityPickup.available=false;
    if(!std::strcmp(sceneName(),"Crossroads_49")||!std::strcmp(sceneName(),"Crossroads_49b"))for(const auto& object:roomFsms.loadedObjects()){
        if(!std::strcmp(object.name,"elev_main")||!std::strcmp(object.name,"Toll Machine Lift"))
            roomFsms.disable(object.owner);
    }
    // A door with a Door Control FSM is run by it (prompt, Can Enter?, Enter, Change Scene). Doors to rooms the port
    // lacks (unavailable) keep the FSM off, so it never takes the hero's control for a load that cannot happen.
    if(rules_){
        fsmDoorOwners_.assign(rules_->gates.size(),0);std::vector<bool> owned(rules_->gates.size(),false);
        for(std::size_t i=0;i<rules_->gates.size();++i){
            const auto& gate=rules_->gates[i];
            for(const auto& o:roomFsms.loadedObjects()){
                if(std::strcmp(o.name,gate.name)||!roomFsms.fsm(o.owner,"Door Control")||roomFsms.disabledInHierarchy(o.owner))continue;
                if(gate.unavailable||!gate.scene[0]){roomFsms.disable(o.owner);break;}
                fsmDoorOwners_[i]=o.owner;owned[i]=true;break;
            }
        }
        flow.setFsmDoors(std::move(owned));
    }
    for(const auto owner:roomFsms.damageOwners())if(!roomFsms.disabledInHierarchy(owner))roomFsmTargets_.push_back({owner,0});
    roomFsmBridge_.battleDone=roomBattleDone();
    if(roomFsmBridge_.battleDone)roomBattleWon();
    const auto dungeonGateOwner=[&](unsigned owner){
        return nativeDungGates&&std::any_of(scene.bossRoom.gates.begin(),scene.bossRoom.gates.end(),[owner](const auto& gate){
            return std::find(gate.owners.begin(),gate.owners.end(),owner)!=gate.owners.end();
        });
    };
    std::vector<unsigned> conflictingOwners;
    for(std::size_t i=0;i<roomFsms.count();++i){
        const auto& fsm=roomFsms.at(i);
        const auto owner=fsm.owner();
        bool nativeLiftConflict=false;
        if(terrain_&&!roomFsms.blocked(i))for(auto& lift:terrain_->lifts){
            const bool chain=std::find(lift.chains.begin(),lift.chains.end(),owner)!=lift.chains.end();
            if(!chain&&std::find(lift.owners.begin(),lift.owners.end(),owner)==lift.owners.end())continue;
            const auto& definition=fsm.definition();
            const auto& table=fsm.table();
            bool mask=chain&&!lift.falling&&!lift.scripted,renderer=false;
            for(unsigned si=0;mask&&si<definition.states;++si){
                const auto& state=table.state(definition.firstState+si);
                for(unsigned ai=0;mask&&ai<state.acts;++ai){
                    const auto& action=table.action(state.firstAct+ai);
                    if(!action.enabled)continue;
                    const char* type=table.string(action.type);
                    if(!std::strcmp(type,"FloatCompare"))continue;
                    const bool visibility=!std::strcmp(type,"SetSpriteRenderer");
                    mask=(visibility||!std::strcmp(type,"GetPosition"))&&
                         table.value(action.params).get("gameObject").get("owner").boolean();
                    renderer|=visibility;
                }
            }
            if(mask&&renderer){
                if(std::find(lift.fsmChains.begin(),lift.fsmChains.end(),owner)==lift.fsmChains.end())
                    lift.fsmChains.push_back(owner);
            }else nativeLiftConflict=true;
        }
        const bool nativeMantisScenery=MantisLords::sceneryOwner(owner)&&!std::strcmp(sceneName(),"Fungus2_15");
        if(!roomFsms.blocked(i)&&(nativeLiftConflict||nativeMantisScenery||roomFsms.disabledInHierarchy(owner))&&
           std::find(conflictingOwners.begin(),conflictingOwners.end(),owner)==conflictingOwners.end()){
            conflictingOwners.push_back(owner);
            std::fprintf(stderr,"Room load: dual_enemy_owners=%u scene=%s owner=%u\n",
                         ++dualEnemyOwners,sceneName(),unsigned(owner));
        }
        if(nativeBasinGate&&(broken_vessel_data::contains(broken_vessel_data::gateOwners,owner)||
                            broken_vessel_data::contains(broken_vessel_data::doorOwners,owner)))continue;
        if(dungeonGateOwner(owner))continue;
        if(owner<(1u<<16)){roomFsmOwnerBits_.set(owner);}
    }
    roomFsms.visitNamedRoomWrites([&](unsigned target,unsigned writer,const char* fsm,const char* action){
        bool native=(MantisLords::sceneryOwner(target)&&!std::strcmp(sceneName(),"Fungus2_15"))||dungeonGateOwner(target)||
            (nativeBasinGate&&(broken_vessel_data::contains(broken_vessel_data::gateOwners,target)||
                               broken_vessel_data::contains(broken_vessel_data::bossOwners,target)||
                               broken_vessel_data::contains(broken_vessel_data::doorOwners,target)));
        if(terrain_)for(auto& lift:terrain_->lifts){
            const bool chain=std::find(lift.chains.begin(),lift.chains.end(),target)!=lift.chains.end();
            const bool writesNativePosition=!std::strcmp(action,"SetPosition")||!std::strcmp(action,"SetPositionToObject")||
                !std::strcmp(action,"iTweenMoveTo")||!std::strcmp(action,"iTweenMoveBy")||!std::strcmp(action,"iTweenShakePosition");
            const bool writesNativeVisibility=chain&&(!std::strcmp(action,"SetSpriteRenderer")||!std::strcmp(action,"SetMeshRenderer"))&&
                std::find(lift.fsmChains.begin(),lift.fsmChains.end(),target)==lift.fsmChains.end();
            const bool moving=std::find(lift.owners.begin(),lift.owners.end(),target)!=lift.owners.end();
            const auto* sprite=moving?roomFsms.loadedObject(target):nullptr;
            const auto* trigger=sprite?roomFsms.loadedObject(writer):nullptr;
            const bool landingOffset=moving&&!chain&&lift.falling&&sprite&&trigger&&sprite->renderer&&
                !sprite->collider&&trigger->trigger&&sprite->parent&&sprite->parent==trigger->parent&&
                !roomFsms.hasFall(target)&&!roomFsmAnimation.animates(target)&&
                (!std::strcmp(action,"SetPosition")||!std::strcmp(action,"iTweenMoveBy"));
            if(landingOffset&&std::find(lift.fsmLiftOffsets.begin(),lift.fsmLiftOffsets.end(),target)==lift.fsmLiftOffsets.end())
                lift.fsmLiftOffsets.push_back(target);
            native|=writesNativeVisibility||(writesNativePosition&&(chain||moving)&&!landingOffset);
        }
        if(!native||std::find(conflictingOwners.begin(),conflictingOwners.end(),target)!=conflictingOwners.end())return;
        conflictingOwners.push_back(target);
        std::fprintf(stderr,"Room load: dual_enemy_owners=%u scene=%s owner=%u writer=%u fsm=%s action=%s\n",
                     ++dualEnemyOwners,sceneName(),target,writer,fsm,action);
    });
    for(const auto& o:roomFsms.objects())if((o.flags&64)&&o.owner<(1u<<16)){
        roomFsmAlphaBits_.set(o.owner);}
    {   // Governed: the object or any ancestor in the table owns a room FSM.
        const auto& objs=roomFsms.loadedObjects();
        for(std::size_t i=0;i<objs.size();++i){
            bool governed=false;
            for(int k=int(i);k>=0&&!governed;k=objs[std::size_t(k)].parentIndex){
                const auto id=objs[std::size_t(k)].owner;governed=id<roomFsmOwnerBits_.size()&&roomFsmOwnerBits_[id];
            }
            const auto id=objs[i].owner;
            if(governed&&id<(1u<<16)){roomFsmGovernedBits_.set(id);}
        }
    }
    // Objects a C# DeactivateIfPlayerdata component switches off (marked by tools/psp/export_room_objects.py) start
    // inactive in the FSM table too: Town sad_club under Cloth NPC Town, Deepnest_30 quirrel_death_nail under Quirrel
    // Spa. Predicates from other FSMs' tests (temple gate Shaman) are not marked and stay with the FSMs.
    const bool directDeactivators=std::any_of(scene.rules.activation.targets.begin(),scene.rules.activation.targets.end(),
        [](const auto& target){return target.kind==SceneActivationTarget::GameObject;});
    for(const auto& object:roomFsms.loadedObjects()){
        const bool disabled=directDeactivators
            ? !activation_.enabled(SceneActivationTarget::GameObject,object.owner)
            : object.componentOff()&&!activation_.enabled(SceneActivationTarget::Visual,object.owner);
        if(disabled)roomFsms.deactivateAtStart(object.owner);
    }
    {   // An FSM on a natively run object (an enemy) is off, so its own startup test never runs: Mines_32 Zombie Beam
        // Miner Rematch's FSM waits a frame, tests defeatedMegaBeamMiner and deactivates itself, children included.
        // The scene's activation predicate already carries that test; start the object inactive in the table too, so
        // the table does not show Beam Glow while the game hides it.
        const auto& objs=roomFsms.loadedObjects();
        for(const auto& o:objs){
            if(activation_.enabled(SceneActivationTarget::Visual,o.owner)){continue;}
            for(int k=objs.indexOf(o);k>=0;k=objs[std::size_t(k)].parentIndex)
                if(roomFsms.disabled(objs[std::size_t(k)].owner)){roomFsms.deactivateAtStart(o.owner);break;}
        }
    }
    if(!directDeactivators){   // Legacy renderer probes used by packages without GameObject targets.
        const auto& objs=roomFsms.loadedObjects();
        for(const auto& o:objs){
            if(!o.componentProbe()||activation_.enabled(SceneActivationTarget::Visual,o.owner)){continue;}
            for(int k=o.parentIndex;k>=0;k=objs[std::size_t(k)].parentIndex)
                if(objs[std::size_t(k)].componentOff()){roomFsms.deactivateAtStart(objs[std::size_t(k)].owner);break;}
        }
    }
    for(const auto& o:roomFsms.loadedObjects())
        if(o.owner<(1u<<16)){roomFsmTableBits_.set(o.owner);}
    addRoomFsmShapes();
    return true;
}
// Solid boxes the room FSMs switch but the converted terrain leaves out: battle gates ("kept open" while no FSM ran
// them), breakable walls and platforms with a body. Without a shape a closed gate was only a picture and the hero
// walked through it. The shape follows its object as every other FSM collider does (applyRoomFsmObjects,
// moveRoomFsmShapes).
void TutorialSession::addRoomFsmShapes()
{
    if(!terrain_)return;
    auto& t=*terrain_;const auto& objs=roomFsms.loadedObjects();
    const std::size_t authored=t.shapes.size();
    shadeGateCount_=0;
    for(std::size_t i=0;i<std::size(shadeGateSolids);++i){
        const auto& g=shadeGateSolids[i];if(std::strcmp(g.scene,sceneName()))continue;
        const std::uint32_t id=0x53470000u+std::uint32_t(i);std::size_t at=0;
        while(at<t.shapes.size()&&t.shapes[at].id!=id)++at;
        if(at==t.shapes.size()){
            TerrainShape shape;shape.id=id;shape.flags=2u|8u|TerrainShape::heroOnly|TerrainShape::nailQueryExcluded|TerrainShape::terrainQueryExcluded;
            shape.first=std::uint32_t(t.vertices.size());shape.count=4;shape.material=t.actorMaterial;
            shape.bounds={g.left,g.bottom,g.right,g.top};shape.queryBoundsValid=true;
            t.vertices.push_back({g.left,g.bottom});t.vertices.push_back({g.right,g.bottom});
            t.vertices.push_back({g.right,g.top});t.vertices.push_back({g.left,g.top});
            t.shapes.push_back(shape);
        }
        if(shadeGateCount_<shadeGates_.size())shadeGates_[shadeGateCount_++]=std::uint16_t(at);
    }
    for(std::size_t i=0;i<objs.size();++i){
        const auto& o=objs[i];
        if(!o.collider||(o.flags&(32|128))||o.owner>=roomFsmGovernedBits_.size()||!roomFsmGovernedBits_[o.owner]||
           roomFsms.disabledInHierarchy(o.owner))continue;
        const int layer=roomFsms.objectLayer(o.owner);
        if(layer!=8&&layer!=25)continue;
        const auto r=RoomFsms::colliderBounds(RoomFsms::Object(o));
        if(!(r.right-r.left>.05f)||!(r.top-r.bottom>.05f))continue;
        bool present=false;
        for(std::size_t k=0;k<t.shapes.size()&&!present;++k){
            const auto& q=t.shapes[k];
            // The same collider, or the same box under another id: one wall is enough.
            present=q.id==o.collider||(k<authored&&q.actorContact()&&std::fabs(q.bounds.left-r.left)<.1f&&std::fabs(q.bounds.right-r.right)<.1f&&
                std::fabs(q.bounds.bottom-r.bottom)<.1f&&std::fabs(q.bounds.top-r.top)<.1f);
        }
        if(present)continue;
        TerrainShape shape;shape.id=o.collider;shape.kind=0;
        shape.flags=8u|(layer==25?TerrainShape::terrainQueryExcluded:0u);  // NonThunker
        shape.first=std::uint32_t(t.vertices.size());shape.count=4;shape.material=t.actorMaterial;
        shape.bounds={r.left,r.bottom,r.right,r.top};shape.queryBoundsValid=true;
        shape.enabled=roomFsms.loadedSolid(i);
        t.vertices.push_back({r.left,r.bottom});t.vertices.push_back({r.right,r.bottom});
        t.vertices.push_back({r.right,r.top});t.vertices.push_back({r.left,r.top});
        t.shapes.push_back(shape);
#ifndef __PSP__
        if(std::getenv("HKPSP_SHAPE_LOG"))std::printf("fsm shape %s %u %s %u %d %.2f %.2f %.2f %.2f\n",sceneName(),unsigned(o.owner),o.name,
            unsigned(o.collider),int(shape.enabled),double(r.left),double(r.bottom),double(r.right),double(r.top));
#endif
    }
}
void TutorialSession::startRoomFsms()
{
    roomFsmStartActivation_=activation_;
    if(roomFsms.empty()){fsmWalkers_.clear();fsmEnemyChildren_.clear();return;}
    for(const auto& e:sceneEnemies.spawns()){
        const auto* health=roomFsms.loadedObject(e.owner);
        const bool fsmEnemy=roomFsms.fsm(e.owner,"Crawler")||roomFsms.fsm(e.owner,"chaser")||roomFsms.fsm(e.owner,"Bouncer Control")||roomFsms.fsm(e.owner,"Zombie Swipe")||roomFsms.fsm(e.owner,"spitter")||roomFsms.fsm(e.owner,"Fungus Flyer")||roomFsms.fsm(e.owner,"Moss Knight Control")||roomFsms.fsm(e.owner,"Fungoon baby")||roomFsms.fsm(e.owner,"Jellyfish Baby")||roomFsms.fsm(e.owner,"Random Frame")||roomFsms.fsm(e.owner,"Blocker Control")||roomFsms.fsm(e.owner,"Moss Walker")||roomFsms.fsm(e.owner,"Pigeon")||roomFsms.fsm(e.owner,"Mozzie")||roomFsms.fsm(e.owner,"Acid Walker")||roomFsms.fsm(e.owner,"Mossy Control")||roomFsms.fsm(e.owner,"Ruins Sentry")||roomFsms.fsm(e.owner,"Ruins Sentry Fat")||roomFsms.fsm(e.owner,"Flying Sentry Nail");
        const bool hornetBoss=sceneEnemyKind(e.prefab)==SceneEnemyKind::Hornet2&&roomFsms.fsm(e.owner,"Control")&&roomFsms.fsm(e.owner,"Stun Control");
        const bool falseKnightBody=roomFsms.fsm(e.owner,"FalseyControl");
        const auto kind=sceneEnemyKind(e.prefab);
        const bool vengeflyKingBody=kind==SceneEnemyKind::VengeflyKing&&
            (roomFsms.fsm(e.owner,"Big Buzzer")||roomFsms.fsm(e.owner,"Encounter Control"));
        const bool dreamBody=isDreamWarriorKind(kind)||kind==SceneEnemyKind::Radiance||kind==SceneEnemyKind::NightmareGrimm||kind==SceneEnemyKind::BrokenVessel||
            (kind==SceneEnemyKind::HollowKnight&&health&&health->hasHealth()&&roomFsms.hasOwnerFsm(e.owner));
        if(!health||roomFsms.disabled(e.owner))continue;
        // Special-death FsmBodies still need the bridge even when their movement FSM is not in the legacy
        // admission list (God Tamer's Lancer receives ZERO HP in Death Detect and sets Control.Death).
        // Dung Defender and Soul Master keep their native bodies; admit their authored chains as well.
        if(fsmEnemy||hornetBoss||sceneEnemies.pendingFsmBody(e.owner)||falseKnightBody||vengeflyKingBody||dreamBody){
            fsmEnemies_.push_back({e.owner,0});continue;
        }
#if !defined(__PSP__)
        // Host report: an enemy whose own FSMs run although no body follows them (two behaviours at once: the FSM's
        // sounds and events, the native code's movement).
        if(std::getenv("HKPSP_UNBOUND")&&roomFsms.hasOwnerFsm(e.owner)){
            std::string names;roomFsms.eachFsmState([&](std::uint32_t id,const char* fsm,const char*){if(id==e.owner&&fsm){names+=fsm;names+=',';}});
            std::fprintf(stderr,"Room load: unbound_enemy_fsm scene=%s owner=%u prefab=%s kind=%d hp=%d fsms=%s\n",sceneName(),unsigned(e.owner),e.prefab,int(kind),health->hasHealth()?int(health->hp):-1,names.c_str());
        }
#endif
    }
    roomFsmBridge_.positioned=false;
    forcedFootstep=0;roomFsmBridge_.summoned.clear();roomFsmBridge_.mawlekStart=roomFsmBridge_.mawlekEnd=false;
    roomFsms.start(roomFsmBridge_,[this]{bindFsmEnemies();});
    // Start states that wait one frame (Bone Gate Pause Frame, then its saved Activated) settle before the first
    // drawn frame, so an opened gate never blocks or flashes on re-entry.
    roomFsms.update(0);
    syncFsmEnemiesOut();
    applyRoomFsmObjects();
}
bool TutorialSession::roomBattleDone() const
{
    return sceneSave_.sceneBools.get(SceneBoolSave::key(sceneName(),"Battle Scene"));
}
// [H] shaman=4 (Shaman Killed Blocker meets the hero) is not written by any FSM of Crossroads_ShamanTemple; it most
// likely comes from Elder Baldur's corpse prefab, which the port does not spawn. Until prefab FSMs are exported,
// the won Battle Scene of the temple stands in for it.
void TutorialSession::roomBattleWon()
{
    if(!std::strcmp(sceneName(),shamanquest::scene)&&playerData_.get("shaman")<4)setPlayerData("shaman",4);
}
// Colliders an FSM switched (SetCollider, ActivateGameObject, DestroySelf) follow it; triggers stay with the FSM host.
void TutorialSession::applyRoomFsmObjects()
{
    // Walk the table only after an FSM changed an object: the temple table has ~300 objects (every ancestor), and
    // walking each one's hierarchy every tick cost ~0.15 ms/frame in PPSSPP.
    if(roomFsms.revision()==roomFsmRevision_)return;
    roomFsmRevision_=roomFsms.revision();
    for(const auto owner:roomFsmHidden_)roomFsmHiddenBits_.reset(owner);
    roomFsmHidden_.clear();  // objects() is sorted by owner, so the list stays sorted
    // The same pass marks every ancestor of a renderer: visualAlphaFilters asks "is any art of this enemy shown" for each
    // draw, and a walk over the whole table per draw cost several ms a frame in rooms with many FSM enemies.
    const auto& all=roomFsms.objects();
    roomFsmArtScratch_.assign(all.size(),0);
    for(std::size_t index=0;index<all.size();++index){
        const auto& o=all[index];if(!o.renderer)continue;
        // Battle Gate (BG Control): BG Open ends and BG Opened stays on the retracted gate. A room without the clip art
        // kept the baked closed gate on screen over an open passage.
        const bool openGate=(o.clip=="BG Open"||o.clip=="BG Opened")&&!roomFsmAnimation.animates(o.owner);
        const bool shown=!openGate&&roomFsms.shownInHierarchy(o);
        const std::uint8_t mark=shown?3:1;
        int up=int(index);
        for(int depth=0;up>=0&&depth<64;++depth){
            auto& seen=roomFsmArtScratch_[std::size_t(up)];
            if((seen&mark)==mark)break;  // its ancestors have the mark already
            seen|=mark;up=all[std::size_t(up)].parentIndex;
        }
        if(shown)continue;
        roomFsmHidden_.push_back(o.owner);
        if(o.owner<(1u<<16))roomFsmHiddenBits_.set(o.owner);
    }
    // An enemy is drawn from its own art. The room's table holds a picture of most of them too (their renderers belong
    // to FSM objects), a still one that followed the enemy: every such enemy showed two bodies.
    const auto drawnElsewhere=[&](std::uint32_t owner){
        if(owner>=(1u<<16)||(owner<roomFsmHiddenBits_.size()&&roomFsmHiddenBits_[owner]))return;
        roomFsmHiddenBits_.set(owner);roomFsmHidden_.push_back(owner);
    };
    sceneEnemies.visitArtOwners(drawnElsewhere);
    for(const auto& e:fsmEnemies_)if(e.kind!=0||e.gp)drawnElsewhere(e.owner);
    roomFsmArtHiddenBits_.zero();
    for(std::size_t index=0;index<all.size();++index)if(roomFsmArtScratch_[index]==1&&all[index].owner<(1u<<16)){
        const auto owner=all[index].owner;
        roomFsmArtHiddenBits_.set(owner);
    }
    for(const auto owner:roomFsmFaded_)roomFsmFadeBits_.reset(owner);
    roomFsmFaded_.clear();roomFsmFadeValues_.clear();
    {
        const auto& objs=roomFsms.objects();
        for(std::size_t i=0;i<objs.size();++i){
            if(!objs[i].renderer||objs[i].owner>=(1u<<16))continue;
            float a=1;
            for(int k=int(i);k>=0;k=objs[std::size_t(k)].parentIndex)if(!(objs[std::size_t(k)].flags&64))a*=std::clamp(objs[std::size_t(k)].alpha,0.f,1.f);
            if(a>=1)continue;
            const auto id=objs[i].owner;
            roomFsmFadeBits_.set(id);roomFsmFaded_.push_back(id);roomFsmFadeValues_.push_back(a);
        }
        // Colour tint: the object's own sprite / material colour (not its children's), objects() sorted by owner.
        roomFsmTinted_.clear();
        const auto byte=[](float v){return std::uint32_t(std::lround(std::clamp(v,0.f,1.f)*255.f));};
        for(const auto& o:objs){
            if(!o.renderer||o.owner>=(1u<<16)||(o.red==1&&o.green==1&&o.blue==1))continue;
            const std::uint32_t t=byte(o.red)|byte(o.green)<<8|byte(o.blue)<<16;
            if(t!=0xffffffu)roomFsmTinted_.push_back({o.owner,t});
        }
    }
    if(!terrain_)return;
    moveRoomFsmShapes();
    if(dreamPlatformsAuthored_){
        constexpr unsigned children[]={765,539,648};
        constexpr unsigned colliders[]={2538,2519,2526};
        for(unsigned index=0;index<3;++index){
            const auto* child=roomFsms.object(children[index]);
            bool solid=child&&child->solid()&&!child->trigger;
            for(int parent=child?child->parentIndex:-1;solid&&parent>=0;){
                const auto& ancestor=roomFsms.objects()[std::size_t(parent)];
                solid=ancestor.active&&!ancestor.destroyed;
                parent=ancestor.parentIndex;
            }
            terrain_->setEnabled(colliders[index],solid);
        }
    }
    for(const auto& o:roomFsms.objects()){
        // A trigger collider is not ground; one an FSM made solid (Quake Floor) is, and the reverse.
        if(roomFsms.changedInHierarchy(o)&&o.collider&&!((o.flags&32)&&o.trigger))terrain_->setEnabled(o.collider,roomFsms.solidInHierarchy(o)&&!o.trigger&&roomFsms.blocksActors(o.owner));
        // Further solid colliders of the object (HRX1) live and die with the GameObject.
        if(o.changed){
            const auto& x=roomFsms.extraColliders();
            for(auto it=std::lower_bound(x.begin(),x.end(),std::make_pair(std::uint32_t(o.owner),std::uint32_t(0)));it!=x.end()&&it->first==o.owner;++it)
                terrain_->setEnabled(it->second,o.active&&!o.destroyed&&roomFsms.blocksActors(o.owner));
        }
    }
}
void TutorialSession::moveRoomFsmShapes()
{
    auto& t=*terrain_;
    const auto& init=roomFsms.loadedObjects();const auto& objs=roomFsms.objects();
    const auto* key=init.empty()?nullptr:&init[0];
    if(movingKey_!=key||movingTerrain_!=t.shapes.data()||movingCount_!=init.size()){
        movingKey_=key;movingTerrain_=t.shapes.data();movingCount_=init.size();
        movingShapes_.clear();movingBase_.clear();ownerShapes_.clear();
        const auto& extra=roomFsms.extraColliders();
        for(std::size_t i=0;i<init.size();++i){
            const auto& o=init[i];
            if(!o.collider||(o.flags&128))continue;
            const auto add=[&](std::uint32_t collider){
                for(std::size_t k=0;k<t.shapes.size();++k)if(t.shapes[k].id==collider){
                    // Debris on a layer that meets neither the hero nor enemies (False Knight's floor pieces) is no wall.
                    if(!roomFsms.blocksActors(o.owner))t.shapes[k].enabled=false;
                    const auto& s=t.shapes[k];
                    movingShapes_.push_back({i,k,movingBase_.size(),o.x,o.y,o.angle,o.x,o.y,o.angle});
                    movingBase_.insert(movingBase_.end(),t.vertices.begin()+s.first,t.vertices.begin()+s.first+s.count);
                    ownerShapes_.push_back({o.owner,k});
                    return;
                }
            };
            if(!(o.flags&32))add(o.collider);
            for(auto it=std::lower_bound(extra.begin(),extra.end(),std::make_pair(std::uint32_t(o.owner),std::uint32_t(0)));
                it!=extra.end()&&it->first==o.owner;++it)add(it->second);
        }
        std::sort(ownerShapes_.begin(),ownerShapes_.end());
    }
    if(objs.size()!=init.size())return;
    bool moved=false;
    for(auto& m:movingShapes_){
        const auto& o=objs[m.object];
        if(o.x==m.x&&o.y==m.y&&o.angle==m.a)continue;
        m.x=o.x;m.y=o.y;m.a=o.angle;moved=true;
        // world = pose * local, local = the rest vertex relative to the loaded pose.
        const float r=(o.angle-m.a0)*0.017453292519943295f,c=std::cos(r),sn=std::sin(r);
        auto& s=t.shapes[m.shape];Rect b{1e30f,1e30f,-1e30f,-1e30f};
        for(std::uint32_t j=0;j<s.count;++j){
            const auto q=movingBase_[m.first+j];const float lx=q.x-m.x0,ly=q.y-m.y0;
            auto& v=t.vertices[s.first+j];v={o.x+c*lx-sn*ly,o.y+sn*lx+c*ly};
            b.left=std::min(b.left,v.x);b.right=std::max(b.right,v.x);b.bottom=std::min(b.bottom,v.y);b.top=std::max(b.top,v.y);
        }
        if(s.queryBoundsValid){if(s.kind)b={b.left-s.radius,b.bottom-s.radius,b.right+s.radius,b.top+s.radius};s.bounds=b;}
    }
    if(moved)++t.vertexRevision;
}
// GameManager.FreezeMoment(int type) (decompiled): StartCoroutine(FreezeMoment(rampDown, wait, rampUp, targetSpeed)).
bool TutorialSession::RoomFsmBridge::freezeMoment(int type)
{
    auto& c=s->simulation.clock;
    switch(type){
    case 0:c.start(0.01f,0.35f,0.1f,0.f);return true;
    case 1:c.start(0.04f,0.03f,0.04f,0.f);return true;
    case 2:c.start(0.25f,2.f,0.25f,0.15f);return true;
    case 3:case 4:case 5:c.start(0.01f,0.25f,0.1f,0.f);return true;
    default:return true;  // other types start nothing in the original either
    }
}
void TutorialSession::RoomFsmBridge::ignoreOwnColliders(std::uint32_t owner,bool on)
{
    auto* t=s->terrain_;if(!t)return;
    if(!on){for(const auto k:s->ownIgnored_)t->shapes[k].enabled=true;s->ownIgnored_.clear();return;}
    const auto& v=s->ownerShapes_;
    for(auto it=std::lower_bound(v.begin(),v.end(),std::make_pair(owner,std::size_t(0)));it!=v.end()&&it->first==owner;++it)
        if(t->shapes[it->second].enabled){t->shapes[it->second].enabled=false;s->ownIgnored_.push_back(it->second);}
}
void TutorialSession::updateRoomFsms(float seconds,bool nativeInteraction)
{
    auto& ui=worldQuestDialogue;auto& h=simulation.hero;auto& b=roomFsmBridge_;
    if (roomFsms.hasBossScene() && bossSceneDeathWait_<0 && !bossSceneTransitionOut_ &&
        roomFsms.allBossesDead([&](std::uint32_t owner){
            if (const auto* object=roomFsms.object(owner); object && object->dead) return true;
            const auto* combat=fsmEnemyCombatObject(owner);
            return combat && combat->health.dead;
        })) b.endBossScene();
    if (bossSceneDeathWait_>=0) {
        bossSceneDeathWait_=std::max(0.f,bossSceneDeathWait_-seconds);
        if (bossSceneDeathWait_==0) { bossSceneTransitionOut_=true; roomFsms.sendEventRegister("GG TRANSITION OUT STATUE"); bossSceneTransitionWait_=0.5f; bossSceneDeathWait_=-1; }
    } else if (bossSceneTransitionWait_>=0) {
        bossSceneTransitionWait_=std::max(0.f,bossSceneTransitionWait_-seconds);
        if (bossSceneTransitionWait_==0) { roomFsms.sendEventRegister("GG TRANSITION END"); bossSceneTransitionWait_=-1; }
    }
    const bool available=flow.phase==RoomPhase::Playing&&h.vitals.health>0&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage;
    if(!nativeInteraction)ui.step(seconds);
    // The native Mawlek: Mawlek Control Wake sends START to Battle Scene / Battle Control; its death ends the battle.
    // [H] BATTLE END most likely comes from the Mawlek corpse prefab, which the port does not spawn; its death stands in.
    {bool dead=false;
     if(sceneEnemies.mawlekFight(dead)){
        if(!b.mawlekStart){b.mawlekStart=true;roomFsms.sendToObject("Battle Scene","START");}
        if(dead&&!b.mawlekEnd){b.mawlekEnd=true;roomFsms.sendToObject("Battle Scene","BATTLE END");}}}
    // HealthManager.Die of a native enemy an arena counts (SetBattleScene): one off its Battle Enemies.
    for(std::size_t i=0;i<roomFsms.battleLinks().size();++i){
        const auto l=roomFsms.battleLinks()[i];if(l.notified)continue;
        bool found=false;bool dead=sceneEnemies.ownerDead(l.enemy,found);
        if(!found)dead=greenpath.ownerGone(l.enemy,found);
        if(!found||!dead)continue;
        // A shared body dies as HealthManager.Die does, corpse included: Mawlek's corpse ends the battle (BATTLE END).
        // Counting it here first marked the object dead, so its corpse never came and the gates stayed closed.
        const bool body=std::any_of(fsmEnemies_.begin(),fsmEnemies_.end(),[&](const FsmEnemy& e){return e.owner==l.enemy&&e.body;});
        const auto* object=roomFsms.object(l.enemy);
        if(body&&object&&!object->dead&&!sceneEnemies.fsmBodyDeathManaged(l.enemy))roomFsms.killExternal(l.enemy);
        else roomFsms.enemyKilled(l.enemy);
    }
    if(!nativeInteraction&&b.pending[0]&&ui.opened()){ui.read(b.pending);b.pending[0]=0;}
    // The player ends a conversation on its last page: DialogueManager CONVO_FINISH.
    // A yes/no box: once its page is read the choice shows; left / right pick, confirm answers YES or NO (the
    // City Crest gate's choice handling).
    if(!nativeInteraction&&b.yn&&ui.phase()==WorldQuestDialogue::Phase::Reading){
        const unsigned confirm=h.input.pressed&(hk3ds::Jump|hk3ds::Attack|hk3ds::Focus|hk3ds::Dash);
        if(!ui.pageComplete()){if(confirm)ui.proceed();}
        else{
            ui.choiceVisible=true;
            const int direction=h.input.x<-.5f?-1:h.input.x>.5f?1:0;
            b.ynRepeat=std::max(0.f,b.ynRepeat-seconds);
            if(direction&&(direction!=b.ynDirection||b.ynRepeat<=0)){ui.choiceYes=direction<0;b.ynRepeat=direction!=b.ynDirection?.25f:.15f;}
            b.ynDirection=direction;
            if(confirm){
                bool yes=ui.choiceYes;
                // DialogueTextYN with a Toll Cost: yes takes the geo; without enough geo the box answers no.
                if(const int cost=roomFsms.ynCost();yes&&cost>0){if(geo>=unsigned(cost)){geo-=unsigned(cost);++saveRevision;}else yes=false;}
                ui.choiceVisible=false;ui.close();b.yn=false;roomFsms.conversationAnswer(yes);}
        }
    }
    else if(!nativeInteraction&&ui.phase()==WorldQuestDialogue::Phase::Reading&&(h.input.pressed&(hk3ds::Jump|hk3ds::Attack|hk3ds::Focus|hk3ds::Dash))&&
       ui.proceed()){ui.close();roomFsms.conversationFinished();}
    if(!b.battleDone&&roomBattleDone()){
        b.battleDone=true;roomBattleWon();
        // Battle Scene / Destroy waits for KILLED from the room's enemy (here the native Elder Baldur).
        roomFsms.sendToObject("Battle Scene","KILLED");
        // The Blocker corpse's Shaman Update sets shaman=4 and broadcasts UPDATE SHAMAN: Shaman Trapped and
        // Shaman Killed Blocker take it as a global transition to Check Active, so the gate shaman appears in
        // the same visit (public HK3DS export; before this he showed only after leaving and re-entering).
        roomFsms.broadcast("UPDATE SHAMAN");
    }
    // damages_enemy on the slash: each slash (serial) hits a Geo Rock once, while its collider is on.
    // Targets are collected when the room loads; an object spawned from the pool or enabled later (the Colosseum's Grub
    // Mimic bottle) starts to wait for a slash after that. Checked once per slash.
    if(available&&nails_&&h.nail.hitbox&&h.nail.serial!=roomFsmTargetSerial_){
        roomFsmTargetSerial_=h.nail.serial;
        roomFsms.eachNailTrigger([&](std::uint32_t owner,float,float){
            for(const auto& t:roomFsmTargets_)if(t.owner==owner)return;
            roomFsmTargets_.push_back({owner,0});
        });
    }
    if(available&&nails_&&h.nail.hitbox)for(auto& t:roomFsmTargets_){
        if(t.serial==h.nail.serial)continue;
        const auto* o=roomFsms.object(t.owner);
        if(!o||!o->colliderOn||!o->active||o->destroyed)continue;
        if(o->external&&(o->flags&128)&&!std::strcmp(o->name,"Spawn Roller v2"))continue;
        // A pooled copy keeps its bounds around its origin and may hang under another parent than the authored one.
        const auto bounds=RoomFsms::colliderBounds(*o);
        if(!nailOverlaps(h,nails_->shapes[nailVariant(h.nail)],Rect{bounds.left,bounds.bottom,bounds.right,bounds.top})||
           !roomFsms.activeNow(t.owner))continue;
        t.serial=h.nail.serial;
        const auto d=h.nail.direction;
        roomFsms.nailHit(t.owner,0,d==Strike::Right?0.f:d==Strike::Up?90.f:d==Strike::Left?180.f:270.f,h.effectiveNailDamage());
    }
    if(available&&hasAbility(AbilityReward::DreamNail)&&h.input.isPressed(hk3ds::Dream))roomFsms.dreamNailHit();
    // Every entry path (enterScene, a save restore, a return) places the hero before the first frame; the load-time
    // update(0) runs before that. WaitForHeroInPosition waits for this first frame (2026-12-04: FSMs loaded after a
    // restore stayed in Pause in Crossroads_01/04, Fungus2_15, Fungus3_47).
    roomFsmBridge_.positioned=true;
    // PlayMaker updates once per drawn frame and gets that frame's delta time. The console draws every second control
    // tick, so the FSMs take both ticks' time in one step there; presses of the tick between are kept for it, and the
    // fixed steps inside update() still run at 50 Hz. Two steps a frame cost it a fifth of the frame in rooms with enemies.
    roomFsmSeconds_+=available?seconds:0;
    roomFsmPresses_|=b.pressed();
#ifndef __PSP__
    static const bool everyTick=std::getenv("HKPSP_FSM_EVERY_TICK")!=nullptr;  // compare with a step per control tick
#else
    constexpr bool everyTick=false;
#endif
    if(!available||nativeInteraction||everyTick||(roomFsmTick_^=1u)==0u){
        syncFsmEnemiesIn(available?roomFsmSeconds_:0);
        b.gathered=true;b.presses=roomFsmPresses_;
        if(available)roomFsms.update(roomFsmSeconds_);
        b.gathered=false;roomFsmPresses_=0;roomFsmSeconds_=0;
        syncFsmEnemiesOut();
        applyRoomFsmObjects();
    }
    // A Door Control marker is the door's own arrow prompt (RoomFlow draws it), not the Listen prompt.
    const int doorPrompt=fsmDoorGate(roomFsms.prompt());
    flow.setFsmDoorPrompt(doorPrompt);
    if(nativeInteraction)return;
    const bool bridgeRoar=roomFsms.bridgeRoarLocked();
    ui.prompt=available&&doorPrompt<0&&!ui.locked()&&b.control&&!bridgeRoar&&roomFsms.prompt()!=0&&h.controlEnabled&&h.contacts.ground&&
        !inspection.locked()&&!abilityPickup.locked();
    const bool held=available&&(!b.control||bridgeRoar||roomFsms.talking()||ui.locked());
    if(held){
        h.controlEnabled=false;h.velocity={b.vx,0};
        if(b.vx!=0)h.facingRight=b.vx>0;
        h.focus=FocusPhase::None;h.focusTime=0;h.nail={};
        h.jumpQueued=h.dashQueued=h.attackQueued=-1;h.lookTime=0;
        const auto* clip=b.clip&&heroBank_?heroBank_->find(b.clip):nullptr;
        if(b.clip&&heroBank_&&!clip)std::snprintf(missingHeroClip,sizeof missingHeroClip,"%s",b.clip);
        if(clip&&simulation.animator.overrideClip!=clip){simulation.animator.overrideClip=clip;simulation.animator.player.play(clip);}
    }else if(b.held&&flow.phase!=RoomPhase::Transition){
        // A door's Change Scene keeps its Enter clip and the held hero until the next room loads.
        simulation.animator.overrideClip=nullptr;b.clip=nullptr;b.vx=0;b.control=true;
        if(available&&!inspection.locked()&&!furyChest.collecting()){
            h.focus=FocusPhase::None;h.focusTime=0;h.preventCastByDialogueEnd();h.controlEnabled=true;
        }
    }
    b.held=held;
}
void TutorialSession::resetWorldQuest()
{
    if(worldQuestDialogue.locked())simulation.animator.overrideClip=nullptr;
    const auto* field=WorldQuests::playerDataField(worldQuests.definition().event);
    bool absent=field&&playerData_.get(field)!=0;
    if(worldQuests.definition().event==WorldQuestEvent::Quirrel){
        const auto* scene=sceneName();
        if(!std::strcmp(scene,"Fungus2_01"))absent=hasAbility(AbilityReward::MantisClaw);
        else if(!std::strcmp(scene,"Fungus2_14"))absent=playerData_.get("quirrelArchiveEncountered")!=0;
        else if(!std::strcmp(scene,"Ruins1_02"))absent=playerData_.get("quirrelCityLeft")||playerData_.get("mageLordDefeated");
        else if(!std::strcmp(scene,"Fungus3_47"))absent=uumuuProgress.encounteredMegaJelly;
    }
    worldQuests.enter(sceneName(),collectibles.saved(),absent);
    tiso.enter(sceneName(),collectibles.saved(),!hasAbility(AbilityReward::MothwingCloak)||playerData_.get("tisoEncounteredTown"));
    talkingToTiso=false;
    worldQuestDialogue.reset();
}
bool TutorialSession::worldQuestCallbackAllowed() const
{
    const auto& worldQuests=dialogueQuest();
    const auto& h=simulation.hero;
    return !std::strcmp(sceneName(),worldQuests.definition().scene)&&
        flow.phase==RoomPhase::Playing&&h.vitals.health>0&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage&&
        // FSM119 checks OUT OF RANGE before Convo Start; its scripted walk and
        // active conversation keep control until finish, damage or cancellation.
        (worldQuestDialogue.locked()||worldQuests.talking()||worldQuests.nearby(bodyBounds(h.position)));
}
void TutorialSession::updateWorldQuest(float seconds)
{
    updateKnightFsms(seconds);
    auto& ui=worldQuestDialogue;auto& h=simulation.hero;
    const auto releaseDoorControl=[&]{
        simulation.animator.overrideClip=nullptr;
        // Door adapters can finish their closing phase before the shared
        // dialogue code samples locked(). Release the control they owned here.
        if(flow.phase==RoomPhase::Playing&&h.vitals.health>0&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage&&
           !inspection.locked()&&!furyChest.collecting()){
            h.focus=FocusPhase::None;h.focusTime=0;
            h.preventCastByDialogueEnd();h.controlEnabled=true;
        }
    };
    // Rooms with their own FSMs (room-fsms.bin) run conversations from those FSMs.
    if(roomFsms.empty()&&(roomFsms.hasLifecycle()||roomFsmAnimation.hasTouchShakes())){
        roomFsmBridge_.positioned=flow.phase==RoomPhase::Playing;
        roomFsms.update(seconds);
        applyRoomFsmObjects();
    }
    const bool fullRoomFsms=!roomFsms.empty()&&!enemyOnlyFsms_;
    if(!roomFsms.empty()&&enemyOnlyFsms_)stepEnemyOnlyFsms(seconds);
    stepRespawnTriggers();
    if(!fullRoomFsms&&stagToll.bound()&&!std::strcmp(sceneName(),"Crossroads_47")){
        Rect range{};float stationX=0;bool found=false;
        if(rules_)for(const auto& point:rules_->restPoints)if(point.kind==1&&point.station==StagStationToll::station){
            stationX=point.position.x;range=StagStationToll::trigger;found=true;break;
        }
        if(found){
            const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
            const bool owned=stagToll.controlsHero();
            const bool tollControl=stagToll.update(seconds,h,ui,range,stationX,
                flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuests.talking()&&
                !furyChest.collecting()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage,
                turn&&turn->fps>0?float(turn->count)/turn->fps:0);
            stagToll.takeUnlocked();
            if(tollControl){
                stagTollHoldsControl=true;
                h.controlEnabled=false;h.velocity={ui.velocity(),0};
                if(ui.moving())h.facingRight=ui.facingRight();
                const char* clip=ui.phase()==WorldQuestDialogue::Phase::Walking?"Walk":
                    ui.phase()==WorldQuestDialogue::Phase::Turning?"Turn":
                    ui.phase()==WorldQuestDialogue::Phase::Closing?"LookUpEnd":"LookUp";
                if(heroBank_){simulation.animator.overrideClip=heroBank_->find(clip);
                    if(simulation.animator.overrideClip)simulation.animator.player.play(simulation.animator.overrideClip);}
                return;
            }
            if(owned)releaseDoorControl();
            // The shared dialogue lock keeps hero control off for the closing frames after the paid toll.
            // Release once the toll is Open and the dialogue has unlocked, not on the transition frame alone.
            if(stagTollHoldsControl&&!owned&&stagToll.phase()==StagStationToll::Phase::Open&&!ui.locked()){
                stagTollHoldsControl=false;releaseDoorControl();
            }
            if(stagToll.blocksResting()||owned)return;
        }
    }
    if(cityLift.bound()&&!roomFsmBridge_.held&&!roomFsms.prompt()&&
       (!ui.locked()||cityToll.controlsHero())){
        const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
        const bool released=cityLift.takeControlRelease()||cityTransport.takeRelease();
        const bool owned=cityToll.controlsHero()||cityLift.controlsHero()||cityTransport.locked()||released;
        const bool tollControl=cityToll.update(seconds,h,bodyBounds(h.position),ui,
            flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuests.talking()&&
            !furyChest.collecting()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage,
            turn&&turn->fps>0?float(turn->count)/turn->fps:0);
        if(cityToll.phase()==CityLiftToll::Phase::PaidWait)cityLift.lower();
        // Original Call Lever FSM847/1102 checks only Hero Check and the nail. The upper station
        // (Crossroads_49) therefore uses its lever while the cage is still raised and unpaid; the
        // lowered cage needs the toll in Crossroads_49b.
        const bool upperStation=!std::strcmp(sceneName(),"Crossroads_49");
        if(cityTransport.bound()&&(cityLift.phase()==CityLiftLowering::Phase::Open||upperStation)&&!cityTransport.locked()&&
           flow.phase==RoomPhase::Playing&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage&&nails_&&h.nail.active&&h.nail.hitbox&&
           h.nail.serial!=cityLeverAttack_){
            const auto& d=cityTransport.data();Rect lever=d.lever(),check=d.heroCheck();
            const float delta=cityLift.y()-d.initial();lever.bottom+=delta;lever.top+=delta;check.bottom+=delta;check.top+=delta;
            if(nailOverlaps(h,nails_->shapes[nailVariant(h.nail)],lever)){
                cityLeverAttack_=h.nail.serial;cityLift.strikeLever(h.facingRight);
                const auto body=bodyBounds(h.position);
                const bool inside=body.left<check.right&&body.right>check.left&&body.bottom<check.top&&body.top>check.bottom;
                auto pending=playerData_;const bool canSave=pending.set(SavedPlayerData::key("liftArrival"),1);
                // Only the lowered cage (Crossroads_49b) needs the paid flag; the upper departure is unconditional.
                const bool unlocked=canSave&&(upperStation||playerData_.get("cityLift1")!=0);
                if(cityTransport.depart(unlocked,inside,true,cityLift.y())){
                    cityLift.travelDoors(true);h.controlEnabled=h.gravityEnabled=false;h.velocity={};
                }
            }
        }
        if(cityTransport.ready()&&setPlayerData("liftArrival",1)){
            requestRestTransition(cityTransport.data().destination,cityTransport.data().entry);
            std::snprintf(restTransition_.name,sizeof(restTransition_.name),"elev_entrance");
        }
        if(tollControl||cityLift.controlsHero()||cityTransport.locked()){
            h.controlEnabled=false;h.velocity={tollControl?ui.velocity():0,0};
            if(ui.moving())h.facingRight=ui.facingRight();
            if(heroBank_){simulation.animator.overrideClip=heroBank_->find(tollControl?cityToll.heroClip(ui):"Idle");
                if(simulation.animator.overrideClip)simulation.animator.player.play(simulation.animator.overrideClip);}
            if(fullRoomFsms)updateRoomFsms(seconds,true);
            return;
        }
        if(owned)releaseDoorControl();
        if(ui.prompt||owned){if(fullRoomFsms)updateRoomFsms(seconds,true);return;}
    }
    if(waterways.bound()&&!roomFsmBridge_.held&&!roomFsms.prompt()&&(!ui.locked()||waterways.controlsHero())){
        const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
        const bool owned=waterways.controlsHero();
        const bool previousUp=ui.upHeld;
        if(waterways.update(seconds,h,bodyBounds(h.position),ui,
            flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuests.talking()&&
            !furyChest.collecting()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage,
            turn&&turn->fps>0?float(turn->count)/turn->fps:0)){
            if(heroBank_){
                const auto* clip=waterways.heroClip(ui);
                simulation.animator.overrideClip=clip?heroBank_->find(clip):nullptr;
                if(simulation.animator.overrideClip)simulation.animator.player.play(simulation.animator.overrideClip);
            }
            if(fullRoomFsms)updateRoomFsms(seconds,true);
            return;
        }
        if(owned)releaseDoorControl();
        if(ui.prompt||owned){if(fullRoomFsms)updateRoomFsms(seconds,true);return;}
        ui.upHeld=previousUp;
    }
    if(cityCrest.bound()&&!roomFsmBridge_.held&&!roomFsms.prompt()){
        const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
        const bool owned=cityCrest.controlsHero();
        if(cityCrest.update(seconds,h,ui,
            flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuests.talking()&&
            !furyChest.collecting()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage,
            turn&&turn->fps>0?float(turn->count)/turn->fps:0)){
            if(heroBank_){simulation.animator.overrideClip=heroBank_->find(ui.heroClip());
                if(simulation.animator.overrideClip)simulation.animator.player.play(simulation.animator.overrideClip);}
            if(fullRoomFsms)updateRoomFsms(seconds,true);
            return;
        }
        if(owned)releaseDoorControl();
        if(ui.prompt||owned){if(fullRoomFsms)updateRoomFsms(seconds,true);return;}
    }
    if(jijiDoor.bound()&&(jijiDoor.controlsHero()||(!roomFsmBridge_.held&&!roomFsms.prompt()))){
        const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
        const bool owned=jijiDoor.controlsHero();
        if(jijiDoor.update(seconds,h,bodyBounds(h.position),ui,
            flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuests.talking()&&
            !furyChest.collecting()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage,
            turn&&turn->fps>0?float(turn->count)/turn->fps:0)){
            if(heroBank_){
                const auto* clip=jijiDoor.heroClip(ui);
                simulation.animator.overrideClip=clip?heroBank_->find(clip):nullptr;
                if(simulation.animator.overrideClip)simulation.animator.player.play(simulation.animator.overrideClip);
            }
            if(fullRoomFsms)updateRoomFsms(seconds,true);
            return;
        }
        if(owned)releaseDoorControl();
        if(ui.prompt||owned){if(fullRoomFsms)updateRoomFsms(seconds,true);return;}
    }
    if(fullRoomFsms){updateRoomFsms(seconds);return;}
    ui.promptLabel[0]=0;
    worldQuests.step(seconds);
    tiso.step(seconds);
    if(slyShopVisible())slyShopAnimation.advance(seconds);
    const bool wasLocked=ui.locked(),up=h.input.y>.5f;
    if(flow.phase==RoomPhase::Playing&&h.vitals.health>0&&h.actor!=Actor::Dead&&
       worldQuests.elderbugWalkedBy(bodyBounds(h.position),areaTitle.visitedCrossroads(),playerData_))
        setPlayerData("elderbug",1);
    if(wasLocked&&!worldQuestCallbackAllowed()){
        worldQuestInteraction(WorldQuestInteraction::Cancel);
        return;
    }
    ui.step(seconds);ui.observePosition(h.position.x);
    if(!wasLocked&&!dialogueQuest().talking())talkingToTiso=tiso.nearby(bodyBounds(h.position));
    auto& quest=dialogueQuest();
    ui.prompt=canTalkWorldQuest()&&!ui.locked()&&!inspection.locked()&&!furyChest.collecting();
    if(ui.prompt&&up&&!ui.upHeld){
        lemmShopSelected=quest.lemmShopNearby(bodyBounds(h.position));
        const auto* turn=heroBank_?heroBank_->find("Turn"):nullptr;
        const float turnSeconds=turn&&turn->fps>0?float(turn->count)/turn->fps:0;
        if(talkingToTiso||quest.definition().event==WorldQuestEvent::Elderbug||
           quest.definition().event==WorldQuestEvent::Quirrel||quest.definition().event==WorldQuestEvent::Seer||
           quest.definition().event==WorldQuestEvent::Lemm)
            ui.approachEither(h.position.x,quest.definition().position.x,2,6,h.facingRight,turnSeconds);
        else ui.approach(h.position.x,quest.definition().position.x,h.facingRight,turnSeconds);
    }
    ui.upHeld=up;
    if(ui.opened()){
        if(quest.talking()||worldQuestInteraction(WorldQuestInteraction::DialogueOpened))ui.read(quest.text());
        else ui.close();
    }else if(ui.phase()==WorldQuestDialogue::Phase::Reading){
        if((h.input.pressed&(Jump|Attack|Focus|Dash))&&ui.proceed()){
            worldQuestInteraction(WorldQuestInteraction::ConversationFinished);
            if(quest.talking()){
                const auto talk=quest.talk();
                if(quest.definition().event==WorldQuestEvent::BrettaRescued&&
                   (talk==WorldQuestTalk::Rescue3||talk==WorldQuestTalk::Rescue4))ui.intermission();
                else ui.read(quest.text());
            }else ui.close();
        }
    }
    if(wasLocked&&!ui.locked())simulation.animator.overrideClip=nullptr;
    if(ui.locked()&&heroBank_){
        simulation.animator.overrideClip=heroBank_->find(ui.heroClip());
        simulation.animator.player.play(simulation.animator.overrideClip);
    }
    if(wasLocked||ui.locked()){
        h.focus=FocusPhase::None;h.focusTime=0;h.nail={};
        h.jumpQueued=h.dashQueued=h.attackQueued=-1;h.lookTime=0;
    }
    if(ui.locked()){
        h.controlEnabled=false;h.velocity={ui.velocity(),0};
        h.facingRight=ui.moving()?ui.facingRight():h.position.x<quest.definition().position.x;
    }else if(wasLocked){h.preventCastByDialogueEnd();h.controlEnabled=true;}
}
bool TutorialSession::canTalkWorldQuest() const
{
    const auto& h=simulation.hero;
    // Original HeroController.CanTalk, evaluated before the NPC takes control.
    return worldQuestCallbackAllowed()&&!dialogueQuest().talking()&&h.controlEnabled&&h.inputEnabled&&
        h.contacts.ground&&!h.nail.active&&!h.dashing;
}
bool TutorialSession::completeWorldQuest(WorldQuestEvent event)
{
    return worldQuestCallbackAllowed()&&commitWorldQuest(event,false);
}
bool TutorialSession::commitWorldQuest(WorldQuestEvent event,bool beginTalk)
{
    const auto* field=WorldQuests::playerDataField(event);
    if(!field)return false;
    const auto previous=collectibles.saved();
    const auto revision=saveRevision;
    if(!(beginTalk?worldQuests.beginTalk(collectibles):worldQuests.complete(event,collectibles)))return false;
    // A full named table must not consume the event and strand relocation.
    if(!setPlayerData(field,1)){
        collectibles.restore(previous,simulation.hero.vitals);
        if(beginTalk)worldQuests.cancelTalk();
        return false;
    }
    if(previous.count!=collectibles.saved().count||saveRevision!=revision)saveRevision=revision+1;
    return true;
}
void TutorialSession::updateWaterways(float dt,const Input& input)
{
    const bool up=input.y>.5f,pressed=up&&!waterwaysUpHeld_;waterwaysUpHeld_=up;
    auto& h=simulation.hero;
    if(h.actor==Actor::Dead||h.actor==Actor::Damage||!h.controlEnabled)return;
    if(!std::strcmp(sceneName(),"Ruins1_05b")&&pressed&&playerData_.get("simpleKeys")>0&&
       !playerData_.get("openedWaterwaysManhole")&&std::abs(h.position.x-27.85f)<2&&std::abs(h.position.y-6.8f)<3){
        const auto previous=playerData_;
        if(setPlayerData("openedWaterwaysManhole",1)&&setPlayerData("simpleKeys",previous.get("simpleKeys")-1))return;
        playerData_=previous;applySceneActivation();
    }
    if(std::strcmp(sceneName(),"Waterways_05")){waterwaysPumpDelay_=-1;return;}
    if((crossroadsBoss.savedFlags()&TutorialSave::dungDefenderFlag)&&!playerData_.get("defeatedDungDefender"))
        setPlayerData("defeatedDungDefender",1);
    if(waterwaysPumpDelay_>=0){
        waterwaysPumpDelay_=std::max(0.f,waterwaysPumpDelay_-dt);
        if(waterwaysPumpDelay_<=0&&setPlayerData("waterwaysAcidDrained",1))waterwaysPumpDelay_=-1;
    }
    if(!playerData_.get("waterwaysAcidDrained")&&waterwaysPumpDelay_<0&&nails_&&h.nail.hitbox&&
       nailOverlaps(h,nails_->shapes[nailVariant(h.nail)],{101.79819f,13.33745f,103.93827f,17.62463f}))
        waterwaysPumpDelay_=.75f;
    if(pressed&&playerData_.get("defeatedDungDefender")&&!charmInventory.has(10)&&
       overlaps(bodyBounds(h.position),{79.66377f,6.22722f,82.17623f,6.60762f})&&setPlayerData("gotCharm_10",1)){
        charmInventory.owned|=charmBit(10);++saveRevision;
    }
}
bool TutorialSession::waterwaysHides(unsigned owner) const
{
    if(!std::strcmp(sceneName(),"Ruins1_17")){
        // Shiny Item222 hierarchy, level97 transforms (build22529139).
        for(const unsigned child:{222u,223u,220u,218u,219u})
            if(owner==child)return sceneSave_.sceneBools.get(SceneBoolSave::key("Ruins1_17","level97-222"));
    }
    if(!std::strcmp(sceneName(),"Ruins1_05b")&&owner==238)return playerData_.get("openedWaterwaysManhole")!=0;
    if(!std::strcmp(sceneName(),"Waterways_05")&&owner==152)
        return !playerData_.get("defeatedDungDefender")||charmInventory.has(10);
    return false;
}
bool TutorialSession::worldQuestInteraction(WorldQuestInteraction event)
{
    auto& worldQuests=dialogueQuest();
    if(event==WorldQuestInteraction::Cancel){
        const bool talking=worldQuests.talking(),locked=worldQuestDialogue.locked();
        const bool upHeld=worldQuestDialogue.upHeld||simulation.hero.input.y>.5f;
        if(locked)simulation.animator.overrideClip=nullptr;
        worldQuests.cancelTalk();worldQuestDialogue.reset();
        lemmShopSelected=false;
        worldQuestDialogue.upHeld=upHeld;
        auto& h=simulation.hero;
        if(locked&&h.vitals.health>0&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage){
            h.focus=FocusPhase::None;h.focusTime=0;
            h.preventCastByDialogueEnd();h.controlEnabled=true;
        }
        return talking||locked;
    }
    if(!worldQuestCallbackAllowed()){worldQuests.cancelTalk();return false;}
    if(event==WorldQuestInteraction::ConversationFinished){
        const bool lemmShopIntro=lemmShopSelected&&worldQuests.talk()==WorldQuestTalk::LemmIntro;
        const bool seer=worldQuests.definition().event==WorldQuestEvent::Seer;
        if(!worldQuests.finishDialogue(seer&&playerData_.get("completedRGDreamPlant"),
                                       seer&&playerData_.get("killedGhostXero")))return false;
        if(lemmShopIntro)return worldQuestInteraction(WorldQuestInteraction::DialogueOpened);
        lemmShopSelected=false;
        if(worldQuests.talk()==WorldQuestTalk::IntroMain&&!setPlayerData("metElderbug",1))worldQuests.cancelTalk();
        return true;
    }
    if(event!=WorldQuestInteraction::DialogueOpened)return false;
    if(worldQuests.definition().event==WorldQuestEvent::Lemm){
        const char* flag=nullptr;
        if(!worldQuests.beginLemm(lemmShopSelected,playerData_,charmInventory.wears(10),
                                  hasAbility(AbilityReward::CrystalHeart),flag))return false;
        if(flag&&!setPlayerData(flag,1)){worldQuests.cancelTalk();return false;}
        return true;
    }
    if(!talkingToTiso&&worldQuests.definition().event==WorldQuestEvent::Seer){
        const bool met=playerData_.get("metMoth")!=0;
        if(!worldQuests.beginSeer(met,playerData_.get("ignoredMoth")!=0))return false;
        if(!met&&!setPlayerData("metMoth",1)){worldQuests.cancelTalk();return false;}
        return true;
    }
    if(talkingToTiso){
        const bool encountered=playerData_.get("tisoEncounteredTown")!=0;
        if(!tiso.beginTiso(encountered))return false;
        if(!encountered&&!setPlayerData("tisoEncounteredTown",1)){tiso.cancelTalk();return false;}
        return true;
    }
    if(worldQuests.definition().event==WorldQuestEvent::Elderbug){
        const char* flag=nullptr;
        if(!worldQuests.beginElderbug(areaTitle.visitedCrossroads(),playerData_,flag))return false;
        if(flag&&!setPlayerData(flag,1)){worldQuests.cancelTalk();return false;}
        return true;
    }
    if(worldQuests.definition().event==WorldQuestEvent::Quirrel){
        const auto* scene=sceneName();
        const auto cityTalks=std::clamp<int32_t>(playerData_.get("quirrelRuins"),0,3);
        if(!std::strcmp(scene,"Ruins1_02")&&cityTalks<3&&!setPlayerData("quirrelRuins",cityTalks+1))return false;
        if(!std::strcmp(scene,"Fungus2_14")&&!setPlayerData("quirrelMantisEncountered",1))return false;
        return worldQuests.beginQuirrel(unsigned(cityTalks));
    }
    return commitWorldQuest(worldQuests.definition().event,true);
}
void TutorialSession::updateAbilityPickup(float dt,const Input& input)
{
    if(abilityPickup.kind==AbilityPickup::Kind::Memorial||abilityPickup.kind==AbilityPickup::Kind::DreamNail){
        updateDreamNail(dt,input);return;
    }
    if(!roomFsms.empty()&&(abilityPickup.kind==AbilityPickup::Kind::Spirit||
                           (roomFsmBridge_.item&&spellOrbScene(sceneName())))){
        // Item board opened by the room FSM: Msg Control listens to Jump, Attack and Cast after 5.75 s.
        auto& p=abilityPickup;
        if(roomFsmBridge_.item){
            p.age+=dt;p.seconds+=dt;
            if(p.age>=5.75f&&(input.isPressed(Jump)||input.isPressed(Attack)||input.isPressed(Spell)||input.isPressed(Focus))){
                p.phase=AbilityPickup::Phase::Idle;p.age=0;roomFsmBridge_.item=false;roomFsms.itemMessageFinished();
            }
        }
        return;
    }
    const bool wasLocked=abilityPickup.locked();
    const bool grant=abilityPickup.update(dt,input,simulation.hero);
    if(terrain_&&abilityPickup.kind==AbilityPickup::Kind::CrystalHeart&&abilityPickup.heartBlasted)
        terrain_->setEnabled(4354,false);
    if(abilityPickup.authoredSequence()&&heroBank_){
        const auto* clip=abilityPickup.heroClip();
        if(clip){simulation.animator.overrideClip=heroBank_->require(clip);
            simulation.animator.player.play(simulation.animator.overrideClip);
            if(abilityPickup.kind==AbilityPickup::Kind::CrystalHeart&&abilityPickup.phase==AbilityPickup::Phase::HeartFall)
                simulation.animator.player.play(simulation.animator.overrideClip,6,true);
            if(!wasLocked)
                simulation.animator.player.advance(dt);
            if(abilityPickup.kind==AbilityPickup::Kind::CrystalHeart)
                simulation.hero.presentation.reset(simulation.hero.position);
        }else if(wasLocked)simulation.animator.overrideClip=nullptr;
    }
    if(!grant)return;
    if(abilityPickup.kind==AbilityPickup::Kind::SimpleKey){
        const auto previousLedger=sceneSave_.sceneBools;
        auto ledger=previousLedger;
        const auto key=SceneBoolSave::key("Ruins1_17","level97-222");
        if(playerData_.get("simpleKeys")<std::numeric_limits<int>::max()&&
           !sceneSave_.sceneBools.get(key)&&ledger.set(key)){
            // Activation refresh reads this identity while publishing the count.
            sceneSave_.sceneBools=ledger;
            if(setPlayerData("simpleKeys",playerData_.get("simpleKeys")+1))return;
            sceneSave_.sceneBools=previousLedger;
        }
        abilityPickup.collected=sceneSave_.sceneBools.get(key);
    }else if(abilityPickup.kind==AbilityPickup::Kind::CityCrest){
        if(setPlayerData("hasCityKey",1))return;
        abilityPickup.collected=false;
    }else if(collectAbility(abilityPickup.reward()))return;
    // Do not show an acquired panel or remove a pickup that could not be saved.
    if(!abilityPickup.trinketSequence())abilityPickup.collected=hasAbility(abilityPickup.reward());
    abilityPickup.phase=AbilityPickup::Phase::Idle;abilityPickup.popupAge=-1;
    simulation.animator.overrideClip=nullptr;
    simulation.hero.inputEnabled=simulation.hero.controlEnabled=simulation.hero.gravityEnabled=true;
}
void TutorialSession::updateAreaTitle(float seconds)
{
    if(areaTitle.waitsForContact()&&(!testHeroPinned_||testPinnedHeroTriggers))
        areaTitle.observeEntry(bodyBounds(simulation.hero.position));
    if(areaTitle.step(seconds,&playerData_)){applySceneActivation();++saveRevision;}
    flow.setVisitedCrossroads(areaTitle.visitedCrossroads());
}
void TutorialSession::rememberTutorialGate(const char* gate){std::snprintf(sceneSave_.gate,32,"%s",gate);}
void TutorialSession::updateRemasks()
{
    for(unsigned i=0;i<rules_->remasks.size();++i)
    {
        const auto& mask=rules_->remasks[i];auto& fade=remaskFade_[i];
        if(!fade.enabled)continue;
        // Older fixtures disable Rigidbody2D. Reveal fixtures instead freeze
        // its constraints and retain callbacks, matching the source player.
        const bool inside=testHeroPinned_&&!testPinnedHeroTriggers?fade.inside:roomMaskOverlap(bodyBounds(simulation.hero.position),mask);
        const bool exited=!inside&&fade.inside;fade.inside=inside;
        const float seconds=float(tuning::controlStep)*simulation.hero.scale;
        if(fade.state==RemaskState::Pause)
        {
            // Trigger callbacks during Pause do not reach Idle's listener.
            fade.pause=std::max(0.0,fade.pause-seconds);
            if(fade.pause>0)continue;
            fade.state=RemaskState::Idle;fade.start=fade.alpha;fade.elapsed=0;
            fade.target=mask.opaqueInside?0.0f:1.0f;fade.duration=mask.startupFade;
        }
        // UNCOVER is OnTriggerStay2D, including a contact made during
        // Pause. Restarting it every step would prevent the tween finishing.
        else if((inside&&fade.state!=RemaskState::FadeOut)||
                (exited&&fade.state==RemaskState::FadeOut))
        {
            fade.state=inside?RemaskState::FadeOut:RemaskState::FadeIn;
            fade.start=fade.alpha;fade.elapsed=0;fade.duration=mask.seconds;
            fade.target=(inside==mask.opaqueInside)?1.0f:0.0f;
        }
        else fade.elapsed=std::min(fade.duration,fade.elapsed+seconds);
        fade.alpha=fade.duration>0?fade.start+(fade.target-fade.start)*(fade.elapsed/fade.duration):fade.target;
    }
}
void TutorialSession::resetRemasks()
{
    remaskFade_={};
    for(unsigned i=0;i<rules_->remasks.size()&&i<remaskFade_.size();++i)
    {
        const auto& mask=rules_->remasks[i];auto& fade=remaskFade_[i];
        fade.enabled=!mask.requiredCharm||charmInventory.wears(mask.requiredCharm);
        fade.target=mask.opaqueInside?0.0f:1.0f;
        fade.alpha=fade.start=mask.startupPause>0?1.0f:fade.target;
        fade.duration=mask.seconds;fade.pause=mask.startupPause;
        if(mask.startupPause>0)fade.state=RemaskState::Pause;
    }
}
void TutorialSession::placeBenchRespawn()
{
    if(std::strcmp(sceneSave_.gate,"bench"))return;
    auto& hero=simulation.hero;
    hero.position={resting.saved.benchX,resting.saved.benchY};
    if(!std::strcmp(sceneName(),shamanquest::scene)&&
       resting.saved.benchX==shamanquest::checkpoint.x&&resting.saved.benchY==shamanquest::checkpoint.y){
        hero.facingRight=shamanquest::facingRight;
        flow.hazardMarker=shamanquest::hazard;flow.hazardRight=shamanquest::facingRight;
    }
    // RestBench saves the seated marker. Its body can overlap the floor;
    // resolve the standing body before the first physics step, as for doors.
    if(const auto* source=traversalReward(sceneName());source&&source->checkpoint&&hasAbility(source->reward)){
        const auto& checkpoint=*source->checkpoint;
        if(resting.saved.benchX==checkpoint.position.x&&resting.saved.benchY==checkpoint.position.y)
            placeTraversalCheckpoint(hero,terrain_->world(),checkpoint);
    }
    flow.groundRespawn(hero,terrain_->world());
    hero.vitals.health=hero.vitals.maxHealth;hero.vitals.blueHealth=charmBlueHealth(hero.charms);hero.shellHits=4;hero.vitals.soul=hero.vitals.reserve=0;
}
void TutorialSession::placeAuthoredRespawn()
{
    if(std::strcmp(sceneSave_.gate,"bench")||std::strcmp(sceneName(),resting.saved.benchScene))return;
    const Vec2 saved{resting.saved.benchX,resting.saved.benchY};
    const auto samePoint=[&](Vec2 point){return std::fabs(point.x-saved.x)<.05f&&std::fabs(point.y-saved.y)<.05f;};
    const char* name=nullptr;
    if(!std::strcmp(sceneName(),shamanquest::scene)&&samePoint(shamanquest::checkpoint))name=shamanquest::marker;
    else if(const auto* source=traversalReward(sceneName());source&&source->checkpoint&&samePoint(source->checkpoint->position))
        name="Death Respawn Marker";
    else if(!std::strcmp(sceneName(),"Fungus2_21")&&playerData_.get("cityGateClosed"))
        name="Death Respawn Marker";
    if(!name){
        for(const auto& rest:rules_->restPoints)if(rest.kind==0&&samePoint(rest.position))return;
        if(const auto* marker=roomFsms.respawnMarkerAt(saved.x,saved.y))name=marker->name;
    }
    if(!name){
        if(roomFsms.authoredRespawnMarkerAt(saved.x,saved.y))return;
        // The original finds the return point by its name in the scene, so it cannot be a wrong place. A stored point that
        // is neither a bench nor a marker of this room (another version's save) put the hero below the town: use the bench.
        for(const auto& rest:rules_->restPoints)if(rest.kind==0){
            auto& hero=simulation.hero;
            hero.position=rest.position;
            resting.saved.benchX=rest.position.x;resting.saved.benchY=rest.position.y;
            flow.groundRespawn(hero,terrain_->world());
            hero.presentation.reset(hero.position);
            flow.hazardMarker=hero.position;
            return;
        }
        return;
    }
    TraversalCheckpoint checkpoint{};
    if(!roomFsms.respawnMarker(name,checkpoint.position.x,checkpoint.position.y,checkpoint.facingRight))return;
    if(!samePoint(checkpoint.position))return;
    auto& hero=simulation.hero;
    hero.position=checkpoint.position;
    hero.facingRight=checkpoint.facingRight;
    flow.groundRespawn(hero,terrain_->world());
    hero.presentation.reset(hero.position);
    if(std::strcmp(sceneName(),shamanquest::scene)){
        flow.hazardMarker=hero.position;
        flow.hazardRight=hero.facingRight;
    }
}
void TutorialSession::enterScene(const RoomConfig& rules,TerrainBank& terrain,const char* scene,const char* gate)
{
    if(!roomFsmBridge_.wroteDreamReturn&&scene&&!std::strncmp(scene,"Dream_",6)&&sceneActive_&&std::strncmp(sceneName(),"Dream_",6))
        std::snprintf(dreamReturnScene_,sizeof dreamReturnScene_,"%s",sceneName());
    // The loader may already have released the departing SceneBank's gates.
    const float entryPause=flow.departureEntryPause();
    roomBreakables.clear();
    stalactiteCount=0;
    worldSwitch.clear();worldSwitchVisuals.clear();shamanPillar.clear();mantisGates.clear();townLift.clear();jijiDoor.clear();cityCrest.clear();cityCrestDust.clear();waterways.clear();cityToll.clear();stagToll.clear();cityLift.clear();cityTransport.clear();flow.setGateFilter(nullptr,nullptr);
    slyShop.reset();
    routeTolls={};cityGate={};
    doorPromptPresentation.reset();arrowPrompt.reset();
    decorEffects.reset();
    contactEffects.reset();
    const int superDashDirection=simulation.hero.superDash.flying()?simulation.hero.superDash.direction:0;
    const auto keep=saved();const SceneHeroState entryState(simulation.hero);
    if(keep.flags&FuryChest::gotCharm6Flag)resting.saved.ownedCharms|=1u<<12;
    sceneSave_=keep;std::snprintf(sceneSave_.scene,32,"%s",scene);std::snprintf(sceneSave_.gate,32,"%s",gate);
    const bool crossroads=std::strncmp(scene,"Crossroads_",10)==0;
    areaTitle.resetScene(scene,&playerData_,mapZoneId(scene));if(crossroads)sceneSave_.flags|=AreaTitle::visitedCrossroadsFlag;
    sceneActive_=true;rules_=&rules;terrain_=&terrain;accumulator_=0;levelSeconds_=0;
    credits.begin(true);
    sceneAmbient_=false;ambientParticles.reset();
    resetRemasks();
    heroEffects.reset();focusEffects.reset();
    if(geoConfig_)coins.bindRoom(*geoConfig_,random_,sceneName());
    geoVisuals.reset();
    uumuu.reset();monomon.reset();sceneEnemies.clear();enemyC.clear();
    enemyCRewards_.clear();
    resting.leave();deathRecorded_=false;
    crossroadsBoss.reset();greenpath.clear(keep.flags);bossFlags_=keep.flags&TutorialSave::bossFlags;darkness.reset(lightingConfig_,hasLantern());heroLight.reset(lightingConfig_);
    sceneWalls.bind(terrain,sceneSave_.sceneBools,playerData_,&decorEffects);
    roomMasks.bind(terrain.masks,&sceneSave_.sceneBools);
    terrain.bindMotionSave(sceneSave_.sceneBools,&playerData_);
    archiveShortcut.bind(sceneSave_.scene,terrain,playerData_.get(SavedPlayerData::key(archive_shortcut_data::playerData))!=0);
    applySceneActivation();
    const RoomFlow::HazardCheckpoint previousHazard{flow.hazardMarker,flow.hazardRight};
    flow={};
    flow.setCameraLockFilter(&sceneWalls,[](const void* context,unsigned owner){
        return !static_cast<const SceneWalls*>(context)->hidesLock(owner);});
    flow.begin(rules,simulation,terrain.world(),false,areaTitle.visitedCrossroads(),true);flow.setActivation(&activation_);flow.phase=RoomPhase::Playing;flow.enteredThrough(gate,&previousHazard);
    flow.groundDoorArrival(simulation.hero,terrain.world());
    // RoomFlow creates a new hero; its reset serial is not another damage hit.
    lightDamageSerial_=simulation.hero.lightDamageSerial;
    entryState.apply(simulation.hero);
    collectibles.restore(keep.collectibles,simulation.hero.vitals);
    resetWorldQuest();
    if(worldQuests.present()&&worldQuests.definition().event==WorldQuestEvent::Quirrel){
        if(!std::strcmp(sceneName(),"Fungus2_01"))setPlayerData("quirrelLeftStation",1);
        else if(!std::strcmp(sceneName(),"Fungus3_47"))setPlayerData("quirrelArchiveEncountered",1);
    }
    placeBenchRespawn();
    sceneWalls.enter(simulation.hero.position.x);
    // Entering a loaded room delivers the source HERO IN POSITION event.
    for(unsigned i=0;i<rules_->remasks.size();++i)
        if(rules_->remasks[i].startupHeroPositioned)remaskFade_[i].pause=0;
    simulation.hero.vitals.maxSoul=shadePresent_?66:99;resting.applyCharms(simulation.hero);charmInventory.apply(simulation.hero);bindSceneShade();
    applyAbilities();
    simulation.hero.inputEnabled=simulation.hero.controlEnabled=simulation.hero.gravityEnabled=true;
    if(!flow.beginDoorArrival(simulation,*heroBank_,entryPause)&&
       (superDashDirection||!flow.beginSideArrival(simulation,terrain.world(),entryPause))){
        flow.fadeIn();flow.finishedEnteringScene();
        if(!std::strncmp(gate,"top",3)||!std::strncmp(gate,"bot",3))flow.beginVerticalArrival(simulation.hero,gate[0]=='b');
    }
    areaTitle.heroInPosition();roomFsmBridge_.positioned=true;
    enterAbilityPickup();
    cartographer.progress.visitRoom(savedMapRoomIndex(scene));
    cartographer.enter(scene,playerData_.get("openedMapperShop")!=0);
    resting.enterStation(rules.stag,!std::strcmp(gate,"stag"),simulation.hero,playerData_);
    if(!std::strncmp(gate,"bot",3))simulation.hero.velocity.y=40;
    // Source ENTER SUPER DASH resumes flight after the old scene's FSM cancels.
    if(superDashDirection)simulation.hero.resumeSuperDash(superDashDirection);
    // Crossroads_47 FSM1077 owns the bell toll before the existing travel menu.
    stagToll.bind(worldTollSaveHooks(),&resting.saved);
    crawlerCount=doorCount=buzzerCount=stalactiteCount=0;++audioEpoch;++saveRevision;
}
bool TutorialSession::restore(const TutorialSave& save)
{
    if(!save.playerData.valid()||!save.sceneBools.valid())return false;
    if(!enemyLife.restoreSnapshot(save.enemyDeaths,save.sceneBools))return false;
    sceneSave_.sceneBools=save.sceneBools;
    if(!enemyLife.bindPersistent(sceneSave_.sceneBools))return false;
    playerData_=save.playerData;
    std::memcpy(dreamReturnScene_,save.dreamReturnScene,32);dreamReturnScene_[31]=0;
    cartographer.progress=save.cartography;
    resting.saved=save.resting;watcherProgress=save.watcherProgress;uumuuProgress=save.uumuuProgress;
    if(!std::strcmp(save.scene,"Tutorial_01"))rememberTutorialGate(save.gate);
    flow.progress.broken=save.broken;floorBroken=save.flags&1;flow.progress.collapsed=save.flags&2;
    charmInventory=save.charms;if(save.flags&128)charmInventory.owned|=charmBit(6);
    geo=save.geo;crawlerJournalKills=save.crawlerKills;buzzerJournalKills=save.buzzerKills;
    secretFlags=save.flags&TutorialSave::secretFlags;
    bossFlags_=save.flags&TutorialSave::bossFlags;
    if(playerData_.get("openedCityGate")){bossFlags_&=~TutorialSave::cityCrestFlag;sceneSave_.flags&=~TutorialSave::cityCrestFlag;}
    // Older Dung Defender saves used the bit now assigned to False Knight's first plop.
    // The persisted PlayerData event unambiguously recovers a completed Dung encounter.
    if(playerData_.get("defeatedDungDefender"))bossFlags_|=TutorialSave::dungDefenderFlag;
    greenpath.clear(bossFlags_);
    abilityFlags_=save.flags&TutorialSave::abilityFlags;
    // The PlayerData fields are the original's record. A save made between the Shaman's own write and the ability's flag
    // had hasSpell without the spell: it could never be cast, and Elder Baldur (who asks for it) never spat Baldurs.
    if(playerData_.get("hasSpell")>0&&playerData_.get("fireballLevel")>0)abilityFlags_|=TutorialSave::vengefulSpiritFlag;
    if(playerData_.get("hasDash")>0)abilityFlags_|=TutorialSave::mothwingCloakFlag;
    shadePresent_=save.shadePresent!=0;shadeGeo_=save.shadeGeo;shadeSpawn_={save.shadeX,save.shadeY};shadeHealth_=save.shadeHealth;
    conditionalEvents.reset(save.conditional);
    prompts.reset(save.flags);
    areaTitle.reset(save.flags&AreaTitle::visitedCrossroadsFlag);
    journal[0]={crawlerJournalKills>0,crawlerJournalKills>0,0};
    journal[1]={buzzerJournalKills>0,buzzerJournalKills>0,buzzerJournalKills>=45?0:45-buzzerJournalKills};
    if(!restart(true))return false;
    collectibles.restore(save.collectibles,simulation.hero.vitals);
    // Promote only the loaded ledger, never the previous slot's transient state.
    const auto event=worldQuests.definition().event;
    const auto* field=WorldQuests::playerDataField(event);
    if(field&&worldQuests.completed(event,collectibles.saved()))setPlayerData(field,1);
    resetWorldQuest();
    applyAbilities();
    enterAbilityPickup();
    credits={};credits.begin((save.flags&OpeningCredits::playedFlag)!=0);
    furyChest.restore(save.flags);
    resting.applyCharms(simulation.hero);
    charmInventory.apply(simulation.hero);
    if((save.flags&4)&&greatDoorConfig_)greatDoor.bind(*greatDoorConfig_,*terrain_,objects[crawlerCount+doorCount+buzzerCount+stalactiteCount],true);
    // Restart precedes restoration of the persistent ability pickup ledger.
    applySceneActivation();
    return sceneEnemies.updateActivation(activation_,terrain_->world());
}
bool TutorialSession::restoreSceneEntry(const TutorialSave& save,const SceneHeroState& entryState,const char* gate)
{
    if(!gate||!restore(save))return false;
    if(std::strcmp(gate,"bench"))entryState.apply(simulation.hero);
    // The save restore places the hero too (WaitForHeroInPosition, as enterScene).
    roomFsmBridge_.positioned=true;
    return true;
}
void TutorialSession::floorHit(void* context,const NailHit&,HitOutcome)
{
    auto& self=*static_cast<TutorialSession*>(context);
    if(self.floorBroken||self.floorWait_>0||!roomOverlap(bodyBounds(self.simulation.hero.position),self.floorRange_))return;
    ++self.floorHits;self.floorWait_=self.rules_->breakFloorWait;
    self.decorEffects.ownerBreak(self.floorHits==1?2422:self.floorHits==2?2423:2421,Strike::Down,self.terrain_->world());
    // level6 FSM12191 Hit 1/2: Self (Transform6289 through parent6422)
    // plus SpawnObjectFromGlobalPool position (0,-2,0).
    if(self.floorHits<3)self.decorEffects.nailHit({144.21f,59.01f},-.02f);
    if(self.floorHits>=3)
    {
        self.floorBroken=true;self.objects[self.floorIndex_].colliderEnabled=false;
        for(unsigned i=0;i<self.floorConfig_.count;++i)self.terrain_->setEnabled(self.floorConfig_.disabledShapes[i],false);
        self.decorEffects.floorBreak({144.21f,61.01f},self.terrain_->world());
    }
}
void TutorialSession::combatTrace(void* context,const CombatTrace& trace)
{
    if(trace.phase!=CombatPhase::HealthHit)return;
    auto& self=*static_cast<TutorialSession*>(context);
    if(trace.outcome==HitOutcome::Damaged||trace.outcome==HitOutcome::Killed){
        Vec2 origin{};float offset=0;bool sourceOwner=false;
        if(trace.target<self.crawlerCount){
            origin=self.crawlers[trace.target].position;offset=-.2f;sourceOwner=true;
        }else if(self.shadeConfig_&&self.shadePresent_&&trace.target==self.objectCount_-1){
            origin=self.shade.position;offset=-.5f;sourceOwner=true;
        }else{
            const unsigned first=self.crawlerCount+self.doorCount;
            if(trace.target>=first&&trace.target<first+self.buzzerCount){
                origin=self.buzzers[trace.target-first].position;sourceOwner=true;
            }
        }
        if(sourceOwner){
            // HealthManager.Hit: midpoint of nail collider Transform and Self,
            // then authored effectOrigin (crawler Y=-.2, Shade Y=-.5, buzzer zero).
            const auto& h=self.simulation.hero;
            const auto nail=nailPoint(h,self.nails_->shapes[nailVariant(h.nail)],{});
            origin={(origin.x+nail.x)*.5f,(origin.y+nail.y)*.5f+offset};
            self.decorEffects.enemyNailHit(origin,h.nail.direction);
        }
    }
    if(trace.outcome!=HitOutcome::Killed)return;
    JournalEnemy type;Vec2 position;float scale=1;unsigned count=0;
    if(trace.target<self.crawlerCount)
    {
        const unsigned i=trace.target;if(self.crawlerRecorded_[i])return;
        self.crawlerRecorded_[i]=true;++self.crawlerJournalKills;
        type=JournalEnemy::Crawler;position=self.crawlers[i].position;scale=self.crawlers[i].scaleX;count=self.crawlerConfig_.smallGeo;
    }
    else
    {
        const unsigned first=self.crawlerCount+self.doorCount;
        if(trace.target<first||trace.target>=first+self.buzzerCount)return;
        const unsigned i=trace.target-first;if(self.buzzerRecorded_[i])return;
        self.buzzerRecorded_[i]=true;++self.buzzerJournalKills;
        type=JournalEnemy::Buzzer;position=self.buzzers[i].position;count=self.entities_->buzzers[i].smallGeo;
    }
    if(self.geoConfig_)
    {
        recordJournalKill(type,*self.geoConfig_,self.journal[static_cast<unsigned>(type)],false);
        if(!self.coins.spawn(count,type,position,scale))++self.rejectedDrops;
    }
}
bool TutorialSession::visible(unsigned owner) const
{
    return visualAlpha(owner)>0;
}
void TutorialSession::cacheVisualAlphaInputs(const std::vector<unsigned>& owners) const
{
    if(visualAlphaCacheOrder_!=owners){
        visualAlphaCacheOrder_=owners;
        visualAlphaCache_.resize(owners.size());
        for(std::size_t i=0;i<owners.size();++i)visualAlphaCache_[i].owner=owners[i];
        std::sort(visualAlphaCache_.begin(),visualAlphaCache_.end(),[](const auto& a,const auto& b){return a.owner<b.owner;});
    }
    for(auto& entry:visualAlphaCache_){
        entry.monomon=monomon.visualAlpha(entry.owner);
        entry.sceneWalls=sceneWalls.alpha(entry.owner);
        entry.sceneEnemyHidden=sceneActive_&&!roomFsmGoverned(entry.owner)&&sceneEnemies.hides(entry.owner,crossroadsBoss);
        entry.activated=visualActivated(entry.owner);
    }
    visualAlphaCacheActive_=true;
}
const VisualAlphaCacheEntry* TutorialSession::cachedVisualAlpha(unsigned owner) const
{
    if(!visualAlphaCacheActive_)return nullptr;
    const auto it=std::lower_bound(visualAlphaCache_.begin(),visualAlphaCache_.end(),owner,
        [](const auto& entry,unsigned key){return entry.owner<key;});
    return it!=visualAlphaCache_.end()&&it->owner==owner?&*it:nullptr;
}
void TutorialSession::clearVisualAlphaCache() const
{
    visualAlphaCacheActive_=false;
}
void TutorialSession::captureVisualAlphaInputs(const std::vector<unsigned>& owners,std::vector<VisualAlphaInput>& output) const
{
    enum Source : unsigned {
        CityToll, ShamanPillar, MantisGates, RouteTolls, Activation, Monomon, SceneWalls, ArchiveShortcut, RoomMasks, TerrainLevers,
        AbilityPickup, Waterways, SceneEnemies, Collectibles, WorldQuests, Collapse, Floor, ContactEffects, Stalactites, Ambient,
        RoomBreakables, HealthCocoon, Plants, Decor, Secrets, Remasks, Reveals, Doors, DoorFade, DreamPlatforms, RoomFsmAlpha,
        RoomFsmTint, BasinGate, DungGate
    };
    output.clear();
    cacheVisualAlphaInputs(owners);
    // Capture controller outputs once per affected owner, rather than re-walking
    // every controller/rule for every room draw. Keep each input separate: a
    // hidden owner must still notice changes to its other dependencies.
    const auto add=[&](unsigned group,unsigned owner,float value,unsigned slot=0,bool terminal=false){
        if(terminal||value!=1.f)output.push_back({owner,(group<<16)|slot,value});
    };
    cityToll.visitAlphaOwners([&](unsigned owner){add(CityToll,owner,cityToll.hides(owner)?0.f:1.f);});
    shamanPillar.visitAlphaOwners([&](unsigned owner){add(ShamanPillar,owner,shamanPillar.hides(owner)?0.f:1.f);});
    mantisGates.visitAlphaOwners([&](unsigned owner){add(MantisGates,owner,mantisGates.hides(owner)?0.f:1.f);});
    for(const auto owner:routeTolls.opened?routeTolls.hidePaid:routeTolls.hideUnpaid)add(RouteTolls,owner,0);
    activation_.visitDisabledVisuals([&](unsigned owner){add(Activation,owner,0);});
    // These scene controllers contain authored special-case owners. Query the
    // room's dense owner set only while the corresponding encounter is active.
    if(monomon.active())for(const auto& entry:visualAlphaCache_)add(Monomon,entry.owner,entry.monomon);
    sceneWalls.visitAlphaOwners([&](unsigned owner){
        const auto* cached=cachedVisualAlpha(owner);
        add(SceneWalls,owner,cached?cached->sceneWalls:sceneWalls.alpha(owner));
    });
    archiveShortcut.visitHiddenOwners([&](unsigned owner){add(ArchiveShortcut,owner,0);});
    // Objects a room FSM turned off (Bone Gate after OPEN, a destroyed NPC).
    for(const auto owner:roomFsmHidden_)add(SceneEnemies,owner,0);
    if(sceneEnemies.brokenVessel.active())add(BasinGate,broken_vessel_data::gateVisual,sceneEnemies.brokenVessel.locked()?1.f:0.f,0,true);
    sceneEnemies.visitDungGateOwners([&](unsigned owner){add(DungGate,owner,dungGateAlpha(),0,true);});
    // Opacity room FSMs drive (WaveEffectControl live, fades cached): without these inputs the renderer kept the first
    // alpha it computed and a fading object stood still on screen.
    for(std::size_t owner=0;owner<roomFsmAlphaBits_.size();++owner)
        if(roomFsmAlphaBits_[owner])if(const auto* o=roomFsms.object(unsigned(owner)))add(RoomFsmAlpha,unsigned(owner),o->active?o->alpha:0.f);
    for(std::size_t i=0;i<roomFsmFaded_.size();++i)add(RoomFsmAlpha,roomFsmFaded_[i],roomFsmFadeValues_[i],1);
    // The tint is an input too (its bits as the value), so a colour change resets the owner's cached draw colour.
    for(const auto& t:roomFsmTinted_){float v;std::memcpy(&v,&t.second,4);add(RoomFsmTint,t.first,v,0,true);}
    roomMasks.visitAlphaOwners([&](unsigned owner){add(RoomMasks,owner,roomMasks.alpha(owner));});
    if(sceneActive_&&terrain_)for(const auto& lever:terrain_->levers)add(TerrainLevers,lever.gate,terrain_->leverAlpha(lever.gate));
    abilityPickup.visitHiddenOwners([&](unsigned owner){add(AbilityPickup,owner,0);});
    captureDreamPlatformAlpha(DreamPlatforms<<16,output);
    for(const unsigned owner:{222u,223u,220u,218u,219u,238u,152u})if(waterwaysHides(owner))add(Waterways,owner,0);
    if(sceneActive_)for(const auto& entry:visualAlphaCache_)if(entry.sceneEnemyHidden)add(SceneEnemies,entry.owner,0);
    for(unsigned i=0;i<collectibles.records().size();++i)if(collectibles.collected(i)){
        const auto& record=collectibles.records()[i];add(Collectibles,record.owner,0);
        for(const auto owner:record.visualOwners)add(Collectibles,owner,0);
    }
    const auto& quest=worldQuests.definition();
    if(worldQuests.hides(quest.owner))add(WorldQuests,quest.owner,0);
    for(unsigned i=0;i<quest.ownerCount;++i)if(worldQuests.hides(quest.owners[i]))add(WorldQuests,quest.owners[i],0);
    if(tiso.hides(tiso.definition().owner))add(WorldQuests,tiso.definition().owner,0);
    if(!sceneActive_){
        if(flow.progress.collapsed)roomDynamics.visitCollapseOwners([&](unsigned owner){add(Collapse,owner,0);});
        if(floorBroken&&rules_)for(const auto owner:rules_->breakFloorOwners)add(Floor,owner,0);
        if(contactEffects.ready())for(const auto& drip:contactEffects.bank().drips)add(ContactEffects,drip.owner,0);
        for(unsigned i=0;i<stalactiteVisuals.count();++i)add(Stalactites,stalactiteVisuals.record(i).owner,0);
        if(roomAmbient.ready())for(const auto& tablet:roomAmbient.tablets()){
            add(Ambient,tablet.config.lit,roomAmbient.alpha(tablet.config.lit));
            add(Ambient,tablet.config.light,roomAmbient.alpha(tablet.config.light));
        }
        if(healthCocoon.broken())add(HealthCocoon,971,0);
    }else roomBreakables.visitAlphaOwners([&](unsigned owner){add(RoomBreakables,owner,roomBreakables.alpha(owner)==0?0.f:1.f);});
    if(!rules_)return;
    // Rules below return even at alpha 1. Record their membership and slot as
    // well, so a rebind cannot silently change precedence for overlapping rules.
    if(!sceneActive_&&plantBank_)for(unsigned i=0;i<plantBank_->count;++i){
        const auto& plant=plantBank_->plants[i];
        add(Plants,plant.owner,plantBreaks[i].alpha(plant.owner),i,true);
        add(Plants,plant.collision.remnant,plantBreaks[i].alpha(plant.collision.remnant),i,true);
    }
    if(!sceneActive_&&decorBank_)for(unsigned i=0;i<decorBank_->count;++i){
        const auto& item=decorBank_->items[i];
        for(const auto owner:{item.whole,item.remnant})add(Decor,owner,decor[i].alpha(owner),i,true);
    }
    for(unsigned i=0;i<rules_->secrets.size();++i){
        const auto& secret=rules_->secrets[i];
        add(Secrets,secret.owner,secretActivate_[i]<0?1:std::max(0.f,1-secretActivate_[i]/
            (secretReload_[i]?secret.reloadSeconds:secret.discoverySeconds)),i,true);
    }
    for(unsigned i=0;i<rules_->remasks.size();++i)for(const auto owner:rules_->remasks[i].owners)
        add(Remasks,owner,remaskFade_[i].alpha,i,true);
    for(unsigned i=0;i<rules_->reveals.size();++i){
        const auto& reveal=rules_->reveals[i];
        for(const auto owner:reveal.owners)add(Reveals,owner,revealFade_[i]<0?1:std::max(0.f,1-revealFade_[i]/reveal.seconds),i,true);
    }
    for(unsigned i=0;i<doorCount;++i){
        const auto& door=rules_->doors[i];const bool broken=doors[i].broken();
        add(Doors,door.owner,broken?0.f:1.f,i,true);
        for(const auto owner:door.wholeOwners)add(Doors,owner,broken?0.f:1.f,i,true);
        for(const auto owner:door.fadeOwners)add(DoorFade,owner,broken?std::max(0.f,1-doorFade_[i]/door.fadeSeconds):1,i,true);
    }
}
// What the player sees: the port's hide filters times the opacity a room-FSM component sets on the object. The Shiny
// Item wave (Generate Wave pulses it every 2.2 s, WaveEffectControl fades it, a = 1 - timer) was drawn at full
// opacity, a steady glow over the temple (user 2026-12-02).
float TutorialSession::visualAlpha(unsigned owner) const
{
    if(owner==broken_vessel_data::gateVisual&&sceneEnemies.brokenVessel.active())
        return sceneEnemies.brokenVessel.locked()?1.f:0.f;
    bool dungGate=false;
    sceneEnemies.visitDungGateOwners([&](unsigned gateOwner){if(gateOwner==owner)dungGate=true;});
    if(dungGate)return dungGateAlpha();
    float a=1;
    if(owner<roomFsmAlphaBits_.size()&&roomFsmAlphaBits_[owner])if(const auto* o=roomFsms.object(owner))a=std::clamp(o->alpha,0.f,1.f);
    a*=roomFsmFade(owner);
    if(roomFsmGoverned(owner))a=roomMasks.alpha(owner,true,a);
    return a>0?a*visualAlphaFilters(owner):0.f;
}
std::uint32_t TutorialSession::visualTint(unsigned owner) const
{
    const auto it=std::lower_bound(roomFsmTinted_.begin(),roomFsmTinted_.end(),owner,[](const auto& t,unsigned key){return t.first<key;});
    return it!=roomFsmTinted_.end()&&it->first==owner?it->second:0xffffffu;
}
bool TutorialSession::visualActivated(unsigned owner) const
{
    if(owner<roomFsmTableBits_.size()&&roomFsmTableBits_[owner])
        return roomFsmStartActivation_.enabled(SceneActivationTarget::Visual,owner);
    return activation_.enabled(SceneActivationTarget::Visual,owner);
}
const char* TutorialSession::visualAlphaLayer(unsigned owner) const
{
    const auto* cached=cachedVisualAlpha(owner);
    const float monomonAlpha=cached?cached->monomon:monomon.visualAlpha(owner);
    const float sceneWallsAlpha=cached?cached->sceneWalls:sceneWalls.alpha(owner);
    const bool activated=cached?cached->activated:visualActivated(owner);
    if(owner<roomFsmHiddenBits_.size()&&roomFsmHiddenBits_[owner])return "roomFsmHidden";
    if(cityToll.hides(owner))return "cityToll";
    if(shamanPillar.hides(owner))return "shamanPillar";
    if(mantisGates.hides(owner))return "mantisGates";
    if(routeTolls.hides(owner))return "routeTolls";
    if(!activated&&!(owner<roomFsmOwnerBits_.size()&&roomFsmOwnerBits_[owner]))return "activation";
    if(monomonAlpha!=1)return "monomon";
    if(sceneWallsAlpha!=1)return "sceneWalls";
    if(archiveShortcut.alpha(owner)!=1)return "archiveShortcut";
    if(roomMasks.alpha(owner,roomFsmGoverned(owner))!=1)return "roomMasks";
    if(sceneActive_&&terrain_&&terrain_->leverAlpha(owner)!=1)return "terrainLevers";
    if(abilityPickup.hides(owner))return "abilityPickup";
    if(waterwaysHides(owner))return "waterways";
    if(dreamPlatformAlpha(owner)!=1)return "dreamPlatform";
    if(sceneActive_&&!roomFsmGoverned(owner)&&(cached?cached->sceneEnemyHidden:sceneEnemies.hides(owner,crossroadsBoss)))return "sceneEnemies";
    if(collectibles.hides(owner))return "collectibles";
    if(worldQuests.hides(owner)||tiso.hides(owner))return "worldQuests";
    if(sceneActive_&&roomBreakables.alpha(owner)==0)return "roomBreakables";
    return visualAlphaFilters(owner)<1?"rules":"";
}
float TutorialSession::visualAlphaFilters(unsigned owner) const
{
    const auto* cached=cachedVisualAlpha(owner);
    const float monomonAlpha=cached?cached->monomon:monomon.visualAlpha(owner);
    const float sceneWallsAlpha=cached?cached->sceneWalls:sceneWalls.alpha(owner);
    const bool activated=cached?cached->activated:visualActivated(owner);
    // Room FSM objects not shown in hierarchy (inactive at start until an FSM activates them, or hidden/destroyed
    // by one). One byte per owner: this runs for every room draw (~2800 in the temple) each frame, and a binary
    // search here cost 0.39 ms/frame in PPSSPP with the temple gate open.
    if(owner<roomFsmHiddenBits_.size()&&roomFsmHiddenBits_[owner])return 0;
    if(owner<roomFsmOwnerBits_.size()&&roomFsmOwnerBits_[owner]&&
       owner<roomFsmArtHiddenBits_.size()&&roomFsmArtHiddenBits_[owner])return 0;
    if(cityToll.hides(owner)||shamanPillar.hides(owner)||mantisGates.hides(owner))return 0;
    if(routeTolls.hides(owner))return 0;
    // Shaman Killed Blocker: Check Active (compiled as an activation predicate) runs only on Init / UPDATE SHAMAN in
    // the original, so after Open Gate Dial sets shaman = 6 he stays for the rest of the visit (user 2026-12-02: he
    // vanished when the gate opened while his dialogue went on).
    if(!activated&&!(owner<roomFsmOwnerBits_.size()&&roomFsmOwnerBits_[owner]))return 0;
    // Room masks (the port's remask table) give way to an FSM that governs the object (unmasker fades).
    const float encounterAlpha=monomonAlpha*sceneWallsAlpha*archiveShortcut.alpha(owner)*
                               (roomFsmGoverned(owner)?1.f:roomMasks.alpha(owner))*
                               (sceneActive_&&terrain_?terrain_->leverAlpha(owner):1.f);
    if(encounterAlpha!=1)return encounterAlpha;
    if(abilityPickup.hides(owner)||waterwaysHides(owner))return 0;
    const float dreamAlpha=dreamPlatformAlpha(owner);
    if(dreamAlpha!=1)return dreamAlpha;
    // A room FSM that governs the object (Fungus2_05 BG Control plays the gate clips) decides; the legacy battle
    // controller hid open gates because gate art had no clips.
    if(sceneActive_&&!roomFsmGoverned(owner)&&(cached?cached->sceneEnemyHidden:sceneEnemies.hides(owner,crossroadsBoss)))return 0;
    if(collectibles.hides(owner)||worldQuests.hides(owner)||tiso.hides(owner))return 0;
    // These banks stay resident from Tutorial; their owner IDs are scene local.
    if(!sceneActive_&&flow.progress.collapsed&&roomDynamics.collapseOwner(owner))return 0;
    if(!sceneActive_&&floorBroken&&rules_&&
       std::find(rules_->breakFloorOwners.begin(),rules_->breakFloorOwners.end(),owner)!=rules_->breakFloorOwners.end())return 0;
    if(!sceneActive_&&!tutorialOwnerActive(owner))return 0;
    if(!sceneActive_&&contactEffects.owns(owner))return 0;
    if(!sceneActive_&&stalactiteVisuals.hides(owner))return 0;
    const float ambientAlpha=sceneActive_?1:roomAmbient.alpha(owner);
    if(ambientAlpha!=1)return ambientAlpha;
    if(sceneActive_&&roomBreakables.alpha(owner)==0)return 0;
    // HealthCocoon.SetBroken disables this source haze child with the mesh.
    if(!sceneActive_&&owner==971&&healthCocoon.broken())return 0;
    if(!rules_)return 1;
    if(!sceneActive_&&plantBank_)for(unsigned i=0;i<plantBank_->count;++i)
    {
        const auto& plant=plantBank_->plants[i];
        if(owner==plant.owner||owner==plant.collision.remnant)return plantBreaks[i].alpha(owner);
    }
    if(!sceneActive_&&decorBank_)for(unsigned i=0;i<decorBank_->count;++i)
    {
        const auto& c=decorBank_->items[i];
        if(owner==c.whole || owner==c.remnant)return decor[i].alpha(owner);
    }
    // A room FSM governs this object: its fades and visibility are the FSM's, not the port's secret/remask/reveal rules.
    const bool fsmGoverned=roomFsmGoverned(owner);
    if(!fsmGoverned)for(unsigned i=0;i<rules_->secrets.size();++i)
        if(owner==rules_->secrets[i].owner)
            return secretActivate_[i]<0?1:std::max(0.f,1-secretActivate_[i]/
                (secretReload_[i]?rules_->secrets[i].reloadSeconds:rules_->secrets[i].discoverySeconds));
    if(!fsmGoverned)for(unsigned i=0;i<rules_->remasks.size();++i)
    {
        const auto& owners=rules_->remasks[i].owners;
        if(std::find(owners.begin(),owners.end(),owner)!=owners.end())return remaskFade_[i].alpha;
    }
    if(!fsmGoverned)for(unsigned i=0;i<rules_->reveals.size();++i)
    {
        const auto& reveal=rules_->reveals[i];
        if(std::find(reveal.owners.begin(),reveal.owners.end(),owner)!=reveal.owners.end())
            return revealFade_[i]<0?1:std::max(0.0f,1-revealFade_[i]/reveal.seconds);
    }
    for(unsigned i=0;i<doorCount;++i)
    {
        const auto& d=rules_->doors[i];
        if(d.owner==owner||std::find(d.wholeOwners.begin(),d.wholeOwners.end(),owner)!=d.wholeOwners.end())
            return doors[i].broken()?0:1;
        if(std::find(d.fadeOwners.begin(),d.fadeOwners.end(),owner)!=d.fadeOwners.end())
            return doors[i].broken()?std::max(0.0f,1-doorFade_[i]/d.fadeSeconds):1;
    }
    return 1;
}

bool TutorialSession::tutorialOwnerActive(unsigned owner) const
{
    if(owner&&owner==conditionalEvents.animatedFlameOwner)return false;
    for(unsigned depth=0;owner&&depth<64;++depth)
    {
        if(owner==conditionalEvents.spawnerOwner&&!conditionalEvents.saved().flamePresent())return false;
        const auto* object=roomFsms.object(owner);
        if(!object)return true;
        if(!object->active||object->destroyed)return false;
        owner=object->parent;
    }
    return !owner;
}
}

namespace hk3ds {
// Prompts for actions in the room are drawn on the top screen like the original Arrow Prompt;
// nothing is requested while a dialogue, shop, bench menu or pickup already owns the screen.
ArrowPromptRequest TutorialSession::gameplayPrompt() const
{
    const Vec2 at=simulation.hero.position;
    if(slyShop.open||routeTolls.menu.open||cityGate.menu.open||cartographer.locked()||conditionalEvents.dialogue!=EventDialogue::None||
       worldQuestDialogue.locked()||inspection.locked()||abilityPickup.locked()||resting.sitting||
       resting.travelMenu||resting.charmMenu)return {};
    if(slyShop.prompt||(worldQuestDialogue.prompt&&worldQuests.lemmShopNearby(bodyBounds(simulation.hero.position))))return {"SHOP",at};
    if(cityGate.menu.prompt)return {"INSPECT",at};
    if(routeTolls.menu.prompt)return {"INSPECT",at};
    if(resting.prompt){
        if(rules_&&resting.nearby>=0&&unsigned(resting.nearby)<rules_->restPoints.size()&&
           !std::strcmp(sceneName(),"Town")){
            const auto& point=rules_->restPoints[resting.nearby];
            if(!point.kind)
                return {"REST",{point.position.x,point.position.y+3.39f},true};
        }
        return {"REST",at};
    }
    // Stag toll and station prompts: the original Arrow Prompt replaces the port "UP: Inspect" / "UP: Listen" text.
    if(resting.tollPrompt)return {"INSPECT",at};
    if(resting.talkPrompt)return {"LISTEN",at};
    if(worldQuestDialogue.prompt)if(const char* label=roomFsms.promptLabel())return {label,at};
    if(cartographer.prompt)return {cartographer.promptLabel(),{36.31f,37.9078f},true};
    if(worldQuestDialogue.prompt&&worldQuestDialogue.promptLabel[0])return {worldQuestDialogue.promptLabel,at};
    if(conditionalEvents.listenPrompt||worldQuestDialogue.prompt)return {"LISTEN",at};
    if(abilityPickup.near)return {abilityPickup.kind==AbilityPickup::Kind::Spirit?"LISTEN":"INSPECT",at};
    return {};
}
}
