#pragma once
#include "build_config.hpp"
#include "uumuu_room.hpp"
#include "monomon_room.hpp"
#include "cartographer.hpp"
#include "route_tolls.hpp"
#include "city_gate.hpp"
#include "enemy_c.hpp"
#include "nail_interactions.hpp"
#include "world_switch_room.hpp"
#include "world_town_lift.hpp"
#include "world_city_lift.hpp"
#include "world_city_transport.hpp"
#include "world_city_crest_room.hpp"
#include "world_city_crest_effects.hpp"
#include "world_jiji_door.hpp"
#include "world_waterways_room.hpp"
#include "world_city_toll.hpp"
#include "world_stag_lever.hpp"
#include "world_shaman_pillar.hpp"
#include "world_mantis_runtime.hpp"
#include "world_switch_save.hpp"
#include "arrow_prompt.hpp"
#include "door_prompt_presentation.hpp"
#include "room.hpp"
#include "scene_lifecycle.hpp"
#include "hero_death.hpp"
#include "hero_effects.hpp"
#include "focus_effects.hpp"
#include "great_door.hpp"
#include "save.hpp"
#include "world_quests.hpp"
#include "room_fsms.hpp"
#include "room_fsm_animation.hpp"
#include "sly_shop.hpp"
#include "fury_chest.hpp"
#include "plant.hpp"
#include "room_dynamics.hpp"
#include "scene_walls.hpp"
#include "archive_shortcut.hpp"
#include "grass_scene.hpp"
#include "lighting_math.hpp"
#include "ambient_particles.hpp"
#include "geo_visual.hpp"
#include "health_cocoon.hpp"
#include "health_cocoon_fx.hpp"
#include "health_scuttler.hpp"
#include "tutorial_prompts.hpp"
#include "opening_credits.hpp"
#include "initial_fall.hpp"
#include "lore_tablets.hpp"
#include "contact_effects.hpp"
#include "stalactite_visual.hpp"
#include "shade.hpp"
#include "conditional_events.hpp"
#include "room_ambient.hpp"
#include "world_transport_save.hpp"
#include "area_title.hpp"
#include "crossroads_boss.hpp"
#include "scene_enemies.hpp"
#include "ability_pickup.hpp"
#include "greenpath_enemy.hpp"
#include "world_stag_toll.hpp"
#include <algorithm>
#include <array>
namespace hk3ds
{
// A semantic input to visualAlpha. Missing factors have value 1; terminal rules
// also retain identity inputs to preserve membership/precedence on a rebind.
// source identifies a controller/rule slot, preserving overlapping owner rules.
struct VisualAlphaInput {unsigned owner=0,source=0;float value=1;};
struct VisualAlphaCacheEntry {
    unsigned owner=0;
    float monomon=1,sceneWalls=1;
    bool sceneEnemyHidden=false,activated=true;
};
struct AnimationColliderClipData;
class TutorialSession
{
    friend struct SimulationStateHash;
public:
    TutorialPrompts prompts;
    WorldSwitchRuntime worldSwitch;
    WorldSwitchVisuals worldSwitchVisuals;
    TownMineLift townLift;
    JijiDoorRuntime jijiDoor;
    CityCrestGate cityCrest;
    CityCrestDust cityCrestDust;
    WaterwaysRoom waterways;
    CityLiftToll cityToll;
    StagStationToll stagToll;
    // The Crossroads_47 toll took hero control; it returns when the toll reaches Open (see updateWorldQuest).
    bool stagTollHoldsControl=false;
    StagStationLever stagLever;
    ShamanPillar shamanPillar;
    MantisGates mantisGates;
    bool bindSavedMantisGates(const char* directory);
    bool bindSavedShamanPillar(const char* directory);
    ShamanPillarHooks shamanPillarSaveHooks();
    CityLiftLowering cityLift;
    CityLiftTransport cityTransport;
    // presentation: art already bound by the caller (PSP PSA1 table); null loads the HK3DS sidecars.
    bool bindSavedCityToll(const char* directory,const CityLiftArtAssets* presentation=nullptr);
    bool bindSavedStagStation(const char* directory);
    bool bindSavedStagLever(const char* directory);
    StagBellHooks stagLeverSaveHooks();
    bool bindSavedWaterways(const char* directory);
    bool bindSavedWaterways(const WaterwaysRoomData& data);
    bool bindSavedCityCrest(const char* directory);
    bool bindSavedCityCrest(const CityCrestRoomData& data);
    bool bindSavedJijiDoor(const char* directory);
    bool bindSavedJijiDoor(const JijiDoorRoomData& data);
    const RoomVisualBank& worldActorBank()const{return cityCrestDust.ready()?cityCrestDust.visuals:shamanPillar.bound()?shamanPillar.bank():mantisGates.bound()?mantisGates.bank():stagLever.bound()?stagLever.bank():stagToll.hasArt()?stagToll.bank():townLift.bound()?townLift.bank():waterways.bound()?waterways.bank():cityLift.bound()?cityLift.bank():worldSwitchVisuals.bank();}
    bool bindSavedTownLift(const TownLiftRoomData&,const AnimationBank&);

    // Data/animation/identity storage must outlive this scene binding. The save
    // owner supplies callbacks; an absent schema cannot admit an unlocked gate.
    bool bindWorldSwitch(const WorldSwitchRoomData&,const AnimationBank&,SceneBoolHooks);
    bool bindSavedWorldSwitch(const WorldSwitchRoomData& data,const AnimationBank& art){
        return bindWorldSwitch(data,art,worldSceneBoolSaveHooks());
    }
    AbilityPickup abilityPickup;
    AreaTitle areaTitle;
    OpeningCredits credits;
    InitialFallPresentation initialFall;
    LoreTabletBank loreBank;
    LoreInspection inspection;
    bool bindLore(const char* path) {if(!loreBank.load(path))return false;inspection.bind(loreBank);return true;}
    bool bind(const RoomConfig& rules,TerrainBank& terrain,const AnimationBank& heroBank,
              const AnimationBank& crawlerBank,const CrawlerConfig& crawlerConfig,
              const NailBank& nails,const RoomEntityBank& entities,EnemyRandom random,const GreatDoorConfig* greatDoor=nullptr,const GeoConfig* geoConfig=nullptr,const AnimationBank* buzzerBank=nullptr,const DecorBank* decorBank=nullptr,float viewportAspect=400.0f/240.0f,bool visitedDirtmouth=false,const PlantBank* plantBank=nullptr,const ShadeConfig* shadeConfig=nullptr,const AnimationBank* shadeBank=nullptr);
    void setViewportAspect(float aspect);
    void bindLighting(const LightingConfig* config){lightingConfig_=config;darkness.reset(config,hasLantern());heroLight.reset(config);}
    DarknessState darkness;
    HeroLightState heroLight;
    bool restart(bool retry=false);
    void enterScene(const RoomConfig& rules,TerrainBank& terrain,const char* scene,const char* gate);
    bool sceneActive() const {return sceneActive_;}
    const char* sceneName() const {return sceneActive_?sceneSave_.scene:"Tutorial_01";}
    // Read-only view of the room terrain for run reports.
    const TerrainBank* terrainBank() const {return terrain_;}
    void rememberTutorialGate(const char* gate);
    // A fixed view override also moves the emitters, never existing world motes.
    void advance(double seconds,InputLatch& input,const Vec2* emitterCamera=nullptr,float coroutineDelta=-1);
    // Only the explicitly enabled test-command adapter writes these controls.
    // A frozen Rigidbody2D can still deliver trigger callbacks in source fixtures.
    bool testPinnedHeroTriggers=false;
    void setFrameCaptureActive(bool active,bool pinHero=false)
    {
        // The source fixture disables HeroController/Rigidbody2D, while scene
        // effects and FSM timers keep advancing at the requested fixed steps.
        // Canonicalize once per capture epoch; later fixed steps keep their phase.
        if(active&&!testFrameCaptureActive_){accumulator_=0;simulation.frameTime.remainder=0;}
        testFrameCaptureActive_=active;testHeroPinned_=active&&pinHero;
    }
    bool testFreezeEnemies=false,testInvulnerable=false;
    CrossroadsBoss crossroadsBoss;
    SceneEnemies sceneEnemies;
    SceneWalls sceneWalls;
    RoomMasks roomMasks;
    ArchiveShortcut archiveShortcut;
    WatcherProgress watcherProgress{}; // Typed save-owner hook; no private save-bit allocation.
    UumuuProgress uumuuProgress{};
    UumuuRoom uumuu;
    MonomonRoom monomon;
    EnemyLifeState enemyLife;
    char sceneAssetRoot_[256]{};
    bool bindSceneEnemies(const SceneBank& scene,const char* root,const SavedPlayerData* dreamArrival=nullptr,
                          bool loadLegacyCityGate=true){
        std::snprintf(sceneAssetRoot_,sizeof(sceneAssetRoot_),"%s",root);
        // Names the part that failed for the game's error message (PSP 2026-11-29 showed only "Scene enemies failed").
        const auto fail=[&](const char* part){sceneBindFailure=part;return false;};
        sceneBindFailure="";
        dualEnemyOwners=0;
        if(!std::strcmp(sceneName(),"Room_shop")&&!slyShop.loadRegion(root))return fail("shop");
        const bool tollPaid=!std::strcmp(sceneName(),"Crossroads_49b")?playerData_.get("cityLift1")!=0:
                            collectibles.saved().contains(!std::strcmp(sceneName(),"Fungus1_31")?158001811:272000380);
        if(!routeTolls.load(root,sceneName(),*terrain_,tollPaid,
                            !std::strcmp(sceneName(),"Crossroads_49b"),collectibles.saved().contains(158000686)))return fail("tolls");
        if(loadLegacyCityGate&&!cityGate.load(root,sceneName(),*terrain_,playerData_.get("openedCityGate")!=0,playerData_.get("cityGateClosed")!=0))return fail("city gate");
        greenpath.setLifecycle(&enemyLife,sceneName(),scene.enemies);
        if(!bindRoomFsms(scene)){
            std::snprintf(roomFsmFailure_,sizeof(roomFsmFailure_),"room fsms: %s",roomFsmLoadError_);return fail(roomFsmFailure_);}
        placeAuthoredRespawn();
        SceneBank enemyScene=scene;
        const auto fsmBodyVariantKind=[&](std::uint32_t owner,const char* prefab){
            const auto kind=sceneEnemyKind(prefab);
            // An enemy with its own native actor keeps it: the Heavy Sentry has the same FSM as the Colosseum's "Colosseum_Worm"
            // and took that kind's bank, which a player package does not hold (invisible in seven rooms).
            if(findGreenpathEnemy(prefab)||isFsmBodyKind(kind)||usesEncounterActor(kind))return kind;
            const auto* object=roomFsms.loadedObject(owner);
            if(!object||!object->hasHealth())return kind;
            const auto fsmSetMatches=[&](const FsmBodyKind& row){
                unsigned expected=0,actual=0;
                for(const char* name:row.fsms)if(name)++expected;
                for(std::size_t i=0;i<roomFsms.count();++i){
                    const auto& fsm=roomFsms.at(i);
                    if(fsm.owner()!=owner)continue;
                    ++actual;
                    bool listed=false;
                    for(const char* name:row.fsms)
                        if(name&&!std::strcmp(name,fsm.name())){listed=true;break;}
                    if(!listed)return false;
                }
                if(actual!=expected)return false;
                for(const char* name:row.fsms)
                    if(name&&!roomFsms.fsm(owner,name))return false;
                return true;
            };
            unsigned match=fsmBodyKindCount;
            for(unsigned index=0;index<fsmBodyKindCount;++index){
                if(!fsmSetMatches(fsmBodyKinds[index]))continue;
                if(match!=fsmBodyKindCount)return kind;
                match=index;
            }
            // An FSM name is not an identity: the Aspid ("Spitter") and the Super Spitter both run "spitter". A placement whose
            // name is a known enemy keeps its own body; the FSM names only tell what an unknown name is.
            if(match!=fsmBodyKindCount&&kind!=SceneEnemyKind::Unsupported)return kind;
            return match==fsmBodyKindCount?kind:fsmBodySceneKinds[match];
        };
        for(auto& spawn:enemyScene.enemies){
            const auto kind=fsmBodyVariantKind(spawn.owner,spawn.prefab);
            if(kind==sceneEnemyKind(spawn.prefab)||!isFsmBodyKind(kind))continue;
            const auto* prefab=fsmBodyKinds[fsmBodyIndex(kind)].prefabs[0];
            if(prefab)std::snprintf(spawn.prefab,sizeof(spawn.prefab),"%s",prefab);
        }
        const auto hasBodyFsm=[&](std::uint32_t owner,SceneEnemyKind kind){
            if(!isFsmBodyKind(kind))return false;
            const auto& row=fsmBodyKinds[fsmBodyIndex(kind)];
            for(const char* name:row.fsms)if(name&&roomFsms.fsm(owner,name))return true;
            return false;
        };
        const auto canInferPlacement=[&](const RoomFsms::Authored& object){
            if(!object.active&&!object.parent)return false;
            std::uint32_t parent=object.parent;
            for(unsigned depth=0;parent&&depth<64;++depth){
                const auto* ancestor=roomFsms.loadedObject(parent);
                if(!ancestor||!ancestor->active)return false;
                parent=ancestor->parent;
            }
            return !parent;
        };
        for(const auto& object:roomFsms.loadedObjects()){
            if(std::any_of(enemyScene.enemies.begin(),enemyScene.enemies.end(),[&](const auto& spawn){return spawn.owner==object.owner;}))continue;
            if(!object.additiveOverlay()&&!object.hasHealth())continue;  // most of a room's objects: no name lookup
            const auto namedKind=sceneEnemyKind(object.name);
            const auto kind=fsmBodyVariantKind(object.owner,object.name);
            const bool inferred=kind!=namedKind;
            if(inferred&&!canInferPlacement(object))continue;
            if(!object.additiveOverlay()&&(!object.hasHealth()||!hasBodyFsm(object.owner,kind)))continue;
            if(!isFsmBodyKind(kind))continue;
            SceneSpawn spawn{};spawn.owner=object.owner;
            const auto* prefab=inferred?fsmBodyKinds[fsmBodyIndex(kind)].prefabs[0]:object.name;
            std::snprintf(spawn.prefab,sizeof(spawn.prefab),"%s",prefab?prefab:object.name);
            spawn.position={object.x,object.y};spawn.scale={object.scaleX,object.scaleY};
            // A pooled copy (flag 128) is no enemy yet: it gets its body when an FSM creates one from it.
            spawn.active=spawn.saveActive=!(object.flags&128);
            enemyScene.enemies.push_back(spawn);
        }
        if(!sceneEnemies.bind(enemyScene,root,*nails_,*crawlerBank_,crawlerConfig_,random_,terrain_->world(),sceneSave_.flags,crossroadsBoss,
                                 watcherProgress,sceneSave_.conditional.nailSmithUpgrades,sceneName(),&enemyLife,&activation_,&sceneSave_.sceneBools,playerData_.get("defeatedMantisLords")!=0,BrokenVesselProgress::read(playerData_),playerData_.get("openedCityGate")!=0,!roomFsms.empty(),&roomFsms)){std::snprintf(enemyFailure_,sizeof(enemyFailure_),"enemies, scene_enemies.cpp:%d",sceneEnemies.failLine);return fail(enemyFailure_);}
        startRoomFsms();
        if(dualEnemyOwners)return fail("dual enemy ownership");
        if(!uumuu.enter(root,sceneName(),*nails_,random_,uumuuProgress))return fail("uumuu");
        if(!monomon.enter(root,sceneName(),*nails_,dreamArrival?*dreamArrival:playerData_))return fail("monomon");
        if(!bindSceneBreakables(root)){std::snprintf(enemyFailure_,sizeof(enemyFailure_),"breakables, breakable.cpp:%d id %u",breakableFailLine,breakableFailId);return fail(enemyFailure_);}
        return true;
    }
    bool bindGreenpathStalactites(const char* path);
    static constexpr std::array<unsigned,5> greenpathStalactiteOwners{591,749,1638,1672,2213};
    const char* sceneBindFailure="";
    unsigned dualEnemyOwners=0;
    bool checkGreenpathOwnership();
    const char* roomFsmLoadError_="";char roomFsmFailure_[64]={};
    char enemyFailure_[48]={};
    void bindBossArt(const AnimationBank* bank){bossBank_=bank;if(crossroadsBoss.active())crossroadsBoss.bindArt(bank);}
    bool startBossArena(unsigned kind);
    bool startGreenpathArena(unsigned kind);
    unsigned testDecorLayers=7;
    bool testIsolateDecor=false;
    bool testBreakDecor(unsigned owner,AttackType type=AttackType::Nail);
    unsigned testDecorBreaks() const;
    void presentPlants();
    // Scenes present no plants on the PSP; the room FSM clips still advance (presentPlants does both otherwise).
    void presentRoomFsmAnimation(){roomFsmAnimation.present(plantSeconds_,roomFsms);plantSeconds_=0;}
    bool ambientEnabled() const{return !sceneActive_||sceneAmbient_;}
    void presentAmbient(){if(ambientEnabled())ambientParticles.present(presentationTime());}
    void setSceneAmbient(bool enabled,unsigned zone=5,const char* config=nullptr){
        bool loaded=ambientParticles.ready();
        if(enabled){
            // A room-specific bank is loaded and bound by the scene loader before
            // this flag is published.  Keep that bank; only select a resident
            // zone when there is no already-loaded bank.  Explicit fixtures still
            // replace the bank so their source path remains authoritative.
            if(config)loaded=ambientParticles.load(config);
            else if(!loaded)loaded=ambientParticles.selectZone(zone);
        }else loaded=false;
        sceneAmbient_=enabled&&loaded;ambientParticles.reset();
        if(sceneAmbient_&&ambientParticles.ready())ambientParticles.prewarm({flow.camera.x,flow.camera.y});
    }
    // Captures compare the committed frame with Unity's non-interpolated bodies.
    // Normal rendering retains the shared delayed display clock.
    PresentationTime presentationTime() const {return testFrameCaptureActive_?PresentationTime{1}:simulation.presentationTime(accumulator_);}
    float levelSeconds() const {return float(levelSeconds_+accumulator_*simulation.clock.scale);}
    Vec2 heroRenderPosition() const {return simulation.heroRenderPosition(accumulator_);}
    Vec2 cameraRenderPosition() const {return testFrameCaptureActive_?flow.camera:flow.renderCamera(accumulator_);}
    bool visible(unsigned owner) const;
    float visualAlpha(unsigned owner) const;
    // Colour r, g, b a room FSM gave the object (Tk2dSpriteSetColor, SetMaterialColor), packed 0x00BBGGRR; white
    // (0xFFFFFF) for every other owner. The room draw multiplies it into the vertex colour.
    std::uint32_t visualTint(unsigned owner) const;
    float visualAlphaFilters(unsigned owner) const;
    // The port layer that hides or dims an owner (test dumps: which hand-made system disagrees with a room FSM).
    const char* visualAlphaLayer(unsigned owner) const;
    float fsmOpacity(unsigned owner) const { return roomFsmOpacity(owner); }
    // The hand-made Snail Shaman drawn beside the legacy spell pickup (psp/src/actors.cpp). In a room on its own FSMs the
    // Shaman Meeting object is the Shaman, so this copy stays off (user 2026-12-02: a second Shaman at the meeting spot).
    bool spellShamanActor() const {
        return abilityPickup.kind==AbilityPickup::Kind::Spirit&&abilityPickup.available&&!roomFsms.count();
    }
    const RoomFsmAnimation& fsmAnimation() const { return roomFsmAnimation; }
    void captureVisualAlphaInputs(const std::vector<unsigned>& owners,std::vector<VisualAlphaInput>& output) const;
    void clearVisualAlphaCache() const;
    // Exact original PlayerData names; progression adapters can grant flags here.
    bool setPlayerData(const char* field,std::int32_t value);
    bool setPlayerData(std::uint32_t field,std::int32_t value);
    const SavedPlayerData& playerData() const {return playerData_;}
    // Check runs only: the joined boss scene arrives whatever its loader decided.
    // The departing room's machines, freed before the next room loads: loading beside them took page slots for good.
    void releaseRoomFsms();
    void admitBossScene(){roomFsms.setAdditiveOverlayActive(true);bossLoadResult_=1;bossLoadForced_=sceneName();}
    // Transport controllers publish through session activation and revision.
    LiftPlayerBoolHooks worldLiftSaveHooks();
    SceneBoolHooks worldSceneBoolSaveHooks();
    JijiKeyDoorSaveHooks worldKeyDoorSaveHooks();
    TollSaveHooks worldTollSaveHooks();
    bool hasLantern() const {return playerData_.get("hasLantern")!=0;}
    TutorialSave saved() const;
    bool restore(const TutorialSave& save);
    bool restoreSceneEntry(const TutorialSave& save,const SceneHeroState& entryState,const char* gate);
    // Empty-slot placeholders must not turn New Game into a grounded Continue.
    bool restoreContinue(const char* path,bool newGame,TutorialSave& save)
    {return !newGame&&save.load(path)&&restore(save);}
    // Room scripts call this when an original ability reward is collected.
    bool collectAbility(AbilityReward reward);
    bool completeWorldQuest(WorldQuestEvent);
    bool canTalkWorldQuest() const;
    bool worldQuestInteraction(WorldQuestInteraction);
    // The shop actor uses the same source Idle as rescued Sly, with its shop transform.
    bool slyShopVisible() const {return !std::strcmp(sceneName(),"Room_shop")&&playerData_.get("slyRescued");}
    bool shopMenuOpen() const {return slyShop.open||routeTolls.menu.open||cityGate.menu.open||roomFsms.shopMenuOpen();}
    AnimationPlayer slyShopAnimation;
    WorldQuests worldQuests;
    WorldQuests tiso;
    bool talkingToTiso=false;
    bool lemmShopSelected=false;
    WorldQuests& dialogueQuest(){return talkingToTiso?tiso:worldQuests;}
    const WorldQuests& dialogueQuest() const{return talkingToTiso?tiso:worldQuests;}
    WorldQuestDialogue worldQuestDialogue;
    // The room's own PlayMaker FSMs (room-fsms.bin); they drive NPC conversations, gates and PlayerData in rooms
    // that have them, through the dialogue box above (general room approach, include/room_fsms.hpp).
    RoomFsms roomFsms;
    // HeroController.ForceFootstepSound a room FSM set (ForceHeroFootstepSound): 0 None, 1 Walk, 2 Run; the hero
    // audio plays it while the hero is outside its own running footsteps. None on every room start.
    std::uint8_t forcedFootstep=0;
    // The Knight's own FSMs (romfs knight-fsms.bin: Blocker Shield / Control, Charm Effects / Thorn Counter). Empty
    // when the table is not loaded; the hero then keeps its native charm rules.
    RoomFsms knightFsms;
    // The global FSMs the game runs (romfs global-fsms.bin + global-objects.bin, tools/psp/export_global_fsms_table.py):
    // GameCameras CameraParent / CameraShake, which takes the shake events room and Knight FSMs send.
    RoomFsms globalFsms;
    bool loadGlobalFsms(std::vector<std::uint8_t> bytes,std::vector<std::uint8_t> objects);
    // CameraParent's offset from its start while CameraShake shakes it (world units; the game adds it to the camera).
    Vec2 cameraShake() const;
    // Alpha of the global HUD Blanker (Blanker Control), 0 when it is hidden or not loaded.
    float hudBlanker() const;
    float hudBlankerWhite() const;  // GameCameras' white sheet (Blanker White), drawn over the black fades
    // Kind of HUD mask i from its original health_display FSM: -1 the snapshot decides (not loaded, or a load /
    // charm state), 0 hidden, 1 empty, 2 full.
    int hudMaskFromFsm(unsigned i) const;
    // Test counters: events sent to the Knight FSMs and frames the Thorn Hit was active from them.
    // Last hero clip a room FSM played that the hero bank lacks (the hero then kept his own animation); for checks.
    char missingHeroClip[48]{};
    unsigned knightThornCounters=0,knightBlockerHits=0,knightThornFrames=0,knightShellSpent=0,knightBlocksWhileShelled=0;
    bool loadKnightFsms(std::vector<std::uint8_t> bytes,std::vector<std::uint8_t> objects={});
    // map-zones.bin (tools/psp/export_map_zones.py): SceneManager.mapZone of every room.
    bool loadMapZones(std::vector<std::uint8_t> bytes);
    // GlobalEnums.MapZone name of a room's zone ("CROSSROADS"); nullptr when the room is not in the table.
    const char* mapZoneName(const char* scene) const;
    int mapZoneId(const char* scene,const char** canonical=nullptr) const;
    const char* lastRoomConversation() const {return roomFsmBridge_.last;}
    // Diagnostic fixture uses the ordinary transition loader, without grants.
    bool testWorldQuestRoom() {
        if(!worldQuests.definition().sourceId)return false;
        requestRestTransition(worldQuests.definition().scene,"left1");return true;
    }
    bool hasAbility(AbilityReward reward) const;
    bool testSceneLeverState(unsigned owner,bool activated,bool solid,bool visible)const {
        if(!sceneActive_||!terrain_)return false;
        bool found=false;
        for(const auto& lever:terrain_->levers)if(lever.owner==owner){
            found=true;
            if(lever.shape>=terrain_->shapes.size()||lever.state.activated!=activated||
               sceneSave_.sceneBools.get(lever.key)!=activated||
               lever.state.colliderEnabled()!=solid||terrain_->shapes[lever.shape].enabled!=solid||
               lever.state.visible()!=visible)return false;
        }
        return found;
    }
    unsigned saveRevision=0,crawlerJournalKills=0,buzzerJournalKills=0,geo=0;
    Resting resting;
    Collectibles collectibles;
    unsigned secretFlags=0;
    std::array<unsigned,2> secretCues{};
    // Audio adapters clear detached voices and serial snapshots on every room rebuild.
    unsigned audioEpoch=0;
    Simulation simulation;
    RoomFlow flow;
    DoorPromptPresentation doorPromptPresentation;
    ArrowPrompt arrowPrompt; // top-screen Listen/Rest/Shop/Inspect prompt, fed by gameplayPrompt()
    ArrowPromptRequest gameplayPrompt() const;
    HeroDeathPresentation death;
    HeroEffects heroEffects;
    FocusEffects focusEffects;
    CombatScene combat;
    EnemyCEncounter enemyC;
    GreenpathEncounter greenpath;
    GreatDoor greatDoor;
    RoomPlants plants;
    RoomDynamics roomDynamics;
    RoomBreakables roomBreakables;
    RoomGrass grass;
    DecorEffects decorEffects;
    RoomContactEffects contactEffects;
    NailInteractions nailInteractions;
    AmbientParticles ambientParticles;
    GeoBank coins;
    GeoVisuals geoVisuals;
    StalactiteVisuals stalactiteVisuals;
    FuryChest furyChest;
    CharmInventory charmInventory;
    Cartographer cartographer;
    SlyShop slyShop;
    CityGate cityGate;
    bool openCityGate();
    void updateCityGate(const Input&);
    RouteTolls routeTolls;
    bool buyRouteToll();
    void updateRouteToll(const Input& input);
    bool slyStockVisible(unsigned index) const;
    bool buySlyItem(unsigned index);
    void updateSlyShop(const Input& input);
    bool updateCartographer(float,const Input&);
    CharmsPage charmsPage;
    bool canEquipCharms() const { const auto& h=simulation.hero;return resting.sitting&&flow.phase==RoomPhase::Playing&&!inspection.locked()&&!worldQuestDialogue.locked()&&h.actor!=Actor::Dead&&h.actor!=Actor::Damage&&!furyChest.collecting(); }
    void syncRestCharms(bool fromRest=false);
    bool toggleCharm() { if(!canEquipCharms())return false;const bool changed=charmInventory.toggle(charmsPage.selected,charmsPage.overcharmAttempts);if(changed){syncRestCharms();charmInventory.apply(simulation.hero);++saveRevision;}return changed; }
    bool buyCharmNotch() {const bool changed=charmInventory.buyNotch(geo,sceneName());if(changed)++saveRevision;return changed;}
    bool charmStockAvailable() const {
        if(!std::strcmp(sceneName(),"Room_shop"))return playerData_.get("slyRescued")!=0;
        if(!std::strcmp(sceneName(),"Room_mapper"))return playerData_.get("openedMapperShop")!=0;
        return true;
    }
    bool buyCharm();
    HealthCocoon healthCocoon;
    HealthCocoonFx healthCocoonFx;
    HealthScuttlers healthScuttlers;
    HollowShade shade;
    ConditionalEvents conditionalEvents;
    RoomAmbient roomAmbient;
    HealthCocoon::BreakEffect healthCocoonBreakEffect=nullptr;
    void* healthCocoonEffectContext=nullptr;
    std::array<JournalProgress,2> journal{};
    unsigned rejectedDrops=0;
    unsigned floorHits=0;
    bool floorBroken=false;
    std::array<Crawler,pools::sessionCrawlers> crawlers;
    std::array<BreakableDoor,16> doors;
    std::array<BreakableDecor,DecorBank::capacity> decor;
    std::array<BreakablePlant,4> plantBreaks;
    std::array<Buzzer,RoomEntityBank::maxBuzzers> buzzers;
    double enemyAudioSeconds()const{return levelSeconds_;}
    float crawlerAudioDepth(unsigned i)const{return crawlers[i].active()?crawlerSourceDepth_[i].value(levelSeconds_):rules_->crawlers[i].audioInitialDepth;}
    const RoomConfig* roomRules()const{return rules_;}
    double crawlerAudioActivatedAt(unsigned i)const{return crawlerSourceDepth_[i].activatedAt();}
    float buzzerAudioDepth(unsigned i)const{return buzzerSourceDepth_[i].value(levelSeconds_);}
    std::array<Stalactite,RoomEntityBank::maxStalactites> stalactites;
    std::array<CombatObject,CombatScene::capacity> objects;
    unsigned crawlerCount=0,doorCount=0,buzzerCount=0,stalactiteCount=0;
private:
    std::array<EnemySourceDepth,16> crawlerSourceDepth_{};
    std::array<EnemySourceDepth,RoomEntityBank::maxBuzzers> buzzerSourceDepth_{};
    bool bindSceneBreakables(const char* root);
    static void roomBreakableHit(void*,const RoomBreakableConfig&,unsigned,const NailHit&);
    static void roomBreakableLanding(void*,unsigned,Vec2);
    bool reloadWorldTransport();
    bool worldQuestCallbackAllowed() const;
    bool commitWorldQuest(WorldQuestEvent,bool beginTalk);
    void updateWorldQuest(float seconds);
    // RoomFsmGame over this session: hero, input, PlayerData, scene bools and the dialogue box.
    struct RoomFsmBridge final : RoomFsmGame {
        TutorialSession* s=nullptr;
        float vx=0;
        bool control=true,held=false,upHeld=false,leftHeld=false,rightHeld=false,battleDone=false,item=false;
        bool yn=false;int ynDirection=0;float ynRepeat=0;  // room FSM yes/no box open (DialogueTextYN)
        // Native Mawlek -> Crossroads_09 Battle Control: START sent, BATTLE END sent.
        bool mawlekStart=false,mawlekEnd=false;
        const char* clip=nullptr;
        char pending[96]{};
        char last[96]{};  // last conversation a room FSM started ("@sheet/key"), for automatic checks
        bool heroState(const char* name) override;
        Box heroBox() override;
        Box heroTriggerBox() override;
        void stepTouchShakes(float seconds) override;
        void setHeroWalkZone(bool inside) override;
        void setHeroConveyorZone(bool inside, float speed) override;
        void setHeroConveyorBelt(bool onBelt) override;
        void setHeroVerticalConveyor(float speed) override;
        bool heroTouchesTerrain(std::uint32_t collider) override;
        bool heroOnTerrain(std::uint32_t collider) override;
        bool heroHitsLift(std::uint32_t collider) override;
        std::uint32_t nailOverlapSerial(const Box& box) override;
        std::uint32_t downwardNailOverlapSerial(const Box& box) override;
        void highNailBounce() override;
        int bindSlopeCollider(std::uint32_t collider) override;
        void moveSlopeCollider(unsigned fixture,float delta) override;
        bool cameraCenter(float& x,float& y) override;
        void ignoreOwnColliders(std::uint32_t owner,bool on) override;
        bool freezeMoment(int type) override;
        bool loadLevel(const char* scene,bool additive) override;
        int bossLoadResult() const override;
        bool bossScene() const override;
        bool bossFirstScene() const override;
        bool bossTransitionIn() const override;
        void bossTransitionInComplete() override;
        void endBossScene() override;
        float clipSeconds(std::uint32_t object,const char* clip) override;
        float clipCompletionSeconds(std::uint32_t object,const char* clip,std::uint32_t frame) override;
        float clipTriggerSeconds(std::uint32_t object,const char* clip,float after) override;
        float clipFrameSeconds(std::uint32_t object,const char* clip,std::uint32_t frame) override;
        // Walker on an enemy run on its FSM (Zombie Swipe: StopWalker / StartWalker / SetWalkerFacing).
        void walkerStart(std::uint32_t owner,int facing) override;
        void walkerStop(std::uint32_t owner) override;
        void walkerFacing(std::uint32_t owner,int facing) override;
        void walkerGo(std::uint32_t owner,int facing) override;
        void forceFootstepSound(int sound) override;
        bool heroFacingRight() override;
        bool terrainRay(float x,float y,float dx,float dy,float length,float& distance) override;
        float nativePositionOffsetY(std::uint32_t owner) override;
        bool positioned=true;  // the hero stands at this room's entry (cleared while a room loads)
        bool heroInPosition() override {return positioned;}
        void setHeroFacing(bool right) override;
        void setHeroPosition(float x,float y) override;
        void setHeroVelocityX(float x) override {vx=x;}
        void heroControl(bool enabled) override {control=enabled;if(enabled)vx=0;}
        void heroAnimation(const char* name) override {clip=name;}
        unsigned pressed() override;bool gathered=false;unsigned presses=0;  // presses kept over the ticks between two FSM steps
        bool heldButtons(unsigned& buttons) override;
        float axis(const char* name) override;
        int playerInt(const char* name) override;
         void setPlayerBool(const char* name,bool value) override;
        int sceneDarkness() const override { return s->lightingConfig_ ? s->lightingConfig_->sceneDarkness : 0; }
        const char* playerString(const char* name) override;
        void setPlayerInt(const char* name,int value) override;
        void setPlayerString(const char* name,const char* value) override;
        void conversation(const char* sheet,const char* key) override;
        void conversationYN(const char* sheet,const char* key) override;
        void dialogueCentred(bool centred) override {s->dialogueCentred=centred;}
        void dialogueBox(bool up) override;
        bool call(const char* behaviour,const char* method,FsmInstance& fsm,FsmTable::Value params) override;
        bool sceneBool(const char* object) override;
        void setSceneBool(const char* object,bool value) override;
        bool sceneBoolIn(const char* scene,const char* object) override;
        void setSceneBoolIn(const char* scene,const char* object) override;
        bool enteredBy(const char* gate) override;
        void itemMessage(std::uint32_t owner) override;
        // PlayerData floats the room FSMs write (Door Control map marker gMap_doorX/Y); not saved yet.
        struct Float { char name[32]{}; float value=0; };
        std::array<Float,8> floats{};
        struct String { char name[32]{}; char value[64]{}; };
        std::array<String,8> strings{};
        bool wroteDreamReturn=false;
        float playerFloat(const char* name) override;
        void setPlayerFloat(const char* name,float value) override;
        void cameraFade(std::uint32_t owner,bool out) override;
        void cameraParentEvent(const char* event) override;
        void bridgeRumble(bool enabled) override;
        void componentNailStrike(float x, float y, float z) override;
        void enemyDeathFreeze() override;
        void cameraToHero() override;
        void hudBlankerEvent(const char* event) override;
        void hudBlankerFloat(const char* variable,float value) override;
        void hudBlankerWhiteEvent(const char* event) override;
        void hudBlankerWhiteFloat(const char* variable,float value) override;
        void sceneTransition(std::uint32_t owner,const char* scene,const char* gate,float entryDelay) override;
        void eventRegister(const char* event) override;
        int sceneInt(const char* object,int fallback) override;
        void setSceneInt(const char* object,int value) override;
        void fling(const char* asset,int prefab,float x,float y,int count,float speedMin,float speedMax,
                   float angleMin,float angleMax,float variationX,float variationY) override;
        // Native enemies a room FSM creates (arena summons): hidden until activated, then a Greenpath actor.
        struct Summoned { std::uint32_t handle=0; unsigned kind=0; float x=0,y=0; bool spawned=false; };
        std::vector<Summoned> summoned;
        std::uint32_t createEnemy(const char* asset,std::uint32_t path,float x,float y) override;
        bool enemyActive(std::uint32_t handle,bool on) override;
        bool enemyDead(std::uint32_t handle) override;
        bool enemyPrefab(const char* name) override;
        bool placeEnemy(std::uint32_t handle,float x,float y) override;
        unsigned enemyBodies(EnemyBody* out,unsigned max) override;
        bool hitObject(std::uint32_t target,const Hit& hit) override;
        int* sharedEnemyHp(std::uint32_t owner) override;
        bool sharedEnemyPosition(std::uint32_t owner,Vec2& position) override;
        void nailImpact(Vec2 target,Vec2 offset,Strike direction) override;
        bool heroMessage(const char* function,float value) override;
        void contactDamage(int damage,unsigned hazard,float originX,bool shadow) override;
        void managerMessage(ManagerMessage message) override;
        void preventInvincibleEffect(std::uint32_t owner,bool set) override;
        void healthManagerDeathEvent(std::uint32_t owner) override;
    };
    // GeoRock hitsLeft per scene object for this session (SceneData); a broken rock is also a saved scene bool.
    struct RoomInt { std::uint32_t scene=0,object=0; int value=0; };
    std::vector<RoomInt> roomInts_;
    // Objects a nail slash is tested against (Geo Rock FSMs) and the slash serial that last hit each.
    struct RoomFsmTarget {
        std::uint32_t owner=0,serial=0;
        std::array<std::uint32_t,SpiritProjectiles::capacity> spellSerials{};
    };
    std::vector<RoomFsmTarget> roomFsmTargets_;
    std::uint32_t roomFsmTargetSerial_=0; // the slash the late targets were last looked up for
    float roomFsmSeconds_=0;unsigned roomFsmPresses_=0,roomFsmTick_=0;  // time and presses waiting for the next room FSM step
    // Gate index -> owner of its running Door Control FSM (0: the native door handles it).
    std::vector<std::uint32_t> fsmDoorOwners_;
    int fsmDoorGate(std::uint32_t owner) const;
    RoomFsmBridge roomFsmBridge_;
    int bossLoadResult_=-1;
    std::string bossLoadForced_;  // admitBossScene's room: the check run did not walk in through the loader's gate
    struct KnightFsmBridge final : RoomFsmGame {
        TutorialSession* s=nullptr;
        int playerInt(const char* name) override;
        void setPlayerInt(const char* name,int value) override;
        void cameraParentEvent(const char* event) override;
        void cameraToHero() override;
        unsigned pressed() override;
        bool heldButtons(unsigned& buttons) override;
        bool call(const char* behaviour,const char* method,FsmInstance& fsm,FsmTable::Value params) override;
        bool spawnPrefab(int prefab,std::uint32_t spawnPoint) override;
        int tagCount(const char* tag) override;
        bool heroMessage(const char* function,float value) override;
        float clipSeconds(std::uint32_t object,const char* clip) override;
    };
    KnightFsmBridge knightFsmBridge_;
    struct GlobalFsmBridge final : RoomFsmGame {
        TutorialSession* s=nullptr;
        int playerInt(const char* name) override;
        bool playerBool(const char* name) override;
        bool heroRespawning() override;
    };
    GlobalFsmBridge globalFsmBridge_;
    std::array<std::uint32_t,11> healthMasks_{};
    std::vector<std::uint8_t> globalFsmBytes_,globalObjectBytes_;
    std::uint32_t cameraParent_=0,hudBlanker_=0,hudBlankerWhite_=0;
    void sendCameraParent(const char* event);
    std::vector<std::uint8_t> knightFsmBytes_,knightObjectBytes_;
    std::vector<std::uint8_t> mapZones_;
    // PlayerData.dreamReturnScene: the room the hero left for the current dream (Dream_* rooms read it to go back).
    char dreamReturnScene_[32]{};
    int knightHealth_=-1,knightBlue_=-1;  // HERO DAMAGED / HEALED / ADD BLUE HEALTH edges for Charm Effects / Fury
    bool knightFocus_=false,knightThorns_=false,knightCharm5_=false,knightCharm12_=false,knightCharm10_=false,knightCharm19_=false,knightStarted_=false;
    unsigned knightBlockSerial_=0,knightFocusSerial_=0;
    void updateKnightFsms(float seconds);
    void knightSpellDamage();
    void knightSpellPhase();
    // HeroController MP drain for Knight / Spell Control (StartMPDrain / StopMPDrain, decompiled): dormant until
    // Spell Control is in the Knight run list (docs/tasks/spell-control-fsm.md).
    bool knightDrain_=false,knightSpellFsm_=false;char knightSpellState_[40]{};unsigned knightFocusSeen_=0,knightThornSeen_=0;float knightDrainTime_=0,knightDrainTimer_=0;int knightDrained_=0;std::uint32_t knightOwner_=0;
    std::vector<unsigned> roomFsmHidden_;
    // One bit per scene object id. A byte per id took up to 64 KiB a table, and one growing table asked for twice that
    // in one block: a PSP-1000 ran out of memory in Deepnest_East_04.
    struct OwnerBits{
        std::vector<std::uint32_t> words;
        std::size_t size()const{return words.size()*32;}
        void clear(){words.clear();}
        void zero(){std::fill(words.begin(),words.end(),0u);}
        bool operator[](std::size_t id)const{return id/32<words.size()&&(words[id/32]>>(id%32)&1u);}
        void set(std::size_t id){if(id/32>=words.size())words.resize(id/32+1,0u);words[id/32]|=1u<<(id%32);}
        void reset(std::size_t id){if(id/32<words.size())words[id/32]&=~(1u<<(id%32));}
    };
    OwnerBits roomFsmHiddenBits_;
    mutable std::vector<VisualAlphaCacheEntry> visualAlphaCache_;
    mutable std::vector<unsigned> visualAlphaCacheOrder_;
    mutable bool visualAlphaCacheActive_=false;
    void cacheVisualAlphaInputs(const std::vector<unsigned>& owners) const;
    const VisualAlphaCacheEntry* cachedVisualAlpha(unsigned owner) const;
    // Owners with a room FSM: their own FSM decides visibility, so the compiled scene activation (initial-state
    // predicates, tools/scene_activation.py) must not re-hide them when PlayerData changes mid-visit.
    OwnerBits roomFsmOwnerBits_;
    OwnerBits roomFsmArtHiddenBits_;  // by owner: it or its children have renderers and none is shown
    std::vector<std::uint8_t> roomFsmArtScratch_;     // by object index: 1 renderer below, 2 one of them shown
    // Objects in the room FSM table and the scene activation as it was when the table started. The original evaluates
    // these predicates once (an FSM's Check state or a C# Awake); a later PlayerData write must not hide a table object
    // (Abyss_17: Cloth's Emerge sets savedCloth, and the port's re-evaluation hid her Club).
    OwnerBits roomFsmTableBits_;
    SceneActivationState roomFsmStartActivation_;
    bool visualActivated(unsigned owner) const;
    // Objects whose opacity a room-FSM component drives (RoomFsms::Object::alpha, e.g. WaveEffectControl).
    OwnerBits roomFsmAlphaBits_;
    // Opacity room FSMs set by fading (iTweenFadeTo, includeChildren): the product over the object and its ancestors,
    // refreshed when an FSM changes an object. Owners below 1 are listed so they reset and feed the alpha cache.
    // roomFsmFaded_ is sorted by owner, roomFsmFadeValues_ goes with it; the bits answer the usual "not faded" at once.
    OwnerBits roomFsmFadeBits_;std::vector<float> roomFsmFadeValues_;
    float roomFsmFade(unsigned owner)const{
        if(!roomFsmFadeBits_[owner])return 1;
        const auto it=std::lower_bound(roomFsmFaded_.begin(),roomFsmFaded_.end(),owner);
        return it!=roomFsmFaded_.end()&&*it==owner?roomFsmFadeValues_[std::size_t(it-roomFsmFaded_.begin())]:1.f;
    }
    std::vector<unsigned> roomFsmFaded_;
    // Room-FSM objects with a renderer whose colour is not white, sorted by owner, with the packed tint.
    std::vector<std::pair<unsigned,std::uint32_t>> roomFsmTinted_;
    // Terrain shapes of solid room-FSM objects, moved with their object (Unity moves a collider with its transform):
    // object index, shape index, its rest vertices in movingBase_, the object's loaded pose and the pose last applied.
    struct MovingShape{std::size_t object=0,shape=0,first=0;float x0=0,y0=0,a0=0,x=0,y=0,a=0;};
    std::vector<MovingShape> movingShapes_;std::vector<Vec2> movingBase_;
    const void* movingKey_=nullptr;const void* movingTerrain_=nullptr;std::size_t movingCount_=0;
    std::vector<std::size_t> ownIgnored_;  // shapes switched off for a body's own rays
    std::vector<std::pair<std::uint32_t,std::size_t>> ownerShapes_;  // (owner, shape index) of movingShapes_, sorted
    void moveRoomFsmShapes();
    // Objects a room FSM governs (an FSM on the object or an ancestor): the port's own secret, remask and reveal fades
    // give way to the FSM (Crossroads_ShamanTemple Secret Mask: its unmasker FSM showed it, a remask rule hid it).
    OwnerBits roomFsmGovernedBits_;
    // Opacity the room FSMs give an object: WaveEffectControl (live) times fades on it and its ancestors.
    float roomFsmOpacity(unsigned owner) const {
        float a=1;
        if(owner<roomFsmAlphaBits_.size()&&roomFsmAlphaBits_[owner])if(const auto* o=roomFsms.object(owner))a=o->active?o->alpha:0.f;
        a*=roomFsmFade(owner);
        return a<0?0.f:a>1?1.f:a;
    }
    bool roomFsmGoverned(unsigned owner) const { return owner<roomFsmGovernedBits_.size()&&roomFsmGovernedBits_[owner]; }
    RoomFsmOwnerQuery roomFsmOwnerQuery() const {
        return {this, [](const void* context, std::uint32_t owner) {
            return static_cast<const TutorialSession*>(context)->roomFsmGoverned(owner);
        }};
    }
    float dungGateAlpha() const { return crossroadsBoss.locked()&&crossroadsBoss.phase!=BossPhase::Dormant?1.f:0.f; }
    std::uint32_t roomFsmRevision_=0;  // RoomFsms::revision() applyRoomFsmObjects last saw  // indexed by owner: 1 when in roomFsmHidden_
public:
    // Conversation lines centred (room FSM SetTextMeshProAlignment on DialogueText: lore tablets).
    bool dialogueCentred=false;
    RoomFsmAnimation roomFsmAnimation;  // FSM tk2d clips swapped into baked draws (room-fsm-anims.bin)
private:  // room FSM objects with a renderer not shown in hierarchy, sorted
    bool bindRoomFsms(const SceneBank& scene);
    void unbindRoomFsms();
    void addRoomFsmShapes();
    bool tutorialOwnerActive(unsigned owner) const;
    bool checkNativeRoomOwners(const unsigned* first,const unsigned* end);
    bool checkNativeRoomOwner(unsigned owner){return checkNativeRoomOwners(&owner,&owner+1);}
    void startRoomFsms();
    void syncPoolEffects();
public:
    struct PoolRow{std::size_t at=~std::size_t(0);bool live=true;};
    std::vector<PoolRow> poolRows_;  // per pooled visual: its object row, and whether it was live at the last sync
    unsigned poolEffectMisses=0;  // pooled visuals whose bank or clip did not load (room-spawns.bin HRPV)
private:
    // Scene enemies the exported room table gives their original FSM (tools/psp/fsm_enemies.py): the FSM runs, the
    // native actor keeps the body. bindFsmEnemies runs after the scene enemies bind; the sync wraps roomFsms.update.
public:
    // kind 0: a scene enemy (SceneEnemies, by owner); 1: King's Pass crawlers[index]; 2: King's Pass buzzers[index].
    struct FsmEnemy {std::uint32_t owner=0,roomOwner=0,clipPlays=0,turns=0,injury=0;int hpSeen=-1,blocksSeen=0;float startX=0;unsigned kind=0,index=0;bool boxless=false,colliderAuthored=false,spitter=false,flyer=false,fungoon=false,jelly=false,awake=false,attackR=false,attackL=false,gp=false,sentry=false,body=false,elder=false;std::uint32_t rollerPlays=0;std::uint32_t slash1=0,slash2=0;float inX=0,inY=0;char state[24]{};std::uint32_t physicsAtOut=0;float vyIn=0;
        // Entries of the FSM states that fire native shots, as last read (RoomFsms::entries): a zero-time state counts.
        unsigned fireSeen=0,dribbleSeen=0,spitSeen=0;
        int walkerIndex=-1;
        unsigned childBegin=0,childEnd=0;
        std::uint32_t wakeRegion=0;
        int contact=1;};  // DamageHero on the enemy itself in the original (contact_damage.hpp)
    const std::vector<FsmEnemy>& fsmEnemies()const{return fsmEnemies_;}
    const Crawler* fsmCrawler(const FsmEnemy& e)const{return const_cast<TutorialSession*>(this)->fsmCrawler(e);}
    const Buzzer* fsmBuzzer(const FsmEnemy& e)const{return const_cast<TutorialSession*>(this)->fsmBuzzer(e);}
    const EnemyB* fsmHusk(const FsmEnemy& e)const{return e.kind==0?const_cast<TutorialSession*>(this)->sceneEnemies.husk(e.owner):nullptr;}
    const CrossroadsEnemy* fsmGruzzer(const FsmEnemy& e)const{return e.kind==0?const_cast<TutorialSession*>(this)->sceneEnemies.gruzzer(e.owner):nullptr;}
    // King's Pass: only its enemies run their original FSMs (user 2026-12-06 option 1; tools/psp/
    // export_kings_pass_enemy_fsms.py). Called after every bind of Tutorial_01; the rest of the room stays native, so
    // the room-FSM dialogue path stays off (roomFsmsDriveDialogue).
    bool bindEnemyOnlyFsms(const std::vector<std::uint8_t>& fsms,const std::vector<std::uint8_t>& objects);
    bool roomFsmsDriveDialogue()const{return !roomFsms.empty()&&!enemyOnlyFsms_;}
    bool roomFsmsDriveStag()const{return roomFsmsDriveDialogue()&&roomFsms.hasFsmNamed("Stag Control");}
private:
    // Children of an FSM-run enemy (Attack Range, Alert Range, TileDetector): their table boxes follow the body, as
    // Unity children follow their parent's transform. Initial positions and boxes from the loaded table.
    // x / box: offsets from the root at its serialized position and mirror (scaleX0); they mirror with the root.
    struct FsmEnemyChild {std::uint32_t enemy=0,owner=0;float x=0,y=0;RoomFsmGame::Box box{};float scaleX0=1;
        float setX=0,setY=0;bool placed=false;int damage=0;
        float ownX=1,ownY=1;  // the child's own scale when its table box was measured
        // The collider the current animation frame sets (animation_colliders_data.hpp): frameType 0 = the clip has none
        // of its own and the exported collider counts, 1 = off, 2 = box, 3 = polygon in outline.
        const AnimationColliderClipData* shapes=nullptr;std::string shapeClip;bool shapeOn=false;unsigned shapePlays=0;unsigned frameType=0;std::vector<Vec2> outline;};  // where the last follow put it (an FSM move since then re-bases x, y)
    std::vector<FsmEnemyChild> fsmEnemyChildren_;
    void bindFsmEnemyChildren();void bindObjectDamage();
    bool enemyOnlyFsms_=false;
    std::array<std::uint16_t,2> shadeGates_{};unsigned shadeGateCount_=0; // terrain shapes of the room's shade gates
    CombatObject* fsmEnemyCombatObject(std::uint32_t owner);
    Crawler* fsmCrawler(const FsmEnemy& e);
    Buzzer* fsmBuzzer(const FsmEnemy& e);
    void stepEnemyOnlyFsms(float seconds);
    std::uint32_t fsmCrawlerOwner(unsigned index)const;
    std::vector<FsmEnemy> fsmEnemies_;
    std::vector<SceneEnemies::WalkerDrive> fsmWalkers_;
    SceneEnemies::WalkerDrive* enemyWalker(std::uint32_t owner);
    void syncWalkerClip(FsmEnemy& enemy);
    // Fixed physics steps run so far: an FSM frame with no step since the last one keeps the velocity the FSM set.
    std::uint32_t physicsSteps_=0;
    void bindSpawnedEnemy(std::uint32_t owner);
    void bindFsmEnemyBody(FsmEnemy& e);
    void bindFsmEnemyChildren(std::uint32_t enemy);
    void bindFsmEnemies();
    void syncFsmEnemiesIn(float seconds=0);
    void syncFsmEnemiesOut();
    void updateRoomFsms(float seconds,bool nativeInteraction=false);
    void applyRoomFsmObjects();
    bool roomBattleDone() const;
    void roomBattleWon();
    void resetWorldQuest();
    bool sceneActive_=false;
    bool sceneAmbient_=false;
    TutorialSave sceneSave_{};
    SavedPlayerData playerData_{};
    bool commitPlayerData(const SavedPlayerData& next);
    SceneActivationState activation_;
    void applySceneActivation();
    bool cloakPickupUnlocked() const;
    void enterAbilityPickup();
    RoomGate restTransition_{};
    void bindSceneShade();
    void placeBenchRespawn();
    void placeAuthoredRespawn();
    void updateResting(const Input&);
    void stepRespawnTriggers();
    std::uint32_t respawnTriggerInside_=0;
    void requestRestTransition(const char* scene,const char* entry);
    const LightingConfig* lightingConfig_=nullptr;
    std::uint32_t lightDamageSerial_=0;
    float bossSceneDeathWait_=-1.f;
    float bossSceneTransitionWait_=-1.f;
    bool bossSceneTransitionOut_=false;
    bool bossSceneFirst_=true;
    bool bossSequenceStarted_=false;
    void updateLighting();
    const RoomConfig* rules_=nullptr;
    TerrainBank* terrain_=nullptr;
    const AnimationBank* heroBank_=nullptr,*crawlerBank_=nullptr,*buzzerBank_=nullptr;
    const NailBank* nails_=nullptr;
    const RoomEntityBank* entities_=nullptr;
    CrawlerConfig crawlerConfig_;
    EnemyRandom random_;
    float viewportAspect_=400.0f/240.0f;
    bool visitedDirtmouth_=false;
    WaterwaysArtAssets waterwaysArt_;
    CityLiftArtAssets cityLiftArt_;
    unsigned cityLeverAttack_=0;
    void cityLiftPhysics(float seconds);
    const AnimationBank* bossBank_=nullptr;
    std::uint32_t bossFlags_=0;
    bool activateCrawler(unsigned index,double audioSeconds);
    void activateContacts();
    static void activationPhysics(void* context);
    static void presentationPhysics(void* context);
    static void greenpathPhysics(void* context);
    static void decorHit(void*,unsigned,const NailHit&);
    static void plantHit(void*,unsigned,const NailHit&);
    float plantSeconds_=0;
    double levelSeconds_=0;
    const GreatDoorConfig* greatDoorConfig_=nullptr;
    const GeoConfig* geoConfig_=nullptr;
    EnemyRewardQueue<EnemyCEncounter::capacity> enemyCRewards_;
    std::uint32_t enemyLifeRevision_=0;
    void syncEnemyLifeSave();
    const DecorBank* decorBank_=nullptr;
    const PlantBank* plantBank_=nullptr;
    const ShadeConfig* shadeConfig_=nullptr;
    const AnimationBank* shadeBank_=nullptr;
    bool shadePresent_=false,deathRecorded_=false;
    unsigned shadeGeo_=0,shadeHealth_=0;
    Vec2 shadeSpawn_{};
    RoomGate greatDoorExit_;
    DoorConfig floorConfig_;
    unsigned floorIndex_=0;
    Rect floorRange_{};
    float floorWait_=0;
    std::array<float,16> doorFade_{};
    // Negative time means the player has not entered a reveal trigger yet.
    std::array<float,16> revealFade_{};
    enum class RemaskState { Pause, Idle, FadeOut, FadeIn };
    struct RemaskFade
    {
        float alpha=0,start=0,elapsed=0,duration=0,target=0;
        double pause=0;
        bool inside=false;
        bool enabled=true;
        RemaskState state=RemaskState::FadeIn;
    };
    std::array<RemaskFade,RoomConfig::maxRemasks> remaskFade_{};
    void resetRemasks();
    void updateRemasks();
    std::array<float,2> secretActivate_{};
    std::array<bool,2> secretReload_{};
    std::array<bool,16> crawlerRecorded_{};
    std::array<std::uint16_t,128> messageContacts_{};
    std::array<bool,RoomEntityBank::maxBuzzers> buzzerRecorded_{};
    static void floorHit(void*,const NailHit&,HitOutcome);
    void roomFsmSpellHit(Rect swept,const SpiritProjectile& spell);
public:
    template<class F> void eachRoomFsmTarget(F visit) const {
        for(const auto& target:roomFsmTargets_){
            const auto* object=roomFsms.object(target.owner);
            if(object&&object->hp>=0)visit(target.owner,*object);
        }
    }
private:
    static void combatTrace(void*,const CombatTrace&);
    double accumulator_=0;
    bool testFrameCaptureActive_=false,testHeroPinned_=false;
    unsigned objectCount_=0;
    unsigned abilityFlags_=0;
    void applyAbilities();
    void updateAbilityPickup(float dt,const Input& input);
    void enterDreamNail();
    void updateDreamNail(float dt,const Input& input);
    float dreamPlatformAlpha(unsigned owner) const;
    void captureDreamPlatformAlpha(unsigned source,std::vector<VisualAlphaInput>& output) const;
    float dreamPlatformAge_=-1;
    bool dreamPlatformsRepeat_=false;
    bool dreamPlatformsAuthored_=false;
    bool dreamWakeSent_=false;
    void updateWaterways(float dt,const Input& input);
    void updateAreaTitle(float seconds);
    bool waterwaysHides(unsigned owner) const;
    bool waterwaysUpHeld_=false;
    float waterwaysPumpDelay_=-1;
};
}
