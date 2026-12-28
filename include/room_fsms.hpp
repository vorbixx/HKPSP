#pragma once
// Room FSMs (general room approach, docs/psp/best-port-plan.md section 3): every PlayMaker FSM of a room runs on the
// shared HFT1 runtime (fsm_table.hpp) against the room object table. Files written by tools/convert_scenes.py:
//   room-fsms.bin    'HRF1', u32 n, u32 owner[n], then the HFT1 table (FSM i belongs to GameObject owner[i])
//   room-objects.bin 'HRO2'/'HRO3', u32 n, then n records (tools/psp/export_room_objects.py)
// Objects, triggers, prompts, FSM-to-FSM events and FSM variables are handled here for every room; the game supplies
// the hero, input, PlayerData, dialogue and the item message through RoomFsmGame. Action types this host does not
// know are listed by unsupported() at run time and by the build audit (tools/psp/export_room_fsms.py).
#include "chunked_array.hpp"
#include "split_bytes.hpp"
#include "enemy_particles.hpp"
#include "area_title_data.hpp"
#include "combat.hpp"
#include "unity_tags.hpp"
#include "fsm_audio.hpp"
#include "uumuu_zap_data.hpp"
#include "physics2d_layers.hpp"
#include "fsm_table.hpp"
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <array>
#include <cstdio>
#include <new>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <string>
#include <vector>
#include <utility>

namespace hk3ds {

struct RoomFsmOwnerQuery {
    const void* context = nullptr;
    bool (*contains)(const void*, std::uint32_t) = nullptr;
    bool operator()(std::uint32_t owner) const { return contains && contains(context, owner); }
};

struct RoomFsmGame {
    struct Box { float left = 0, bottom = 0, right = 0, top = 0; };
    enum Button : unsigned { Up = 1, Down = 2, Left = 4, Right = 8, Jump = 16, Attack = 32, Cast = 64, Inventory = 128 };
    virtual ~RoomFsmGame() = default;
    virtual Box heroBox() { return {}; }
    virtual void contactDamage(int, unsigned, float, bool) {}
    virtual Box heroTriggerBox() { return heroBox(); }
    virtual void stepTouchShakes(float) {}
    virtual void setHeroWalkZone(bool) {}
    virtual void setHeroConveyorZone(bool, float) {}
    virtual void setHeroConveyorBelt(bool) {}
    virtual void setHeroVerticalConveyor(float) {}
    virtual bool heroTouchesTerrain(std::uint32_t) { return false; }
    virtual bool heroOnTerrain(std::uint32_t) { return false; }
    virtual bool heroHitsLift(std::uint32_t) { return false; }
    virtual std::uint32_t nailOverlapSerial(const Box&) { return 0; }
    virtual std::uint32_t downwardNailOverlapSerial(const Box&) { return 0; }
    virtual void highNailBounce() {}
    virtual int bindSlopeCollider(std::uint32_t) { return -1; }
    virtual void moveSlopeCollider(unsigned, float) {}
    virtual float nativePositionOffsetY(std::uint32_t) { return 0; }
    // The main camera's position (Renderer.isVisible: FinishingRigidBody concludes rocks off screen); false: unknown.
    virtual bool cameraCenter(float& /*x*/, float& /*y*/) { return false; }
    // Walker component of a natively moved enemy (StartWalker / StopWalker / SetWalkerFacing, decompiled): facing 0 =
    // Walker.StartMoving, +1/-1 = Walker.Go(facing); both clear the turn cooldown. Stop is StopReasons.Controlled.
    virtual void walkerStart(std::uint32_t /*owner*/, int /*facing*/) {}
    virtual void walkerStop(std::uint32_t /*owner*/) {}
    virtual void walkerFacing(std::uint32_t /*owner*/, int /*facing*/) {}
    // Walker.RecieveGoMessage (SendEnemyMessage, SendEnemyMessageTrigger: GO LEFT -1 / GO RIGHT +1).
    virtual void walkerGo(std::uint32_t /*owner*/, int /*facing*/) {}
    // HeroController.ForceFootstepSound (ForceHeroFootstepSound): 0 None, 1 Walk, 2 Run.
    virtual void forceFootstepSound(int /*sound*/) {}
    virtual bool heroFacingRight() { return true; }
    // HeroController.isHeroInPosition: the hero stands at the room entry (WaitForHeroInPosition waits for it).
    virtual bool heroInPosition() { return true; }
    // Physics2D.Raycast against the room's terrain (layer 8): distance to the first hit along a unit direction.
    virtual bool terrainRay(float /*x*/, float /*y*/, float /*dx*/, float /*dy*/, float /*length*/, float& /*distance*/) { return false; }
    // A body's own colliders are not terrain to its own rays (Box2D never collides a body with itself): on while a
    // falling body sweeps, off after. Matters once its terrain shapes follow it.
    virtual void ignoreOwnColliders(std::uint32_t /*owner*/, bool /*on*/) {}
    // GameManager.FreezeMoment(int type) (decompiled): the time-scale ramp of that type. false: not available here.
    virtual bool freezeMoment(int /*type*/) { return false; }
    virtual void setHeroFacing(bool /*right*/) {}
    virtual void setHeroPosition(float /*x*/, float /*y*/) {}
    virtual void setHeroVelocityX(float /*x*/) {}
    // Rigidbody2D.isKinematic on the hero (SetIsKinematic2d: the bench holds the hero without gravity).
    virtual void setHeroKinematic(bool /*on*/) {}
    virtual void setPlayerString(const char* /*name*/, const char* /*value*/) {}
    virtual float playerFloat(const char* /*name*/) { return 0; }
    virtual void setPlayerFloat(const char* /*name*/, float /*value*/) {}
    // FADE OUT / FADE IN sent to the Main Camera (CameraFade): Door Control / Enter darkens the screen before it loads.
    virtual void cameraFade(std::uint32_t /*owner*/, bool /*out*/) {}
    // An event sent to the GameCameras CameraParent (tag CameraParent): the game hands it to the global CameraShake FSM.
    virtual void cameraParentEvent(const char* /*event*/) {}
    virtual void bridgeRumble(bool /*enabled*/) {}
    virtual void componentNailStrike(float, float, float) {}
    virtual void enemyDeathFreeze() {}
    // CameraController.PositionToHero: the camera jumps to its target on the hero (CameraRepositionToHero).
    virtual void cameraToHero() {}
    // An event or SetFsmFloat sent to the GameCameras HUD Blanker: the game hands it to the global Blanker Control.
    virtual void hudBlankerEvent(const char* /*event*/) {}
    virtual void hudBlankerFloat(const char* /*variable*/, float /*value*/) {}
    // GameCameras' white sheet (HUD Blanker White, Blanker Control): 128 rooms' FSMs fade it for white flashes.
    virtual void hudBlankerWhiteEvent(const char* /*event*/) {}
    virtual void hudBlankerWhiteFloat(const char* /*variable*/, float /*value*/) {}
    // BeginSceneTransition from an FSM on `owner` (Door Control / Change Scene): load `scene` at `gate`.
    virtual void sceneTransition(std::uint32_t /*owner*/, const char* /*scene*/, const char* /*gate*/, float /*entryDelay*/) {}
    virtual const char* sceneName() { return ""; }
    // LoadLevel: SceneManager.LoadScene(scene) after Application.CanStreamedLevelBeLoaded. false: the level cannot be
    // loaded (not in the data, or additive, which the port has no second scene for); the FSM then sends failedEvent.
    virtual bool loadLevel(const char* /*scene*/, bool /*additive*/) { return false; }
    // SceneAdditiveLoadConditional admission: -1 rejected, 0 waiting, 1 loaded.
    virtual int bossLoadResult() const { return -1; }
    virtual bool bossScene() const { return false; }
    virtual bool bossFirstScene() const { return false; }
    virtual bool bossTransitionIn() const { return false; }
    virtual void bossTransitionInComplete() {}
    // EventRegister events (SendEventToRegister), e.g. HIDE INTERACT REMINDER.
    virtual void eventRegister(const char* /*event*/) {}
    virtual void heroControl(bool /*enabled*/) {}
    // HeroController.GetState(name): onGround, attacking, dashing... (the bench sits the hero only on the ground and
    // not mid-attack or dash). Default: standing still on the ground.
    virtual bool heroState(const char* name) { return name && !std::strcmp(name, "onGround"); }
    virtual void heroAnimation(const char* /*clip*/) {}
    // Buttons pressed this frame (Button bits).
    virtual unsigned pressed() { return 0; }
    // Buttons held this frame; false when the game does not report them (ListenFor* then reacts to wasPressed only).
    virtual bool heldButtons(unsigned& /*buttons*/) { return false; }
    // Input.GetAxis of a Unity axis ("Horizontal", "Vertical"): -1..1, 0 for unknown axes.
    virtual float axis(const char* /*name*/) { return 0; }
    // GameObject.SendMessage(message) on every object with the tag (SendMessageByTag). The only use in shipped rooms is
    // WindyGrass SetWindy / SetNotWindy (Abyss_18, Abyss_21): grass wind is not modelled on the PSP yet.
    virtual void messageByTag(const char* /*tag*/, const char* /*message*/) {}
    virtual int playerInt(const char* /*name*/) { return 0; }
    // A PlayerData string (GetPlayerDataString); nullptr when the game keeps no such value.
    virtual const char* playerString(const char* /*name*/) { return nullptr; }
    // GeoControl.ActiveCount: geo pieces in the room (CheckGeoCap).
    virtual int activeGeo() { return 0; }
    // GameManager.RespawningHero: the hero is being respawned after a death or hazard (GetRespawningHero, HUD health).
    virtual bool heroRespawning() { return false; }
    virtual void setPlayerInt(const char* /*name*/, int /*value*/) {}
    virtual bool playerBool(const char* name) { return playerInt(name) != 0; }
    virtual int sceneDarkness() const { return 0; }
    virtual void setPlayerBool(const char* name, bool value) { setPlayerInt(name, value ? 1 : 0); }
    // DialogueBox.StartConversation(key, sheet); the game calls RoomFsms::conversationFinished when the player ends it.
    virtual void conversation(const char* /*sheet*/, const char* /*key*/) {}
    // The same on the yes/no box (DialogueTextYN): the game calls RoomFsms::conversationAnswer with the choice.
    virtual void conversationYN(const char* sheet, const char* key) { conversation(sheet, key); }
    virtual void dialogueBox(bool /*up*/) {}
    // TextMeshPro.alignment of the dialogue text (SetTextMeshProAlignment on DialogueText): centred or left lines.
    virtual void dialogueCentred(bool /*centred*/) {}
    // CreateUIMsgGetItem; the game calls RoomFsms::itemMessageFinished when the message closes.
    virtual void itemMessage(std::uint32_t /*owner*/) {}
    // Other component methods (CallMethodProper), e.g. HeroController.SetBenchRespawn. Unhandled calls return false.
    virtual bool call(const char* /*behaviour*/, const char* /*method*/, FsmInstance& /*fsm*/, FsmTable::Value /*params*/) { return false; }
    // A prefab with no room data (the Knight's pool prefabs: Knight Dung Trail 5568) spawned at spawnPoint; true when the
    // game spawned its native object for it.
    virtual bool spawnPrefab(int /*prefab*/, std::uint32_t /*spawnPoint*/) { return false; }
    // An enemy prefab the game runs natively, created by a room FSM (an arena's Mosquito Summon: CreateObject of the
    // Mosquito, then ActivateGameObject / SetPositionToObject / SetBattleScene on it). Returns the handle the FSM stores
    // (0: not a game enemy); it stays hidden until activated, and appears where it was last placed.
    virtual std::uint32_t createEnemy(const char* /*asset*/, std::uint32_t /*path*/, float /*x*/, float /*y*/) { return 0; }
    virtual bool enemyActive(std::uint32_t /*handle*/, bool /*on*/) { return false; }
    virtual bool enemyDead(std::uint32_t /*handle*/) { return false; }
    // The game has a body for this enemy prefab (a pooled copy of it is an enemy, not only an object with FSMs).
    virtual bool enemyPrefab(const char* /*name*/) { return false; }
    virtual bool placeEnemy(std::uint32_t /*handle*/, float /*x*/, float /*y*/) { return false; }
    // GameObject.FindGameObjectsWithTag(tag).Length for objects the game runs (Knight Hatchling); -1: not the game's tag.
    virtual int tagCount(const char* /*tag*/) { return -1; }
    // SendMessage to the hero: HeroController.<function>(value) (Hatchling Spawn: TakeMP 8).
    virtual bool heroMessage(const char* /*function*/, float /*value*/) { return false; }
    enum class ManagerMessage { Save, ResetSemiPersistent, SetRespawnZone, TimePasses, AddDreamPlant };
    virtual void managerMessage(ManagerMessage /*message*/) {}
    // PersistentBoolItem: an FSM's bool "Activated" is saved per scene under its GameObject name (Bone Gate stays open
    // after its OPEN). The game keeps these in its scene save.
    virtual bool sceneBool(const char* /*object*/) { return false; }
    virtual void setSceneBool(const char* /*object*/, bool /*value*/) {}
    // The same store for a named scene (SceneAdditiveLoadConditional names the room of its PersistentBoolData).
    virtual bool sceneBoolIn(const char* /*scene*/, const char* /*object*/) { return false; }
    virtual void setSceneBoolIn(const char* /*scene*/, const char* /*object*/) {}
    // SceneAdditiveLoadConditional.doorTrigger: the hero came through this gate of the last room, or by a dream gate.
    virtual bool enteredBy(const char* /*gate*/) { return true; }
    // tk2d clip length for *WithEvents and WatchAnimationEvents.
    virtual float clipSeconds(std::uint32_t /*object*/, const char* /*clip*/) { return .5f; }
    virtual float clipCompletionSeconds(std::uint32_t, const char*, std::uint32_t) { return -1.f; }
    // tk2d frame triggers for animationTriggerEvent: seconds from the clip start of its first trigger frame after
    // `after` seconds into the clip (after < 0: from frame 0); -1 when the game has no trigger data for the clip.
    virtual float clipTriggerSeconds(std::uint32_t /*object*/, const char* /*clip*/, float /*after*/) { return -1; }
    // Seconds into the clip at which frame starts (frame / fps; tk2d PlayFromFrame sets clipTime = frame).
    virtual float clipFrameSeconds(std::uint32_t /*object*/, const char* /*clip*/, std::uint32_t /*frame*/) { return 0; }
    // GeoRock.geoRockData.hitsLeft: the FSM's int "Hits" is restored on entry and saved back (GeoRock.cs).
    virtual int sceneInt(const char* /*object*/, int fallback) { return fallback; }
    virtual void setSceneInt(const char* /*object*/, int /*value*/) {}
    // FlingObjectsFromGlobalPool of a pooled prefab (its object id in `asset`: resources.assets 5736 Geo Small,
    // 4328 Particle Rock Small) at x,y, `count` objects.
    // GameObject.layer of a room object; -1 when the game's data does not carry it (GetLayer then stores nothing).
    virtual int objectLayer(std::uint32_t /*owner*/) { return -1; }
    // Live enemy bodies the game runs (scene enemies, Greenpath actors, FSM bodies) with their table owner and world
    // collider box, for trigger listeners that admit them (TakeDamage traps). Returns how many were written.
    struct EnemyBody { std::uint32_t owner = 0; Box box; };
    virtual unsigned enemyBodies(EnemyBody* /*out*/, unsigned /*max*/) { return 0; }
    // HitTaker / IHitResponder.Hit on one object (HealthManager.Hit for an enemy the game runs): the decompiled
    // HitInstance; cardinal is DirectionUtils.GetCardinalDirection(GetActualDirection). False when the game runs no
    // HealthManager for that object.
    struct Hit { std::uint32_t source = 0; int attackType = 0, damage = 0, cardinal = 0; float direction = 0, magnitude = 1,
                 multiplier = 1; bool ignoreInvulnerable = false; };
    virtual bool hitObject(std::uint32_t /*target*/, const Hit& /*hit*/) { return false; }
    virtual int* sharedEnemyHp(std::uint32_t /*owner*/) { return nullptr; }
    virtual bool sharedEnemyPosition(std::uint32_t, Vec2&) { return false; }
    virtual void nailImpact(Vec2, Vec2, Strike) {}
    // LimitSendEvents.Add on `owner` for `target`: 1 newly added, 0 already sent, -1 the owner has no LimitSendEvents.
    virtual int limitSendEvents(std::uint32_t /*owner*/, std::uint32_t /*target*/) { return -1; }
    virtual void fling(const char* /*asset*/, int /*prefab*/, float /*x*/, float /*y*/, int /*count*/, float /*speedMin*/, float /*speedMax*/,
                       float /*angleMin*/, float /*angleMax*/, float /*variationX*/, float /*variationY*/) {}
    // FlingObjectsFromGlobalPoolVel: one pooled prefab instance at (x, y) with velocity (vx, vy). Enemy projectiles
    // (Spitting Zombie / Lesser Mawlek / Mimic Spider spit, Lobster, Hollow Knight Boss); the game wires them when
    // those enemies run on their FSMs, until then nothing is spawned.
    virtual void flingVelocity(const char* /*asset*/, int /*prefab*/, float /*x*/, float /*y*/, float /*vx*/, float /*vy*/) {}
    // SetDreamNailConvo: EnemyDreamnailReaction.SetConvoTitle on the object (the line a dream nail hit shows).
    virtual void dreamNailConvo(std::uint32_t /*owner*/, const char* /*title*/) {}
    // HealthManager.SetPreventInvincibleEffect on an enemy the game runs.
    virtual void preventInvincibleEffect(std::uint32_t /*owner*/, bool /*set*/) {}
    // HealthManager.OnDeath on one object (SendHealthManagerDeathEvent). Its only subscriber in the game,
    // BossSceneController (Godhome), is not in the port: no listener, as in every room the port has.
    virtual void healthManagerDeathEvent(std::uint32_t /*owner*/) {}
    virtual void endBossScene() {}
};

class RoomFsms {
private:
    struct Slot;
public:
    // An object as the room's files describe it. Everything the loader sets lives here, so the table kept for
    // respawns stays small: Room_Colosseum_Gold has 5723 objects and a second full copy (1.5 MB) stopped a PSP-1000.
    struct Authored {
        std::uint32_t collider = 0;
        float scaleX = 1, angle = 0;  // angle: world eulerAngles.z, degrees
        float scaleY = 1;  // localScale.y an FSM set (SetScale); the room art is baked at the serialized scale
        float initialX = 0, initialY = 0;  // serialized position the room art was baked at
        float waveAccelStart = 0;  // WaveEffectControl (flag 64) accelStart
        // DamageHero.damageDealt an FSM set (SetDamageHeroAmount); -1: the serialized amount.
        int damageHero = -1;
        RoomFsmGame::Box box;
        char name[32] = {};
        // BoxCollider2D.isTrigger (export flag 32); SetBoxColliderTrigger switches it (Quake Floor Solid/Transient).
        bool trigger = false;
        // A C# DeactivateIfPlayerdataTrue/False component switches the object by a PlayerData bool at scene start
        // (export: name[31] bit 1); the game applies the scene's activation predicate to these objects only.
        // The export's mark byte (export_room_objects.py component_off): 1 a C# DeactivateIfPlayerdataTrue/False switches
        // the object by a PlayerData bool at scene start (the game applies the scene's activation predicate to these
        // objects only); 2 this renderer's scene activation stands in for its nearest componentOff ancestor, whose own
        // renderer is not a visual activation target (Deepnest_30 quirrel_death_nail under Quirrel Spa); 4 AlertRange
        // (hero inside this trigger); 8 LineOfSightDetector; 16 tagged Teleplane (GetRandomObject). One byte: Object keeps
        // its size (196 B on PSP).
        std::uint8_t mark = 0;
        bool componentOff() const { return mark & 1; }
        bool componentProbe() const { return mark & 2; }
        bool additiveOverlay() const { return mark & 128; }
        std::uint8_t components() const { return mark & 12; }
        bool teleplane() const { return mark & 16; }
        bool enemyMessageTrigger() const { return mark & 32; }  // SendEnemyMessageTrigger component
        // HealthManager (room-health.bin, tools/psp/export_room_health.py): hp, -1 without one; invincible; dead
        // once hp reached 0 (Fungus2_04 Shroom Turrets: 25 hp).
        int hp = -1;
        int hpScale1 = 0, hpScale2 = 0, hpScale3 = 0;
        bool invincible = false;
        bool specialDeath = false;  // HealthManager.hasSpecialDeath (HRH1 flags bit 0)
        bool ignoreAcid = false;
        bool hasHealth() const { return hp >= 0 || specialDeath; }
        void applyBodyHealth(EnemyHealth& health) const {
            if (!hasHealth()) return;
            health.hp = hp;
            health.specialDeath = specialDeath;
            health.ignoreAcid |= ignoreAcid;
        }
        std::uint8_t hitFlash = 0;  // the hit-effect receiver's SpriteFlash (HRH1 flags bits 1-2; SceneEnemies::FsmBody)
        // The fields every walk over the table reads stay together at the end of this part and the start of Object:
        // one cache line of the console instead of three or four per visited object.
        std::uint32_t owner = 0, parent = 0;
        // Index of the parent in the sorted object table (-1: root or not in the table), set at load.
        int parentIndex = -1;
        std::uint32_t renderer = 0;
        float x = 0, y = 0;
        std::uint8_t flags = 0;
        bool active = true, visible = false, colliderOn = false;
    };
    // The live object: the authored part and what the scripts and the game change on top of it.
    struct Object : Authored {
        Object() = default;
        explicit Object(const Authored& authored) : Authored(authored) {}
        bool destroyed = false, pendingDestroy = false, transformCollider = false, dead = false;
        // An FSM changed its activity, renderer or collider: the game applies this object's state over the scene's.
        bool changed = false;
        // A non-pooled Rigidbody2D an FSM drives by velocity (AccelerateVelocity: Ruins1_28 Rope Plat): moved like a pooled one.
        bool driven = false;
        // A body the game moves and collides itself (an enemy run on its FSM): CheckCollisionSide registers its events
        // but adds no gravity and casts no rays; the game reports the sides it touched (sideHit).
        bool external = false;
        bool clipPaused = false;  // tk2dSpriteAnimator.Pause (StopLiftChain): the drawn clip holds its frame
        // Rigidbody2D.linearVelocity of a pooled prefab instance (flag 128): integrated every fixed step (0.02 s).
        float vx = 0, vy = 0;
        std::uint32_t clipPlays = 0;  // Tk2dPlayAnimation count: a replayed clip restarts (RoomFsmAnimation)
        std::uint32_t clipSeen = 0;   // see clipStart
        // Material alpha an FSM faded (iTweenFadeTo: Secret Mask, Remasker); the game may draw the object with it.
        float alpha = 1;
        float waveTimer = -1, waveAccel = 0;  // WaveEffectControl: the running wave's timer (-1: not running) and accel
        float drawDepthOffset = 0.f;
        float spriteScaleX = 1, spriteScaleY = 1;  // tk2dBaseSprite.scale (Tk2dSpriteSetScale): the sprite only, not children
        // World eulerAngles.x / .y an FSM set (SetRotation: Zombie Shield turns its Dust emitter about y); 0 as exported.
        float angleX = 0, angleY = 0;
        // Rigidbody2D.gravityScale while a CheckCollisionSide(Enter) watches the body fall (Physics2D gravity -60).
        float gravity = 0;
        // Colour r, g, b a colour action set (Tk2dSpriteSetColor, SetMaterialColor); white as exported. Drawn as a tint.
        float red = 1, green = 1, blue = 1;
        bool canDieInstantly() const { return !dead && (hasHealth() || external); }
        // HealthManager.damageOverride (SetDamageOverride): SubtractHealth then takes 1 whatever the damage.
        bool damageOverride = false;
        // HealthManager geo drop an FSM set (SetGeoDrop; -1: the serialized amount) and SetSendKilledToObject's target.
        int geoSmall = -1, geoMedium = -1, geoLarge = -1;
        std::uint32_t sendKilledTo = 0;
        bool shown() const { return active && visible && !destroyed; }
        bool solid() const { return active && colliderOn && !destroyed; }
        std::string clip;
        // Frame the current play starts on: tk2dSpriteAnimator.PlayFromFrame (Tk2dPlayFrame); 0 for every other play.
        std::uint32_t clipFrame = 0;
        float clipOffset = 0;  // clipFrame in seconds (RoomFsmGame::clipFrameSeconds), counted by clipElapsed
        // When the current clip (re)started on the runtime clock, for frame triggers (clipElapsed).
        double clipStart = 0;
    };
    // Handles for objects outside the room table.
    static constexpr std::uint32_t hero = 0xfffffffeu, gameManager = 0xfffffff0u, dialogueManager = 0xfffffff1u,
                                   dialogueText = 0xfffffff2u, areaTitle = 0xfffffff3u, mainCamera = 0xfffffff4u,
                                   // The hero's nail slash (its damages_enemy FSM: attackType, direction).
                                   nailDamager = 0xfffffff5u,
                                   // GameCameras HUD Blanker: the full-screen sheet cutscenes black the screen with.
                                   hudBlanker = 0xffffffefu, hudBlankerWhite = 0xffffffedu,
                                   // GameCameras/CameraParent, found by tag (FindGameObject withTag "CameraParent").
                                   cameraParent = 0xffffffeeu;

    // Shown as Unity would draw it: renderer on, the object and every ancestor active, not destroyed.
    bool shownInHierarchy(const Object& o) const {
        if (!o.visible || o.destroyed) return false;
        int index = objects_.indexOf(o);
        for (int depth = 0; index >= 0 && depth < 64; ++depth) {
            const Object& p = objects_[std::size_t(index)];
            if (!p.active || p.destroyed) return false;
            index = p.parentIndex;
        }
        return true;
    }
    bool rendererShownInHierarchy(std::uint32_t owner) const {
        bool found = false;
        for (const auto& o : objects_) {
            if (!o.renderer || (o.owner != owner && !childOf(o.owner, owner))) continue;
            found = true;
            if (shownInHierarchy(o)) return true;
        }
        return !found;
    }
    bool load(const char* fsmsPath, const char* objectsPath) {
        std::vector<std::uint8_t> a, b;
        if (!read(fsmsPath, a)) { clear(); return true; }  // a room without the file has no room FSMs
        if (!read(objectsPath, b)) b.clear();
        return loadBytes(std::move(a), std::move(b));
    }
    // By reference: the scene keeps these bytes; only the FSM table body is copied (once) into the table.
    // Why the last load*() returned false ("" after success): the game names it in its error, so a PSP-1000 heap
    // shortage is told apart from bad data (Fungus1_32 "room fsms" on a console, 2026-12-07).
    const char* loadError() const { return loadError_; }
    // Takes the room-fsms.bin bytes over instead of copying them (the caller's vector is left empty).
    // sections: the rest of the objects file when the scene loader keeps it apart from the records (split_bytes.hpp).
    bool loadBytes(std::vector<std::uint8_t>&& fsms, const std::vector<std::uint8_t>& records, const std::vector<std::uint8_t>& sections = {}) {
        donor_ = &fsms;
        const bool ok = loadBytes(static_cast<const std::vector<std::uint8_t>&>(fsms), records, sections);
        donor_ = nullptr;
        return ok;
    }
    bool loadBytes(const std::vector<std::uint8_t>& fsms, const std::vector<std::uint8_t>& records, const std::vector<std::uint8_t>& sections = {}) {
        const SplitBytes objects{records, sections};
        loadError_ = "";
        clear();
        if (fsms.size() < 8 || (std::memcmp(fsms.data(), "HRF1", 4) && std::memcmp(fsms.data(), "HRF2", 4) &&
                                std::memcmp(fsms.data(), "HRF3", 4))) return fail("fsms header");
        const bool hasDisabledComponents = !std::memcmp(fsms.data(), "HRF2", 4) || !std::memcmp(fsms.data(), "HRF3", 4);
        const bool namedDisabledComponents = !std::memcmp(fsms.data(), "HRF3", 4);
        const unsigned n = u32(fsms, 4);
        if (n > 4096 || fsms.size() < 8 + 4 * std::size_t(n)) return fail("fsms owners");
        std::vector<std::uint32_t> owners(n);
        for (unsigned i = 0; i < n; ++i) owners[i] = u32(fsms, 8 + 4 * i);
        struct DisabledComponent { std::uint32_t owner = 0; std::string fsm; };
        std::vector<DisabledComponent> disabledComponents;
        std::size_t headerBytes = 8 + 4 * std::size_t(n);
        if (hasDisabledComponents) {
            if (fsms.size() < headerBytes + 4) return fail("fsms disabled components");
            const unsigned disabled = u32(fsms, headerBytes);
            headerBytes += 4;
            const std::size_t disabledBytes = namedDisabledComponents ? 36 : 4;
            if (disabled > n || fsms.size() < headerBytes + disabledBytes * std::size_t(disabled)) return fail("fsms disabled components");
            disabledComponents.reserve(disabled);
            for (unsigned i = 0; i < disabled; ++i) {
                const std::size_t at = headerBytes + disabledBytes * i;
                DisabledComponent entry; entry.owner = u32(fsms, at);
                if (namedDisabledComponents) {
                    char name[33] = {};
                    std::memcpy(name, fsms.data() + at + 4, 32);
                    entry.fsm = name;
                }
                disabledComponents.push_back(std::move(entry));
            }
            headerBytes += disabledBytes * std::size_t(disabled);
        }
        try {
            if (donor_ == &fsms) {
                // Owned load (bug 28): cut the header in place and move the body into the table, so a 255 KB table
                // needs one heap block, not a second contiguous copy beside the scene's bytes.
                donor_->erase(donor_->begin(), donor_->begin() + std::ptrdiff_t(headerBytes));
                table_ = std::make_unique<FsmTable>(std::move(*donor_));
            } else {
                table_ = std::make_unique<FsmTable>(std::vector<std::uint8_t>(fsms.begin() + std::ptrdiff_t(headerBytes), fsms.end()));
            }
        } catch (const std::bad_alloc&) { clear(); return fail("out of memory (fsm table)"); }
        catch (const std::exception&) { clear(); return fail("fsm table data"); }
        if (table_->fsmCount() != n) { clear(); return fail("fsm count"); }
        if (!objects.empty()) {
            if (objects.size() < 8 || (std::memcmp(objects.data(), "HRO2", 4) && std::memcmp(objects.data(), "HRO3", 4))) {
                clear(); return fail("objects header");
            }
            const bool withScale = !std::memcmp(objects.data(), "HRO3", 4);
            const std::size_t record = withScale ? 84 : 76;
            const unsigned m = u32(objects, 4);
            const std::size_t end = 8 + record * std::size_t(m);
            if (objects.size() < end) { clear(); return fail("objects size"); }
            // Optional tagged sections after the records, {4-char tag, u32 count, records}, each at most once, any order;
            // an unknown tag, a repeat or trailing bytes is a load error. 'HRB2' (tools/psp/export_room_objects.py
            // body_record): one Rigidbody2D per listed object, its mass and the rotation state AddTorque2d /
            // SetAngularVelocity2d act on; older tables carry 'HRB1' (no mass). Both are the one body section, so a table
            // with both, or either twice, is a repeat. 'HRL1': GameObject.m_Layer of every table object not on layer 0 (Default). 'HRP1': the world outline of a trigger
            // whose AABB is not exact (polygon, rotated box). 'HRE1' (tools/psp/export_enemy_particles.py): particle emitters the enemy FSMs toggle.
            bodiesInit_.clear(); particles_.clear(); layers_.clear(); outlines_.clear(); circlesInit_.clear(); outlinePoints_.clear(); comps_.clear(); falls_.clear(); recoilsInit_.clear(); animSegs_.clear(); animCurves_.clear(); animClips_.clear();
            bool haveBodies = false, haveEmitters = false, haveLayers = false, haveOutlines = false, haveCircles = false, haveComps = false, haveFalls = false, haveSources = false, haveRecoils = false, haveAnims = false, haveGameplay = false;
            tracksInit_.clear(); haveTracks_ = false; sources_.clear(); extraColliders_.clear();
            bool haveDreamDetectors = false, haveActivators = false;
            bool haveDreamPlatforms = false, haveMovingDamage = false;
            bool haveDreamAudio = false, haveFlipAudio = false;
            bool haveDropPlatforms = false;
            bool haveLiftPlatforms = false;
            bool haveFlipPlatforms = false;
            bool haveCentipedes = false;
            bool haveBridges = false;
            bool haveShopStock = false, haveComponentStrikes = false;
            bool haveDisabledColliders = false, haveDisabledRenderers = false;
            std::vector<std::uint32_t> disabledColliders;
            std::vector<std::uint32_t> disabledRenderers;
            for (std::size_t at = end; at < objects.size();) {
                if (objects.size() < at + 8) { clear(); return fail("section header"); }
                const std::uint8_t* tag = objects.data() + at;
                if ((!std::memcmp(tag, "HRB1", 4) || !std::memcmp(tag, "HRB2", 4)) && !haveBodies) {
                    // 'HRB2' adds Rigidbody2D.mass after angularDamping; 'HRB1' tables (before it) read as mass 1.
                    haveBodies = true;
                    const bool withMass = tag[3] == '2';
                    const std::size_t rec = withMass ? 20 : 16;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + rec * std::size_t(k)) { clear(); return fail("bodies size"); }
                    bodiesInit_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t o = at + 8 + rec * std::size_t(i);
                        auto& b = bodiesInit_[i];
                        b.owner = u32(objects, o); std::memcpy(&b.inertia, objects.data() + o + 4, 4);
                        std::memcpy(&b.damping, objects.data() + o + 8, 4);
                        if (withMass) std::memcpy(&b.mass, objects.data() + o + 12, 4);
                        b.flags = objects[o + (withMass ? 16 : 12)];
                    }
                    std::sort(bodiesInit_.begin(), bodiesInit_.end(), [](const Body& a, const Body& b) { return a.owner < b.owner; });
                    at += 8 + rec * std::size_t(k);
                } else if (!std::memcmp(tag, "HRT1", 4) && !haveTracks_) {
                    // 'HRT1' (tools/psp/export_room_sources.py): owner, TrackTriggerObjects.ignoreLayers.
                    haveTracks_ = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 8 * std::size_t(k)) { clear(); return fail("tracks size"); }
                    for (unsigned i = 0; i < k; ++i) tracksInit_.push_back({u32(objects, at + 8 + 8 * std::size_t(i)), u32(objects, at + 12 + 8 * std::size_t(i))});
                    at += 8 + 8 * std::size_t(k);
                } else if (!std::memcmp(tag, "HNS1", 4) && !haveComponentStrikes) {
                    haveComponentStrikes = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 16) { clear(); return fail("component strike size"); }
                    for (unsigned index = 0; index < count; ++index, at += 16) {
                        ComponentStrike strike{u32(objects, at), {}};
                        std::memcpy(strike.offset.data(), objects.data() + at + 4, 12);
                        if (!strike.owner || (!componentStrikes_.empty() && strike.owner <= componentStrikes_.back().owner) ||
                            !std::all_of(strike.offset.begin(), strike.offset.end(), [](float v) { return std::isfinite(v); })) {
                            clear(); return fail("component strike record");
                        }
                        componentStrikes_.push_back(strike);
                    }
                } else if (!std::memcmp(tag, "HSM2", 4) && !haveShopStock) {
                    haveShopStock = true;
                    const auto count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 8) { clear(); return fail("shop stock count"); }
                    for (unsigned index = 0; index < count; ++index) {
                        if (objects.size() - at < 8) { clear(); return fail("shop stock header"); }
                        const auto owner = u32(objects, at), items = u32(objects, at + 4);
                        at += 8;
                        if (!owner || (index && owner <= masterStock_.back().owner) || items > (objects.size() - at) / 12) {
                            clear(); return fail("shop stock data");
                        }
                        masterStock_.push_back({owner, {}});
                        auto& stock = masterStock_.back().items;
                        stock.reserve(items);
                        for (unsigned item = 0; item < items; ++item, at += 12)
                            stock.push_back({u32(objects, at), u32(objects, at + 4) | (std::uint64_t(u32(objects, at + 8)) << 32)});
                    }
                } else if (!std::memcmp(tag, "HRS1", 4) && !haveSources) {
                    // 'HRS1': owner, clip asset[32], clip path id, loop, playOnAwake, volume (48-byte records).
                    haveSources = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 48 * std::size_t(k)) { clear(); return fail("sources size"); }
                    sources_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t o = at + 8 + 48 * std::size_t(i);
                        auto& x = sources_[i];
                        x.owner = u32(objects, o); std::memcpy(x.asset, objects.data() + o + 4, 32); x.asset[32] = 0;
                        x.pathId = u32(objects, o + 36); x.loop = objects[o + 40] != 0; x.playOnAwake = objects[o + 41] != 0;
                        std::memcpy(&x.volume, objects.data() + o + 44, 4);
                    }
                    at += 8 + 48 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRL1", 4) && !haveLayers) {
                    haveLayers = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 8 * std::size_t(k)) { clear(); return fail("layers size"); }
                    layers_.resize(k);
                    for (unsigned i = 0; i < k; ++i)
                        layers_[i] = {u32(objects, at + 8 + 8 * std::size_t(i)), objects[at + 12 + 8 * std::size_t(i)]};
                    std::sort(layers_.begin(), layers_.end());
                    at += 8 + 8 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRP1", 4) && !haveOutlines) {
                    haveOutlines = true;
                    const unsigned k = u32(objects, at + 4); at += 8;
                    for (unsigned i = 0; i < k; ++i) {
                        if (objects.size() < at + 8) { clear(); return fail("outlines size"); }
                        const std::uint32_t owner = u32(objects, at);
                        const unsigned n = unsigned(objects[at + 4]) | unsigned(objects[at + 5]) << 8; at += 8;
                        if (n < 3 || objects.size() < at + 8 * std::size_t(n)) { clear(); return fail("outline points"); }
                        outlines_.push_back({owner, unsigned(outlinePoints_.size() / 2), n});
                        for (unsigned j = 0; j < 2 * n; ++j) { float v; std::memcpy(&v, objects.data() + at + 4 * std::size_t(j), 4); outlinePoints_.push_back(v); }
                        at += 8 * std::size_t(n);
                    }
                    std::sort(outlines_.begin(), outlines_.end(), [](const Outline& a, const Outline& b) { return a.owner < b.owner; });
                } else if (!std::memcmp(tag, "HFA1", 4) && !haveActivators) {
                    haveActivators = true;
                    const unsigned k = u32(objects, at + 4);
                    at += 8;
                    for (unsigned i = 0; i < k; ++i) {
                        if (objects.size() < at + 12) { clear(); return fail("activator header"); }
                        FsmActivator activator{};
                        activator.owner = u32(objects, at);
                        activator.staggered = objects[at + 4] != 0;
                        const unsigned nslots = u32(objects, at + 8);
                        at += 12;
                        if (!activator.owner || objects[at - 8] > 1 || !nslots || nslots > n || nslots > (objects.size() - at) / 4) {
                            clear(); return fail("activator record");
                        }
                        activator.slots.reserve(nslots);
                        for (unsigned j = 0; j < nslots; ++j, at += 4) {
                            const unsigned slot = u32(objects, at);
                            if (slot >= n || std::find(activator.slots.begin(), activator.slots.end(), slot) != activator.slots.end()) {
                                clear(); return fail("activator slot");
                            }
                            activator.slots.push_back(slot);
                        }
                        fsmActivators_.push_back(std::move(activator));
                    }
                } else if (!std::memcmp(tag, "HRX1", 4) && extraColliders_.empty()) {
                    // 'HRX1': owner, collider of each further solid collider on a table object; they follow the
                    // object's activity (an inactive GameObject has no live colliders), sorted by owner.
                    const unsigned k = u32(objects, at + 4);
                    if (!k || objects.size() < at + 8 + 8 * std::size_t(k)) { clear(); return fail("extra colliders size"); }
                    for (unsigned i = 0; i < k; ++i) extraColliders_.push_back({u32(objects, at + 8 + 8 * std::size_t(i)), u32(objects, at + 12 + 8 * std::size_t(i))});
                    std::sort(extraColliders_.begin(), extraColliders_.end());
                    at += 8 + 8 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRE1", 4) && !haveEmitters) {
                    haveEmitters = true;
                    const std::size_t used = particles_.load(objects.data() + at + 4, objects.size() - at - 4);
                    if (!used) { clear(); return fail("emitters"); }
                    at += 4 + used;
                } else if ((!std::memcmp(tag, "HGL1", 4) || (at == end && (!std::memcmp(tag, "HGL2", 4) ||
                           !std::memcmp(tag, "HGL3", 4) || !std::memcmp(tag, "HGL4", 4)))) && !haveGameplay) {
                    haveGameplay = true;
                    const auto count = u32(objects, at + 4);
                    const bool withKills = tag[3] == '4';
                    const bool withEvents = tag[3] == '3' || withKills;
                    const bool withGates = tag[3] != '1';
                    at += 8;
                    if (withGates) {
                        if (objects.size() - at < 4) { clear(); return fail("gameplay header"); }
                        const auto gateCount = u32(objects, at);
                        at += 4;
                        if ((!gateCount && !withEvents) || gateCount > (objects.size() - at) / 16) { clear(); return fail("gameplay gates"); }
                        at += 16 * std::size_t(gateCount);
                    }
                    if (withEvents) {
                        if (objects.size() - at < 4) { clear(); return fail("entry events header"); }
                        const auto eventCount = u32(objects, at);
                        at += 4;
                        if ((!eventCount && !withKills) || eventCount > (objects.size() - at) / 12) { clear(); return fail("entry events size"); }
                        for (unsigned index = 0; index < eventCount; ++index, at += 12) {
                            const auto owner = u32(objects, at), slot = u32(objects, at + 4), event = u32(objects, at + 8);
                            if (!owner || slot >= n || event >= table_->stringCount()) { clear(); return fail("entry event target"); }
                            if (entryTriggers_.empty() || entryTriggers_.back().contact.object != owner) {
                                if (!entryTriggers_.empty() && owner <= entryTriggers_.back().contact.object) {
                                    clear(); return fail("entry event owner order");
                                }
                                entryTriggers_.push_back({{owner, {}, {}}, unsigned(entryEvents_.size()), 0, false});
                            }
                            entryEvents_.push_back({slot, event});
                            ++entryTriggers_.back().count;
                        }
                    }
                    if (withKills) {
                        if (objects.size() - at < 4) { clear(); return fail("kill events header"); }
                        const auto killCount = u32(objects, at);
                        at += 4;
                        if (!killCount || killCount > (objects.size() - at) / 18) { clear(); return fail("kill events size"); }
                        for (unsigned index = 0; index < killCount; ++index) {
                            if (objects.size() - at < 16) { clear(); return fail("kill event record"); }
                            const auto owner = u32(objects, at), receiver = u32(objects, at + 4);
                            const auto slot = u32(objects, at + 8), length = u32(objects, at + 12);
                            at += 16;
                            if (!owner || !receiver || (slot >= n && slot < 0xfffffffeu) || length < 2 ||
                                length > objects.size() - at || std::memchr(objects.data() + at, 0, length) !=
                                objects.data() + at + length - 1) { clear(); return fail("kill event target"); }
                            KillEvent event{owner, receiver, slot,
                                std::string(reinterpret_cast<const char*>(objects.data() + at), length - 1), false};
                            if (!killEvents_.empty() && event.name < killEvents_.back().name) {
                                clear(); return fail("kill event order");
                            }
                            killEvents_.push_back(std::move(event));
                            at += length;
                        }
                    }
                    if ((!count && !withGates) || count > (objects.size() - at) / 12) { clear(); return fail("lifecycle size"); }
                    for (unsigned index = 0; index < count; ++index) {
                        if (objects.size() - at < 12) { clear(); return fail("lifecycle size"); }
                        const auto owner = u32(objects, at);
                        const auto animator = u32(objects, at + 4);
                        const auto flags = std::uint16_t(objects[at + 8] | unsigned(objects[at + 9]) << 8);
                        const unsigned targets = objects[at + 10] | unsigned(objects[at + 11]) << 8;
                        at += 12;
                        if (!owner || !flags || (animator && !(flags & 4)) ||
                            (targets && !(flags & 8)) || targets > (objects.size() - at) / 4 ||
                            (!lifecycle_.empty() && owner <= lifecycle_.back().owner)) {
                            clear(); return fail("lifecycle record");
                        }
                        lifecycle_.push_back({owner, animator, unsigned(awakenTargets_.size()), targets, flags});
                        for (unsigned target = 0; target < targets; ++target, at += 4)
                            awakenTargets_.push_back(u32(objects, at));
                        if (flags & 7168) {
                            if (objects.size() - at < 8) { clear(); return fail("conveyor size"); }
                            ConveyorZone zone{};
                            zone.owner = owner; zone.flags = flags;
                            std::memcpy(&zone.speed, objects.data() + at, 4);
                            std::memcpy(&zone.overrideSpeed, objects.data() + at + 4, 4);
                            if (!std::isfinite(zone.speed) || !std::isfinite(zone.overrideSpeed)) { clear(); return fail("conveyor speed"); }
                            conveyorZones_.push_back(zone);
                            at += 8;
                        }
                        if (flags & 32768) {
                            SlopePlatform slope{};
                            slope.owner = owner;
                            if (objects.size() - at < sizeof slope.profile) { clear(); return fail("slope platform size"); }
                            std::memcpy(slope.profile.data(), objects.data() + at, sizeof slope.profile);
                            if (!std::all_of(slope.profile.begin(), slope.profile.end(), [](float value) { return std::isfinite(value); }) ||
                                slope.profile[0] >= slope.profile[1]) { clear(); return fail("slope platform profile"); }
                            slopePlatforms_.push_back(slope);
                            at += sizeof slope.profile;
                        }
                    }
                } else if (!std::memcmp(tag, "HRI2", 4) && infectedHits_.empty()) {
                    const unsigned count = u32(objects, at + 4);
                    constexpr std::size_t recordSize = 292;
                    if (!count || count > (objects.size() - at - 8) / recordSize) { clear(); return fail("hit effects size"); }
                    for (unsigned index = 0; index < count; ++index) {
                        const std::size_t offset = at + 8 + recordSize * std::size_t(index);
                        InfectedHit hit{};
                        hit.room = this;
                        hit.owner = u32(objects, offset);
                        std::memcpy(&hit.x, objects.data() + offset + 4, 4);
                        std::memcpy(&hit.y, objects.data() + offset + 8, 4);
                        const auto flags = u32(objects, offset + 12);
                        hit.noBlood = (flags & 1) != 0;
                        hit.positional = (flags & 2) != 0;
                        hit.armoured = (flags & 4) != 0;
                        hit.blackKnight = (flags & 8) != 0;
                        hit.shade = (flags & 16) != 0;
                        hit.ghost = (flags & 32) != 0;
                        hit.uninfected = (flags & 64) != 0;
                        hit.noFlashEvent = (flags & 128) != 0;
                        std::memcpy(hit.audioAsset, objects.data() + offset + 16, 32);
                        hit.audioPath = u32(objects, offset + 48);
                        std::memcpy(&hit.pitchMin, objects.data() + offset + 52, 4);
                        std::memcpy(&hit.pitchMax, objects.data() + offset + 56, 4);
                        std::memcpy(&hit.volume, objects.data() + offset + 60, 4);
                        std::memcpy(hit.glow.asset, objects.data() + offset + 64, 32);
                        hit.glow.path = u32(objects, offset + 96);
                        std::memcpy(hit.puff.asset, objects.data() + offset + 100, 32);
                        hit.puff.path = u32(objects, offset + 132);
                        for (unsigned index = 0; index < 3; ++index) {
                            const auto start = offset + 136 + index * 36;
                            std::memcpy(hit.slashes[index].asset, objects.data() + start, 32);
                            hit.slashes[index].path = u32(objects, start + 32);
                        }
                        std::memcpy(hit.extraAsset, objects.data() + offset + 244, 32);
                        hit.extraPath = u32(objects, offset + 276);
                        std::memcpy(&hit.extraPitchMin, objects.data() + offset + 280, 4);
                        std::memcpy(&hit.extraPitchMax, objects.data() + offset + 284, 4);
                        std::memcpy(&hit.extraVolume, objects.data() + offset + 288, 4);
                        infectedHits_.push_back(hit);
                    }
                    at += 8 + recordSize * std::size_t(count);
                } else if (!std::memcmp(tag, "HRC1", 4) && !haveComps) {
                    // HRC1 (tools/psp/export_room_components.py): u32 owner, u16 tag, u8 flags, u8 pad, f32 box offset x, y.
                    haveComps = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 16 * std::size_t(k)) { clear(); return fail("components size"); }
                    comps_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t r = at + 8 + 16 * std::size_t(i); auto& c = comps_[i];
                        c.owner = u32(objects, r); c.tag = std::uint16_t(objects[r + 4] | objects[r + 5] << 8); c.flags = objects[r + 6];
                        std::memcpy(&c.ox, objects.data() + r + 8, 4); std::memcpy(&c.oy, objects.data() + r + 12, 4);
                    }
                    std::sort(comps_.begin(), comps_.end(), [](const Comp& a, const Comp& b) { return a.owner < b.owner; });
                    at += 8 + 16 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRG1", 4) && !haveFalls) {
                    // HRG1 (tools/psp/export_room_components.py): u32 owner, f32 gravityScale, u8 bodyType, u8 flags
                    // (1 ObjectBounce, 2 its sendFSMEvent), u16 pad, f32 bounceFactor, f32 speedThreshold.
                    haveFalls = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 20 * std::size_t(k)) { clear(); return fail("falls size"); }
                    falls_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t r = at + 8 + 20 * std::size_t(i); auto& b = falls_[i];
                        b.owner = u32(objects, r); std::memcpy(&b.gravity, objects.data() + r + 4, 4);
                        b.type = b.type0 = objects[r + 8]; b.flags = objects[r + 9];
                        std::memcpy(&b.bounce, objects.data() + r + 12, 4); std::memcpy(&b.threshold, objects.data() + r + 16, 4);
                    }
                    std::sort(falls_.begin(), falls_.end(), [](const Fall& a, const Fall& b) { return a.owner < b.owner; });
                    at += 8 + 20 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRR1", 4) && !haveRecoils) {
                    // HRR1 (tools/psp/export_room_components.py): u32 owner, f32 recoilSpeedBase, f32 recoilDuration,
                    // u8 flags (1 freezeInPlace, 2 preventRecoilUp), 3 pad.
                    haveRecoils = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 16 * std::size_t(k)) { clear(); return fail("recoils size"); }
                    recoilsInit_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t r = at + 8 + 16 * std::size_t(i); auto& c = recoilsInit_[i];
                        c.room = this; c.owner = u32(objects, r); std::memcpy(&c.speedBase, objects.data() + r + 4, 4);
                        std::memcpy(&c.duration, objects.data() + r + 8, 4); c.flags = objects[r + 12];
                    }
                    std::sort(recoilsInit_.begin(), recoilsInit_.end(), [](const auto& a, const auto& b) { return a.owner < b.owner; });
                    at += 8 + 16 * std::size_t(k);
                } else if (!std::memcmp(tag, "HDP1", 4) && !haveDreamDetectors) {
                    haveDreamDetectors = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 8) { clear(); return fail("dream detector size"); }
                    for (unsigned index = 0; index < count; ++index, at += 8)
                        dreamDetectors_.push_back({u32(objects, at), u32(objects, at + 4), false, false, false});
                } else if (!std::memcmp(tag, "HDM1", 4) && !haveDreamPlatforms) {
                    haveDreamPlatforms = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 20) { clear(); return fail("dream platform size"); }
                    for (unsigned index = 0; index < count; ++index, at += 20) {
                        DreamPlatform platform;
                        platform.owner = u32(objects, at);
                        platform.animator = u32(objects, at + 4);
                        platform.outer = u32(objects, at + 8);
                        platform.inner = u32(objects, at + 12);
                        platform.flags = u32(objects, at + 16);
                        platform.outerBodies.object = platform.outer;
                        platform.innerBodies.object = platform.inner;
                        dreamPlatforms_.push_back(std::move(platform));
                    }
                } else if (!std::memcmp(tag, "HBR", 3) && tag[3] >= '1' && tag[3] <= '4' && !haveBridges) {
                    haveBridges = true;
                    const unsigned stride = tag[3] == '4' ? 28 : tag[3] >= '2' ? 24 : 16;
                    const unsigned header = tag[3] >= '3' ? 96 : 44;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / header) { clear(); return fail("bridge size"); }
                    for (unsigned index = 0; index < count; ++index) {
                        if (objects.size() - at < header) { clear(); return fail("bridge header"); }
                        Bridge bridge{};
                        bridge.owner = u32(objects, at);
                        bridge.collider = u32(objects, at + 4);
                        const unsigned sections = u32(objects, at + 8);
                        std::memcpy(bridge.key.data(), objects.data() + at + 12, 32);
                        if (header == 96) {
                            std::memcpy(bridge.soundAsset, objects.data() + at + 44, 32);
                            bridge.soundPath = u32(objects, at + 76);
                            const auto flags = u32(objects, at + 80);
                            bridge.soundPositional = flags != 0;
                            std::memcpy(&bridge.soundVolume, objects.data() + at + 84, 4);
                            std::memcpy(&bridge.soundPitchMin, objects.data() + at + 88, 4);
                            std::memcpy(&bridge.soundPitchMax, objects.data() + at + 92, 4);
                            if (flags > 1 || bridge.soundAsset[31] || (bridge.soundPath && !*bridge.soundAsset) ||
                                !std::isfinite(bridge.soundVolume) || bridge.soundVolume < 0.f ||
                                !std::isfinite(bridge.soundPitchMin) || !std::isfinite(bridge.soundPitchMax) ||
                                bridge.soundPitchMin <= 0.f || bridge.soundPitchMax < bridge.soundPitchMin) {
                                clear(); return fail("bridge sound");
                            }
                        }
                        at += header;
                        if (!bridge.key.front() || bridge.key.back() || sections > (objects.size() - at) / stride) {
                            clear(); return fail("bridge profile");
                        }
                        for (unsigned section = 0; section < sections; ++section, at += stride) {
                            BridgePart part{u32(objects, at), u32(objects, at + 4),
                                            u32(objects, at + 8), u32(objects, at + 12),
                                            stride >= 24 ? u32(objects, at + 16) : 0,
                                            stride >= 24 ? u32(objects, at + 20) : 0};
                            part.hasDepth = stride == 28;
                            if (part.hasDepth) {
                                std::memcpy(&part.bakedZ, objects.data() + at + 24, 4);
                                if (!std::isfinite(part.bakedZ)) { clear(); return fail("bridge depth"); }
                            }
                            bridge.sections.push_back(part);
                        }
                        bridges_.push_back(std::move(bridge));
                    }
                } else if (!std::memcmp(tag, "HBC", 3) && tag[3] >= '1' && tag[3] <= '3' && !haveCentipedes) {
                    const unsigned header = tag[3] == '3' ? 40 : tag[3] == '2' ? 32 : 24;
                    haveCentipedes = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / header) { clear(); return fail("centipede size"); }
                    for (unsigned index = 0; index < count; ++index) {
                        if (objects.size() - at < header) { clear(); return fail("centipede header"); }
                        Centipede actor{};
                        actor.owner = u32(objects, at);
                        actor.entry = u32(objects, at + 4);
                        actor.exit = u32(objects, at + 8);
                        std::memcpy(&actor.speed, objects.data() + at + 12, 4);
                        std::memcpy(&actor.wait, objects.data() + at + 16, 4);
                        const unsigned sections = u32(objects, at + 20);
                        if (header >= 32) {
                            std::memcpy(&actor.damage, objects.data() + at + 24, 4);
                            actor.hazard = objects[at + 28];
                            actor.shadow = objects[at + 29] != 0;
                            if (actor.hazard > 5 || (actor.damage > 0 && !actor.hazard)) {
                                clear(); return fail("centipede damage");
                            }
                        }
                        if (header == 40) {
                            actor.entryDust = u32(objects, at + 32);
                            actor.exitDust = u32(objects, at + 36);
                        }
                        at += header;
                        if (sections > (objects.size() - at) / 4 || !std::isfinite(actor.speed) ||
                            !std::isfinite(actor.wait) || actor.wait < 0.f) { clear(); return fail("centipede profile"); }
                        for (unsigned section = 0; section < sections; ++section, at += 4)
                            actor.sections.push_back({u32(objects, at)});
                        centipedes_.push_back(std::move(actor));
                    }
                } else if (!std::memcmp(tag, "HFL", 3) && (tag[3] == '1' || tag[3] == '2') && !haveFlipPlatforms) {
                    const unsigned stride = tag[3] == '2' ? 28 : 20;
                    haveFlipPlatforms = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / stride) { clear(); return fail("flip platform size"); }
                    for (unsigned index = 0; index < count; ++index, at += stride)
                        flipPlatforms_.push_back({u32(objects, at), u32(objects, at + 4), u32(objects, at + 8),
                                                  u32(objects, at + 12), u32(objects, at + 16),
                                                  stride == 28 ? u32(objects, at + 20) : 0,
                                                  stride == 28 ? u32(objects, at + 24) : 0});
                } else if (!std::memcmp(tag, "HLF1", 4) && !haveLiftPlatforms) {
                    haveLiftPlatforms = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 12) { clear(); return fail("lift platform size"); }
                    for (unsigned index = 0; index < count; ++index, at += 12)
                        liftPlatforms_.push_back({u32(objects, at), u32(objects, at + 4), u32(objects, at + 8)});
                } else if (!std::memcmp(tag, "HDF1", 4) && !haveDropPlatforms) {
                    haveDropPlatforms = true;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 116) { clear(); return fail("drop platform size"); }
                    for (unsigned index = 0; index < count; ++index, at += 116) {
                        DropPlatform platform{};
                        platform.owner = u32(objects, at);
                        platform.animator = u32(objects, at + 4);
                        platform.collider = u32(objects, at + 8);
                        platform.strike = u32(objects, at + 12);
                        platform.path = u32(objects, at + 16);
                        for (unsigned clip = 0; clip < platform.clips.size(); ++clip) {
                            const auto* name = reinterpret_cast<const char*>(objects.data() + at + 20 + 32 * clip);
                            const auto* endName = std::find(name, name + 32, '\0');
                            if (endName == name || endName == name + 32) { clear(); return fail("drop platform clip"); }
                            std::copy(name, endName, platform.clips[clip].begin());
                        }
                        dropPlatforms_.push_back(platform);
                    }
                } else if ((!std::memcmp(tag, "HDQ1", 4) && !haveDreamAudio) ||
                           (!std::memcmp(tag, "HFQ1", 4) && !haveFlipAudio)) {
                    const bool flip = tag[1] == 'F';
                    (flip ? haveFlipAudio : haveDreamAudio) = true;
                    auto& cues = flip ? flipAudio_ : dreamAudio_;
                    const unsigned count = u32(objects, at + 4);
                    at += 8;
                    if (count > (objects.size() - at) / 48) { clear(); return fail("dream audio size"); }
                    for (unsigned index = 0; index < count; ++index, at += 48) {
                        PlatformAudio cue{};
                        cue.owner = u32(objects, at);
                        cue.flags = u32(objects, at + 4);
                        cue.pathId = u32(objects, at + 8);
                        std::memcpy(cue.asset, objects.data() + at + 12, 32);
                        std::memcpy(&cue.volume, objects.data() + at + 44, 4);
                        if (!cue.owner || cue.flags > (flip ? 7u : 3u) || !cue.pathId || !*cue.asset || cue.asset[31] ||
                            !(cue.volume >= 0.f && cue.volume <= 1.f)) { clear(); return fail("dream audio record"); }
                        cues.push_back(cue);
                    }
                } else if (!std::memcmp(tag, "HRA1", 4) && !haveAnims) {
                    // HRA1 (tools/psp/export_room_components.py anim_section): Mecanim clips AnimatorPlay plays.
                    haveAnims = true;
                    const unsigned k = u32(objects, at + 4); at += 8;
                    for (unsigned i = 0; i < k; ++i) {
                        if (objects.size() < at + 44) { clear(); return fail("anims size"); }
                        AnimClip c; c.owner = u32(objects, at); std::memcpy(c.state, objects.data() + at + 4, 32); c.state[31] = 0;
                        std::memcpy(&c.length, objects.data() + at + 36, 4);
                        const unsigned n = u32(objects, at + 40); at += 44;
                        c.firstCurve = unsigned(animCurves_.size()); c.curves = n;
                        for (unsigned j = 0; j < n; ++j) {
                            if (objects.size() < at + 12) { clear(); return fail("anim curve"); }
                            AnimCurve v; v.target = u32(objects, at); v.kind = objects[at + 4];
                            const unsigned m = u32(objects, at + 8); at += 12;
                            if (!m || v.kind > 11 || m > (objects.size() - at) / 20) { clear(); return fail("anim segments"); }
                            v.first = unsigned(animSegs_.size()); v.count = m;
                            for (unsigned q = 0; q < m; ++q) { AnimSeg g; std::memcpy(&g, objects.data() + at, 20); animSegs_.push_back(g); at += 20; }
                            animCurves_.push_back(v);
                        }
                        animClips_.push_back(c);
                    }
                } else if (!std::memcmp(tag, "HMD1", 4) && !haveMovingDamage) {
                    haveMovingDamage = true;
                    const unsigned count = u32(objects, at + 4); at += 8;
                    if (count > (objects.size() - at) / 8) { clear(); return fail("moving damage size"); }
                    for (unsigned index = 0; index < count; ++index, at += 8) {
                        const auto owner = u32(objects, at);
                        const auto amount = objects[at + 4], type = objects[at + 5], shadow = objects[at + 6];
                        if (!owner || !amount || (type != 2 && type != 3) || shadow > 1) {
                            clear(); return fail("moving damage record");
                        }
                        movingDamage_.push_back({owner, amount, type, bool(shadow)});
                    }
                } else if (!std::memcmp(tag, "HRK1", 4) && !haveCircles) {
                    // HRK1 (tools/psp/export_room_objects.py): u32 owner, f32 world radius of each CircleCollider2D object.
                    haveCircles = true;
                    const unsigned k = u32(objects, at + 4);
                    if (objects.size() < at + 8 + 8 * std::size_t(k)) { clear(); return fail("circles size"); }
                    circlesInit_.resize(k);
                    for (unsigned i = 0; i < k; ++i) {
                        const std::size_t r = at + 8 + 8 * std::size_t(i);
                        circlesInit_[i].owner = u32(objects, r); std::memcpy(&circlesInit_[i].r, objects.data() + r + 4, 4);
                    }
                    std::sort(circlesInit_.begin(), circlesInit_.end(), [](const Circle& a, const Circle& b) { return a.owner < b.owner; });
                    at += 8 + 8 * std::size_t(k);
                } else if (!std::memcmp(tag, "HRCD", 4) && !haveDisabledColliders) {
                    haveDisabledColliders = true;
                    const unsigned count = u32(objects, at + 4);
                    if (count > m || objects.size() < at + 8 + 4 * std::size_t(count)) { clear(); return fail("disabled colliders size"); }
                    for (unsigned i = 0; i < count; ++i) disabledColliders.push_back(u32(objects, at + 8 + 4 * i));
                    at += 8 + 4 * std::size_t(count);
                } else if (!std::memcmp(tag, "HRRD", 4) && !haveDisabledRenderers) {
                    haveDisabledRenderers = true;
                    const unsigned count = u32(objects, at + 4);
                    if (count > m || objects.size() < at + 8 + 4 * std::size_t(count)) { clear(); return fail("disabled renderers size"); }
                    for (unsigned i = 0; i < count; ++i) disabledRenderers.push_back(u32(objects, at + 8 + 4 * i));
                    at += 8 + 4 * std::size_t(count);
                } else { clear(); return fail("section tag"); }
            }
            initial_.resize(m);
            for (unsigned i = 0; i < m; ++i) {
                const std::size_t o = 8 + record * i;
                auto& x = initial_[i];
                x.owner = u32(objects, o); x.parent = u32(objects, o + 4);
                x.renderer = u32(objects, o + 8); x.collider = u32(objects, o + 12);
                float f[8]; std::memcpy(f, objects.data() + o + 16, withScale ? sizeof f : sizeof(float) * 6);
                x.x = f[0]; x.y = f[1]; x.initialX = f[0]; x.initialY = f[1]; x.box = {f[2], f[3], f[4], f[5]};
                x.scaleX = withScale ? f[6] : 1.f; x.scaleY = withScale ? f[7] : 1.f;
                // Zero is a valid authored scale (Unity objects hidden or grown by a tween); only non-finite values are bad.
                if (!std::isfinite(x.scaleX) || !std::isfinite(x.scaleY)) { clear(); return fail("objects scale"); }
                const std::size_t tail = withScale ? 48 : 40;
                x.flags = objects[o + tail];
                std::memcpy(x.name, objects.data() + o + tail + 4, 31); x.name[31] = 0;
                x.angle = float(unsigned(objects[o + tail + 1]) | unsigned(objects[o + tail + 2]) << 8) / 100.f;
                x.waveAccelStart = (x.flags & 64) ? float(objects[o + tail + 3]) / 10.f : 0.f;
                x.mark = std::uint8_t(objects[o + record - 1]);
                x.active = (x.flags & 1) != 0; x.visible = (x.flags & 4) != 0; x.colliderOn = (x.flags & 16) != 0; x.trigger = (x.flags & 32) != 0;
            }
            initial_.sort([](const Authored& a, const Authored& b) { return a.owner < b.owner; });
            for (const auto owner : disabledColliders) {
                const int index = indexOf(initial_, owner);
                if (index < 0 || !initial_[index].colliderOn) { clear(); return fail("disabled collider owner"); }
                initial_[index].colliderOn = false;
            }
            for (const auto owner : disabledRenderers) {
                const int index = indexOf(initial_, owner);
                if (index < 0 || !(initial_[index].flags & 4)) { clear(); return fail("disabled renderer owner"); }
                initial_[index].visible = false;
            }
            namedBench_ = false;
            for (auto& x : initial_) {
                x.parentIndex = indexOf(initial_, x.parent);
                namedBench_ |= !std::strcmp(x.name, "BoneBench") || !std::strcmp(x.name, "RestBench");
            }
            for (const auto& activator : fsmActivators_) {
                if (indexOf(initial_, activator.owner) < 0) { clear(); return fail("activator owner"); }
                for (const auto slot : activator.slots)
                    if (owners[slot] != activator.owner) { clear(); return fail("activator owner slot"); }
            }
            for (const auto& strike : componentStrikes_) {
                if (indexOf(initial_, strike.owner) < 0) { clear(); return fail("component strike owner"); }
            }
            for (const auto& link : dreamDetectors_) {
                const int detector = indexOf(initial_, link.detector);
                if (!link.owner || indexOf(initial_, link.owner) < 0 || !link.detector || detector < 0 ||
                    !initial_[detector].trigger || !initial_[detector].colliderOn) {
                    clear(); return fail("dream detector link");
                }
            }
            for (const auto& platform : dreamPlatforms_) {
                const auto trigger = [&](std::uint32_t owner) {
                    const int index = indexOf(initial_, owner);
                    return !owner || (index >= 0 && initial_[index].trigger && initial_[index].colliderOn);
                };
                if (!platform.owner || indexOf(initial_, platform.owner) < 0 ||
                    (platform.animator && indexOf(initial_, platform.animator) < 0) ||
                    !trigger(platform.outer) || !trigger(platform.inner) || platform.flags > 7) {
                    clear(); return fail("dream platform link");
                }
            }
            for (const auto& entry : lifecycle_) {
                if (indexOf(initial_, entry.owner) < 0 || (entry.animator && indexOf(initial_, entry.animator) < 0)) {
                    clear(); return fail("lifecycle owner");
                }
            }
            for (const auto& platform : dropPlatforms_) {
                const int fixture = indexOf(initial_, platform.collider);
                if (!platform.owner || indexOf(initial_, platform.owner) < 0 || !platform.animator ||
                    indexOf(initial_, platform.animator) < 0 || !platform.path || fixture < 0 ||
                    initial_[fixture].collider != platform.path || initial_[fixture].trigger ||
                    (platform.strike && indexOf(initial_, platform.strike) < 0)) {
                    clear(); return fail("drop platform link");
                }
            }
            for (const auto& lift : liftPlatforms_) {
                const int fixture = indexOf(initial_, lift.owner);
                if (!lift.owner || !lift.first || !lift.second || lift.first == lift.second || fixture < 0 ||
                    !initial_[fixture].collider || initial_[fixture].trigger ||
                    indexOf(initial_, lift.first) < 0 || indexOf(initial_, lift.second) < 0) {
                    clear(); return fail("lift platform link");
                }
            }
            for (const auto& flip : flipPlatforms_) {
                const int fixture = indexOf(initial_, flip.owner);
                const auto valid = [&](std::uint32_t owner) { return !owner || indexOf(initial_, owner) >= 0; };
                if (!flip.owner || fixture < 0 || !initial_[fixture].collider || initial_[fixture].trigger ||
                    !flip.animator || !valid(flip.animator) || !valid(flip.strike) || !valid(flip.top) || !valid(flip.bottom) ||
                    !valid(flip.crystal) || !valid(flip.crystalHit)) {
                    clear(); return fail("flip platform link");
                }
            }
            for (const auto target : awakenTargets_) {
                if (!target || indexOf(initial_, target) < 0) { clear(); return fail("awaken target"); }
            }
            for (const auto& bridge : bridges_) {
                const auto valid = [&](std::uint32_t owner) { return owner && indexOf(initial_, owner) >= 0; };
                if (!valid(bridge.owner) || !valid(bridge.collider)) { clear(); return fail("bridge links"); }
                for (const auto& section : bridge.sections)
                    if (!valid(section.owner) || !valid(section.animator) || !valid(section.fenceAnim) ||
                        !valid(section.fenceRenderer) || (section.source && !valid(section.source)) ||
                        (section.fenceSource && !valid(section.fenceSource))) { clear(); return fail("bridge section"); }
            }
            for (const auto& actor : centipedes_) {
                const auto valid = [&](std::uint32_t owner) { return owner && indexOf(initial_, owner) >= 0; };
                if (!valid(actor.owner) || (actor.entry && !valid(actor.entry)) || (actor.exit && !valid(actor.exit)) ||
                    (actor.entryDust && (!valid(actor.entryDust) || actor.entryDust == actor.owner)) ||
                    (actor.exitDust && (!valid(actor.exitDust) || actor.exitDust == actor.owner || actor.exitDust == actor.entryDust))) {
                    clear(); return fail("centipede links");
                }
                for (const auto& section : actor.sections) {
                    if (!valid(section.owner) || section.owner == actor.owner) { clear(); return fail("centipede section"); }
                }
            }
        }
        for (unsigned i = 0; i < n; ++i) {
            slots_.push_back(std::make_unique<Slot>(*this, *table_, i, owners[i]));
            slots_.back()->objectIndex = indexOf(initial_, owners[i]);
            slotsByOwner_[owners[i]].push_back(slots_.back().get());
            if (slots_.back()->hits() || slots_.back()->activated()) persistent_.push_back(slots_.back().get());
            if (slots_.back()->fsm.mayRepeatFixed()) fixedSlots_.push_back(slots_.back().get());
            slots_.back()->disabledComponent = std::any_of(disabledComponents.begin(), disabledComponents.end(), [&](const DisabledComponent& entry) {
                const std::string name = slots_.back()->fsm.name();
                return entry.owner == owners[i] && (entry.fsm.empty() ||
                    entry.fsm == name.substr(0, 31));
            });
        }
        return true;
    }
    // HealthManagers of the room's objects (HRH1, tools/psp/export_room_health.py): u32 owner, i32 hp, u8 invincible,
    // u8 flags (1 hasSpecialDeath), pad[2]. Call after load(), before start().
    bool loadHealth(const std::vector<std::uint8_t>& b) {
        initialBattle_.clear();
        corpseLinks_.clear();
        bossOwners_.clear(); bossSceneWait_ = -1.f;
        if (b.empty()) return true;
        if (b.size() < 8) return fail("health header");
        const bool scaled = !std::memcmp(b.data(), "HRH2", 4);
        const bool legacy = !std::memcmp(b.data(), "HRH1", 4);
        if (b.size() < 8 || (!scaled && !legacy)) return fail("health header");
        const unsigned n = u32(b, 4);
        const std::size_t recordSize = scaled ? 24 : 12;
        const std::size_t end = 8 + recordSize * std::size_t(n);
        if (b.size() < end) return fail("health size");
        // Serialized HealthManager.battleScene links (HRB1 block, tools/psp/export_room_health.py).
        std::size_t tail = end;
        if (b.size() - tail >= 8 && !std::memcmp(b.data() + tail, "HRB1", 4)) {
            const unsigned m = u32(b, tail + 4);
            if (m > (b.size() - tail - 8) / 8) return fail("battle size");
            tail += 8;
            for (unsigned i = 0; i < m; ++i, tail += 8)
                initialBattle_.push_back({u32(b, tail), u32(b, tail + 4), false});
        }
        if (b.size() - tail >= 8 && !std::memcmp(b.data() + tail, "HRC1", 4)) {
            const unsigned count = u32(b, tail + 4);
            tail += 8;
            constexpr std::size_t size = 24;
            if (count > (b.size() - tail) / size) return fail("corpse size");
            for (unsigned i = 0; i < count; ++i, tail += size) {
                CorpseLink link; link.enemy = u32(b, tail); link.owner = u32(b, tail + 4); link.flags = u32(b, tail + 8);
                if (!link.enemy || !link.owner || link.owner == link.enemy || indexOf(initial_, link.owner) < 0)
                    return fail("corpse owner");
                std::memcpy(&link.x, b.data() + tail + 12, 4); std::memcpy(&link.y, b.data() + tail + 16, 4);
                std::memcpy(&link.speed, b.data() + tail + 20, 4);
                corpseLinks_.push_back(link);
            }
        }
        if (tail < b.size()) {
            if (b.size() - tail < 12 || std::memcmp(b.data() + tail, "HBG1", 4)) return fail("boss scene header");
            const auto count = u32(b, tail + 4);
            if ((b.size() - tail - 12) % 4 || count != (b.size() - tail - 12) / 4) return fail("boss scene size");
            float wait;
            std::memcpy(&wait, b.data() + tail + 8, 4);
            if (!std::isfinite(wait) || wait < 0.f) return fail("boss scene wait");
            for (tail += 12; tail < b.size(); tail += 4) {
                const auto owner = u32(b, tail);
                if (!owner) return fail("boss scene owner");
                bossOwners_.push_back(owner);
            }
            bossSceneWait_ = wait;
        }
        for (unsigned i = 0; i < n; ++i) {
            const std::size_t o = 8 + recordSize * i;
            const auto owner = u32(b, o);
            for (auto& x : initial_) if (x.owner == owner) {
                const int baseHp = std::int32_t(u32(b, o + 4));
                x.hpScale1 = scaled ? std::int32_t(u32(b, o + 8)) : 0;
                x.hpScale2 = scaled ? std::int32_t(u32(b, o + 12)) : 0;
                x.hpScale3 = scaled ? std::int32_t(u32(b, o + 16)) : 0;
                x.hp = x.hpScale1 > 0 ? x.hpScale1 : baseHp;
                const std::size_t flags = o + (scaled ? 20 : 8);
                x.invincible = b[flags] != 0; x.specialDeath = (b[flags + 1] & 1) != 0;
                x.hitFlash = std::uint8_t((b[flags + 1] >> 1) & 3); x.ignoreAcid = (b[flags + 1] & 8) != 0;
            }
        }
        return true;
    }
    // Prefabs a room FSM creates that the scene holds as a twin (HRS1, tools/psp/room_spawns.py).
    bool loadSpawns(const std::vector<std::uint8_t>& b) {
        spawns_.clear(); poolVisuals_.clear(); debris_.clear(); bullets_.clear(); orbs_.clear(); zapOwners_.clear(); zapStates_.clear();
        if (b.empty()) return true;
        if (b.size() < 8 || std::memcmp(b.data(), "HRS1", 4)) return fail("spawns header");
        const unsigned n = u32(b, 4);
        const std::size_t end = 8 + 56 * std::size_t(n);
        if (b.size() < end) return fail("spawns size");
        for (unsigned i = 0; i < n; ++i) {
            Spawn s; std::memcpy(s.asset, b.data() + 8 + 56 * i, 48); s.asset[47] = 0;
            s.path = u32(b, 8 + 56 * i + 48); s.owner = u32(b, 8 + 56 * i + 52); spawns_.push_back(s);
        }
        // HRPV (tools/psp/room_spawns.py): the pooled instances' tk2d presentation and DamageHero.
        if (b.size() == end) return true;
        if (b.size() < end + 8 || std::memcmp(b.data() + end, "HRPV", 4)) return fail("spawns visuals header");
        const unsigned m = u32(b, end + 4);
        if (b.size() < end + 8 + 88 * std::size_t(m)) return fail("spawns visuals size");
        for (unsigned i = 0; i < m; ++i) {
            const std::size_t o = end + 8 + 88 * std::size_t(i);
            PoolVisual v; v.owner = u32(b, o);
            std::memcpy(v.bank, b.data() + o + 4, 24); v.bank[23] = 0;
            std::memcpy(v.clip, b.data() + o + 28, 32); v.clip[31] = 0;
            v.flags = std::uint16_t(b[o + 60] | b[o + 61] << 8); v.damage = std::int8_t(b[o + 62]); v.hazard = b[o + 63];
            std::memcpy(&v.spriteScaleX, b.data() + o + 64, 4); std::memcpy(&v.spriteScaleY, b.data() + o + 68, 4);
            std::memcpy(&v.randomScaleMin, b.data() + o + 72, 4); std::memcpy(&v.randomScaleMax, b.data() + o + 76, 4);
            std::memcpy(&v.waveAccelStart, b.data() + o + 80, 4); std::memcpy(&v.waveScale, b.data() + o + 84, 4);
            poolVisuals_.push_back(v);
        }
        // Optional sections after the visuals, each at most once: HRPD (tools/psp/room_spawns.py: DebrisParticle,
        // FinishingRigidBody, AutoRecycleSelf and body data) and HRPS (a copy's root Transform.localScale).
        std::size_t tail = end + 8 + 88 * std::size_t(m);
        bool haveBodies = false, haveScales = false, haveBullets = false, haveOrbs = false, haveZaps = false;
        while (tail < b.size()) {
        if (b.size() < tail + 8) return fail("spawns section header");
        if (!std::memcmp(b.data() + tail, "HRPZ", 4) && !haveZaps) {
            haveZaps = true;
            const unsigned count = u32(b, tail + 4);
            if (count > (b.size() - tail - 8) / 4) return fail("spawns zaps size");
            tail += 8;
            for (unsigned index = 0; index < count; ++index, tail += 4) zapOwners_.push_back(u32(b, tail));
            continue;
        }
        if (!std::memcmp(b.data() + tail, "HRPO", 4) && !haveOrbs) {
            haveOrbs = true;
            const unsigned count = u32(b, tail + 4);
            if (count > (b.size() - tail - 8) / 32) return fail("spawns orbs size");
            tail += 8;
            for (unsigned index = 0; index < count; ++index, tail += 32) {
                PoolOrb orb;
                orb.owner = u32(b, tail);
                std::memcpy(orb.settings.data(), b.data() + tail + 4, 24);
                orb.flags = u32(b, tail + 28);
                orbs_.push_back(orb);
            }
            continue;
        }
        if (!std::memcmp(b.data() + tail, "HRPE", 4) && !haveBullets) {
            haveBullets = true;
            const unsigned count = u32(b, tail + 4);
            if (count > (b.size() - tail - 8) / 80) return fail("spawns bullets size");
            for (unsigned index = 0; index < count; ++index) {
                const std::size_t offset = tail + 8 + 80 * std::size_t(index);
                PoolBullet bullet;
                bullet.owner = u32(b, offset);
                std::memcpy(bullet.settings.data(), b.data() + offset + 4, 24);
                std::memcpy(bullet.audio, b.data() + offset + 28, 47);
                bullet.audioId = u32(b, offset + 76);
                bullets_.push_back(bullet);
            }
            tail += 8 + 80 * std::size_t(count);
            continue;
        }
        if (!std::memcmp(b.data() + tail, "HRPS", 4) && !haveScales) {
            haveScales = true;
            const unsigned k = u32(b, tail + 4);
            if (b.size() < tail + 8 + 12 * std::size_t(k)) return fail("spawns scales size");
            for (unsigned i = 0; i < k; ++i) {
                const std::size_t o = tail + 8 + 12 * std::size_t(i);
                float sx = 1, sy = 1; std::memcpy(&sx, b.data() + o + 4, 4); std::memcpy(&sy, b.data() + o + 8, 4);
                for (auto& x : initial_) if (x.owner == u32(b, o)) { x.scaleX = sx; x.scaleY = sy; }
            }
            tail += 8 + 12 * std::size_t(k);
            continue;
        }
        if (std::memcmp(b.data() + tail, "HRPD", 4) || haveBodies) return fail("spawns bodies header");
        haveBodies = true;
        const unsigned k = u32(b, tail + 4);
        if (b.size() < tail + 8 + 148 * std::size_t(k)) return fail("spawns bodies size");
        for (unsigned i = 0; i < k; ++i) {
            const std::size_t o = tail + 8 + 148 * std::size_t(i);
            DebrisBody d; const std::uint32_t owner = u32(b, o);
            d.count = std::min<std::uint8_t>(4, b[o + 4]); d.conclusion = b[o + 5]; d.persist = b[o + 6] != 0;
            for (int s = 0; s < 4; ++s) { std::memcpy(d.sprites[s], b.data() + o + 8 + 24 * s, 24); d.sprites[s][23] = 0; }
            float g[11]; std::memcpy(g, b.data() + o + 104, sizeof g);
            d.startZ = g[0]; d.black = g[1]; d.wait = g[2]; d.shrink = g[3]; d.autoTime = g[4]; d.mass = g[5] > 0 ? g[5] : 1;
            d.angularDrag = g[6]; d.w = g[7]; d.h = g[8];
            // Copies of one prefab carry the same row: kept once.
            int at = -1;
            const auto same = [](const DebrisBody& a, const DebrisBody& c) {
                return !std::memcmp(a.sprites, c.sprites, sizeof a.sprites) && a.count == c.count && a.conclusion == c.conclusion &&
                       a.persist == c.persist && a.startZ == c.startZ && a.black == c.black && a.wait == c.wait &&
                       a.shrink == c.shrink && a.autoTime == c.autoTime && a.mass == c.mass && a.angularDrag == c.angularDrag &&
                       a.w == c.w && a.h == c.h;
            };
            for (std::size_t j = 0; j < debris_.size() && at < 0; ++j) if (same(debris_[j], d)) at = int(j);
            if (at < 0) { at = int(debris_.size()); debris_.push_back(d); }
            for (auto& v : poolVisuals_) if (v.owner == owner) v.body = at;
        }
        tail += 8 + 148 * std::size_t(k);
        }
        return true;
    }
    // HRPD row of a pooled copy: DebrisParticle sprites (randomSpriteIds), startZ, blackChance; FinishingRigidBody
    // waitDuration, shrinkDuration, conclusion (0 Disable, 1 Recycle, 2 Destroy), persistOffScreen; AutoRecycleSelf
    // TIME timeToWait; Rigidbody2D mass, angular drag and the BoxCollider2D size (rotational inertia).
    struct DebrisBody {
        char sprites[4][24] = {}; std::uint8_t count = 0, conclusion = 0; bool persist = false;
        float startZ = 0, black = 0, wait = 0, shrink = 0, autoTime = 0, mass = 1, angularDrag = 0, w = 0, h = 0;
    };
    std::vector<DebrisBody> debris_;
    // A pooled instance drawn from a converted tk2d library (HRPV row). serial counts its spawns (respawn).
    struct PoolVisual {
        std::uint32_t owner = 0; char bank[24] = {}; char clip[32] = {};
        std::uint16_t flags = 0; std::uint8_t hazard = 0; std::int8_t damage = 0;  // flags: room_prefab_pool.visual
        float spriteScaleX = 1, spriteScaleY = 1; unsigned serial = 0;
        // RandomScale (decompiled): Start scales once (didScale), OnEnable again only with scaleOnEnable (flag 64);
        // localScale = one * Random.Range(minScale, maxScale) stays on the pooled copy between spawns.
        float randomScaleMin = 1, randomScaleMax = 1, randomScale = 1; bool didScale = false;
        // WaveEffectControl (flag 128) accelStart / scaleMultiplier and its timer / accel; ParticleSystemAutoRecycle
        // (flag 256) activated. seen: the serial OnEnable last ran for.
        float waveAccelStart = 5, waveScale = 1, waveTimer = -1, waveAccel = 0; bool psActivated = false; unsigned seen = 0;
        // HRPD body (index in debris_, -1 none). DebrisParticle: the chosen sprite, colour (black: tint 0), scale and
        // didSpin; the copy's box at scale 1. FinishingRigidBody: state (0 Ready, 1 Shrinking, 2 Concluded), timer,
        // shrinkStartScale, framesOffscreen. AutoRecycleSelf TIME timer. PushableRubble: hero / enemies overlapping.
        int body = -1; std::uint8_t sprite = 0, finish = 0; float tint = 1, scale = 1, finishTimer = 0, shrinkStart = 1,
        autoTimer = 0; bool didSpin = true, baseSet = false; int offscreen = 0; unsigned heroIn = 0, enemiesIn = 0;
        int detector = -1;  // row of its EnemyDetector child (-1 not looked up, -2 none)
        RoomFsmGame::Box base{};
        const char* spriteName(const std::vector<DebrisBody>& d) const {
            return body >= 0 && d[std::size_t(body)].count ? d[std::size_t(body)].sprites[sprite] : clip;
        }
    };
    const std::vector<DebrisBody>& debrisBodies() const { return debris_; }
    const std::vector<PoolVisual>& poolVisuals() const { return poolVisuals_; }
    static RoomFsmGame::Box colliderBounds(const Object& object) { return worldBox(object); }
    // GameObject.m_Layer of a table object, usable before the room starts (0: Default).
    int objectLayer(std::uint32_t owner) const {
        const auto it = std::lower_bound(layers_.begin(), layers_.end(), std::make_pair(owner, std::uint8_t(0)));
        return it != layers_.end() && it->first == owner ? it->second : 0;
    }
    // The loaded object stands solid when the scene starts: its collider on, it and every ancestor active.
    bool loadedSolid(std::size_t index) const {
        if (!initial_[index].active || !initial_[index].colliderOn) return false;
        for (int up = initial_[index].parentIndex, depth = 0; up >= 0 && depth < 64; ++depth) {
            if (!initial_[std::size_t(up)].active) return false;
            up = initial_[std::size_t(up)].parentIndex;
        }
        return true;
    }
    struct RigidbodyData { float gravityScale = 0; std::uint8_t bodyType = 0; };
    // The object has a Rigidbody2D record (HRG1): physics can move it, so its baked art must follow it.
    // Physics2DSettings: a solid collider blocks the hero (layer 9) or enemies (11); terrain layers 8 and 25 always count.
    bool blocksActors(std::uint32_t owner) {
        const int layer = layerOf(owner);
        return layer < 0 || layer == 8 || layer == 25 || layersCollide(layer, 9) || layersCollide(layer, 11);
    }
    bool hasFall(std::uint32_t owner) const { for (const auto& f : falls_) if (f.owner == owner) return true; return false; }
    bool rigidbodyData(std::uint32_t owner, RigidbodyData& out) const {
        for (const auto& f : falls_) if (f.owner == owner) {
            out.gravityScale = f.gravity; out.bodyType = f.type; return true;
        }
        return false;
    }
    // Gravity that acts on the body now: a kinematic or static Rigidbody2D keeps its gravityScale but does not fall
    // (Fluke Mother: kinematic, scale 1).
    float bodyGravity(const Object& o, bool* kinematic = nullptr) const {
        if (kinematic) *kinematic = false;
        for (const auto& f : falls_) if (f.owner == o.owner) {
            if (kinematic) *kinematic = f.type == 1;
            return f.type == 0 ? o.gravity : 0.f;
        }
        return o.gravity;
    }
    bool damageHeroData(std::uint32_t owner, int& amount) const {
        const auto* object = loadedObject(owner);
        if (!object || object->damageHero < 0) return false;
        amount = object->damageHero;
        return true;
    }
    // DamageHero of hazard type 1 on an object outside every enemy body (object_damage.hpp): it hurts like the moving
    // hazards of HMD1, while the object is active and its trigger is on.
    void clearObjectDamage() {
        movingDamage_.erase(std::remove_if(movingDamage_.begin(), movingDamage_.end(),
            [](const MovingDamage& damage) { return damage.bound; }), movingDamage_.end());
    }
    template<class Loaded> void addObjectDamage(const Loaded& object, int amount, unsigned type, bool shadow) {
        movingDamage_.push_back({object.owner, std::uint8_t(amount), std::uint8_t(type), shadow, object.x, object.y, object.box, true});
    }
    bool recoilData(std::uint32_t owner, float& speed, float& duration, std::uint8_t& flags) const {
        const auto it = std::lower_bound(recoilsInit_.begin(), recoilsInit_.end(), owner,
            [](const RecoilComp& recoil, std::uint32_t value) { return recoil.owner < value; });
        if (it == recoilsInit_.end() || it->owner != owner) return false;
        speed = it->speedBase; duration = it->duration; flags = it->flags;
        return true;
    }
    bool isChildOf(std::uint32_t owner, std::uint32_t parent) { return childOf(owner, parent); }
    // Further solid colliders of table objects (HRX1): (owner, collider), sorted by owner.
    const std::vector<std::pair<std::uint32_t, std::uint32_t>>& extraColliders() const { return extraColliders_; }
    // RecycleAfter2dtkAnimation: the instance's Once clip ended, so it goes back to the pool (ObjectPool.Recycle).
    void recycle(std::uint32_t owner) { destroy(owner); }
    // Pooled copies that end themselves without an FSM, run each update after the particles step.
    // OnEnable of a pooled copy's body components (decompiled). DebrisParticle: SetSprite(randomSpriteIds[Random.Range(0,
    // n)]), z = startZ + Random.Range(0, .009), localScale x = y = Random.Range(scaleMin, scaleMax), black when
    // Random.Range(0, 1) < blackChance (z - .05), didSpin false. FinishingRigidBody: Ready, timer 0, framesOffscreen 0.
    // The collider scales with the transform.
    void enableBody(PoolVisual& v) {
        if (v.body < 0) return;
        const DebrisBody& d = debris_[std::size_t(v.body)];
        Object* o = find(v.owner);
        if (!o) return;
        if (!v.baseSet) { v.base = o->box; v.baseSet = true; }
        if (v.flags & 2048) {
            if (d.count) v.sprite = std::uint8_t(random01() * d.count) % d.count;
            v.scale = range(v.randomScaleMin, v.randomScaleMax);
            o->scaleX = v.scale; o->scaleY = v.scale;
            v.tint = range(0.f, 1.f) < d.black ? 0.f : 1.f;
            v.didSpin = false;
            o->box = {v.base.left * v.scale, v.base.bottom * v.scale, v.base.right * v.scale, v.base.top * v.scale};
        }
        if (Fall* b = fallOf(v.owner)) b->angularDrag = d.angularDrag;
        v.finish = 0; v.finishTimer = 0; v.offscreen = 0; v.autoTimer = 0; v.heroIn = v.enemiesIn = 0;
    }
    // Rotational inertia of the copy's box collider about its centre at its scale (Box2D polygon: m (w^2 + h^2) / 12).
    float inertia(const PoolVisual& v, const DebrisBody& d) const {
        const float w = d.w * v.scale, h = d.h * v.scale, i = d.mass * (w * w + h * h) / 12;
        return i > 1e-6f ? i : 1e-6f;
    }
    // Rigidbody2D.AddForce / AddTorque (ForceMode2D.Force) from an Update: applied over the next FixedUpdate.
    void addForce(std::uint32_t owner, float fx, float fy, float torque, const PoolVisual& v, const DebrisBody& d) {
        Object* o = find(owner); Fall* b = fallOf(owner);
        if (!o || !b || b->type != 0) return;
        o->vx += fx / d.mass * fixedStep; o->vy += fy / d.mass * fixedStep;
        b->spin += torque / inertia(v, d) * fixedStep * 57.29578f;
        b->awake = true;
    }
    // Conclude (decompiled FinishingRigidBody): the scale it had before shrinking, then Disable / Recycle / Destroy.
    void conclude(PoolVisual& v, Object& o, const DebrisBody& d) {
        if (v.finish == 1) { o.scaleX = o.scaleY = v.shrinkStart; v.scale = v.shrinkStart; }
        v.finish = 2;
        if (d.conclusion == 0) setActive(v.owner, false);
        else destroy(v.owner);  // Recycle; Destroy: a pooled copy is reused either way
    }
    void stepBodies(float dt) {
        bool any = false;
        for (const auto& v : poolVisuals_) if (v.body >= 0) { any = true; break; }
        if (!any) return;
        float cx = 0, cy = 0; const bool cam = game_ && game_->cameraCenter(cx, cy);
        const auto hb = game_ ? game_->heroBox() : RoomFsmGame::Box{};
        unsigned n = 0;
        for (const auto& v : poolVisuals_) if (v.flags & 8192) { n = game_ ? game_->enemyBodies(enemyBodies_.data(), unsigned(enemyBodies_.size())) : 0; break; }
        for (auto& v : poolVisuals_) {
            if (v.body < 0) continue;
            Object* o = find(v.owner);
            if (!o || !o->active || o->destroyed || !activeInHierarchy(v.owner)) continue;
            const DebrisBody& d = debris_[std::size_t(v.body)];
            // DebrisParticle.Update: once, AddTorque(-velocity.x).
            if ((v.flags & 2048) && !v.didSpin) { v.didSpin = true; addForce(v.owner, 0, 0, -o->vx, v, d); }
            // PushableRubble.OnTriggerEnter2D -> Push: AddForce(Random.Range(-100, 100), Random.Range(0, 40)) and
            // AddTorque(Random.Range(-50, 50)) (int ranges, max exclusive). Its collider (layer Particle) meets the hero's
            // HeroBox; its EnemyDetector child (layer Enemy Detector) meets enemy bodies. One push per pair entering.
            if (v.flags & 8192) {
                const auto box = worldBox(*o);
                const unsigned hero = overlap(hb, box) ? 1u : 0u;
                unsigned enemies = 0;
                // The detector's row is looked up once per room visit: every lying piece asks each step.
                if (v.detector == -1) {
                    v.detector = -2;
                    for (std::size_t i = 0; i < objects_.size(); ++i) {
                        const auto& c = objects_[i];
                        if (c.parent == v.owner && !std::strcmp(c.name, "EnemyDetector") && c.box.right > c.box.left) { v.detector = int(i); break; }
                    }
                }
                if (v.detector >= 0 && std::size_t(v.detector) < objects_.size() && objects_[std::size_t(v.detector)].parent == v.owner && n) {
                    const auto db = worldBox(objects_[std::size_t(v.detector)]);
                    for (unsigned i = 0; i < n; ++i) if (overlap(enemyBodies_[i].box, db)) ++enemies;
                }
                for (unsigned k = (hero > v.heroIn ? 1u : 0u) + (enemies > v.enemiesIn ? enemies - v.enemiesIn : 0u); k; --k) {
                    const float fx = float(int(std::floor(range(-100.f, 100.f)))), fy = float(int(std::floor(range(0.f, 40.f))));
                    addForce(v.owner, fx, fy, float(int(std::floor(range(-50.f, 50.f)))), v, d);
                }
                v.heroIn = hero; v.enemiesIn = enemies;
            }
            // FinishingRigidBody.Update: asleep for waitDuration -> Shrinking; shrink to 0 over shrinkDuration, then
            // Conclude. Off screen (not persistOffScreen) for 10 frames: Conclude.
            if (v.flags & 4096) {
                const Fall* b = fallOf(v.owner);
                if (v.finish == 0 && b && !b->awake) {
                    v.finishTimer += dt;
                    if (v.finishTimer > d.wait) { v.finishTimer = 0; v.finish = 1; v.shrinkStart = v.scale; }
                }
                if (v.finish == 1) {
                    v.finishTimer += dt;
                    if (v.finishTimer > d.shrink) { conclude(v, *o, d); continue; }
                    const float k = 1 - std::clamp(v.finishTimer / d.shrink, 0.f, 1.f);
                    v.scale = k * v.shrinkStart; o->scaleX = o->scaleY = v.scale; o->changed = true;
                }
                if (!d.persist && cam && !onScreen(*o, cx, cy, d.startZ)) {
                    if (++v.offscreen >= 10) { conclude(v, *o, d); continue; }
                } else v.offscreen = 0;
            }
            // AutoRecycleSelf, afterEvent TIME: recycle timeToWait after OnEnable.
            if ((v.flags & 16384) && (v.autoTimer += dt) >= d.autoTime) destroy(v.owner);
        }
    }
    // Renderer.isVisible for the original main camera: perspective, vertical field of view 24 degrees at 16:9, the
    // camera 38.1 in front of z 0 (roomFocalLength): the renderer's box against the view rectangle at its depth.
    static bool onScreen(const Object& o, float cx, float cy, float z) {
        const float d = 38.1f + z, hh = d * .21255656f, hw = hh * 16.f / 9.f;
        const auto b = worldBox(o);
        return b.right >= cx - hw && b.left <= cx + hw && b.top >= cy - hh && b.bottom <= cy + hh;
    }
    void zapParticles(std::uint32_t owner, const char* part, bool on) {
        for (const auto& child : objects_) {
            if (!childOf(child.owner, owner) || std::strcmp(child.name, part)) continue;
            if (on) particles_.play(child.owner); else particles_.stop(child.owner);
        }
    }
    void stepPoolEffects(float dt) {
        stepBodies(dt);
        if (!orbs_.empty()) stepOrbs(dt);
        for (auto& bullet : bullets_) {
            Object* object = find(bullet.owner);
            if (!object || !object->active || object->destroyed) continue;
            if (bullet.phase == 1) {
                if (bullet.impactFrame == frame_) continue;
                object->colliderOn = false;
                object->changed = true; ++revision_;
                bullet.phase = 2;
            } else if (bullet.phase == 2) {
                bullet.remaining -= dt;
                if (bullet.remaining <= 0) destroy(bullet.owner);
            } else if (game_ && heroInside(bullet.owner)) {
                impactBullet(bullet, *object, 0);
            } else {
                const float speed = std::hypot(object->vx, object->vy);
                const float stretch = speed * bullet.settings[2] * .01f;
                object->angle = std::atan2(object->vy, object->vx) * 57.2957795f;
                object->scaleX = bullet.scale * std::max(1 + stretch, bullet.settings[3]);
                object->scaleY = bullet.scale * std::min(1 - stretch, bullet.settings[4]);
            }
        }
        for (auto& v : poolVisuals_) {
            if (!(v.flags & (128 | 256))) continue;
            Object* o = find(v.owner);
            if (!o || !o->active || o->destroyed) { v.waveTimer = -1; v.psActivated = false; continue; }
            if (v.seen != v.serial) { v.seen = v.serial; v.waveTimer = 0; v.waveAccel = v.waveAccelStart; v.psActivated = false; }
            if (v.flags & 128) {
                if (v.waveAccelStart < 0) {
                    v.waveTimer -= dt * v.waveAccelStart;
                    o->alpha = std::max(0.f, 1.f - v.waveTimer);
                    o->changed = true;
                    if (v.waveTimer >= 1) destroy(v.owner);
                    continue;
                }
                // WaveEffectControl.Update (decompiled): timer += dt * accel (isRealtime: unscaled time; the room FSM
                // step has one clock), localScale = (1 + timer * 4) * scaleMultiplier, colour alpha 1 - timer; past 1
                // it goes back to the pool (doNotRecycle: SetActive(false)). OnEnable's colour is never applied.
                v.waveTimer += dt * v.waveAccel;
                const float s = (1 + v.waveTimer * 4) * v.waveScale;
                o->scaleX = s; o->scaleY = s; o->alpha = 1 - v.waveTimer; o->changed = true;
                if (v.waveTimer > 1) {
                    if (v.flags & 512) setActive(v.owner, false); else destroy(v.owner);
                    continue;
                }
            }
            if (v.flags & 256) {
                // ParticleSystemAutoRecycle.Update (decompiled): once its system was alive (IsAlive, children
                // included), the copy recycles when it no longer is.
                bool alive = false;
                const auto& ems = particles_.emitters();
                for (const auto i : particles_.running()) if (!alive)
                    if (particles_.alive(i) && (ems[i].owner == v.owner || childOf(ems[i].owner, v.owner))) alive = true;
                if (alive) v.psActivated = true;
                else if (v.psActivated) destroy(v.owner);
            }
        }
        for (const auto owner : zapOwners_) {
            auto* object = find(owner);
            if (!object || !object->active || object->destroyed) continue;
            const auto visual = std::find_if(poolVisuals_.begin(), poolVisuals_.end(),
                [owner](const PoolVisual& v) { return v.owner == owner; });
            if (visual == poolVisuals_.end()) continue;
            auto& state = zapStates_[owner];
            if (state.serial != visual->serial) {
                state.serial = visual->serial; state.phase = 0; state.timer = uumuu_zap_data::anticWait;
                object->colliderOn = false; object->changed = true; ++revision_; zapParticles(owner, "Pt Attack", false); zapParticles(owner, "Pt Antic", true);
            }
            state.timer -= dt;
            if (state.timer > 0) continue;
            if (state.phase == 0) {
                state.phase = 1; state.timer = uumuu_zap_data::activeWait; object->colliderOn = true; object->changed = true; ++revision_;
                zapParticles(owner, "Pt Antic", false); zapParticles(owner, "Pt Attack", true);
            } else if (state.phase == 1) {
                state.phase = 2; state.timer = uumuu_zap_data::endPause; object->colliderOn = false; object->changed = true; ++revision_; zapParticles(owner, "Pt Attack", false);
            } else destroy(owner);
        }
    }
    bool fail(const char* why) { loadError_ = why; return false; }
    std::vector<std::uint8_t>* donor_ = nullptr;
    const char* loadError_ = "";
    void clear() {
        bossOwners_.clear(); bossSceneWait_ = -1.f;
        movingDamage_.clear();
        pooledIds_.clear(); waveIds_.clear();
        ignoredPairs_.clear();
        visibilityResets_.clear();
        activationResets_.clear();
        prepared_.clear();
        poolClaims_.clear();
        enemyTrackers_.clear();
        shopBindings_.clear(); masterStock_.clear();
        lifecycle_.clear();
        fsmActivators_.clear();
        dreamDetectors_.clear();
        dreamPlatforms_.clear();
        dreamAudio_.clear();
        flipAudio_.clear();
        componentStrikes_.clear();
        conveyorZones_.clear();
        conveyorPassengers_.clear();
        slopePlatforms_.clear();
        dropPlatforms_.clear();
        liftPlatforms_.clear();
        flipPlatforms_.clear();
        centipedes_.clear();
        bridges_.clear();
        conveyorSpeed_ = 0;
        entryTriggers_.clear();
        entryEvents_.clear();
        killEvents_.clear();
        eventRegisters_.clear();
        awakenTargets_.clear();
        particleLifecycle_.clear();
        rubble_.clear();
        boundsLifecycle_.clear();
        walkAreas_.clear();
        animationLifecycle_.clear();
        bossGateAt_ = -1; spawns_.clear(); corpseLinks_.clear(); persistent_.clear(); fixedSlots_.clear(); slots_.clear(); slotsByOwner_.clear(); table_.reset(); objects_.clear(); initial_.clear(); virtualChildren_.clear(); bodies_.clear(); bodiesInit_.clear(); particles_.clear(); layers_.clear(); disabled_.clear(); initialBattle_.clear(); contacts_.clear(); outlines_.clear(); outlinePoints_.clear(); comps_.clear(); falls_.clear(); recoilsInit_.clear(); animSegs_.clear(); animCurves_.clear(); animClips_.clear(); msgTriggers_.clear(); battleLinks_.clear(); poolClaims_.clear();
        listeners_.clear(); deferred_.clear(); pendingDestroys_.clear(); tweens_.clear(); colorEases_.clear(); colors_.clear(); blanker_ = 0; blankerOn_ = false; blankerVar_ = -1; convo_ = nullptr; prompt_ = 0;
        // These hold pointers into slots_: none may outlive the table (start() clears them too, but an update can come first).
        repeats_.clear(); delayedSends_.clear(); delayedPlays_.clear(); heroWaits_.clear(); audioWaits_.clear(); floatEases_.clear();
        accels_.clear(); motors_.clear(); buzzes_.clear(); jitters_.clear(); shakes_.clear(); spins_.clear(); scaleTweens_.clear();
        inputs_.clear(); menuInputs_.clear(); sides_.clear(); trackChecks_.clear(); inState_.clear(); footsteps_.clear(); audioInState_.clear();
        boxSwitch_ = {};
        smallTitle_ = {};
        infectedHits_.clear();
        orbs_.clear();
        spawns_.clear(); persistent_.clear(); fixedSlots_.clear(); slots_.clear(); slotsByOwner_.clear(); table_.reset(); objects_.clear(); initial_.clear(); virtualChildren_.clear(); bodies_.clear(); bodiesInit_.clear(); particles_.clear(); layers_.clear(); disabled_.clear(); initialBattle_.clear(); contacts_.clear(); outlines_.clear(); outlinePoints_.clear(); comps_.clear(); falls_.clear(); debris_.clear(); recoilsInit_.clear(); animSegs_.clear(); animCurves_.clear(); animClips_.clear(); msgTriggers_.clear(); battleLinks_.clear(); extraColliders_.clear();
        listeners_.clear(); deferred_.clear(); tweens_.clear(); colorEases_.clear(); spriteLerps_.clear(); colors_.clear(); blanker_ = 0; blankerOn_ = false; blankerVar_ = -1; convo_ = nullptr; prompt_ = 0;
    }
    bool empty() const { return slots_.empty(); }
    std::size_t centipedeAudioIndex(std::uint32_t owner) const {
        const auto actor = std::find_if(centipedes_.begin(), centipedes_.end(),
            [owner](const auto& entry) { return entry.owner == owner; });
        return std::size_t(actor - centipedes_.begin());
    }
    bool centipedeAudio(std::size_t index, std::uint32_t owner, float& x, float& y, float& volume, float& pitch) const {
        if (index >= centipedes_.size() || centipedes_[index].owner != owner) return false;
        const auto& actor = centipedes_[index];
        const auto* head = object(owner);
        if (!head) return false;
        x = head->x; y = head->y;
        volume = actor.started ? actor.audioVolume : 0.f;
        pitch = actor.audioPitch;
        return true;
    }
    bool bridgeRoarLocked() const {
        for (const auto& bridge : bridges_) if (bridge.roaring) return true;
        return false;
    }
    bool hasLifecycle() const {
        return !lifecycle_.empty() || !rubble_.empty() || !dreamDetectors_.empty() || !dreamPlatforms_.empty() ||
            !dropPlatforms_.empty() || !liftPlatforms_.empty() || !flipPlatforms_.empty() ||
            !centipedes_.empty() || !bridges_.empty() || !particles_.empty();
    }
    std::uint16_t gameplayFlags(std::uint32_t owner) const {
        const auto entry = std::lower_bound(lifecycle_.begin(), lifecycle_.end(), owner,
            [](const Lifecycle& record, std::uint32_t id) { return record.owner < id; });
        return entry != lifecycle_.end() && entry->owner == owner ? entry->flags : 0;
    }
    bool suppressKillFreeze(std::uint32_t owner) const { return (gameplayFlags(owner) & 256) != 0 || particles_.suppressKillFreeze(owner); }
    bool bigBouncer(std::uint32_t owner) const { return (gameplayFlags(owner) & 512) != 0; }
    const Object* respawnMarkerAt(float x, float y) {
        for (const auto& entry : lifecycle_) {
            if (!(entry.flags & 128)) continue;
            const auto* marker = object(entry.owner);
            if (marker && std::fabs(marker->x - x) < .05f && std::fabs(marker->y - y) < .05f && activeInHierarchy(entry.owner)) return marker;
        }
        return nullptr;
    }
    // The authored place of any marker of the room, active or not (a RespawnTrigger may store one that is off now).
    bool authoredRespawnMarkerAt(float x, float y) const {
        for (const auto& entry : lifecycle_) {
            if (!(entry.flags & 128)) continue;
            const auto* marker = loadedObject(entry.owner);
            if (marker && std::fabs(marker->x - x) < .1f && std::fabs(marker->y - y) < .1f) return true;
        }
        return false;
    }
    bool respawnMarker(const char* name, float& x, float& y, bool& facingRight) {
        for (const auto& entry : lifecycle_) {
            if (!(entry.flags & 128)) continue;
            const auto* marker = object(entry.owner);
            if (!marker || std::strcmp(marker->name, name) || !activeInHierarchy(entry.owner)) continue;
            x = marker->x;
            y = marker->y;
            facingRight = (marker->mark & 64) != 0;
            return true;
        }
        return false;
    }
    bool objectActive(const Object& object) const {
        return object.active && !object.destroyed && activeAt(object.parentIndex);
    }
    bool wakeRegionActive(const Object& body, const RoomFsmGame::Box& target) const {
        bool hasRegion = false;
        for (const auto& child : objects_) {
            if (child.parent != body.owner || std::strcmp(child.name, "Wake Region")) continue;
            hasRegion = true;
            if (child.colliderOn && objectActive(child) && overlap(child.box, target)) return true;
        }
        return !hasRegion && objectActive(body);
    }
    bool solidInHierarchy(const Object& object) const {
        return object.solid() && activeAt(objects_.indexOf(object));
    }
    bool changedInHierarchy(const Object& object) const {
        int index = objects_.indexOf(object);
        for (int depth = 0; index >= 0 && depth < 64; ++depth) {
            const Object& current = objects_[std::size_t(index)];
            if (current.changed) return true;
            index = current.parentIndex;
        }
        return false;
    }
    bool canDamageHero(const Object& object) const {
        return object.damageHero > 0 && object.colliderOn && activeAt(objects_.indexOf(object));
    }
    std::size_t bytes() const { return table_ ? table_->bytes() + initial_.size() * (sizeof(Object) + sizeof(Authored)) : 0; }

    // Room entry: every FSM on an active object runs its start state.
    void start(RoomFsmGame& game) {
        start(game, []{});
    }
    template<class BeforeEntry>
    void start(RoomFsmGame& game, BeforeEntry beforeEntry) {
        ignoredPairs_.clear();
        visibilityResets_.clear();
        activationResets_.clear();
        prepared_.clear();
        enemyTrackers_.clear();
        shopBindings_.clear();
        for (auto& trigger : entryTriggers_) {
            trigger.contact.now.clear();
            trigger.contact.prev.clear();
            trigger.heroInside = false;
        }
        game_ = &game; alertRangesFor_ = ~std::size_t(0); for (auto& v : poolVisuals_) v.detector = -1; up_.clear(); shown_.clear(); objects_.clear(); objects_.reserve(initial_.size()); for (const auto& o : initial_) objects_.emplace_back(o); animHierarchyDirty_ = true; bodies_ = bodiesInit_; particles_.reset(); resetFalls(); poolFull_ = 0; poolFullBy_.clear(); ++revision_;
        // The boss of this joined scene is already defeated: its scene does not join the room (original boss loader).
        overlayOff_ = overlayDefeated_ && game.playerBool(overlayDefeated_);
        overlayEventDue_ = overlayOff_ && overlayEvent_;
        if (overlayOff_)
            for (auto& object : objects_) if (object.additiveOverlay()) object.active = false;
        hierarchyChanged();
        pooledIds_.clear(); waveIds_.clear(); moversChanged_ = true; clipsChanged_ = true;
        for (unsigned i = 0; i < objects_.size(); ++i) {
            if (objects_[i].flags & 128) pooledIds_.push_back(i);
            if (objects_[i].flags & 64) waveIds_.push_back(i);
        }
        startBridges();
        for (auto& actor : centipedes_) {
            actor.started = actor.burrowing = false;
            actor.elapsed = 0.f;
            actor.pogoSerial = 0;
            actor.audioVolume = 0.f;
            actor.audioPitch = range(.8f, 1.15f);
            actor.highBounce = bigBouncer(actor.owner);
            for (auto& section : actor.sections) section.left = false;
        }
        for (auto& link : dreamDetectors_) { link.inside = false; link.started = false; link.subscribed = false; }
        for (auto& platform : dreamPlatforms_) {
            platform.outerMask = platform.innerMask = 0;
            platform.outerBodies.prev.clear();
            platform.innerBodies.prev.clear();
            platform.visible = platform.outerReady = platform.innerReady = false;
        }
        dreamPromptSeen_ = !dreamDetectors_.empty() && game.playerBool("seenDreamNailPrompt");
        boundsLifecycle_.clear();
        walkAreas_.clear();
        animationLifecycle_.clear();
        const bool unlit = game.sceneDarkness() == 2 && !game.playerBool("hasLantern");
        particleLifecycle_.clear();
        for (const auto& entry : lifecycle_) {
            if (unlit && (entry.flags & 1)) deactivateLifecycle(entry.owner);
            if (entry.flags & 2) boundsLifecycle_.push_back(entry.owner);
            if (entry.flags & 4) animationLifecycle_.push_back({entry.owner, entry.animator ? entry.animator : entry.owner});
            if (entry.flags & 64) walkAreas_.push_back({entry.owner, false});
            if (entry.flags & 48) {
                auto* emitter = particles_.find(entry.owner);
                if (!emitter) for (auto& child : particles_.emitters()) {
                    if (childOf(child.owner, entry.owner)) { emitter = &child; break; }
                }
                if (emitter) particleLifecycle_.push_back({entry.owner, emitter, (entry.flags & 16) != 0});
            }
        }
        if (!walkAreas_.empty()) game.setHeroWalkZone(false);
        for (auto& zone : conveyorZones_) zone.inside = false;
        conveyorPassengers_.clear();
        for (const auto& entry : lifecycle_) {
            if (!(entry.flags & 16384)) continue;
            ConveyorPassenger passenger{};
            passenger.owner = entry.owner;
            conveyorPassengers_.push_back(passenger);
        }
        for (auto& slope : slopePlatforms_) {
            const auto* object = find(slope.owner);
            if (object) slope.authoredY = object->y;
            slope.fixture = object && object->collider ? game.bindSlopeCollider(object->collider) : -1;
        }
        for (auto& platform : dropPlatforms_) {
            platform.phase = DropPhase::Unstarted;
            platform.remaining = 0;
            platform.wasOnTop = false;
        }
        for (auto& lift : liftPlatforms_) {
            lift.tick = 0;
            lift.wasHit = false;
        }
        for (auto& flip : flipPlatforms_) {
            flip.phase = FlipPhase::Start;
            flip.remaining = 0;
            flip.wasTouching = false;
            flip.nailSerial = 0;
        }
        conveyorSpeed_ = 0;
        if (!conveyorZones_.empty()) {
            game.setHeroConveyorZone(false, 0);
            game.setHeroConveyorBelt(false);
            game.setHeroVerticalConveyor(0);
        }
        listeners_.clear(); deferred_.clear(); tweens_.clear(); colorEases_.clear(); colors_.clear(); blanker_ = 0; blankerOn_ = false; blankerVar_ = -1; convo_ = nullptr; prompt_ = 0; pressed_ = 0;
        smallTitle_ = {};
        for (auto& hit : infectedHits_) hit.lastFrame = ~0u;
        for (auto& orb : orbs_) {
            orb.phase = 0;
            if (auto* body = fallOf(orb.owner)) body->freeDamping = orb.settings[0];
        }
        listeners_.clear(); deferred_.clear(); tweens_.clear(); colorEases_.clear(); spriteLerps_.clear(); colors_.clear(); blanker_ = 0; blankerOn_ = false; blankerVar_ = -1; convo_ = nullptr; prompt_ = 0; pressed_ = 0;
        traced_ = 0; frame_ = 0; for (auto& s : slots_) s->traceState = ~0u;
        battleLinks_ = initialBattle_;
        motors_.clear(); accels_.clear(); poolFills_.clear(); shakes_.clear(); inputs_.clear(); menuInputs_.clear(); heroWaits_.clear(); sides_.clear(); contacts2d_.clear(); recoils_ = recoilsInit_; animPlays_.clear(); liftChains_.clear(); buzzes_.clear(); repeats_.clear(); floatEases_.clear(); jitters_.clear(); inState_.clear(); scaleTweens_.clear(); spins_.clear(); forces_.clear(); contacts_.clear(); hitTraced_ = 0; fixed_ = 0;
        tracks_ = tracksInit_; trackChecks_.clear(); footsteps_.clear(); audioWaits_.clear(); clipOverrides_.clear(); delayedPlays_.clear(); audioInState_.clear();
        grimmBalls_.clear();
        for (unsigned index = 0; index < animClips_.size(); ++index) {
            const auto& clip = animClips_[index];
            if (clip.state[0] == '@' && find(clip.owner)) animPlays_.push_back({clip.owner, index, 0, true});
        }
        for (auto& platform : dreamPlatforms_)
            if ((platform.flags & 1u) && activeInHierarchy(platform.owner)) showDreamPlatform(platform, true);
        twoColliders_.clear(); boxSwitch_ = {};
        delayedSends_.clear(); layerBitsReady_ = false; circles_ = circlesInit_;
        // SendEnemyMessageTrigger (decompiled): Start reads its enemy_message FSM's Event and disables that FSM; the
        // component then sends Event to the FSMs of every enemy collider staying in its trigger, once per FixedUpdate
        // (OnTriggerStay2D with enteredEnemies cleared each FixedUpdate).
        msgTriggers_.clear();
        for (const auto& o : objects_) {
            if (!o.enemyMessageTrigger()) continue;
            const char* ev = nullptr;
            if (FsmInstance* m = fsm(o.owner, "enemy_message"))
                if (const auto* v = m->variable("Event"); v && v->type == 's') ev = m->stringOf(v->i);
            disable(o.owner);
            if (!ev || !*ev) continue;
            msgTriggers_.push_back({o.owner, ev});
            if (!contact(o.owner)) contacts_.push_back({o.owner, {}, {}});
        }
        // An FSM stopped by DestroySelf in an earlier visit runs again: the room starts from its saved state.
        itemMsg_.tute = false; itemMsg_.started = -1;  // a message of the room left behind is gone with it
        for (auto& s : slots_) {
            s->started = s->saved = false;
            s->activatorBlocked = false;
            s->fsm.resetVariables();
            s->variablesInitialized = true;
        }
        for (auto& activator : fsmActivators_) {
            activator.active = false;
            activator.next = 0;
            for (const auto slot : activator.slots) slots_[slot]->activatorBlocked = true;
        }
        std::vector<std::uint32_t> awakened;
        for (const auto& entry : lifecycle_) {
            if (!entry.targets || !activeInHierarchy(entry.owner)) continue;
            for (unsigned index = 0; index < entry.targets; ++index) {
                const auto target = awakenTargets_[entry.firstTarget + index];
                const auto* object = find(target);
                if (!object || object->active) continue;
                awakened.push_back(target);
                setActive(target, true);
            }
        }
        updateAnimationLifecycle(0);
        beforeEntry();
        for (const auto& src : sources_) awakeSource(src);
        for (auto& s : slots_) if (!s->started && runnable(*s)) begin(*s);
        for (const auto target : awakened) deactivateLifecycle(target);
    }
    bool inActiveRegion(std::uint32_t owner) {
        float cameraX, cameraY;
        const auto* object = find(owner);
        return object && activeInHierarchy(owner) && object->colliderOn && game_ && game_->cameraCenter(cameraX, cameraY) &&
               overlap(worldBox(*object), {cameraX - 25.f, cameraY - 17.5f, cameraX + 25.f, cameraY + 17.5f});
    }
    void activateFsmActivators() {
        for (auto& activator : fsmActivators_) {
            if (activator.next == activator.slots.size()) continue;
            if (!activator.active && inActiveRegion(activator.owner)) activator.active = true;
            if (!activator.active) continue;
            const unsigned count = activator.staggered ? std::min(activator.next + 1, unsigned(activator.slots.size()))
                                                       : unsigned(activator.slots.size());
            while (activator.next < count) {
                auto& slot = *slots_[activator.slots[activator.next++]];
                slot.activatorBlocked = false;
                if (!slot.started && runnable(slot)) begin(slot);
            }
        }
    }
    void update(float dt) {
        if (!game_) return;
        clock_ += dt;
        if (overlayEventDue_) { overlayEventDue_ = false; broadcast(overlayEvent_); }
        if (bossGateAt_ >= 0 && clock_ >= bossGateAt_) { bossGateAt_ = -1; endBossBattle(); }
        // Charm Tute Msg Down waits 1 s, then Regain Control? (Input false) goes to Destroy.
        if (itemMsg_.tute && itemMsg_.closed >= 0 && clock_ - itemMsg_.closed >= 1) {
            itemMsg_.tute = false; itemMsg_.started = -1; broadcast("SHOP REGION ACTIVE");
        }
        pressed_ = game_->pressed();
        { unsigned h = 0; const bool known = game_->heldButtons(h); released_ = known ? (held_ & ~h) : 0u; held_ = h; }
        activateFsmActivators();
        auto& listening = inputScratch_; listening.clear(); listening.swap(inputs_);
        for (auto& in : listening) {
            if (in.gen != in.slot->fsm.generation() || !runnable(*in.slot)) continue;
            inputs_.push_back(in); checkInput(*in.slot, in.p, in.button);
        }
        auto& menuListening = menuInputScratch_; menuListening.clear(); menuListening.swap(menuInputs_);
        for (auto& in : menuListening) {
            if (in.gen != in.slot->fsm.generation() || !runnable(*in.slot)) continue;
            menuInputs_.push_back(in); checkMenuInput(*in.slot, in.p);
        }
        for (auto& s : slots_) {
            // Most FSMs only wait for an event: nothing to run, so the walk up their parents is not needed either.
            if (s->started && s->fsm.idle()) { s->fsm.idleStep(dt); continue; }
            if (!runnable(*s)) continue;
            if (!s->started) { begin(*s); continue; }
            s->fsm.update(dt);
        }
        bindPoolClaims();
        for (auto* s : persistent_) persist(*s);
        // Clips the FSMs (re)started this step start now (Tk2dWatchAnimationEvents reads the time into the clip).
        if (clipsChanged_) {
            clipsChanged_ = false;
            for (auto& o : objects_) if (o.clipPlays != o.clipSeen) { o.clipSeen = o.clipPlays; o.clipStart = clock_; }
        }
        shake(dt);
        // Test trace: the first state changes of each run (frame, FSM, new state, event, hero Y); fixed size, no heap.
        ++frame_;
#if !defined(__PSP__) || defined(HKPSP_DIAG)
        for (std::size_t i = 0; i < slots_.size() && traced_ < trace_.size(); ++i) {
            auto& s = *slots_[i]; const unsigned st = s.fsm.stateIndex();
            if (s.traceState == st) continue;
            s.traceState = st;
            trace_[traced_++] = {frame_, unsigned(i), st, s.fsm.lastEvent(), game_->heroBox().bottom};
        }
#endif
        // Rigidbody2D of pooled prefab instances (Spore Bomb): Unity runs FixedUpdate (ChaseObjectV2, DecelerateV2)
        // every 0.02 s, then the physics step moves each body by its velocity (mass 1, no gravity, no damping).
        for (fixed_ += dt; fixed_ >= fixedStep; fixed_ -= fixedStep) {
            // WaveEffectControl.FixedUpdate (decompiled): accel *= .95, at least .5.
            for (auto& v : poolVisuals_) if ((v.flags & 128) && v.waveTimer >= 0) v.waveAccel = std::max(.5f, v.waveAccel * .95f);
            // PlayMakerFSM.FixedUpdate: OnFixedUpdate of the everyFrame actions that run there (FsmInstance::fixedRepeat).
            for (auto* s : fixedSlots_) if (s->fsm.hasFixedActions() && runnable(*s)) s->fsm.fixedUpdate(fixedStep);
            // SendEnemyMessageTrigger.OnTriggerStay2D: the last computed contacts (prev after the frame's swap).
            for (const auto& t : msgTriggers_) if (const Contact* c = contact(t.object)) for (auto go : c->prev) {
                sendTo(go, t.event);  // then SendWalkerGoInDirection for GO LEFT / GO RIGHT
                if (game_ && !std::strcmp(t.event, "GO LEFT")) game_->walkerGo(go, -1);
                else if (game_ && !std::strcmp(t.event, "GO RIGHT")) game_->walkerGo(go, 1);
            }
            // CheckTrackTriggerCount.OnFixedUpdate with everyFrame: successEvent while the count test holds.
            for (std::size_t i = 0; i < trackChecks_.size();) {
                auto& t = trackChecks_[i];
                if (t.gen != t.slot->fsm.generation() || !runnable(*t.slot)) { t = trackChecks_.back(); trackChecks_.pop_back(); continue; }
                if (trackTest(t.slot->fsm, t.go, t.p)) {
                    const int e = t.slot->fsm.eventId(t.p.get("successEvent"));
                    if (e >= 0) { defer(*t.slot, e, 0, false); t = trackChecks_.back(); trackChecks_.pop_back(); continue; }
                }
                ++i;
            }
            // ObjectJitter.OnFixedUpdate (decompiled DoTranslate): each fixed step, x / y / z read again from the FSM and
            // Random.Range(-x, x), Random.Range(-y, y), Random.Range(-z, z) drawn in that order (z is not drawn on screen,
            // its draw keeps the random sequence). allowMovement: transform.Translate(dx, dy, dz) in the default
            // Space.Self, i.e. position += rotation * (dx, dy, dz), turned by the world rotation and not scaled.
            auto& shaking = jitterScratch_; shaking.clear(); shaking.swap(jitters_);
            for (auto& j : shaking) {
                if (j.gen != j.slot->fsm.generation() || !runnable(*j.slot)) continue;
                const float jx = j.slot->fsm.num(j.p.get("x")), jy = j.slot->fsm.num(j.p.get("y")),
                            jz = j.slot->fsm.num(j.p.get("z"));
                float dx = range(-jx, jx), dy = range(-jy, jy), dz = range(-jz, jz);
                if (j.move) {
                    if (const Object* o = find(j.go)) rotateVector(eulerQuat(o->angleX, o->angleY, o->angle), dx, dy, dz);
                    float cx = 0, cy = 0; if (position(j.go, cx, cy)) place(j.go, cx + dx, cy + dy);
                } else if (j.local) {
                    const float lx = dx * j.psx, ly = dy * j.psy;  // localPosition offset through the parent's transform
                    place(j.go, j.sx + j.pc * lx - j.ps * ly, j.sy + j.ps * lx + j.pc * ly);
                } else place(j.go, j.sx + dx, j.sy + dy);  // position = start + jitter (world axes)
                jitters_.push_back(j);
            }
            auto& turning = motorScratch_; turning.clear(); turning.swap(motors_);
            for (auto& m : turning) {
                if (m.gen != m.slot->fsm.generation() || !runnable(*m.slot)) continue;
                drive(m); motors_.push_back(m);
            }
            auto& watching = sideScratch_; watching.clear(); watching.swap(sides_);
            for (auto& c : watching) {
                if (c.gen != c.slot->fsm.generation() || !runnable(*c.slot)) continue;
                Object* o = find(c.go);
                if (!o || o->destroyed) continue;
                if (o->external) { sides_.push_back(c); continue; }
                if (!o->driven) { watchSides(c, *o); sides_.push_back(c); continue; }
                o->vy += gravityY * o->gravity * fixedStep;
                // Half extents from the collider (scene bounds are world space at the serialized position).
                const float fromX = o->x, fromY = o->y;
                const bool box = o->box.right > o->box.left;
                const float ext[4] = {box ? o->box.top - o->initialY : 0, box ? o->box.right - o->initialX : 0,
                                      box ? o->initialY - o->box.bottom : 0, box ? o->initialX - o->box.left : 0};
                const float dir[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
                for (int k = 0; k < 4; ++k) {
                    const float v = dir[k][0] * o->vx + dir[k][1] * o->vy;  // speed towards that side
                    float hit = 0;
                    const float sx = o->x + dir[k][0] * (ext[k] - .01f), sy = o->y + dir[k][1] * (ext[k] - .01f);
                    const bool touch = v >= 0 && game_ && game_->terrainRay(sx, sy, dir[k][0], dir[k][1], v * fixedStep + .09f, hit);
                    if (touch) {
                        // Stop on the surface, as the body's collider would.
                        const float d = hit - .01f;
                        if (d < v * fixedStep) { o->x += dir[k][0] * d; o->y += dir[k][1] * d; if (dir[k][0]) o->vx = 0; else o->vy = 0; }
                        if (c.event[k] >= 0 && !(c.enter && c.touching[k])) {
                            contact2d(o->owner, -dir[k][0], -dir[k][1], o->x + dir[k][0] * ext[k], o->y + dir[k][1] * ext[k]);
                            defer(*c.slot, c.event[k], 0, false);
                        }
                    }
                    c.touching[k] = touch;
                    if (c.hit[k].valid()) c.slot->fsm.store(c.hit[k], touch ? 1.f : 0.f);
                }
                carryChildren(o->owner, fromX, fromY);
                sides_.push_back(c);
            }
            for (auto& r : recoils_) recoilStep(r, fixedStep);
            animStep(fixedStep);
            auto& buzzing = buzzScratch_; buzzing.clear(); buzzing.swap(buzzes_);
            for (auto& b : buzzing) {
                if (b.gen != b.slot->fsm.generation() || !runnable(*b.slot)) continue;
                if (auto* o = find(b.go)) if (!o->destroyed) buzz(b, *o);
                buzzes_.push_back(b);
            }
            auto& pushing = accelScratch_; pushing.clear(); pushing.swap(accels_);
            for (auto& a : pushing) {
                if (a.gen != a.slot->fsm.generation() || !runnable(*a.slot)) continue;
                if (auto* o = find(a.go); o && a.mode == 'f') o->angle = faceAngle(*o, a.offset);
                else if (o && a.mode == 't') fireAt(a.slot->fsm, *o, a);
                else if (o && a.mode == 'g') chaseGround(*o, a);
                else if (o && a.mode == 'd') faceDirection(*o, a, fixedStep);
                else if (o && a.mode == 'o') faceObject(*o, a);
                else if (o && a.mode == 'C') chaseObject(*o, a, fixedStep);
                else if (o && a.mode == 'D') distanceFly(*o, a);
                else if (o && a.mode == 'S') decelerate(*o, a);
                else if (o && a.mode == 'F') addForce(*o, a);
                else if (o && a.mode == 'X') decelerateXY(*o, a);
                else if (o && a.mode == 'W') walkLeftRight(*o, a, fixedStep);
                else if (o && a.mode == 'L') distanceFlySmooth(*o, a);
                else if (o && a.mode == 'Q') distanceWalk(*o, a, fixedStep);
                else if (o && a.mode == 'U') runAway(*o, a);
                else if (o && a.mode == 'Z') { lookAtSmooth(*o, a); ++revision_; }
                else if (o && a.mode == 'V') distanceFly(*o, a);
                else if (o && a.mode == 'R') { rotateTo(*o, a, fixedStep); ++revision_; }
                else if (o && a.mode == 'K') {
                    o->x = std::max(a.px - a.ax, std::min(a.px + a.ax, o->x)); o->y = std::max(a.py - a.ay, std::min(a.py + a.ay, o->y));
                    a.px = o->x; a.py = o->y; o->changed = true;
                }
                else if (o) {
                    const auto clamp = [](float v, float m) { return v < -m ? -m : v > m ? m : v; };
                    if (a.x) o->vx = clamp(o->vx + a.ax, a.mx);
                    if (a.y) o->vy = clamp(o->vy + a.ay, a.my);
                }
                accels_.push_back(a);
            }
            // AddTorque2d / SetAngularVelocity2d / SetVelocity2dIfFalse OnFixedUpdate (decompiled), before the physics step.
            auto& spinning = spinScratch_; spinning.clear(); spinning.swap(spins_);
            for (auto& sp : spinning) {
                if (sp.gen != sp.slot->fsm.generation() || !runnable(*sp.slot)) continue;
                spinAction(*sp.slot, sp.type, sp.p, true);
                spins_.push_back(sp);
            }
            for (auto& ball : grimmBalls_) {
                auto* projectile = find(ball.owner);
                if (!projectile || !projectile->active || projectile->destroyed || ball.shrink >= 0) continue;
                if (ball.elapsed >= 10.f) { ball.shrink = 0; continue; }
                queueForce(ball.owner, ball.force, 0);
                ball.elapsed += fixedStep;
                const float offset = ball.height * std::sin(1.570796327f * std::min(1.f, ball.elapsed / .7f));
                projectile->y += offset - ball.offset;
                ball.offset = offset;
            }
            for (const auto& q : forces_) if (Object* o = find(q.owner)) {
                const Body* bd = body(q.owner);
                const float mass = bd && bd->mass > 0 ? bd->mass : 1.f;
                o->vx += q.fx / mass * fixedStep; o->vy += q.fy / mass * fixedStep;
                if (!(o->flags & 128)) setDriven(*o);
            }
            forces_.clear();
            stepRubble();
            game_->stepTouchShakes(fixedStep);
            // A pooled copy's children follow its root (Transform hierarchy): the Falling Barrel's Dust Trail emitter
            // falls with it. Children with their own velocity move by it instead.
            auto& roots = poolRootScratch_; roots.clear();
            for (auto index : pooledIds_) {
                const auto& o = objects_[index];
                if (!o.parent && o.active && !o.destroyed) roots.push_back({o.owner, o.x, o.y});
            }
            stepFalls();
            stepCorpses();
            stepBodies();
            if (moversChanged_) {  // pooled copies and bodies an FSM has driven, in object order
                moversChanged_ = false; movers_.clear();
                for (unsigned i = 0; i < objects_.size(); ++i) if ((objects_[i].flags & 128) || objects_[i].driven) movers_.push_back(i);
            }
            for (std::size_t k = 0; k < movers_.size(); ++k) {
                auto& o = objects_[movers_[k]];
                if (o.external || !((o.flags & 128) || o.driven) || !o.active || o.destroyed || (o.vx == 0 && o.vy == 0)) continue;
                if (o.driven) {
                    // Transform children keep their local position (the talk area of Hornet's corpse, thrown on her death).
                    // The children of a pooled copy's root move with it below (roots), not here as well: Hornet's corpse from
                    // her prefab left its talk area 3.4 units behind the gate, and the room never opened.
                    const float fromX = o.x, fromY = o.y;
                    place(o.owner, o.x + o.vx * fixedStep, o.y + o.vy * fixedStep);
                    if (!(o.flags & 128) || o.parent) carryChildren(o.owner, fromX, fromY);
                    continue;
                }
                if (const Fall* fb = fallOf(o.owner); fb && fb->type == 0) continue;  // a dynamic body: stepFalls moved it
                o.x += o.vx * fixedStep; o.y += o.vy * fixedStep;
            }
            for (const auto& r : roots) {
                const Object* o = find(r.owner);
                if (!o || (o->x == r.x && o->y == r.y)) continue;
                const float dx = o->x - r.x, dy = o->y - r.y;
                refreshHierarchy();
                carryPooledChildren(r.owner, dx, dy);
            }
            stepWalkAreas();
            stepConveyorZones();
            stepConveyorPassengers(fixedStep);
            stepSlopePlatforms();
            stepDropPlatforms();
            stepLiftPlatforms();
            stepFlipPlatforms();
            stepCentipedes();
            stepMovingDamage();
            stepBridges();
            stepEntryTriggers();
            stepDreamDetectors();
            stepDreamPlatforms();
        }
        for (const auto owner : boundsLifecycle_) {
            const auto* object = find(owner);
            if (object && object->y < -1.f && activeInHierarchy(owner)) deactivateLifecycle(owner);
        }
        updateAnimationLifecycle(dt);
        // Scratch vectors swap in and out so their capacity survives: moving the members away freed and
        // reallocated them every tick (heap traffic measured as ~0.2 ms/frame in PPSSPP, Fungus3_02).
        if (!heroWaits_.empty() && game_ && game_->heroInPosition()) {
            for (auto& w : heroWaits_) if (w.gen == w.slot->fsm.generation()) deferred_.push_back(w);
            heroWaits_.clear();
        }
        for (std::size_t index = 0; index < grimmBalls_.size();) {
            auto& ball = grimmBalls_[index];
            auto* projectile = find(ball.owner);
            if (projectile && projectile->active && !projectile->destroyed) {
                if (ball.shrink < 0 && std::find(terrainEnter_.begin(), terrainEnter_.end(), ball.owner) != terrainEnter_.end())
                    ball.shrink = 0;
                if (ball.shrink < 0) { ++index; continue; }
                projectile->colliderOn = false;
                projectile->vx *= .85f; projectile->vy *= .85f;
                ball.shrink += dt;
                projectile->scaleX = projectile->scaleY = std::max(0.f, 1.f - 2.f * ball.shrink);
                projectile->changed = true;
                if (ball.shrink < .5f) { ++index; continue; }
                recycle(ball.owner);
            }
            grimmBalls_[index] = grimmBalls_.back(); grimmBalls_.pop_back();
        }
        auto& due = dueScratch_; due.clear(); due.swap(deferred_);
        for (auto& d : due) {
            if (d.gen != d.slot->fsm.generation() || !runnable(*d.slot)) continue;
            if (d.animator) {
                const auto* actor = find(d.animator);
                if (!actor || actor->clipPaused || actor->clipPlays != d.play) continue;
            }
            if (d.mecanim) {
                if (!d.waited) { d.waited = true; deferred_.push_back(d); continue; }
                const auto playing = std::find_if(animPlays_.begin(), animPlays_.end(),
                    [&d](const AnimPlay& play) { return play.owner == d.mecanim; });
                if (playing == animPlays_.end()) continue;
                d.time = animClips_[playing->clip].length;
                d.mecanim = 0;
            } else d.time -= dt;
            if (d.time > 0) { deferred_.push_back(d); continue; }
            const char* e = d.event >= 0 ? table_->string(unsigned(d.event)) : nullptr;
            if (d.pending) d.slot->fsm.finishAction(e);
            else if (e) d.slot->fsm.sendId(d.event);
        }
        // Delayed SendEvent / SendEventByName(V2): PlayMaker drops these when the state generation changes.
        for (std::size_t i = 0; i < delayedSends_.size();) {
            if (delayedSends_[i].gen != delayedSends_[i].slot->fsm.generation() || !runnable(*delayedSends_[i].slot)) {
                delayedSends_[i] = delayedSends_.back(); delayedSends_.pop_back(); continue;
            }
            delayedSends_[i].time -= dt;
            if (delayedSends_[i].time > 0) { ++i; continue; }
            const DelayedSend d = delayedSends_[i];
            delayedSends_[i] = delayedSends_.back(); delayedSends_.pop_back();
            if (d.target == 0) d.slot->fsm.send(d.event.c_str());
            else deliver(d.slot->fsm, d.event.c_str(), d.target, d.go, d.children, d.named ? d.fsmName.c_str() : nullptr, d.excludeSelf);
            if (d.finish && d.gen == d.slot->fsm.generation()) d.slot->fsm.finishAction(nullptr);
        }
        auto& ticking = repeatScratch_; ticking.clear(); ticking.swap(repeats_);
        for (auto& r : ticking) {
            if (r.gen != r.slot->fsm.generation()) continue;
            if (!runnable(*r.slot)) { repeats_.push_back(r); continue; }
            r.timer += dt;
            if (r.timer >= r.frequency) { r.timer = 0; action(*r.slot, r.type, r.p); }
            if (r.gen == r.slot->fsm.generation()) repeats_.push_back(r);
        }
        auto& moving = tweenScratch_; moving.clear(); moving.swap(tweens_);
        for (auto& w : moving) {
            const bool same = w.gen == w.slot->fsm.generation();
            if (!same && w.stopOnExit) continue;
            w.t += dt;
            if (w.t < 0) { tweens_.push_back(w); continue; }
            const float k = w.time > 0 && w.t < w.time ? w.t / w.time : 1;
            if (w.fade) { if (auto* o = find(w.go)) { o->alpha = w.fx + (w.tx - w.fx) * k; o->changed = true; ++revision_; } }
            else place(w.go, w.fx + (w.tx - w.fx) * k, w.fy + (w.ty - w.fy) * k);
            if (k < 1) { tweens_.push_back(w); continue; }
            if (same && !w.detached) w.slot->fsm.finishAction(w.finish);
        }
        auto& scaling = scaleTweenScratch_; scaling.clear(); scaling.swap(scaleTweens_);
        for (auto& w : scaling) {
            const bool same = w.gen == w.slot->fsm.generation();
            if (!same && w.stopOnExit) continue;
            Object* o = find(w.go);
            if (!o || o->destroyed) continue;
            w.t += dt;
            if (w.t < 0) { scaleTweens_.push_back(w); continue; }
            float k = w.time > 0 ? w.t / w.time : 1.f;
            bool done = false;
            if (k >= 1) {
                if (w.loop == 0) { k = 1; done = true; }
                else {
                    const float cycles = std::floor(k);
                    k -= cycles;
                    if (w.loop == 2 && (int(cycles) & 1)) w.back = !w.back;  // ping-pong turns round each period
                    w.t -= cycles * w.time;
                }
            }
            const float e = w.back ? 1.f - k : k;
            if (w.angle) {
                o->angleX = easeCurve(w.ease, w.fx, w.tx, e); o->angleY = easeCurve(w.ease, w.fy, w.ty, e);
                o->angle = w.base + easeCurve(w.ease, w.fz, w.tz, e);
            } else { o->scaleX = easeCurve(w.ease, w.fx, w.tx, e); o->scaleY = easeCurve(w.ease, w.fy, w.ty, e); }
            o->changed = true; ++revision_;
            if (!done) { scaleTweens_.push_back(w); continue; }
            if (same && !w.keep) { if (w.finish >= 0) defer(*w.slot, w.finish, 0, true); else w.slot->fsm.finishAction(nullptr); }
        }
        // EaseColor (linear, easeType 21 in the temple; other curves taken as linear) and ColorInterpolate (decompiled:
        // n colours over time, Color.Lerp between the two around (n - 1) t / time): r, g, b, a of a colour variable.
        auto& easing = colorEaseScratch_; easing.clear(); easing.swap(colorEases_);
        for (auto& c : easing) {
            if (c.gen != c.slot->fsm.generation()) continue;
            c.t += dt; const float k = c.time > 0 && c.t < c.time ? c.t / c.time : 1;
            Rgba x = lerp(c.from, c.to, k);
            if (c.count > 2 && k < 1) {
                const float u = float(c.count - 1) * k; const unsigned i = unsigned(u);
                x = lerp(colorOf(c.slot->fsm, c.list.at(i), {}), colorOf(c.slot->fsm, c.list.at(i + 1 < c.count ? i + 1 : i), {}), u - float(i));
            }
            writeColor(c.slot->fsm, c.var, x);
            if (k < 1) colorEases_.push_back(c);
            else c.slot->fsm.finishAction(c.finish);
        }
        // LerpTk2dSpriteColor.OnUpdate: StateTime advanced by this frame, then DoAction [H: PlayMaker adds deltaTime to
        // StateTime before the state's OnUpdate].
        auto& lerping = spriteLerpScratch_; lerping.clear(); lerping.swap(spriteLerps_);
        for (auto& l : lerping) {
            if (l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            l.t += dt;
            if (spriteLerpStep(l)) l.slot->fsm.finishAction(nullptr); else spriteLerps_.push_back(l);
        }
        // EaseFloat (decompiled EaseFsmAction.OnUpdate + EaseFloat.OnUpdate), one Update per frame.
        auto& floating = floatEaseScratch_; floating.clear(); floating.swap(floatEases_);
        for (auto& e : floating) {
            if (e.gen != e.slot->fsm.generation() || !runnable(*e.slot)) continue;
            bool threw = false;
            if (e.start && !e.running) {
                if (e.delay >= 0) e.delay -= dt;  // realTime: the PSP has no time scale, so real and scaled time agree
                else { e.running = true; e.start = false; }
            }
            if (e.running && !e.finished) {
                e.run += e.hasSpeed ? dt * e.speed : dt;
                const float pct = e.reverse ? 1.f - e.run / e.time : e.run / e.time;
                if (e.reverse ? pct > 0.f : pct < 1.f) {
                    // easeType punch has no SetEasingFunction case: ease stays null and the call throws, ending
                    // this OnUpdate before EaseFloat writes (the action never finishes while it is in range).
                    if (e.ease >= 0 && e.ease <= 27) e.result = easeCurve(e.ease, e.from, e.to, pct); else threw = true;
                } else { e.finishAct = e.finished = true; e.running = false; }
            }
            if (!threw) {
                if (e.hasVar && e.running) e.slot->fsm.store(e.var, e.result);
                if (e.finishNext) { e.slot->fsm.finishAction(e.finish); continue; }
                if (e.finishAct) { if (e.hasVar) e.slot->fsm.store(e.var, e.reverse ? e.from : e.to); e.finishNext = true; }
            }
            floatEases_.push_back(e);
        }
        // PlayParticleEmitterInState OnExit: its state has left (generation moved) -> Stop.
        // AudioPlayInState.OnExit: AudioSource.Stop.
        for (std::size_t i = 0; i < audioInState_.size();) {
            if (audioInState_[i].gen != audioInState_[i].slot->fsm.generation()) {
                fsmAudio().stop(audioInState_[i].go);
                audioInState_[i] = audioInState_.back(); audioInState_.pop_back();
            } else ++i;
        }
        for (std::size_t i = 0; i < delayedPlays_.size();) {
            auto& d = delayedPlays_[i];
            if (d.gen != d.slot->fsm.generation()) { delayedPlays_[i] = delayedPlays_.back(); delayedPlays_.pop_back(); continue; }
            d.time -= dt;
            if (d.time > 0) { ++i; continue; }
            const DelayedPlay x = d; delayedPlays_[i] = delayedPlays_.back(); delayedPlays_.pop_back();
            playNow_ = true; action(*x.slot, x.type, x.p); playNow_ = false;
            if (x.gen == x.slot->fsm.generation()) x.slot->fsm.finishAction(nullptr);
        }
        for (std::size_t i = 0; i < audioWaits_.size();) {
            auto& w = audioWaits_[i];
            if (w.gen != w.slot->fsm.generation()) { audioWaits_[i] = audioWaits_.back(); audioWaits_.pop_back(); continue; }
            if (!w.checked) { w.checked = true; ++i; continue; }
            if (fsmAudio().playing(w.go)) { ++i; continue; }
            const AudioWait d = w; audioWaits_[i] = audioWaits_.back(); audioWaits_.pop_back();
            if (d.event >= 0) defer(*d.slot, d.event, 0, true); else d.slot->fsm.finishAction(nullptr);
        }
        // ForceHeroFootstepSound.OnExit with endOnStateExit: ForceFootstepSound = None.
        for (std::size_t i = 0; i < footsteps_.size();) {
            if (footsteps_[i].gen != footsteps_[i].slot->fsm.generation()) {
                if (game_) game_->forceFootstepSound(0);
                footsteps_[i] = footsteps_.back(); footsteps_.pop_back();
            } else ++i;
        }
        for (std::size_t i = 0; i < inState_.size();) {
            if (inState_[i].gen != inState_[i].slot->fsm.generation()) { particles_.stop(inState_[i].go); inState_[i] = inState_.back(); inState_.pop_back(); }
            else ++i;
        }
        if (!particles_.empty()) {
            // Each emitter follows its owner and stops when the owner leaves the hierarchy; set in place rather than
            // through place()/stop(), which search the emitters by owner (58 emitters in Waterways_02). An emitter that
            // is not playing has nothing to stop, so only playing ones walk the parent chain.
            for (const auto index : particles_.running()) {
                auto& em = particles_.emitters()[index];
                if (em.trigger || !em.playing) continue;  // up to 218 emitters a room, a few play; Emit(n) places its own
                float px = 0, py = 0;
                if (position(em.owner, px, py)) { em.x = px; em.y = py; }
                if (em.shape == 4) if (const auto* owner = find(em.owner)) {
                    const auto rotation = eulerQuat(owner->angleX, owner->angleY, owner->angle);
                    float ux = 1, uy = 0, uz = 0, vx = 0, vy = 1, vz = 0, wx = 0, wy = 0, wz = 1;
                    rotateVector(rotation, ux, uy, uz);
                    rotateVector(rotation, vx, vy, vz);
                    rotateVector(rotation, wx, wy, wz);
                    em.cone = {ux, uy, vx, vy, wx, wy};
                }
                if (!activeInHierarchy(em.owner)) em.playing = false;
            }
            particles_.terrainCtx = game_;
            particles_.terrain = [](void* g, float x, float y, float dx, float dy, float len, float& hit) {
                return static_cast<RoomFsmGame*>(g)->terrainRay(x, y, dx, dy, len, hit);
            };
            for (auto& entry : particleLifecycle_) {
                if (!entry.activated && (entry.emitter->playing || entry.emitter->liveCount) &&
                    activeInHierarchy(entry.owner)) entry.activated = true;
            }
            particles_.update(dt);
            for (auto& entry : particleLifecycle_) {
                if (entry.activated && !entry.emitter->playing && !entry.emitter->liveCount && activeInHierarchy(entry.owner)) {
                    if (entry.recycle) destroy(entry.owner);
                    else deactivateLifecycle(entry.owner);
                }
            }
        }
        stepPoolEffects(dt);
        // SetMaterialColor everyFrame on the HUD Blanker follows its colour variable while that state runs.
        if (blankerVar_ >= 0) { if (blankerSlot_ && blankerGen_ == blankerSlot_->fsm.generation()) blanker_ = readColor(blankerSlot_->fsm, blankerVar_, {1, 1, 1, blanker_}).a; else blankerVar_ = -1; }
        // WaveEffectControl (decompiled): OnEnable timer 0, accel = accelStart; Update timer += dt * accel, alpha =
        // 1 - timer; FixedUpdate accel *= .95 (min .5); timer > 1 -> SetActive(false) (doNotRecycle). The PSP draws
        // the baked wave at full alpha until then (the growth and fade are not drawn).
        constexpr bool sparseWaves = true;
        const auto waveCount = sparseWaves ? waveIds_.size() : objects_.size();
        for (std::size_t k = 0; k < waveCount; ++k) {
            auto& o = objects_[sparseWaves ? waveIds_[k] : k];
            if (!(o.flags & 64)) continue;
            if (!o.active || o.destroyed) { o.waveTimer = -1; continue; }
            if (o.waveTimer < 0) { o.waveTimer = 0; o.waveAccel = o.waveAccelStart; }
            o.waveTimer += dt * o.waveAccel;
            o.waveAccel = std::max(.5f, o.waveAccel * std::pow(.95f, dt / .02f));
            o.alpha = std::max(0.f, 1 - o.waveTimer);
            if (o.waveTimer > 1) { setActive(o.owner, false); o.waveTimer = -1; }
        }
        auto& heard = heardScratch_; heard.clear(); heard.swap(listeners_);
        if (!contacts_.empty() && game_) {
            const unsigned n = game_->enemyBodies(enemyBodies_.data(), unsigned(enemyBodies_.size()));
            for (unsigned i = 0; i < n; ++i) enemyLayers_[i] = layerOf(enemyBodies_[i].owner);  // once per step, not per pair
            for (auto& c : contacts_) touching(c, n);
        }
        for (auto& l : heard) {
            if (l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            if (l.enemies) { listeners_.push_back(std::move(l)); continue; }  // dispatched per contact below
            bool fire = false;
            if (l.kind == Listener::Button) fire = (pressed_ & l.button) != 0;
            else if (l.kind == Listener::Nail) fire = false;  // fired by nailHit
            else if (l.kind == Listener::DreamNail) fire = false;  // fired by dreamNailHit (a Dream Nail swing), not by leaving the box
            // OnTriggerEnter2D with the terrain: the body's fall reached it this step (stepFalls).
            else if (l.kind == Listener::Terrain) fire = std::find(terrainEnter_.begin(), terrainEnter_.end(), l.object) != terrainEnter_.end();
            else {
                if (l.awaitingPlacement && (dt <= 0 || !game_->heroInPosition())) {
                    listeners_.push_back(l);
                    continue;
                }
                const bool in = heroInside(l.object);
                fire = l.kind == Listener::Stay ? in : l.kind == Listener::Enter ? in && !l.inside : !in && l.inside;
                if (l.awaitingPlacement && fire) {
                    defer(*l.slot, l.event, 0, false);
                    fire = false;
                }
                l.awaitingPlacement = false;
                l.inside = in;
            }
            listeners_.push_back(l);
            if (fire && l.forward) sendTo(l.forward, l.forwardGo, l.forwardChildren, l.forwardFsm);
            else if (fire && l.gen == l.slot->fsm.generation()) l.slot->fsm.sendId(l.event);
        }
        enemyCallbacks();
        terrainEnter_.clear();
        for (auto& c : contacts_) c.prev.swap(c.now);
        applyPendingDestroys();
    }
    // The conversation the FSM started has ended (DialogueManager CONVO_FINISH).
    void conversationFinished() { Slot* s = convo_; convo_ = nullptr; if (s) s->fsm.send("CONVO_FINISH"); }
    // The yes/no box sends YES or NO to its Requester, the FSM that started the conversation (Dialogue Page Control).
    void conversationAnswer(bool yes) { Slot* s = convo_; convo_ = nullptr; ynCost_ = 0; if (s) s->fsm.send(yes ? "YES" : "NO"); }
    int ynCost() const { return ynCost_; }
    void itemMessageFinished() { broadcast("GET ITEM MSG END"); }
    // Objects the game runs natively (enemies): their FSMs stay off so the two never fight over the same object.
    // FSMs on the object's children stay off too (each Roller's Bouncer followed it every frame).
    void disable(std::uint32_t owner) {
        if (std::find(disabled_.begin(), disabled_.end(), owner) == disabled_.end()) disabled_.push_back(owner);
        // Walks the loaded table (initial_): the game disables objects before start() copies it.
        for (auto& s : slots_) {
            if (s->blocked) continue;
            int i = s->objectIndex;
            bool under = s->fsm.owner() == owner;
            for (int depth = 0; !under && i >= 0 && depth < 64; ++depth) {
                under = initial_[std::size_t(i)].owner == owner;
                i = initial_[std::size_t(i)].parentIndex;
            }
            s->blocked = under;
        }
    }
    // The object's C# component switched it off at scene start: the table starts with it inactive, like Awake in the
    // original (an FSM may activate it again).
    void deactivateAtStart(std::uint32_t owner) { for (auto& o : initial_) if (o.owner == owner) o.active = false; }
    bool disabled(std::uint32_t owner) const { return std::find(disabled_.begin(), disabled_.end(), owner) != disabled_.end(); }
    bool disabledInHierarchy(std::uint32_t owner) const {
        if (disabled(owner)) return true;
        const int found = initial_.findOwner(owner);
        if (found < 0) return false;
        for (int index = initial_[std::size_t(found)].parentIndex, depth = 0; index >= 0 && depth < 64; ++depth) {
            const auto& parent = initial_[std::size_t(index)];
            if (disabled(parent.owner)) return true;
            index = parent.parentIndex;
        }
        return false;
    }
    // LineOfSightDetector.CanSeeHero and AlertRange.IsHeroInRange of an object (Walker turns to face the hero).
    bool seesHero(std::uint32_t go) { return canSeeHero(go); }
    // An event to every FSM on the objects with this name (e.g. KILLED to Battle Scene from the game's own enemy).
    void sendToObject(const char* name, const char* event) {
        for (auto& s : slots_) {
            const Object* o = find(s->fsm.owner());
            if (o && s->started && runnable(*s) && !std::strcmp(o->name, name)) s->fsm.send(event);
        }
    }
    // HealthManager.battleScene (SetBattleScene): an enemy counted by an arena's Battle Control. HealthManager.Die
    // decrements that FSM's Battle Enemies once (notifiedBattleScene); the arena's IntCompare then sends END.
    struct BattleLink { std::uint32_t enemy = 0, scene = 0; bool notified = false; };
    // An enemy created by CreateObject from the room's pooled copies. The FSM holds a handle; the enemy takes a copy only
    // when it is active (a Colosseum cage creates its enemy at room entry and activates it waves later), and the copy is
    // free again after its death. With every copy alive the enemy waits for the next free one.
    struct PoolClaim {
        std::uint32_t handle = 0, path = 0, owner = 0, battleScene = 0, spawner = 0;
        const char* asset = nullptr;
        int geoSmall = 0, geoMedium = 0, geoLarge = 0;
        float x = 0, y = 0, angleX = 0, angleY = 0, angleZ = 0;
        bool hasSmall = false, hasMedium = false, hasLarge = false, parked = false, done = false;
    };
    static constexpr std::uint32_t claimBase = 0x20000000u, claimMask = 0xf0000000u;
    const std::vector<BattleLink>& battleLinks() const { return battleLinks_; }
    bool hasBossScene() const { return bossSceneWait_ >= 0.f; }
    float bossSceneWait() const { return bossSceneWait_; }
    template<class IsDead> bool allBossesDead(IsDead isDead) const {
        return !bossOwners_.empty() && std::all_of(bossOwners_.begin(), bossOwners_.end(), isDead);
    }
    void linkBattle(std::uint32_t enemy, std::uint32_t scene) {
        if (auto* claim = poolClaim(enemy)) {
            claim->battleScene = scene;
            if (!claim->owner) return;
            enemy = claim->owner;
        }
        for (auto& l : battleLinks_) if (l.enemy == enemy && !(l.scene & killedLink)) { l.scene = scene; l.notified = false; return; }
        battleLinks_.push_back({enemy, scene, false});
    }
    // scene with killedLink set: health_manager_enemy "Send KILLED to" (tools/psp/export_room_health.py KILLED_LINK).
    static constexpr std::uint32_t killedLink = 0x80000000u;
    // Stand-in for a missing boss corpse (Mawlek, Hive Knight: BATTLE END; Traitor Lord, Nosk: BOSS DEATH; Hornet 1, whose room has no battle
    // scene: BG OPEN to the gates).
    void endBossBattle() {
        bool taken = false, scene = false;
        for (auto& s : slots_) {
            const Object* o = find(s->fsm.owner());
            if (!o || !s->started || !runnable(*s)) continue;
            const bool battle = !std::strncmp(o->name, "Battle Scene", 12) || !std::strncmp(o->name, "Battle Control", 14);
            scene = scene || battle;
            taken = s->fsm.send("BATTLE END") || taken;
            // The corpses of the Traitor Lord, Nosk and Uumuu tell the battle scene BOSS DEATH instead.
            if (battle) taken = s->fsm.send("BOSS DEATH") || taken;
        }
        if (!taken && !scene) broadcast("BG OPEN");
    }
    // The same corpse standing in the room itself, switched off (Hornet Sentinel). Its parts have their own places,
    // which room data exported before 2026-12-26 lost for a prefab's parts: her talk area lay below the Knight.
    std::uint32_t placedTwin(std::uint32_t corpse) const {
        const auto* copy = loadedObject(corpse);
        if (copy) for (const auto& o : initial_)
            if (!o.parent && o.owner < 60000 && !o.active && !std::strncmp(o.name, "Corpse ", 7) && !std::strcmp(o.name, copy->name))
                return o.owner;
        return corpse;
    }
    // Room data without corpse links, whose boss scene holds the corpse itself, switched off (Hornet Sentinel: her
    // corpse talks, leaves and opens the gates): the boss leaves that corpse where it died.
    bool placedCorpse(std::uint32_t enemy) {
        const Object* boss = find(enemy);
        const Authored* corpse = nullptr;
        for (const auto& o : initial_) {
            if (o.parent || o.owner >= 60000 || o.active || std::strncmp(o.name, "Corpse ", 7)) continue;
            if (corpse) return false;
            corpse = &o;
        }
        if (!boss || !corpse || activeInHierarchy(corpse->owner)) return false;
        respawn(corpse->owner, true, boss->x, boss->y, true, 0);
        return true;
    }
    void enemyKilled(std::uint32_t enemy) {
        enemy = resolvedOwner(enemy);
        // A native enemy's room object goes with it (HealthManager.Die destroys it): an arena that counts its
        // children (Waterways_09 Battle Control Check: GetChildCount) sees one fewer.
        // The corpses of these bosses end the battle; a room exported without the corpse still has to open its gates.
        if (const auto* source = loadedObject(enemy); source && source->hp >= 200 &&
            std::none_of(corpseLinks_.begin(), corpseLinks_.end(), [&](const CorpseLink& link) { return link.enemy == enemy; }) &&
            !placedCorpse(enemy))
            bossGateAt_ = clock_ + 2;
        if (auto* o = find(enemy); o && !o->destroyed) { o->dead = true; setActive(enemy, false); o->destroyed = true; hierarchyChanged(); o->changed = true; ++revision_; }
        for (auto& l : battleLinks_) {
            if (l.enemy != enemy || l.notified) continue;
            l.notified = true;
            if (l.scene & killedLink) { l.notified = true; sendTo("KILLED", l.scene & ~killedLink, false, nullptr); continue; }
            if (auto* v = remote(l.scene, "Battle Control", "Battle Enemies")) --v->i;
            // Older room data dropped the KILLED target of an enemy that also has a battle scene (Enraged Guardian).
            else if (std::none_of(battleLinks_.begin(), battleLinks_.end(), [&](const BattleLink& k) {
                         return k.enemy == enemy && (k.scene & killedLink); }))
                sendTo("KILLED", l.scene, false, nullptr);
        }
    }
    bool playEnemyDeath(std::uint32_t owner, float x, float y) {
        bool started = false;
        const bool freeze = particles_.playDeath(owner, x, y, &started);
        float cameraX = 0, cameraY = 0;
        if (const auto* object = started && game_ ? find(owner) : nullptr;
            object && game_->cameraCenter(cameraX, cameraY) &&
            onScreen(*object, cameraX - (x - object->x), cameraY - (y - object->y), 0))
            game_->cameraParentEvent("EnemyKillShake");
        return freeze;
    }
    std::vector<BattleLink> battleLinks_, initialBattle_;
    std::vector<PoolClaim> poolClaims_;
    double bossGateAt_ = -1;
    std::vector<std::uint32_t> bossOwners_;
    float bossSceneWait_ = -1.f;
    // The FSMs of one object, in table order. The room's slots and their owners are fixed after load(), so per-object
    // questions (several per enemy and tick) need not visit every slot of the room: on the console each visit is a
    // cache miss.
    const std::vector<Slot*>& slotsOf(std::uint32_t owner) const {
        static const std::vector<Slot*> none;
        const auto it = slotsByOwner_.find(owner);
        return it == slotsByOwner_.end() ? none : it->second;
    }
    // An event to one FSM by its owner object id and FSM name (HeroController -> ProxyFSM, Charm Effects / Thorn
    // Counter, Blocker Shield / Control on the Knight). Works without a room object table.
    bool sendToFsm(std::uint32_t owner, const char* fsmName, const char* event) {
        bool sent = false;
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && runnable(*s) && !std::strcmp(s->fsm.name(), fsmName)) {
                if (!s->started) begin(*s);
                sent = s->fsm.send(event) || sent;
            }
        return sent;
    }
    // Some loaded FSM has this name (a native owner of the same object yields to it: Fungus2_04 Mantis Gate).
    bool hasFsmNamed(const char* fsmName) const {
        for (const auto& s : slots_) if (!std::strcmp(s->fsm.name(), fsmName)) return true;
        return false;
    }
    const char* stateOf(std::uint32_t owner, const char* fsmName) const {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && !std::strcmp(s->fsm.name(), fsmName)) return s->fsm.state();
        return nullptr;
    }
    // Entries of a state of the owner's FSM (fsmName null: its first FSM, as state()): FsmInstance::entries.
    unsigned entries(std::uint32_t owner, const char* fsmName, const char* stateName) const {
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && (!fsmName || !std::strcmp(s->fsm.name(), fsmName))) return s->fsm.entries(stateName);
        return 0;
    }
    // Runs one FSM of `owner` from its start state until it first waits, on a fresh copy of the object, then holds it:
    // the entry states of a prefab the game itself spawns and moves (the Knight's Fireball: Fireball Control / Set
    // Damage sets damages_enemy damageDealt and the scale from equippedCharm_19). False when there is no such FSM.
    bool runEntry(std::uint32_t owner, const char* fsmName) {
        Slot* hit = nullptr;
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && !std::strcmp(s->fsm.name(), fsmName)) hit = s;
        const int k = indexOf(initial_, owner);
        if (!hit || k < 0 || objects_.size() != initial_.size()) return false;
        objects_[std::size_t(k)] = Object(initial_[std::size_t(k)]);
        hit->blocked = false; hit->variablesInitialized = false; begin(*hit); hit->blocked = true;
        return true;
    }
    void collectSlotTree(std::uint32_t owner, std::vector<std::pair<Slot*, bool>>& affected) {
        const auto it = slotsByOwner_.find(owner);
        if (it != slotsByOwner_.end())
            for (auto* slot : it->second) affected.push_back({slot, activeInHierarchy(slot->fsm.owner())});
        const auto under = below(owner);
        for (std::size_t i = 0; i < objects_.size(); ++i)
            if (under.parentIs(i) && !objects_[i].destroyed) collectSlotTree(objects_[i].owner, affected);
    }
    void collectObjectTree(std::uint32_t owner, std::vector<std::uint32_t>& targets) const {
        targets.push_back(owner);
        const auto under = below(owner);
        for (std::size_t i = 0; i < objects_.size(); ++i)
            if (under.parentIs(i) && !objects_[i].destroyed) collectObjectTree(objects_[i].owner, targets);
    }
    void activateFromAction(Slot& slot, std::uint32_t owner, bool on, bool recursive, bool resetOnExit) {
        if (!owner) return;
        std::vector<std::uint32_t> targets;
        if (recursive) collectObjectTree(owner, targets); else targets.push_back(owner);
        for (const auto target : targets) {
            if (resetOnExit) {
                const auto* object = find(target);
                const bool recorded = std::any_of(activationResets_.begin(), activationResets_.end(),
                    [&](const ActivationReset& entry) { return entry.slot == &slot && entry.owner == target; });
                if (object && !recorded) activationResets_.push_back({&slot, target, object->active});
            }
            setActive(target, on);
        }
    }
    // GameObject.SetActive from the game's own code (GameCameras.StartScene switches HudCamera on in gameplay scenes).
    // AudioSource.playOnAwake at room entry: only with its GameObject active in the hierarchy.
    template <class S> void awakeSource(const S& src) {
        if (!src.playOnAwake || centipedeAudioIndex(src.owner) < centipedes_.size() || fsmAudio().playing(src.owner)) return;
        const Object* object = find(src.owner);
        if (!object || !activeInHierarchy(src.owner) || object->destroyed) return;
        float x = 0, y = 0;
        const bool at = position(src.owner, x, y);
        if (!fsmAudio().play({src.asset, src.pathId}, src.owner, src.volume, 1.f, src.loop, false, x, y, at)) ++audioMisses_;
    }
    void setActive(std::uint32_t owner, bool on) {
        auto* o = find(owner);
        if (!o) return;
        if (o->active == on) return;
        // Each affected FSM by (owner, index among that owner's FSMs): an owner with several FSMs (Battle Control
        // and its siblings) must address each of them, and an index survives slot destruction during DISABLE.
        struct Affected { std::uint32_t owner; std::size_t index; bool was; };
        std::vector<Affected> affected;
        std::vector<std::pair<Slot*, bool>> collected;
        collectSlotTree(owner, collected);
        affected.reserve(collected.size());
        for (const auto& entry : collected) {
            const std::uint32_t id = entry.first->fsm.owner();
            std::size_t index = 0;
            if (auto it = slotsByOwner_.find(id); it != slotsByOwner_.end())
                for (std::size_t k = 0; k < it->second.size(); ++k) if (it->second[k] == entry.first) { index = k; break; }
            affected.push_back({id, index, entry.second});
        }
        const auto slotOf = [this](const Affected& a) -> Slot* {
            auto it = slotsByOwner_.find(a.owner);
            if (it == slotsByOwner_.end() || a.index >= it->second.size()) return nullptr;
            return it->second[a.index];
        };
        if (!on) {
            for (const auto& entry : affected) {
                Slot* slot = slotOf(entry);
                if (!slot) continue;
                Slot& s = *slot;
                if (entry.was && s.started) s.fsm.send("DISABLE");
            }
        }
        o = find(owner);
        if (!o) return;
        o->active = on; hierarchyChanged(); o->changed = true; ++revision_;
        // An inactive GameObject is silent: its AudioSource and those of its children stop (Dirtmouth: Zote, the Grimm
        // tents and the Gravedigger were heard before they are there).
        const bool alone = childless(owner);
        for (auto& src : sources_) {
            if (src.owner != owner && (alone || !childOf(src.owner, owner))) continue;
            if (on) src.stopped = false;
            else if (fsmAudio().playing(src.owner)) fsmAudio().stop(src.owner);
        }
        for (const auto& entry : affected) {
            Slot* slot = slotOf(entry);
            if (!slot) continue;
            Slot& s = *slot;
            const bool now = activeInHierarchy(entry.owner);
            if (entry.was && !now) {
                if (s.started) {
                    const bool restart = s.fsm.restartOnEnable();
                    s.fsm.suspend(restart, !restart);
                    if (restart) s.started = false;
                }
            } else if (!entry.was && now) {
                // An enemy switched on with its parent (Deepnest_East_06 Hopper Spawn: its child Giant Hopper): the game's
                // body for it starts too, as for an enemy an action activates itself.
                if (const auto* body = find(entry.owner); game_ && body && body->hasHealth() && !body->dead)
                    game_->enemyActive(entry.owner, true);
                if (s.fsm.restartOnEnable() && !s.started) begin(s);
            }
        }
    }
    void setAnimatorEnabled(std::uint32_t owner, bool on) {
        for (auto& play : animPlays_) if (play.owner == owner) play.on = on;
    }
    // SetFsmFloat from the game (Fade Time of the global Blanker Control before a room's FADE IN / FADE OUT).
    bool setFsmFloat(std::uint32_t owner, const char* fsmName, const char* variable, float value) {
        auto* v = remote(owner, fsmName, variable);
        if (!v) return false;
        if (v->type == 'f') v->f = value; else v->i = std::int32_t(value);
        return true;
    }
    // An FSM's int / float / bool variable as a number (Blocker Control Chooser, Rollering for the native shot).
    bool fsmNumber(std::uint32_t owner, const char* fsmName, const char* variable, float& out) {
        auto* v = remote(owner, fsmName, variable);
        if (!v) return false;
        out = v->type == 'f' ? v->f : float(v->i);
        return true;
    }
    // A pooled copy the game is done with (the Blocker roller died): destroyed, so the next spawn reuses it.
    void despawn(std::uint32_t owner) { destroy(owner); }
    bool ignoresContact(std::uint32_t first, std::uint32_t second) const {
        for (const auto& pair : ignoredPairs_)
            if ((pair.first == first && pair.second == second) || (pair.first == second && pair.second == first)) return true;
        return false;
    }
    // An FSM's GameObject variable (Blocker Control Shot Instance: the pooled roller Fire spawned).
    bool fsmObject(std::uint32_t owner, const char* fsmName, const char* variable, float& out) {
        auto* v = remote(owner, fsmName, variable);
        if (!v || !v->i) return false;
        out = float(std::uint32_t(v->i)); return true;
    }
    // Particle emitters on table objects (HRE1) for the game to draw.
    const EnemyParticles& enemyParticles() const { return particles_; }
    void globBreakBlood(float x,float y) {
        constexpr float tint[]={.18431373f,.6392157f,1.f,1.f};
        particles_.blood(x,y,4,5,5.f,20.f,80.f,20.f,tint);
    }
    void infectedBreakBlood(float x,float y,int count,const std::array<float,4>& range) {
        particles_.blood(x,y,count,count,range[0],range[1],range[2],range[3]-range[2],nullptr);
    }
    // Spawns dropped because every pooled copy of the prefab was alive (room_prefab_pool sizes the pools).
    unsigned poolFull() const { return poolFull_; }
    const std::vector<std::pair<std::uint32_t, unsigned>>& poolFullBy() const { return poolFullBy_; }  // (prefab path id, drops)
    // HealthManager.invincibleFromDirection an FSM set (SetInvincible), 0 when none did.
    int invincibleFrom(std::uint32_t owner) const {
        for (const auto& e : enemyStates_) if (e.owner == owner) return e.invincibleFrom;
        return 0;
    }
    // The item message a room FSM shows (Shiny Control: CreateObject of the Charm Get Msg prefab, sharedassets6 446,
    // or its tutorial frame 491, then SetSpriteRendererSprite on its Icon and SetTextMeshProText on its Text). The
    // game draws it: icon = resources.assets Sprite path id, text = a language key ("@UI/INV_NAME_...") or text.
    struct ItemMsg { unsigned serial = 0; std::uint32_t icon = 0; int charm = 0; char text[64] = {}; double started = -1;
                     bool tute = false; double closed = -1; };  // tute: in the Charm Tutorial Msg frame (491)
    const ItemMsg& itemMsg() const { return itemMsg_; }
    double itemMsgAge() const { return itemMsg_.started < 0 ? -1 : clock_ - itemMsg_.started; }
    // Seconds since Shiny Control sent CLOSE to the tutorial frame (Charm Tute Msg Down), -1 while it is up.
    double itemMsgClosedAge() const { return itemMsg_.closed < 0 ? -1 : clock_ - itemMsg_.closed; }
    // A game-moved body (Object::external) touched its top (0), right (1), bottom (2) or left (3): the side events of
    // its running CheckCollisionSide actions (Bouncer Control BONK UP / RIGHT / DOWN / LEFT).
    void setExternal(std::uint32_t owner) { if (auto* o = find(owner)) o->external = true; }
    void syncRecoilBounds(std::uint32_t owner, float x, float y) {
        if (auto* recoil = recoilOf(owner)) { recoil->originX = x; recoil->originY = y; }
    }
    // The sides (1 top, 2 right, 4 bottom, 8 left) a game-moved body touched in this step: the bools and the side events.
    void sidesTouched(std::uint32_t owner, unsigned sides) {
        for (auto& c : sides_)
            if (c.go == owner && c.gen == c.slot->fsm.generation() && runnable(*c.slot))
                for (int k = 0; k < 4; ++k) if (c.hit[k].valid()) c.slot->fsm.store(c.hit[k], sides & (1u << k) ? 1.f : 0.f);
        for (int k = 0; k < 4; ++k) if (sides & (1u << k)) sideHit(owner, k);
    }
    void sideHit(std::uint32_t owner, int side) {
        for (auto& c : sides_)
            if (c.go == owner && c.event[side] >= 0 && c.gen == c.slot->fsm.generation() && runnable(*c.slot)) {
                // side 0 top, 1 right, 2 bottom, 3 left: the surface normal points back from that side.
                static constexpr float n[4][2] = {{0, -1}, {-1, 0}, {0, 1}, {1, 0}};
                float x = 0, y = 0; position(owner, x, y);
                contact2d(owner, n[side & 3][0], n[side & 3][1], x, y);
                defer(*c.slot, c.event[side], 0, false);
            }
    }
    // An event to the running FSMs of one object. HealthManager target events also reach child FSMs.
    void sendTo(std::uint32_t owner, const char* event) {
        const bool healthEvent = !std::strcmp(event, "HIT") || !std::strcmp(event, "BLOCKED HIT") ||
                                 !std::strcmp(event, "TOOK DAMAGE") || !std::strcmp(event, "ZERO HP");
        if (!healthEvent || !std::strcmp(event, "ZERO HP")) {
            for (auto* s : slotsOf(owner)) if (runnable(*s)) {
                if (!s->started) begin(*s);
                s->fsm.send(event);
            }
            return;
        }
        for (auto& s : slots_) {
            bool target = s->fsm.owner() == owner;
            if (!target && healthEvent && std::strcmp(event, "ZERO HP")) {
                const auto fsmOwner = s->fsm.owner();
                target = childOf(fsmOwner, owner) || childOf(owner, fsmOwner);
            }
            if (target && runnable(*s)) {
                if (!s->started) begin(*s);
                s->fsm.send(event);
            }
        }
    }
    // EventRegister.SendEvent from engine-owned systems such as BossSceneController.
    void addEventRegister(std::uint32_t owner, const char* event) {
        if (!owner || !event || !*event) return;
        for (const auto& registration : eventRegisters_)
            if (registration.owner == owner && registration.event == event) return;
        eventRegisters_.push_back({owner, event});
    }
    void sendEventRegister(const char* event) {
        if (!event || !*event) return;
        sendKillEvent(event);
        for (const auto& registration : eventRegisters_)
            if (registration.event == event) sendTo(registration.owner, event);
    }
    bool acceptsEvents(std::uint32_t owner) {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && s->started && runnable(*s)) return true;
        return false;
    }
    // except: the sending FSM of an event target with excludeSelf (PlayMaker Fsm.BroadcastEvent). The bench's charm hint
    // sends CHARM MSG to every other hint; without this it destroyed itself and the bench waited for ever.
    void broadcast(const char* event, const FsmInstance* except = nullptr) { for (auto& s : slots_) if (&s->fsm != except && runnable(*s)) {
        if (!s->started) begin(*s);
        s->fsm.send(event);
    } }

    bool hasAdditiveOverlay() const {
        return std::any_of(objects_.begin(), objects_.end(), [](const auto& object) { return object.additiveOverlay(); });
    }
    // PlayerData field of the original boss loader; nullptr keeps the joined scene on. Read at every start.
    // `event`: the SendPlaymakerEventOnEnable of the "defeated" scene that loads instead (it opens the arena gates).
    void additiveOverlayDefeated(const char* field, const char* event = nullptr) { overlayDefeated_ = field; overlayEvent_ = event; }
    void setAdditiveOverlayActive(bool active) {
        if (active && overlayOff_) return;  // the loader named its "defeated" scene, whose objects are not marked apart
        // Loading the boss scene switches on what is serialized active there; the rest waits for its own FSM. Ruins1_24
        // played "Knight Get Quake Fake" on entry (hero control off for the whole Soul Master fight, 2026-12-25).
        const bool known = initial_.size() == objects_.size();
        for (std::size_t k = 0; k < objects_.size(); ++k)
            if (objects_[k].additiveOverlay()) setActive(objects_[k].owner, active && (!known || initial_[k].active));
    }
    template<class FindBody> void bindHitReceivers(FindBody findBody) {
        for (auto& receiver : infectedHits_) {
            auto* body = findBody(receiver.owner);
            if (!body || body->onAcceptedHit || body->acceptedHitReceiver) continue;
            body->acceptedHitReceiver = &receiver;
            body->onAcceptedHit = acceptedReceiverHit;
        }
        for (auto& recoil : recoilsInit_) {
            const auto* object = find(recoil.owner);
            auto* body = object && object->external ? findBody(recoil.owner) : nullptr;
            if (!body || body->onAcceptedHit || body->acceptedHitReceiver) continue;
            body->acceptedHitReceiver = &recoil;
            body->onAcceptedHit = acceptedRecoilHit;
        }
    }
    template<class FindBody> void unbindHitReceivers(FindBody findBody) {
        for (auto& receiver : infectedHits_) {
            auto* body = findBody(receiver.owner);
            if (!body || body->acceptedHitReceiver != &receiver || body->onAcceptedHit != acceptedReceiverHit) continue;
            body->acceptedHitReceiver = nullptr;
            body->onAcceptedHit = nullptr;
        }
        for (auto& recoil : recoilsInit_) {
            auto* body = findBody(recoil.owner);
            if (!body || body->acceptedHitReceiver != &recoil || body->onAcceptedHit != acceptedRecoilHit) continue;
            body->acceptedHitReceiver = nullptr;
            body->onAcceptedHit = nullptr;
        }
    }
    void dreamNailHit() {
        std::vector<Listener> hits;
        for (const auto& l : listeners_)
            if (l.kind == Listener::DreamNail && l.gen == l.slot->fsm.generation() && runnable(*l.slot) && heroInside(l.object))
                hits.push_back(l);
#ifndef __PSP__
        dreamNailLanded += unsigned(hits.size());
#endif
        for (const auto& l : hits)
            if (l.gen == l.slot->fsm.generation() && runnable(*l.slot)) l.slot->fsm.sendId(l.event);
    }
#ifndef __PSP__
    unsigned dreamNailLanded = 0;  // check runs: Dream Nail swings an FSM accepted
#endif
    static bool additiveIntTest(int type, int actual, int expected) {
        switch (type) {
        case 0: return actual == expected;
        case 1: return actual < expected;
        case 2: return actual > expected;
        case 3: return actual != expected;
        case 4: return actual <= expected;
        case 5: return actual >= expected;
        default: return false;
        }
    }
#ifndef __PSP__
    bool arenaEntryTarget(float& x) {
        for (const auto& listener : listeners_) {
            if (listener.kind != Listener::Enter || !listener.forward || std::strcmp(listener.forward, "HERO CENTRE") ||
                listener.gen != listener.slot->fsm.generation() || !runnable(*listener.slot)) continue;
            const auto* trigger = find(listener.object);
            if (!trigger || !trigger->colliderOn || !activeInHierarchy(trigger->owner)) continue;
            const auto bounds = worldBox(*trigger);
            x = (bounds.left + bounds.right) * .5f;
            return true;
        }
        return false;
    }
#endif
    bool dreamNailTarget(float& x, float& y) {
        for (const auto& listener : listeners_) {
            if (listener.kind != Listener::DreamNail || !listener.slot || !runnable(*listener.slot)) continue;
            // The shared dream line of an NPC only shows text and never starts a fight (Cliffs_02 lists one before
            // the warrior grave).
            const char* name = listener.slot->fsm.name();
            if (name && !std::strcmp(name, "npc_dream_dialogue")) continue;
#ifndef __PSP__
            // A listener that leads to another room ends the fight check here (sleeping Grimm -> Grimm_Nightmare).
            if (listener.slot->fsm.hasAction("BeginSceneTransition")) continue;
#endif
            if (position(listener.object, x, y)) return true;
        }
        for (const auto& slot : slots_) {
            const char* name = slot->fsm.name();
            const bool dream = name && (std::strstr(name, "dream") || std::strstr(name, "Dream") || std::strstr(name, "DREAM"));
            const bool nail = name && (std::strstr(name, "nail") || std::strstr(name, "Nail") || std::strstr(name, "NAIL"));
            if (dream && nail && position(slot->fsm.owner(), x, y)) return true;
        }
        return false;
    }
    // A nail slash hit `owner` (HitTaker / damages_enemy): TAKE DAMAGE to its FSMs, sent by the slash, whose
    // damages_enemy attackType (0 nail, 2 spell) and direction (0 right, 90 up, 180 left, 270 down) they read.
    // damage: the hero's nail damage, taken from a HealthManager's hp (its death switches the object off).
    void nailHit(std::uint32_t owner, int attackType, float direction, int damage = 0) {
        if (!activeInHierarchy(owner)) return;
        attackType_ = attackType; attackDirection_ = direction;
        // An external body (an enemy on the shared FSM body) keeps its HealthManager hp in the game's combat object.
        // Route the hit through that responder instead of mutating the room-table copy or leaving the body at its
        // initial one-HP floor; the responder also owns the generic death transition.
        if (auto* o = find(owner); o && o->external && damage > 0 && game_) {
            RoomFsmGame::Hit hit{};
            hit.source = nailDamager; hit.attackType = attackType; hit.damage = damage;
            hit.cardinal = int(std::floor(direction / 90.f + .5f)) & 3; hit.direction = direction;
            hit.magnitude = 1.f; hit.multiplier = 1.f;
            game_->hitObject(owner, hit);
        }
        if (auto* o = find(owner); o && !o->external && (o->hp >= 0 || o->specialDeath) && !o->dead && !o->invincible && damage > 0) {
            if (attackType == int(AttackType::Acid) && o->ignoreAcid) return;
            sendTo(owner, "TOOK DAMAGE");
            particles_.playHit(owner, o->x, o->y, direction);
            if (attackType != int(AttackType::RuinsWater)) {
                const int cardinal = int(std::floor(direction / 90.f + .5f)) & 3;
                constexpr Strike strikes[] = {Strike::Right, Strike::Up, Strike::Left, Strike::Down};
                for (auto& receiver : infectedHits_) if (receiver.owner == owner) {
                    infectedHit(receiver, strikes[cardinal]);
                    break;
                }
            }
            beginRecoil(owner, int(std::floor(direction / 90.f + .5f)) & 3, 1.f);
            o->hp = std::max(-50, o->hp - (o->damageOverride ? 1 : damage));  // HealthManager.SubtractHealth
            // HealthManager.Die (decompiled IL): ZERO HP first; hasSpecialDeath takes a NonFatalHit instead of dying.
            if (o->hp <= 0) { sendTo(owner, "ZERO HP"); if (!o->specialDeath) { kill(*o, &direction); return; } }
        }
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && s->started && runnable(*s)) { sender_ = nailDamager; s->fsm.send("TAKE DAMAGE"); }
        // Trigger2dEvent with collideTag "Nail Attack" (Crossroads_06 Switch Control, levers): the slash's trigger
        // enters the object's collider. Copied first: an event may change state and drop or add listeners.
        std::vector<Listener> hits;
        for (const auto& l : listeners_) if (l.kind == Listener::Nail && l.object == owner) hits.push_back(l);
        for (const auto& l : hits) if (l.gen == l.slot->fsm.generation() && runnable(*l.slot)) l.slot->fsm.sendId(l.event);
    }
    // Mechanics check: the first active object whose name contains `part` (a collider preferred), its world centre.
    bool objectNamed(const char* part, std::uint32_t& owner, float& x, float& y) {
        const Object* best = nullptr;
        for (const auto& o : objects_)
            if (std::strstr(o.name, part) && !o.destroyed && activeInHierarchy(o.owner) && (!best || (o.collider && !best->collider)))
                best = &o;
        if (!best) return false;
        owner = best->owner;
        if (best->collider) { const auto b = worldBox(*best); x = (b.left + b.right) * .5f; y = (b.bottom + b.top) * .5f; }
        else { x = best->x; y = best->y; }
        return true;
    }
    // Owners with an FSM that handles TAKE DAMAGE (Geo Rock): the objects a nail slash is tested against.
    std::vector<std::uint32_t> damageOwners() const {
        std::vector<std::uint32_t> out;
        for (const auto& s : slots_)
            if ((s->fsm.table().find("TAKE DAMAGE") >= 0 || s->fsm.table().find("Nail Attack") >= 0) &&
                std::find(out.begin(), out.end(), s->fsm.owner()) == out.end())
                out.push_back(s->fsm.owner());
        // Objects with a HealthManager (enemies the room FSMs run: Shroom Turret).
        for (const auto& o : objects_)
            if (o.hasHealth() && std::find(out.begin(), out.end(), o.owner) == out.end()) out.push_back(o.owner);
        // Owners listening for a slash (ReceivedDamage, Trigger2dEvent "Nail Attack").
        for (const auto& l : listeners_)
            if (l.kind == Listener::Nail && std::find(out.begin(), out.end(), l.object) == out.end()) out.push_back(l.object);
        return out;
    }
    // An FSM of `owner` takes a nail hit in its current state (False Knight's Opened: the armour is invincible, but
    // TAKE DAMAGE moves it to Hit). The autofight check aims at such owners too.
    // tookDamage: also TOOK DAMAGE, which HealthManager sends after damage lands (Collector's Death Wound counts hits
    // at hp <= 0 with it); an invincible body never gets it, so it only counts for a body that still takes damage.
    bool waitsForHit(std::uint32_t owner, bool tookDamage = false) const {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && s->started &&
                                         (s->fsm.handlesNow("TAKE DAMAGE") || (tookDamage && s->fsm.handlesNow("TOOK DAMAGE")))) return true;
        return false;
    }
    // An invincible body whose running state answers a blocked nail hit (the sleeping Crystal Guardian wakes on it).
    bool waitsForBlockedHit(std::uint32_t owner) const {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && s->started && s->fsm.handlesNow("BLOCKED HIT")) return true;
        return false;
    }
    bool reachedDeadEnd(std::uint32_t owner) const {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && s->started && s->fsm.atDeadEnd()) return true;
        return false;
    }
    // The owner's largest started FSM (its control FSM) sits in a dead end: a boss whose original fight ends by a
    // scripted sequence with hp left (Radiance: Final Hit -> Final Black -> Ending Scene). Used by the autofight check.
    bool mainReachedDeadEnd(std::uint32_t owner) const {
        const Slot* main = nullptr;
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && s->started && (!main || s->fsm.stateCount() > main->fsm.stateCount())) main = s;
        return main && main->fsm.atDeadEnd();
    }
    // Objects a nail slash can hit: a running FSM waits for TAKE DAMAGE on them (Geo Rock).
    bool takesDamage(std::uint32_t owner) {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && s->started && runnable(*s) && s->fsm.table().find("TAKE DAMAGE") >= 0) return true;
        return false;
    }

    const ChunkedArray<Object>& objects() const { return objects_; }
    // Opacity of the HUD Blanker a room FSM drives (0 when its renderer is off).
    float blankerAlpha() const { return blankerOn_ ? std::clamp(blanker_, 0.f, 1.f) : 0.f; }
    float falseKnightTitleAlpha() const {
        if (smallTitle_.activated < 0 || !smallTitle_.visited || !smallTitle_.right || !smallTitle_.falseKnight) return 0;
        const float age = float(clock_ - smallTitle_.activated) - 2.f / 60;
        return std::clamp(std::min(age / areatitledata::fadeIn,
            1.f - (age - areatitledata::appear) / areatitledata::fadeOut), 0.f, 1.f);
    }
    // The loaded table before start() copies it into objects(): for setup the game does before the room starts.
    const char* overlayDefeated_ = nullptr;
    bool overlayOff_ = false, overlayEventDue_ = false;
    const char* overlayEvent_ = nullptr;
    const ChunkedArray<Authored>& loadedObjects() const { return initial_; }
    const Authored* loadedObject(std::uint32_t owner) const {
        const int index = indexOf(initial_, owner);
        return index < 0 ? nullptr : &initial_[std::size_t(index)];
    }
    const Object* object(std::uint32_t owner) const { return const_cast<RoomFsms*>(this)->find(owner); }
    // Active with every current parent (objectActive follows the authored parents).
    bool activeNow(std::uint32_t owner) const { return activeInHierarchy(owner); }
    bool hasNamedBench() const { return namedBench_ && !initial_.empty(); }
    void worldScale(const Object& object, float& x, float& y) { lossyScale(object, x, y); }
    float clipElapsed(const Object& object) const {
        return (object.clipFrame ? object.clipOffset : 0.f) + (object.clipPlays != object.clipSeen ? 0.f : float(clock_ - object.clipStart));
    }
    bool touchShakeActive(std::uint32_t owner) {
        return find(owner) && activeInHierarchy(owner);
    }
    void emitTouchShake(std::uint32_t owner, unsigned count) {
        if (!owner || !count || !activeInHierarchy(owner)) return;
        float x = 0, y = 0;
        if (position(owner, x, y)) particles_.place(owner, x, y);
        particles_.play(owner, int(count));
    }
    bool isEnemyLayer(std::uint32_t owner) { return layerOf(owner) == 11; }
    unsigned touchShakeContacts(std::uint32_t owner) {
        const auto* trigger = find(owner);
        if (!game_ || !game_->heroInPosition() || !trigger || !trigger->trigger || !trigger->colliderOn ||
            !activeInHierarchy(owner)) return 0;
        const int layer = layerOf(owner);
        const auto box = worldBox(*trigger);
        return unsigned(layersCollide(layer, 9) && overlap(box, game_->heroBox())) |
               (unsigned(layersCollide(layer, 20) && overlap(box, game_->heroTriggerBox())) << 1);
    }
    // An object a native actor shares with its FSM (an enemy run on its FSM): the game writes the body's position in
    // and reads velocity, facing and clip out.
    Object* sharedObject(std::uint32_t owner) { return find(owner); }
    const char* state(std::uint32_t owner, const char* fsmName = nullptr) const {
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && (!fsmName || !std::strcmp(s->fsm.name(), fsmName))) return s->fsm.state();
        return nullptr;
    }
    // Every running FSM: owner, FSM name, current state (host FSM trace, tools/psp/fsm_trace_diff.py).
    // Hero trigger regions (Trigger2dEvent Enter/Stay for the hero) that an FSM is waiting on right now and the hero is
    // not inside: owner and box centre. The autofight check walks into them when nothing is hittable, as a player
    // walks into an arena (Dream_01_False_Knight's Battle Scene waits in Detect for the hero).
    template <class F> void eachHeroTrigger(F visit) {
        for (const auto& l : listeners_) {
            if (l.enemies || (l.kind != Listener::Enter && l.kind != Listener::Stay) || l.inside) continue;
            if (l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            Object* o = find(l.object);
            if (!o || !(o->flags & 16) || !o->colliderOn || !activeInHierarchy(l.object)) continue;
            const auto b = worldBox(*o);
            visit(l.object, (b.left + b.right) * .5f, (b.bottom + b.top) * .5f);
        }
    }
    // Objects whose running state waits for a nail slash in their collider (Trigger2dEvent "Nail Attack"): owner and
    // box centre. The autofight check strikes them when nothing is hittable (the chains that hold the Hollow Knight).
    template <class F> void eachNailTrigger(F visit) {
        for (const auto& l : listeners_) {
            if (l.kind != Listener::Nail || l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            Object* o = find(l.object);
            if (!o || !o->colliderOn || !activeInHierarchy(l.object)) continue;
            const auto b = worldBox(*o);
            visit(l.object, (b.left + b.right) * .5f, (b.bottom + b.top) * .5f);
        }
    }
    // A harness or scene transition may move the hero without a frame at the old position. Unity still emits Exit for
    // every trigger occupied before that move, so clear those contacts before the next room-FSM update.
    void heroTeleported() {
        std::vector<Listener> exits;
        for (auto& l : listeners_) {
            if (l.enemies || l.kind != Listener::Exit || !l.inside ||
                l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            l.inside = false;
            exits.push_back(l);
        }
        for (const auto& l : exits) {
            if (l.forward) sendTo(l.forward, l.forwardGo, l.forwardChildren, l.forwardFsm);
            else if (l.gen == l.slot->fsm.generation()) l.slot->fsm.sendId(l.event);
        }
    }
    template <class F> void eachFsmState(F visit) const {
        for (const auto& s : slots_) visit(s->fsm.owner(), s->fsm.name(), s->fsm.state());
    }
    bool shopMenuOpen() const {
        for (const auto& s : slots_)
            if (!std::strcmp(s->fsm.name(), "shop_control") && !std::strcmp(s->fsm.state(), "Open")) return true;
        return false;
    }
    float stateTimeout(std::uint32_t owner, const char* fsmName = nullptr) const {
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner && (!fsmName || !std::strcmp(s->fsm.name(), fsmName))) return s->fsm.stateTimeout();
        return -1.f;
    }
    bool surveyActive(std::uint32_t owner) { return activeInHierarchy(owner); }
    // A placed AudioSource (room-audio.bin) is heard only while its object is there: active with all its parents, alive.
    bool sourceAudible(std::uint32_t owner) const {
        const Object* o = find(owner);
        if (!o) return true;
        // AudioStop silences it (the Gravedigger's ghost before the Dream Nail) until the object is activated again.
        const auto* src = source(owner);
        return !o->dead && !(src && src->stopped) && activeInHierarchy(owner);
    }
    float stateElapsed(std::uint32_t owner) const {
        for (auto* slot : slotsOf(owner))
            if (slot->fsm.owner() == owner) return slot->started ? slot->fsm.stateElapsed() : -1.f;
        return -1.f;
    }
    bool stateSetsHorizontalVelocity(std::uint32_t owner) const {
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner) return s->fsm.stateSetsHorizontalVelocity();
        return false;
    }
    bool hasOwnerFsm(std::uint32_t owner) const {
        for (auto* s : slotsOf(owner)) if (!s->blocked && s->fsm.owner() == owner) return true;
        return false;
    }
    int stateWalkFacingConvention(std::uint32_t owner) const {
        for (auto* s : slotsOf(owner))
            if (s->fsm.owner() == owner) return s->fsm.stateWalkFacingConvention();
        return 0;
    }
    FsmInstance* fsm(std::uint32_t owner, const char* fsmName) {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner && !std::strcmp(s->fsm.name(), fsmName)) return &s->fsm;
        return nullptr;
    }
    // Every FSM of the room in table order (diagnostics, tests).
    std::size_t count() const { return slots_.size(); }
    using LifetimeObserver = void (*)(void*, std::uint32_t, std::uint32_t, std::uint32_t, bool);
    void observeLifetime(void* context, LifetimeObserver observer) {
        lifetimeContext_ = context;
        lifetimeObserver_ = observer;
    }
#ifndef __PSP__
    void stimulateTimedPoolCopy(std::uint32_t owner) { respawn(owner, false, 0, 0, true, 0); }
    using DispatchObserver = void (*)(void*, const FsmInstance&, const char*);
    void observeDispatch(void* context, DispatchObserver observer) {
        dispatchContext_ = context;
        dispatchObserver_ = observer;
    }
#endif
    const FsmInstance& at(std::size_t i) const { return slots_.at(i)->fsm; }
    bool blocked(std::size_t i) const { return slots_.at(i)->blocked; }

    template<class Report>
    void visitNamedRoomWrites(Report report) const {
        // Load-time may-write analysis: keep the union across states, not the last assignment.
        struct Binding { const char* variable; std::uint32_t object; };
        struct StringBinding { const char* variable; std::string value; };
        using Bindings = std::vector<Binding>;
        using StringBindings = std::vector<StringBinding>;
        std::vector<Bindings> allBindings(slots_.size());
        std::vector<StringBindings> allStrings(slots_.size());
        const auto actions = [](const FsmInstance& fsm, auto visit) {
            const auto& definition = fsm.definition();
            const auto& table = fsm.table();
            for (unsigned si = 0; si < definition.states; ++si) {
                const auto& state = table.state(definition.firstState + si);
                for (unsigned ai = 0; ai < state.acts; ++ai) {
                    const auto& action = table.action(state.firstAct + ai);
                    if (action.enabled) visit(table.string(action.type), table.value(action.params));
                }
            }
        };
        const auto variable = [](FsmTable::Value value, const char* key) {
            return value.get(key).get("var").string();
        };
        std::size_t bindingCount = 0, stringBindingCount = 0;
        const auto addString = [&](StringBindings& bindings, const char* name, const char* value) {
            if (!name || !*name || !value) return;
            if (std::none_of(bindings.begin(), bindings.end(), [name, value](const StringBinding& b) {
                return !std::strcmp(name, b.variable) && b.value == value;
            })) { bindings.push_back({name, value}); ++stringBindingCount; }
        };
        const auto visitStrings = [](const FsmInstance& fsm, const StringBindings& bindings, FsmTable::Value operand, auto visit) {
            const char* source = operand.get("var").string();
            if (source && *source) {
                const auto count = bindings.size();
                for (std::size_t i = 0; i < count; ++i)
                    if (!std::strcmp(source, bindings[i].variable)) visit(bindings[i].value.c_str());
                return;
            }
            if (const char* literal = fsm.text(operand)) visit(literal);
        };
        const auto add = [&](Bindings& bindings, const char* name, std::uint32_t object) {
            if (!name || !*name || !object) return;
            if (std::none_of(bindings.begin(), bindings.end(), [name, object](const Binding& b) {
                return !std::strcmp(name, b.variable) && b.object == object;
            })) { bindings.push_back({name, object}); ++bindingCount; }
        };
        const auto visitTargets = [](const FsmInstance& fsm, const Bindings& bindings, FsmTable::Value operand, auto visit) {
            if (operand.get("owner").boolean()) { visit(fsm.owner()); return; }
            const char* source = operand.get("var").string();
            if (!source) return;
            const auto count = bindings.size();
            for (std::size_t i = 0; i < count; ++i)
                if (!std::strcmp(source, bindings[i].variable)) visit(bindings[i].object);
        };
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            const auto& fsm = slots_[index]->fsm;
            const auto& definition = fsm.definition();
            const auto& table = fsm.table();
            const auto defaults = table.value(FsmTable::variablesOffset(definition));
            for (unsigned i = 0; i < defaults.size(); ++i) {
                const auto item = defaults.item(i), value = item.get("value");
                const char* type = item.get("type").string();
                if (type && (!std::strcmp(type, "gameobject") || !std::strcmp(type, "object")) &&
                    !value.get("file").valid() && !value.get("asset").valid())
                    add(allBindings[index], table.string(defaults.keyId(i)), std::uint32_t(value.get("go").number()));
                else if (type && !std::strcmp(type, "string"))
                    addString(allStrings[index], table.string(defaults.keyId(i)), fsm.text(value));
            }
        }
        for (std::size_t previous = ~std::size_t(0); previous != bindingCount + stringBindingCount;) {
            previous = bindingCount + stringBindingCount;
            for (std::size_t index = 0; index < slots_.size(); ++index) {
                if (slots_[index]->blocked) continue;
                const auto& fsm = slots_[index]->fsm;
                auto& bindings = allBindings[index];
                actions(fsm, [&](const char* type, FsmTable::Value params) {
                    if (!std::strcmp(type, "GetOwner")) {
                        add(bindings, variable(params, "storeGameObject"), fsm.owner());
                    } else if (!std::strcmp(type, "FindGameObject")) {
                        const char* store = variable(params, "store");
                        visitStrings(fsm, allStrings[index], params.get("objectName"), [&](const char* name) {
                            if (name && *name && store) for (const auto& object : initial_)
                                if (!std::strcmp(object.name, name)) add(bindings, store, object.owner);
                        });
                    } else if (!std::strcmp(type, "GetParent") || !std::strcmp(type, "GetGrandparent")) {
                        const char* store = variable(params, "storeResult");
                        visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t object) {
                            int parentOf = indexOf(initial_, object);
                            if (parentOf >= 0 && !std::strcmp(type, "GetGrandparent"))
                                parentOf = indexOf(initial_, initial_[std::size_t(parentOf)].parent);
                            if (parentOf >= 0) add(bindings, store, initial_[std::size_t(parentOf)].parent);
                        });
                    } else if (!std::strcmp(type, "FindChild") || !std::strcmp(type, "GetChild")) {
                        if (!std::strcmp(type, "GetChild")) {
                            const char* tag = fsm.text(params.get("withTag"));
                            if (tag && *tag && std::strcmp(tag, "Untagged")) return;
                        }
                        const char* store = variable(params, "storeResult");
                        visitStrings(fsm, allStrings[index], params.get("childName"), [&](const char* name) {
                            if (name && *name && store) visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t parent) {
                                for (const auto& object : initial_)
                                    if (object.parent == parent && !std::strcmp(object.name, name)) add(bindings, store, object.owner);
                            });
                        });
                    } else if (!std::strcmp(type, "SetGameObject") || !std::strcmp(type, "SetGameObjectSelf")) {
                        const char* store = variable(params, "variable");
                        visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t object) { add(bindings, store, object); });
                    } else if (!std::strcmp(type, "GetFsmGameObject") || !std::strcmp(type, "SetFsmGameObject")) {
                        const char* name = fsm.text(params.get("fsmName"));
                        const char* remoteVar = fsm.text(params.get("variableName"));
                        if (!remoteVar || !*remoteVar) return;
                        visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t object) {
                            for (std::size_t remoteIndex = 0; remoteIndex < slots_.size(); ++remoteIndex) {
                                const auto& remoteFsm = slots_[remoteIndex]->fsm;
                                if (remoteFsm.owner() != object || (name && *name && std::strcmp(name, remoteFsm.name())) ||
                                    !remoteFsm.variable(remoteVar)) continue;
                                auto& remoteBindings = allBindings[remoteIndex];
                                if (type[0] == 'G') {
                                    const auto count = remoteBindings.size();
                                    for (std::size_t entry = 0; entry < count; ++entry)
                                        if (!std::strcmp(remoteVar, remoteBindings[entry].variable))
                                            add(bindings, variable(params, "storeValue"), remoteBindings[entry].object);
                                } else {
                                    visitTargets(fsm, bindings, params.get("setValue"), [&](std::uint32_t value) {
                                        add(remoteBindings, remoteVar, value);
                                    });
                                }
                                break;
                            }
                        });
                    } else if (!std::strcmp(type, "SetStringValue")) {
                        const char* store = variable(params, "stringVariable");
                        visitStrings(fsm, allStrings[index], params.get("stringValue"), [&](const char* value) {
                            addString(allStrings[index], store, value);
                        });
                    } else if (!std::strcmp(type, "SetFsmString")) {
                        const char* name = fsm.text(params.get("fsmName"));
                        const char* remoteVar = fsm.text(params.get("variableName"));
                        if (!remoteVar || !*remoteVar) return;
                        visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t object) {
                            for (std::size_t remoteIndex = 0; remoteIndex < slots_.size(); ++remoteIndex) {
                                const auto& remoteFsm = slots_[remoteIndex]->fsm;
                                if (remoteFsm.owner() != object || (name && *name && std::strcmp(name, remoteFsm.name())) ||
                                    !remoteFsm.variable(remoteVar)) continue;
                                visitStrings(fsm, allStrings[index], params.get("setValue"), [&](const char* value) {
                                    addString(allStrings[remoteIndex], remoteVar, value);
                                });
                                break;
                            }
                        });
                    } else if (!std::strcmp(type, "GetFsmString")) {
                        const char* name = fsm.text(params.get("fsmName"));
                        const char* remoteVar = fsm.text(params.get("variableName"));
                        const char* store = variable(params, "storeValue");
                        if (!remoteVar || !*remoteVar || !store) return;
                        visitTargets(fsm, bindings, params.get("gameObject"), [&](std::uint32_t object) {
                            for (std::size_t remoteIndex = 0; remoteIndex < slots_.size(); ++remoteIndex) {
                                const auto& remoteFsm = slots_[remoteIndex]->fsm;
                                if (remoteFsm.owner() != object || (name && *name && std::strcmp(name, remoteFsm.name())) ||
                                    !remoteFsm.variable(remoteVar)) continue;
                                for (const auto& value : allStrings[remoteIndex])
                                    if (!std::strcmp(value.variable, remoteVar)) addString(allStrings[index], store, value.value.c_str());
                                break;
                            }
                        });
                    } else if (!std::strcmp(type, "SetObjectValue")) {
                        const char* store = variable(params, "objectVariable");
                        const auto source = params.get("objectValue");
                        if (!source.get("file").valid() && !source.get("asset").valid()) {
                            add(bindings, store, std::uint32_t(source.get("go").number()));
                            visitTargets(fsm, bindings, source, [&](std::uint32_t object) { add(bindings, store, object); });
                        }
                    }
                });
            }
        }
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            const auto& bindings = allBindings[index];
            if (slots_[index]->blocked || bindings.empty()) continue;
            const auto& fsm = slots_[index]->fsm;
            actions(fsm, [&](const char* type, FsmTable::Value params) {
                static constexpr const char* writes[] = {
                    "SetPosition", "SetPositionToObject", "SetRotation", "SetRandomRotation", "SetScale", "FlipScale",
                    "SetVelocity", "SetVelocity2d", "SetVelocityAsAngle", "SetAngularVelocity2d", "SetGravity2dScale",
                    "Tk2dPlayAnimation", "Tk2dPlayAnimationWithEvents", "Tk2dPlayAnimationV2", "SetSpriteRenderer",
                    "SetMeshRenderer", "SetCollider", "ActivateGameObject", "DestroyObject",
                    "iTweenMoveTo", "iTweenMoveBy", "iTweenRotateTo", "iTweenRotateBy", "iTweenScaleTo", "iTweenShakePosition"
                };
                const bool hp = !std::strcmp(type, "SetHP");
                const char* name = variable(params, hp ? "target" : "gameObject");
                if (!name || (!hp && std::none_of(std::begin(writes), std::end(writes),
                    [type](const char* candidate) { return !std::strcmp(candidate, type); }))) return;
                for (const auto& binding : bindings)
                    if (binding.object != fsm.owner() && !std::strcmp(name, binding.variable))
                        report(binding.object, fsm.owner(), fsm.name(), type);
            });
        }
    }
    template<class Report>
    void visitNativeOwnerConflicts(const unsigned* first, const unsigned* end, Report report) const {
        if (first == end) return;
        std::vector<unsigned> reported;
        const auto candidate = [&](unsigned target, unsigned writer, const char* fsm, const char* action) {
            if (std::find(first, end, target) == end ||
                std::find(reported.begin(), reported.end(), target) != reported.end()) return;
            reported.push_back(target);
            report(target, writer, fsm, action);
        };
        for (const auto& slot : slots_) if (!slot->blocked) {
            const auto& fsm = slot->fsm;
            candidate(fsm.owner(), fsm.owner(), fsm.table().string(fsm.definition().name), "direct");
        }
        visitNamedRoomWrites(candidate);
    }
    bool running(std::size_t i) { return slots_.at(i)->started && runnable(*slots_.at(i)); }
    std::uint32_t prompt() const { return prompt_ && activeAt(indexOf(objects_, prompt_)) ? prompt_ : 0; }
    const char* promptLabel() const { return prompt() && !promptLabel_.empty() ? promptLabel_.c_str() : nullptr; }
    std::uint32_t revision() const { return revision_; }
    bool talking() const { return convo_ != nullptr; }
    const std::vector<std::string>& unsupported() const { return unsupported_; }
    struct ShopItemRef { std::uint32_t file; std::uint64_t path; };
    const std::vector<ShopItemRef>* shopStock(std::uint32_t owner) const {
        for (const auto& binding : shopBindings_)
            if (binding.first == owner) return &masterStock_[binding.second].items;
        return nullptr;
    }
    // takedamage,frame,source,target,type,damage,gameHit,box rows: every HitTaker call (test trace).
    void dumpHits(std::FILE* out) const {
        for (unsigned i = 0; i < hitTraced_; ++i) { const auto& r = hitTrace_[i];
            std::fprintf(out, "takedamage,%u,%u,%u,%d,%d,%d,%.2f,%.2f,%.2f,%.2f%c", r.frame, unsigned(r.source), unsigned(r.target), r.type, r.damage,
                         int(r.game), double(r.box.left), double(r.box.bottom), double(r.box.right), double(r.box.top), 10); }
    }
    // trace,frame,owner,fsm,state,event,heroBottom rows of the test trace.
    // Finish a scene-owned HealthManager death on its external room object.
    void killExternal(std::uint32_t owner) { if (auto* o = find(owner); o && !o->dead) kill(*o); }
    bool hasDeathCorpse(std::uint32_t owner) const {
        return std::any_of(corpseLinks_.begin(), corpseLinks_.end(),
            [owner](const auto& link){ return link.enemy == owner; });
    }
    void dumpTrace(std::FILE* f) const {
        for (unsigned k = 0; k < traced_; ++k) {
            const auto& t = trace_[k]; if (t.slot >= slots_.size()) continue; const auto& s = *slots_[t.slot];
            const char* ev = t.event >= 0 ? table_->string(unsigned(t.event)) : "";
            std::fprintf(f, "trace,%u,%u,%s,%s,%s,%.2f%c", t.frame, unsigned(s.fsm.owner()), s.fsm.name(), s.fsm.stateName(t.state), ev ? ev : "", double(t.heroY), 10);
        }
    }

private:
#ifndef __PSP__
    void* dispatchContext_ = nullptr;
    DispatchObserver dispatchObserver_ = nullptr;
#endif
    void* lifetimeContext_ = nullptr;
    LifetimeObserver lifetimeObserver_ = nullptr;
    struct Slot final : FsmHost {
        Slot(RoomFsms& r, const FsmTable& t, unsigned i, std::uint32_t owner) : room(r), fsm(t, i, *this) {
            fsm.setOwner(owner);
            // An FSM that deals damage to what touches it (TakeDamage: damages_enemy traps): its Trigger2dEvents admit
            // enemy colliders. Other tagless triggers (enemy steering: Enemy Msg, GO UP / DOWN Message, EnemyDetector)
            // also touch enemies in the original; they come with SendEnemyMessage and its receivers.
            enemyMessage = !std::strcmp(t.string(t.fsm(i).name), "enemy_message");
            const int td = t.find("TakeDamage");
            const auto& f = t.fsm(i);
            for (unsigned k = 0; td >= 0 && k < f.states && !takesDamage; ++k) {
                const auto& st = t.state(f.firstState + k);
                for (unsigned a = 0; a < st.acts && !takesDamage; ++a) takesDamage = t.action(st.firstAct + a).type == unsigned(td);
            }
        }
        bool takesDamage = false;
        // The enemy_message template (Enemy Msg, EnemyDetector without SendEnemyMessageTrigger): its tagless triggers
        // admit enemy colliders and send them Event (SendEventByName + SendEnemyMessage).
        bool enemyMessage = false;
        bool action(FsmInstance&, const char* type, FsmTable::Value p) override { return room.action(*this, type, p, FsmTable::ActionOther); }
        bool action(FsmInstance&, const char* type, FsmTable::Value p, std::uint16_t typeId) override { return room.action(*this, type, p, typeId); }
        bool canRun() const override { return room.runnable(*this); }
        void exitState() override {
            if (enableFsmReset) {
                enableFsmReset->disabledComponent = enableFsmExitDisabled;
                enableFsmReset = nullptr;
            }
            auto& resets = room.visibilityResets_;
            for (auto it = resets.begin(); it != resets.end();) {
                if (it->slot != this) { ++it; continue; }
                if (auto* object = room.find(it->owner)) {
                    object->visible = it->visible;
                    object->changed = true;
                    ++room.revision_;
                }
                it = resets.erase(it);
            }
            auto& activations = room.activationResets_;
            for (auto it = activations.begin(); it != activations.end();) {
                if (it->slot != this) { ++it; continue; }
                const auto entry = *it;
                it = activations.erase(it);
                room.setActive(entry.owner, entry.active);
            }
        }
        bool playerBool(const char* n) override { return room.game_ && room.game_->playerBool(n); }
        int playerInt(const char* n) override { return room.game_ ? room.game_->playerInt(n) : 0; }
        void setPlayerBool(const char* n, bool v) override { if (room.game_) room.game_->setPlayerBool(n, v); }
        void setPlayerInt(const char* n, int v) override { if (room.game_) room.game_->setPlayerInt(n, v); }
        void setPlayerString(const char* n, const char* v) override { if (room.game_) room.game_->setPlayerString(n, v ? v : ""); }
        float playerFloat(const char* n) override { return room.game_ ? room.game_->playerFloat(n) : 0; }
        void setPlayerFloat(const char* n, float v) override { if (room.game_) room.game_->setPlayerFloat(n, v); }
        std::uint32_t globalObject(const char* n) override { return room.global(n); }
        bool objectPosition(std::uint32_t go, float& x, float& y) override { return room.position(go, x, y); }
#ifndef __PSP__
        void observeDispatch(const FsmInstance& fsm, const char* event) override {
            if (room.dispatchObserver_ && event) room.dispatchObserver_(room.dispatchContext_, fsm, event);
        }
#endif
        // PersistentBoolItem's "Activated", looked up once instead of by name every frame.
        FsmInstance::Var* activated() { if (activatedId == -2) activatedId = fsm.table().find("Activated"); return activatedId >= 0 ? fsm.variableById(activatedId) : nullptr; }
        // GeoRock's FSM int "Hits" (only on FSMs named "Geo Rock").
        FsmInstance::Var* hits() {
            if (hitsId == -2) hitsId = !std::strcmp(fsm.name(), "Geo Rock") ? fsm.table().find("Hits") : -1;
            return hitsId >= 0 ? fsm.variableById(hitsId) : nullptr;
        }
        int hitsId = -2, savedHits = -1;
        RoomFsms& room;
        FsmInstance fsm;
        int activatedId = -2;
        int objectIndex = -1;  // the owner in objects_ (-1: not in the table)
        bool activatorBlocked = false;
        bool disabledComponent = false;
        Slot* enableFsmReset = nullptr;
        bool enableFsmExitDisabled = false;
        bool blocked = false;  // the owner or an ancestor is disabled (run natively)
        bool started = false, saved = false, variablesInitialized = false;
        unsigned traceState = ~0u;  // last state the test trace recorded
    };
    struct TraceRow { unsigned frame, slot, state; int event; float heroY; };
    std::array<TraceRow, 96> trace_{}; unsigned traced_ = 0, frame_ = 0;
    struct Listener {
        enum Kind { Enter, Stay, Exit, Button, Nail, DreamNail, Terrain } kind;
        Slot* slot; unsigned gen; int event; std::uint32_t object; unsigned button; bool inside;
        // SendTrigger2DEventByName: the trigger's event goes to another object's FSMs (Wake Region -> its parent).
        const char* forward = nullptr; const char* forwardFsm = nullptr; std::uint32_t forwardGo = 0; bool forwardChildren = false;
        // Trigger2dEvent that admits enemy bodies (collideTag empty, collideLayer empty or Enemies, and the layer
        // collision matrix lets the trigger's layer touch theirs): one OnTriggerEnter/Stay/Exit2D per enemy collider,
        // each storing that enemy in storeCollider before its event (the hero keeps the hero path above).
        bool enemies = false; int enemyLayer = -1; FsmTable::Value store{};
        bool awaitingPlacement = false;
    };
    struct VisibilityReset { Slot* slot; std::uint32_t owner; bool visible; };
    std::vector<VisibilityReset> visibilityResets_;
    struct ActivationReset { Slot* slot; std::uint32_t owner; bool active; };
    std::vector<ActivationReset> activationResets_;
    std::unordered_map<std::uint32_t, std::vector<Slot*>> slotsByOwner_;
    struct EnemyTracker {
        std::uint32_t owner;
        std::vector<std::uint32_t> enemies, spawners;
    };
    std::vector<EnemyTracker> enemyTrackers_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ignoredPairs_;
    struct PreparedArray { Slot* slot; int name; std::vector<std::uint32_t> owners; };
    std::vector<PreparedArray> prepared_;
    bool reserved(std::uint32_t owner) const {
        for (const auto& entry : prepared_)
            if (std::find(entry.owners.begin(), entry.owners.end(), owner) != entry.owners.end()) return true;
        return false;
    }
    bool freeCopy(std::uint32_t owner) const {
        const Object* copy = find(owner);
        return copy && (copy->flags & 128) && !reserved(owner) && (!copy->active || copy->destroyed);
    }
    bool bindPoolClaim(PoolClaim& claim) {
        if (claim.owner || claim.done) return true;
        for (const auto& sp : spawns_) {
            if (sp.path != claim.path || std::strcmp(sp.asset, claim.asset) || !freeCopy(sp.owner)) continue;
            for (auto& other : poolClaims_) if (other.owner == sp.owner) { other.owner = 0; other.done = true; }
            claim.owner = sp.owner;
            respawn(sp.owner, true, claim.x, claim.y, true, 0);
            Object* copy = find(sp.owner);
            copy->angleX = claim.angleX; copy->angleY = claim.angleY; copy->angle = claim.angleZ;
            if (claim.hasSmall) copy->geoSmall = claim.geoSmall;
            if (claim.hasMedium) copy->geoMedium = claim.geoMedium;
            if (claim.hasLarge) copy->geoLarge = claim.geoLarge;
            for (auto& l : battleLinks_) if (l.enemy == sp.owner) l.notified = !claim.battleScene;
            if (claim.battleScene) linkBattle(sp.owner, claim.battleScene);
            game_->enemyActive(sp.owner, true);
            trackSpawn(claim.spawner, sp.owner);
            return true;
        }
        return false;
    }
    // Instantiate returns an active object: a claim its FSM did not switch off in the same step appears now.
    void bindPoolClaims() {
        for (std::size_t i = 0; i < poolClaims_.size(); ++i) if (!poolClaims_[i].parked) bindPoolClaim(poolClaims_[i]);
    }
    int* trackedHealth(std::uint32_t owner) {
        auto* actor = find(owner);
        if (actor && actor->destroyed) return nullptr;
        if (!actor || actor->external) if (auto* hp = game_->sharedEnemyHp(owner)) return hp;
        return actor && actor->hasHealth() ? &actor->hp : nullptr;
    }
    void trackSpawn(std::uint32_t spawner, std::uint32_t enemy) {
        if (!spawner || enemyTrackers_.empty() || !trackedHealth(enemy)) return;
        for (auto& tracker : enemyTrackers_) for (auto source : tracker.spawners)
            if (source == spawner) tracker.enemies.push_back(enemy);
    }
    struct Deferred { Slot* slot; unsigned gen; int event; float time; bool pending; std::uint32_t animator = 0, play = 0, mecanim = 0; bool waited = false; };
    struct GrimmBall { std::uint32_t owner; float force, height, elapsed = 0, offset = 0, shrink = -1; };
    std::vector<GrimmBall> grimmBalls_;
    // iTweenMoveTo/MoveBy: linear move over time; the action finishes when the move ends (dropped on state exit).
    // fade: iTweenFadeTo, fx -> tx is the alpha (fy, ty unused).
    // detached: the tween belongs to a component (ColorFader), not to the action, so it neither stops on state exit nor
    // finishes the action.
    // finish: the iTween action's finishEvent (iTweenFsmAction oncomplete sends it at once, even while an everyFrame
    // action of the same state still runs: Mosquito Summon Enter has Tk2dSpriteSetColor everyframe).
    struct Tween { Slot* slot; unsigned gen; std::uint32_t go; float fx, fy, tx, ty, t, time; bool stopOnExit, fade = false, detached = false; const char* finish = nullptr; };

    template<class Bytes> static std::uint32_t u32(const Bytes& b, std::size_t o) {
        return std::uint32_t(b[o] | b[o + 1] << 8 | b[o + 2] << 16 | std::uint32_t(b[o + 3]) << 24);
    }
    static bool read(const char* path, std::vector<std::uint8_t>& bytes) {
        FILE* f = path ? std::fopen(path, "rb") : nullptr;
        if (!f) return false;
        std::uint8_t buffer[4096];
        for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) bytes.insert(bytes.end(), buffer, buffer + n);
        const bool ok = !std::ferror(f);
        std::fclose(f);
        return ok;
    }
    static bool given(FsmTable::Value v) { return v.valid() && v.tag() != 0 && !(v.tag() == 7 && v.get("none").boolean()); }
    static bool overlap(const RoomFsmGame::Box& a, const RoomFsmGame::Box& b) {
        return a.left < b.right && b.left < a.right && a.bottom < b.top && b.bottom < a.top;
    }
    PoolClaim* poolClaim(std::uint32_t handle) {
        const auto index = std::size_t(handle - claimBase);
        return (handle & claimMask) == claimBase && index < poolClaims_.size() ? &poolClaims_[index] : nullptr;
    }
    std::uint32_t resolvedOwner(std::uint32_t handle) const {
        const auto index = std::size_t(handle - claimBase);
        return (handle & claimMask) == claimBase && index < poolClaims_.size() ? poolClaims_[index].owner : handle;
    }
    // Where an owner was found last, by the low bits of its id: the objects are large, and the binary search missed the
    // PSP's cache at nearly every step. The entry is checked against the object, so a stale one only costs the search.
    mutable std::array<std::uint16_t, 1024> found_{};
    int findIndex(std::uint32_t owner) const {
        auto& hint = found_[(owner ^ (owner >> 10)) & 1023];
        if (hint < objects_.size() && objects_[hint].owner == owner) return hint;
        const int index = objects_.findOwner(owner);
        if (index >= 0) hint = std::uint16_t(index);
        return index;
    }
    Object* find(std::uint32_t owner) {
        owner = resolvedOwner(owner);
        const int index = findIndex(owner);
        return index < 0 ? nullptr : &objects_[std::size_t(index)];
    }
    const Object* find(std::uint32_t owner) const {
        owner = resolvedOwner(owner);
        const int index = findIndex(owner);
        return index < 0 ? nullptr : &objects_[std::size_t(index)];
    }
    Object* findName(const char* name) {
        for (auto& o : objects_) if (!o.destroyed && !std::strcmp(o.name, name)) return &o;
        return nullptr;
    }
    template<class V> static int indexOf(const V& v, std::uint32_t owner) {
        return v.findOwner(owner);
    }
    // Walks precomputed parent indices: the binary search per ancestor was a third of the temple FSM update.
    bool activeAt(int index) const {
        for (int depth = 0; index >= 0 && depth < 64; ++depth) {
            const Object& o = objects_[std::size_t(index)];
            if (!o.active || o.destroyed) return false;
            index = o.parentIndex;
        }
        return true;
    }
    // The room table has an authored bench (known since the load; asked every tick).
    bool namedBench_ = false;
    bool activeInHierarchy(std::uint32_t owner) const {
        // Not in the table (prefab, global): treated as active. The parents follow by index: a search per level cost
        // the PSP more than a tenth of the room logic.
        for (int depth = 0; owner && depth < 64;) {
            int index = findIndex(resolvedOwner(owner));
            if (index < 0) return true;
            // The answer is kept per row until something is switched, destroyed or given another parent.
            if (shown_.size() != objects_.size()) shown_.assign(objects_.size(), -1);
            const auto first = std::size_t(index); const bool whole = depth == 0;
            if (shown_[first] >= 0) return shown_[first] != 0;
            do {
                const Object& o = objects_[std::size_t(index)];
                if (!o.active || o.destroyed) { if (whole) shown_[first] = 0; return false; }
                owner = o.parent; index = o.parentIndex;
            } while (index >= 0 && ++depth < 64);
            if (whole && !owner) shown_[first] = 1;
            ++depth;  // a parent without an index (virtual child): looked up by its owner
        }
        return true;
    }
    mutable std::vector<signed char> shown_;  // activeInHierarchy per row: -1 not known
    void hierarchyChanged() const { shown_.clear(); }
    bool childOf(std::uint32_t owner, std::uint32_t parent) const {
        for (int depth = 0; owner && depth < 64;) {
            int index = findIndex(resolvedOwner(owner));
            if (index < 0) return false;
            do {
                const Object& o = objects_[std::size_t(index)];
                if (o.parent == parent) return true;
                owner = o.parent; index = o.parentIndex;
            } while (index >= 0 && ++depth < 64);
            ++depth;
        }
        return false;
    }
    // Each object's parent as an index, side by side: the objects are large, and a walk over all of them that asks
    // "is this below X?" (a copy spawned or destroyed, an event sent to children) searched every owner again. Removing
    // the False Knight's rubble pieces one second after the room starts took 0.64 s on a PSP-1000.
    static constexpr std::uint16_t noParent = 0xffff, looseParent = 0xfffe;  // loose: a parent id without a row index
    mutable std::vector<std::uint16_t> up_;
    void noteParent(std::size_t i) const {
        hierarchyChanged();
        if (i >= up_.size()) return;
        const Object& o = objects_[i];
        up_[i] = o.parentIndex >= 0 ? std::uint16_t(o.parentIndex) : o.parent ? looseParent : noParent;
    }
    void ensureParents() const {
        if (up_.size() == objects_.size()) return;
        up_.resize(objects_.size());
        for (std::size_t i = 0; i < up_.size(); ++i) noteParent(i);
    }
    // childOf(objects_[i].owner, owner) for a walk over many objects.
    struct Below {
        const RoomFsms& room; std::uint32_t owner; int root; bool direct;
        bool operator()(std::size_t i) const {
            if (!direct) return room.childOf(room.objects_[i].owner, owner);
            std::size_t at = i;
            for (int depth = 0; depth < 64; ++depth) {
                const auto up = room.up_[at];
                if (up == noParent) return false;
                if (up == looseParent) return room.childOf(room.objects_[i].owner, owner);
                if (int(up) == root) return true;
                at = up;
            }
            return false;
        }
        bool parentIs(std::size_t i) const {
            return !direct || room.up_[i] == looseParent ? room.objects_[i].parent == owner : int(room.up_[i]) == root;
        }
    };
    Below below(std::uint32_t owner) const {
        ensureParents();
        const int root = owner && resolvedOwner(owner) == owner ? findIndex(owner) : -1;
        return {*this, owner, root, root >= 0};
    }
    // No row hangs under this owner (a rubble piece, most projectiles): only its own FSMs and sounds are concerned.
    bool childless(std::uint32_t owner) const {
        const auto under = below(owner);
        if (!under.direct) return false;
        for (const auto up : up_) if (up == looseParent || int(up) == under.root) return false;
        return true;
    }
    // The same for an FSM's object, whose row the slot knows.
    bool slotBelow(const Slot& s, const Below& under) const {
        return s.objectIndex >= 0 && std::size_t(s.objectIndex) < objects_.size() && objects_[std::size_t(s.objectIndex)].owner == s.fsm.owner()
            ? under(std::size_t(s.objectIndex)) : childOf(s.fsm.owner(), under.owner);
    }

    bool runnable(const Slot& s) const {
        return !s.fsm.stopped() && !s.blocked && !s.activatorBlocked && !s.disabledComponent &&
               (s.objectIndex >= 0 ? activeAt(s.objectIndex) : activeInHierarchy(s.fsm.owner()));
    }
    const char* ownerName(Slot& s) { const Object* o = find(s.fsm.owner()); return o && o->name[0] ? o->name : nullptr; }
    // Start one FSM with its saved "Activated" value (PersistentBoolItem restores it before the FSM runs).
    void begin(Slot& s) {
        if (s.activatorBlocked) return;
        s.started = true;
        if (!s.variablesInitialized) {
            s.fsm.resetVariables();
            s.variablesInitialized = true;
        }
        auto* v = s.activated();
        const char* n = ownerName(s);
        if (v && v->type == 'b' && n && game_->sceneBool(n)) { v->i = 1; s.saved = true; }
        // GeoRock.LevelActivated: a saved hitsLeft replaces the FSM's Hits before it starts.
        if (auto* h = s.hits(); h && n) { h->i = game_->sceneInt(n, h->i); s.savedHits = h->i; }
        s.fsm.start(true);
    }
    void persist(Slot& s) {
        if (!s.started) return;
        // GeoRock.SaveState: hitsLeft follows the FSM's Hits.
        if (auto* h = s.hits(); h && h->i != s.savedHits) { s.savedHits = h->i; if (const char* n = ownerName(s)) game_->setSceneInt(n, h->i); }
        if (s.saved) return;
        const auto* v = s.activated();
        if (!v || v->type != 'b' || !v->i) return;
        if (const char* n = ownerName(s)) { game_->setSceneBool(n, true); s.saved = true; }
    }
    // CreateObject on a prefab with a scene twin: the twin and its children start over from their serialized state
    // at the given position and their FSMs run their start states, as a fresh instance would (AP59).
    void respawn(std::uint32_t owner, bool place, float x, float y, bool activate, [[maybe_unused]] std::uint32_t spawner,
                 const Object* corpsePose = nullptr) {
        const int root = indexOf(initial_, owner);
        if (root < 0 || objects_.size() != initial_.size()) return;
        const float dx = place ? x - initial_[std::size_t(root)].x : 0.f, dy = place ? y - initial_[std::size_t(root)].y : 0.f;
        const auto copyRows = below(owner);
        for (std::size_t k = 0; k < objects_.size(); ++k) {
            const auto id = initial_[k].owner;
            if (id != owner && !copyRows(k)) continue;
            const bool external = objects_[k].external;
            objects_[k] = Object(initial_[k]); objects_[k].external = external; noteParent(k);
            objects_[k].x += dx; objects_[k].y += dy; objects_[k].changed = true; ++revision_;
            if (id != owner) animTranslate(objects_[k], dx, dy);  // a level child's box is in world space
            // A pooled prefab instance (export flag 128) is stored inactive; spawning it switches its root on.
            if (activate && id == owner) { objects_[k].active = true; hierarchyChanged(); }
        }
        if (activate) {
            lastSpawned_ = owner;
            for (auto& bullet : bullets_) if (bullet.owner == owner) {
                bullet.phase = 0;
                bullet.scale = range(bullet.settings[0], bullet.settings[1]);
                Object& object = objects_[std::size_t(root)];
                object.colliderOn = true;
                object.transformCollider = true;
                object.scaleX = object.scaleY = bullet.scale;
                object.clip = "Idle"; object.clipFrame = 0; ++object.clipPlays; clipsChanged_ = true;
            }
            // The copy's Rigidbody2D bodies start over: serialized gravityScale and body type, awake when they fall.
            for (auto& b : falls_) if (b.owner == owner || childOf(b.owner, owner)) {
                Object* o = find(b.owner); if (!o) continue;
                b.type = b.type0; o->gravity = b.gravity; b.touching = false; b.steps = 0; b.speed = b.rest = 0; b.spin = 0;
                b.awake = b.type == 0 && b.gravity != 0;
            }
            // Enabling the copy plays its playOnAwake particle systems from the start (Barrel Dust Trail, Shockwave
            // Roll Dust); the others wait for PlayParticleEmitter.
            for (auto& em : particles_.emitters())
                if (em.owner == owner || childOf(em.owner, owner)) {
                    em.playing = (em.flags & EnemyParticles::PlayOnAwake) && activeInHierarchy(em.owner);
                    em.emitting = (em.flags & EnemyParticles::EmissionOn) != 0; em.time = em.carry = 0; em.rate = em.f[1];
                }
            for (auto& v : poolVisuals_) if (v.owner == owner) {
                ++v.serial;
                if ((v.flags & 32) && (!v.didScale || (v.flags & 64))) { v.randomScale = range(v.randomScaleMin, v.randomScaleMax); v.didScale = true; }
                if (v.flags & 32) if (Object* o = find(owner)) { o->scaleX = v.randomScale; o->scaleY = v.randomScale; }
                enableBody(v);
            }
        }
        if (corpsePose) {
            auto& corpse = objects_[std::size_t(root)];
            corpse.scaleX *= corpsePose->scaleX; corpse.scaleY *= corpsePose->scaleY;
            corpse.angle = corpsePose->angle;
            corpse.vx = corpsePose->vx; corpse.vy = corpsePose->vy;
        }
        if (activate) trackSpawn(spawner, owner);
        if (lifetimeObserver_) lifetimeObserver_(lifetimeContext_, owner, spawner, objects_[std::size_t(root)].parent, true);
        ensureParents();
        for (auto& s : slots_) if (s->fsm.owner() == owner || slotBelow(*s, copyRows)) {
            s->started = s->saved = false;
            s->variablesInitialized = false;
            // runnable() is false for an FSM DestroySelf stopped; the fresh instance runs regardless.
            if (!s->blocked && (s->objectIndex >= 0 ? activeAt(s->objectIndex) : activeInHierarchy(s->fsm.owner()))) begin(*s);
        }
    }
    // HealthManager.Die: hp 0, dead, the object switched off (its FSMs stop running with it).
    // HealthManager.Die also sends KILLED to sendKilledTo (SetSendKilledToObject), which was stored but never sent.
    void kill(Object& o, const float* direction = nullptr) {
        if (o.dead) return;
        if (playEnemyDeath(o.owner, o.x, o.y) && game_) game_->enemyDeathFreeze();
        o.hp = 0; o.dead = true;
        for (const auto& link : corpseLinks_) if (link.enemy == o.owner && !activeInHierarchy(link.owner)) {
            float x = o.x + link.x, y = o.y + link.y;
            Object pose;
            if (link.flags & 1) {
                toWorld(o, link.x, link.y, x, y);
                pose.scaleX = std::copysign(1.f, o.scaleX); pose.scaleY = std::copysign(1.f, o.scaleY);
            }
            pose.angle = link.flags & 2 ? o.angle : 0.f;
            if (direction) {
                const int cardinal = int(std::floor(*direction / 90.f + .5f)) & 3;
                const bool low = link.flags & 8, facesRight = link.flags & 4;
                float angle = 270.f, speed = link.speed;
                if (cardinal == 0 || cardinal == 2) {
                    angle = cardinal == 0 ? (low ? 10.f : 60.f) : (low ? 170.f : 120.f);
                    pose.scaleX *= std::copysign(1.f, o.scaleX) * ((cardinal == 0) == facesRight ? -1.f : 1.f);
                } else if (cardinal == 1) { angle = range(75.f, 105.f); speed *= 1.3f; }
                pose.vx = std::cos(angle * .017453293f) * speed; pose.vy = std::sin(angle * .017453293f) * speed;
            }
            const auto corpse = placedTwin(link.owner);
            respawn(corpse, true, x, y, true, 0, &pose);
            startCorpse(corpse, o.owner);
            break;
        }
        setActive(o.owner, false); o.changed = true; ++revision_; enemyKilled(o.owner);
        if (o.sendKilledTo) sendTo("KILLED", o.sendKilledTo, false, nullptr);
    }
    // DestroySelf/DestroyObject finishes the current action/state chain, then Unity destroys at frame end.
    void destroy(std::uint32_t owner, bool detachChildren = false) {
        Object* o = find(owner);
        if (!o || o->destroyed || o->pendingDestroy) return;
        o->pendingDestroy = true;
        pendingDestroys_.push_back({owner, detachChildren});
    }
    void applyPendingDestroys() {
        auto pendingDestroys = std::move(pendingDestroys_);
        for (const auto& pending : pendingDestroys) {
            Object* o = find(pending.owner);
            if (!o || o->destroyed) continue;
            setActive(pending.owner, false);
            std::vector<std::uint32_t> children;
            {
                const auto under = below(pending.owner);
                for (std::size_t i = 0; i < objects_.size(); ++i) if (under(i) && !objects_[i].destroyed) children.push_back(objects_[i].owner);
            }
            if (lifetimeObserver_) lifetimeObserver_(lifetimeContext_, pending.owner, 0, o->parent, false);
            o->destroyed = true; hierarchyChanged(); o->pendingDestroy = false; o->changed = true; ++revision_;
            for (const auto child : children) {
                auto* c = find(child);
                if (!c) continue;
                if (pending.detachChildren) { c->parent = 0; c->parentIndex = -1; noteParent(std::size_t(findIndex(child))); c->changed = true; ++revision_; continue; }
                c->destroyed = true; hierarchyChanged(); c->pendingDestroy = false; c->changed = true; ++revision_;
            }
            if (childless(pending.owner)) {
                if (auto it = slotsByOwner_.find(pending.owner); it != slotsByOwner_.end()) for (auto* s : it->second) s->fsm.stop();
                continue;
            }
            const auto under = below(pending.owner);
            for (auto& s : slots_) if (s->fsm.owner() == pending.owner ||
                                        (!pending.detachChildren && slotBelow(*s, under))) s->fsm.stop();
        }
    }
    // The Knight's transform sits above its body collider's bottom: BoxCollider2D offset y -0.75, size y 1.28125
    // (_private/knight-fsms resources.assets-13753). GetPosition / SetPosition work on the transform; with the feet
    // instead, the Maskfly's Hero Range ray ended on the ground under the hero and always reported the view obscured,
    // so pigeons never flew (Fungus1_01 2026-12-06).
    static constexpr float heroPivot = 0.75f + 1.28125f / 2;
    // Position as GetPosition reports it (the hero: its transform, heroPivot above the feet centre).
    bool position(std::uint32_t go, float& x, float& y) {
        if (go == hero) { const auto b = game_->heroBox(); x = (b.left + b.right) * .5f; y = b.bottom + heroPivot; return true; }
        if (go == mainCamera) return game_ && game_->cameraCenter(x, y);
        if (const auto* o = find(go)) { x = o->x; y = o->y; return true; }
        if (const auto* claim = poolClaim(go); claim && !claim->done) { x = claim->x; y = claim->y; return true; }
        return false;
    }
    void place(std::uint32_t go, float x, float y) {
        if (go == hero) game_->setHeroPosition(x, y - heroPivot); else if (auto* o = find(go)) { o->x = x; o->y = y; }
        else if (auto* claim = poolClaim(go)) { claim->x = x; claim->y = y; }
    }
    // Transform.TransformPoint / InverseTransformPoint of a parent from the table: its world position, world z angle and
    // lossy scale (the product of the table scales up its chain; an FsmBody root carries its placement scale).
    void lossyScale(const Object& p, float& sx, float& sy) {
        sx = 1; sy = 1;
        for (const Object* q = &p; q; q = q->parent ? find(q->parent) : nullptr) { sx *= q->scaleX; sy *= q->scaleY; }
    }
    void toWorld(const Object& p, float lx, float ly, float& wx, float& wy) {
        float sx, sy; lossyScale(p, sx, sy);
        const float a = p.angle * 0.017453293f, c = std::cos(a), s = std::sin(a), x = lx * sx, y = ly * sy;
        wx = p.x + c * x - s * y; wy = p.y + s * x + c * y;
    }
    void toLocal(const Object& p, float wx, float wy, float& lx, float& ly) {
        float sx, sy; lossyScale(p, sx, sy);
        const float a = p.angle * 0.017453293f, c = std::cos(a), s = std::sin(a), dx = wx - p.x, dy = wy - p.y;
        lx = (c * dx + s * dy) / (sx != 0 ? sx : 1.f); ly = (-s * dx + c * dy) / (sy != 0 ? sy : 1.f);
    }
    // A pooled instance's collider bounds are stored around its origin; scene objects' bounds are in world space.
    static RoomFsmGame::Box worldBox(const Object& o) {
        if (!(o.flags & 128)) return o.box;
        if (o.transformCollider) {
            const float radians = o.angle * .017453293f;
            const float cosine = std::cos(radians), sine = std::sin(radians);
            const float centerX = (o.box.left + o.box.right) * .5f * o.scaleX;
            const float centerY = (o.box.bottom + o.box.top) * .5f * o.scaleY;
            const float halfX = std::fabs((o.box.right - o.box.left) * .5f * o.scaleX);
            const float halfY = std::fabs((o.box.top - o.box.bottom) * .5f * o.scaleY);
            const float x = o.x + cosine * centerX - sine * centerY;
            const float y = o.y + sine * centerX + cosine * centerY;
            const float extentX = std::fabs(cosine) * halfX + std::fabs(sine) * halfY;
            const float extentY = std::fabs(sine) * halfX + std::fabs(cosine) * halfY;
            return {x - extentX, y - extentY, x + extentX, y + extentY};
        }
        return {o.box.left + o.x, o.box.bottom + o.y, o.box.right + o.x, o.box.top + o.y};
    }
    // AlertRange.Find: the first direct child with an AlertRange (named childName when given).
    std::uint32_t alertRangeOf(std::uint32_t root, const char* childName) {
        if (!root) return 0;
        for (const auto& c : objects_)
            if ((c.components() & 4) && c.parent == root && (!childName || !*childName || !std::strcmp(c.name, childName)))
                return c.owner;
        return 0;
    }
    std::vector<std::uint32_t> alertRanges_; std::size_t alertRangesFor_ = ~std::size_t(0);
    bool canSeeHero(std::uint32_t go) {
        const Object* o = find(go);
        if (!o || !(o->components() & 8) || !game_) return false;
        bool ranges = false, inRange = false;  // GetComponentsInChildren<AlertRange> (Awake)
        // Component bits are fixed when the room loads: list the AlertRange objects once, not per enemy and step.
        if (alertRangesFor_ != objects_.size()) {
            alertRangesFor_ = objects_.size(); alertRanges_.clear();
            for (std::size_t i = 0; i < objects_.size(); ++i) if (objects_[i].components() & 4) alertRanges_.push_back(std::uint32_t(i));
        }
        const auto under = below(go);
        for (const auto i : alertRanges_)
            if (const auto& c = objects_[i]; under(i)) { ranges = true; inRange = inRange || heroInside(c.owner); }
        if (ranges && !inRange) return false;
        const auto h = game_->heroBox();
        const float dx = (h.left + h.right) * .5f - o->x, dy = (h.bottom + h.top) * .5f - o->y;
        const float len = std::sqrt(dx * dx + dy * dy);
        float hit = 0;
        return len <= 1e-4f || !game_->terrainRay(o->x, o->y, dx / len, dy / len, len, hit) || hit >= len;
    }
    // HealthManager / Recoil fields an FSM set and the native enemy has no slot for yet; few objects, kept apart.
    struct EnemyState { std::uint32_t owner; int invincibleFrom = 0; bool deathReset = false; };
    std::vector<EnemyState> enemyStates_;
    EnemyState& enemyState(std::uint32_t owner) {
        for (auto& e : enemyStates_) if (e.owner == owner) return e;
        enemyStates_.push_back({owner}); return enemyStates_.back();
    }
    bool heroInside(std::uint32_t owner) {
        Object* o = find(owner);
        if (!(o && (o->flags & 16) && o->colliderOn && activeInHierarchy(owner) && overlap(game_->heroBox(), worldBox(*o)))) return false;
        const Circle* c = circleOf(owner);
        return !c || circleTouches(*o, c->r, game_->heroBox());
    }
    // ChaseObjectV2 / DecelerateV2 (decompiled), one FixedUpdate.
    struct Motor { Slot* slot; unsigned gen; std::uint32_t go, target; bool chase; float a, b, ox, oy; };
    void drive(const Motor& m) {
        Object* o = find(m.go);
        if (!o || o->destroyed) return;
        if (m.chase) {
            float tx, ty;
            if (m.target == hero) { const auto h = game_->heroBox(); tx = (h.left + h.right) * .5f; ty = (h.bottom + h.top) * .5f; }
            else if (!position(m.target, tx, ty)) return;
            float dx = tx + m.ox - o->x, dy = ty + m.oy - o->y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len > 1) { dx /= len; dy /= len; }
            // AddForce (ForceMode2D.Force, mass 1): the velocity changes by force * fixed step.
            o->vx += dx * m.b * fixedStep; o->vy += dy * m.b * fixedStep;
            const float v = std::sqrt(o->vx * o->vx + o->vy * o->vy);
            if (v > m.a && v > 0) { o->vx *= m.a / v; o->vy *= m.a / v; }
        } else {
            // Each component is scaled and stops at 0 instead of changing sign.
            const auto slow = [&](float& c) { const float n = c * m.a; c = (c < 0 && n > 0) || (c > 0 && n < 0) ? 0.f : n; };
            slow(o->vx); slow(o->vy);
        }
    }
    std::uint32_t global(const char* n) {
        if (!std::strcmp(n, "Hero") || !std::strcmp(n, "HeroController")) return hero;
        if (!std::strcmp(n, "GameManager")) return gameManager;
        if (!std::strcmp(n, "DialogueManager")) return dialogueManager;
        if (!std::strcmp(n, "DialogueText")) return dialogueText;
        if (!std::strcmp(n, "AreaTitle")) return areaTitle;
        // In the global table (global-fsms.bin) the PlayMaker globals MainCamera and HUD Blanker are real objects: the
        // GameCameras tk2dCamera (CameraFade) and Blanker (Blanker Control), so 2dtk Blanker links itself into
        // CameraFade as in the original. Room tables keep the handles the game answers for.
        if (!std::strcmp(n, "MainCamera") || !std::strcmp(n, "Main Camera")) {
            const Object* o = findName("tk2dCamera");
            return o && fsm(o->owner, "CameraFade") ? o->owner : mainCamera;
        }
        if (!std::strcmp(n, "HUD Blanker White")) {
            const Object* o = findName("Blanker White");
            return o && fsm(o->owner, "Blanker Control") ? o->owner : hudBlankerWhite;
        }
        if (!std::strcmp(n, "HUD Blanker")) {
            const Object* o = findName("Blanker");
            return o && fsm(o->owner, "Blanker Control") ? o->owner : hudBlanker;
        }
        return 0;
    }
    // A trigger's collideTag the hero matches: none, empty or "Player".
    static bool heroTag(FsmInstance& f, FsmTable::Value v) {
        if (!v.valid()) return true;
        const char* tag = f.text(v);
        return !tag || !*tag || !std::strcmp(tag, "Player");
    }
    const char* eventName(FsmInstance& f, FsmTable::Value v) {
        if (v.tag() == 7 && v.get("event").valid()) { const int id = v.get("event").stringId(); return id >= 0 ? table_->string(unsigned(id)) : nullptr; }
        return f.text(v);
    }
    // An event to a target other than this FSM: the objects the game stands in for, broadcast (4), or a GameObject's
    // FSMs (1-3). SendEvent* immediate and delayed sends both come here.
    void deliver(FsmInstance& f, const char* e, int target, std::uint32_t go, bool children, const char* fsmName, bool excludeSelf = false) {
        auto& g = *game_;
        if (go == dialogueManager) { g.dialogueBox(!std::strcmp(e, "BOX UP")); return; }
        // The tutorial frame: CLOSE takes Charm Tute Msg from Stop to Down (Stop off, DOWN to every fader, 1 s, then
        // Destroy); its other events go to its own faders, which the game draws.
        if (go == kItemTute) {
            if (!std::strcmp(e, "CLOSE") && itemMsg_.tute && itemMsg_.closed < 0) itemMsg_.closed = clock_;
            return;
        }
        if (go == cameraParent) { g.cameraParentEvent(e); return; }
        if (go == hudBlanker) { g.hudBlankerEvent(e); return; }
        if (go == hudBlankerWhite) { g.hudBlankerWhiteEvent(e); return; }
        if (go == mainCamera) { if (!std::strcmp(e, "FADE OUT") || !std::strcmp(e, "FADE IN")) g.cameraFade(f.owner(), e[5] == 'O'); return; }
        if (target == 4) { broadcast(e, excludeSelf ? &f : nullptr); return; }
        if (target >= 1 && target <= 3) sendTo(e, go, children, fsmName, excludeSelf && target == 1 ? &f : nullptr);
    }
    void sendTo(const char* event, std::uint32_t go, bool children, const char* fsmName, const FsmInstance* except = nullptr) {
        const auto under = below(go);
        for (auto& s : slots_) {
            if (&s->fsm == except) continue;
            if (!(s->fsm.owner() == go || (children && slotBelow(*s, under))) || !runnable(*s)) continue;
            if (fsmName && *fsmName && std::strcmp(s->fsm.name(), fsmName)) continue;
            if (!s->started) begin(*s);
            s->fsm.send(event);
        }
    }
    void defer(Slot& s, int event, float time, bool pending) { deferred_.push_back({&s, s.fsm.generation(), event, time, pending}); }
    void listen(Slot& s, Listener::Kind kind, int event, std::uint32_t object, unsigned button) {
        if (event < 0) return;
        const bool awaitingPlacement = kind == Listener::Enter && !game_->heroInPosition();
        listeners_.push_back({kind, &s, s.fsm.generation(), event, object, button,
                              kind != Listener::Button && kind != Listener::Nail && kind != Listener::DreamNail &&
                              !awaitingPlacement && heroInside(object)});
        listeners_.back().awaitingPlacement = awaitingPlacement;
    }
    static unsigned buttonOf(const char* name) {
        if (!std::strcmp(name, "Up")) return RoomFsmGame::Up;
        if (!std::strcmp(name, "Down")) return RoomFsmGame::Down;
        if (!std::strcmp(name, "Left")) return RoomFsmGame::Left;
        if (!std::strcmp(name, "Right")) return RoomFsmGame::Right;
        if (!std::strcmp(name, "Jump")) return RoomFsmGame::Jump;
        if (!std::strcmp(name, "Attack")) return RoomFsmGame::Attack;
        if (!std::strcmp(name, "Cast")) return RoomFsmGame::Cast;
        if (!std::strcmp(name, "Inventory")) return RoomFsmGame::Inventory;
        return 0;
    }
    // FSM variable of another FSM on an object (SetFsm*/GetFsm*).
    FsmInstance::Var* remote(std::uint32_t go, const char* fsmName, const char* variable, Slot** owner = nullptr) {
        for (auto& s : slots_) {
            if (s->fsm.owner() != go || (fsmName && *fsmName && std::strcmp(s->fsm.name(), fsmName))) continue;
            if (auto* v = s->fsm.variable(variable)) { if (owner) *owner = s.get(); return v; }
        }
        return nullptr;
    }

    Slot* findSlot(std::uint32_t go, const char* fsmName) {
        for (auto& slot : slots_)
            if (slot->fsm.owner() == go && (!fsmName || !*fsmName || !std::strcmp(slot->fsm.name(), fsmName))) return slot.get();
        return nullptr;
    }

    bool action(Slot& s, const char* type, FsmTable::Value p, std::uint16_t typeId = FsmTable::ActionOther) {
        auto& f = s.fsm;
        auto& g = *game_;
        const auto obj = [&](const char* key) { return f.object(p.get(key)); };
        if (!std::strcmp(type, "MakeEnemyDreamnailReactionReady")) return true;
        if (!std::strcmp(type, "EnableFSM")) {
            const auto target = obj("gameObject");
            const char* name = f.text(p.get("fsmName"));
            if (auto* targetSlot = findSlot(target ? target : s.fsm.owner(), name)) {
                const bool on = f.flag(p.get("enable"));
                if (f.flag(p.get("resetOnExit"))) {
                    s.enableFsmReset = targetSlot;
                    s.enableFsmExitDisabled = on;
                }
                targetSlot->disabledComponent = !on;
            }
            return true;
        }
        if (!std::strcmp(type, "GhostMovement")) {
            if (auto* body = find(obj("gameObject"))) {
                const float xMin = f.num(p.get("xPosMin")), xMax = f.num(p.get("xPosMax"));
                const float yMin = f.num(p.get("yPosMin")), yMax = f.num(p.get("yPosMax"));
                const float ax = f.num(p.get("accel_x")), sx = f.num(p.get("speedMax_x"));
                const float ay = f.num(p.get("accel_y")), sy = f.num(p.get("speedMax_y"));
                int dx = f.integer(p.get("direction_x")), dy = f.integer(p.get("direction_y"));
                const auto move = [](float pos, float min, float max, float accel, float speed, float& velocity, int& direction) {
                    if (!direction) {
                        if (velocity > -speed) velocity = std::max(-speed, velocity - accel);
                        if (pos < min) direction = 1;
                    } else {
                        if (velocity < speed) velocity = std::min(speed, velocity + accel);
                        if (pos > max) direction = 0;
                    }
                };
                move(body->x, xMin, xMax, ax, sx, body->vx, dx);
                move(body->y, yMin, yMax, ay, sy, body->vy, dy);
                f.storeInt(p.get("direction_x"), dx); f.storeInt(p.get("direction_y"), dy);
                if (!(body->flags & 128)) setDriven(*body);
            }
            return true;
        }
        // Events to other objects (Self is handled by the runtime).
        // SendEvent / SendEventByName / SendEventByNameV2 (decompiled; V2 takes the event name as an FsmString): with
        // delay < 0.001 the event goes out at once and the action finishes unless everyFrame; otherwise Fsm.DelayedEvent
        // sends it after delay and the action finishes when it has been sent. everyFrame sends it again on every update
        // (OnUpdate, whatever the delay). A delayed event outlives the state: PlayMaker keeps it in the FSM's delayed
        // list until it is sent. Immediate one-shot Self sends of SendEvent / SendEventByName run in fsm_table.hpp.
        const bool sendRun = !std::strcmp(type, "SendEvent run") || !std::strcmp(type, "SendEventByName run") ||
                             !std::strcmp(type, "SendEventByNameV2 run");
        const bool byNameV2 = !std::strncmp(type, "SendEventByNameV2", 17);
        if (!std::strcmp(type, "SendEventByName") || !std::strcmp(type, "SendEvent") || !std::strcmp(type, "SendEventByNameV2") ||
            sendRun) {
            const auto t = p.get("eventTarget");
            const char* e = byNameV2 ? f.text(p.get("sendEvent")) : eventName(f, p.get("sendEvent"));
            if (e && !*e) e = nullptr;
            if (!e) return true;
            const int target = int(t.get("target").number(-1));
            const auto go = f.object(t.get("go"));
            const bool children = t.get("children").boolean(), excludeSelf = t.get("exclude").boolean();
            const char* fsmName = f.text(t.get("fsmName"));
            const bool every = !sendRun && p.get("everyFrame").boolean();
            const char* run = !type[9] ? "SendEvent run" : byNameV2 ? "SendEventByNameV2 run" : "SendEventByName run";
            const float delay = sendRun ? 0.f : f.num(p.get("delay"));
            if (delay >= .001f) {
                delayedSends_.push_back({&s, s.fsm.generation(), std::string(e), target, go, children,
                                         std::string(fsmName ? fsmName : ""), fsmName != nullptr, delay, !every, excludeSelf});
                if (every) repeats_.push_back({&s, s.fsm.generation(), run, p, 0.f, 0.f});
                return false;
            }
            if (target == 0) {
                // To this FSM (SendEventByNameV2 Self): the transition leaves the state, so an everyFrame repeat ends there.
                const int id = table_->find(e);
                if (id < 0) return !every;
                if (sendRun) { s.fsm.sendId(id); return true; }
                defer(s, id, 0, true);
                return false;
            }
            deliver(f, e, target, go, children, fsmName, excludeSelf);
            if (every) { repeats_.push_back({&s, s.fsm.generation(), run, p, 0.f, 0.f}); return false; }
            return true;
        }
        // SendEventByScale (decompiled): positiveEvent when the object's x (or y) scale is above 0, else negativeEvent,
        // to the event target. Only x scale is tracked here; the hero's scale is -1 facing right (GetScale above).
        if (!std::strcmp(type, "SendEventByScale")) {
            const auto go = obj("gameObject");
            float sc = 1;
            if (go == hero) sc = g.heroFacingRight() ? -1.f : 1.f; else if (const auto* o = find(go)) sc = o->scaleX;
            const auto ev = p.get(sc > 0 ? "positiveEvent" : "negativeEvent");
            const auto t = p.get("eventTarget");
            const int target = int(t.get("target").number(0));
            if (target <= 0) { const int id = f.eventId(ev); if (id < 0) return true; defer(s, id, 0, true); return false; }
            const char* e = eventName(f, ev); if (!e) return true;
            const FsmInstance* except = t.get("exclude").boolean() ? &f : nullptr;
            if (target == 4) broadcast(e, except);
            else if (target <= 3) sendTo(e, f.object(t.get("go")), t.get("children").boolean(), f.text(t.get("fsmName")), target == 1 ? except : nullptr);
            return true;
        }
        // Objects.
        // Enemy bridge (decompiled, build/psp/enemy-bridge-decomp*.txt). AlertRange.IsHeroInRange: the hero inside the
        // child's trigger (a circle exported as its box [A]). LineOfSightDetector.CanSeeHero: some AlertRange of the
        // object sees the hero (when it has any) and Physics2D.Raycast from the object to the hero on the terrain layer
        // (256) hits nothing. HealthManager / Recoil fields are kept for the game to read (enemyState).
        // Rigidbody2D movement (decompiled): each runs on enter and then every fixed step while the state runs
        // (AddForce2dV2 only with everyFrame).
        if (!std::strcmp(type, "ChaseObject") || !std::strcmp(type, "DistanceFly") || !std::strcmp(type, "Decelerate") ||
            !std::strcmp(type, "AddForce2dV2")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 0};
            if (type[0] == 'C') {
                a.mode = 'C'; a.ax = f.num(p.get("acceleration")); a.mx = f.num(p.get("speedMax"));
                a.target = f.object(p.get("target")); a.spread = f.num(p.get("targetSpread"));
                a.lo = f.num(p.get("spreadResetTimeMin")); a.hi = f.num(p.get("spreadResetTimeMax"));
                chaseObject(*o, a, 0);
            } else if (type[0] == 'D' && type[1] == 'i') {
                a.mode = 'D'; a.ax = f.num(p.get("acceleration")); a.mx = f.num(p.get("speedMax"));
                a.target = f.object(p.get("target")); a.offset = f.num(p.get("distance"));
                a.y = p.get("targetsHeight").boolean(); a.py = f.num(p.get("height"));
                distanceFly(*o, a);
            } else if (type[0] == 'D') {
                a.mode = 'S'; a.ax = f.num(p.get("deceleration")); decelerate(*o, a);
            } else {
                a.mode = 'F';
                float fx = 0, fy = 0, fz = 0;
                if (given(p.get("vector"))) f.vec(p.get("vector"), fx, fy, fz);
                else { fx = f.num(p.get("x")); fy = f.num(p.get("y")); }
                if (given(p.get("vector3"))) f.vec(p.get("vector3"), fx, fy, fz);
                if (given(p.get("x"))) fx = f.num(p.get("x"));
                if (given(p.get("y"))) fy = f.num(p.get("y"));
                a.ax = fx; a.ay = fy;
                // The original tests the FsmFloat fields against null: a serialized cap applies even when it is 0.
                if (p.get("maxSpeedX").valid()) a.capX = std::fabs(f.num(p.get("maxSpeedX")));
                if (p.get("maxSpeedY").valid()) a.capY = std::fabs(f.num(p.get("maxSpeedY")));
                if (p.get("maxSpeed").valid()) a.cap = std::fabs(f.num(p.get("maxSpeed")));
                addForce(*o, a);
                if (!p.get("everyFrame").boolean()) return true;
            }
            // Never finished while the state runs (the original actions do not call Finish); pending keeps them out of
            // the generic everyFrame repeat, which would apply them a second time.
            accels_.push_back(a);
            return false;
        }
        // GetComponent (decompiled): stores the object's component of the variable's type. The runtime answers the
        // components FSMs read this way (AlertRange, LineOfSightDetector, HealthManager) by their object, so the object
        // stands in for its component.
        // GetVelocityAsAngle (decompiled): atan2(vx, -vy) in degrees - 90, into [0, 360) (everyFrame repeats it).
        if (!std::strcmp(type, "GetVelocityAsAngle")) {
            if (const auto* o = find(obj("gameObject"))) {
                float a = std::atan2(o->vx, -o->vy) * 57.2957795f - 90.f;
                if (a < 0) a += 360.f;
                f.store(p.get("storeAngle"), a);
            }
            return true;
        }
        // DecelerateXY (decompiled), mode 'X': velocity components multiplied by decelerationX / Y (when given), never
        // past 0, and zeroed below 0.001; each fixed step until the state exits. DistanceFlyV2, mode 'V': DistanceFly
        // with stayLeft / stayRight. RotateTo, mode 'R': angle moves toward targetAngle at speed degrees a second.
        if (!std::strcmp(type, "DecelerateXY") || !std::strcmp(type, "DistanceFlyV2") || !std::strcmp(type, "RotateTo")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 0};
            if (type[0] == 'D' && type[1] == 'e') {
                a.mode = 'X'; a.x = given(p.get("decelerationX")); a.y = given(p.get("decelerationY"));
                a.ax = f.num(p.get("decelerationX")); a.ay = f.num(p.get("decelerationY"));
                decelerateXY(*o, a);
            } else if (type[0] == 'D') {
                a.mode = 'V'; a.ax = f.num(p.get("acceleration")); a.mx = f.num(p.get("speedMax"));
                a.target = f.object(p.get("target")); a.offset = f.num(p.get("distance"));
                a.y = p.get("targetsHeight").boolean(); a.py = f.num(p.get("height"));
                a.lo = f.flag(p.get("stayLeft")) ? 1.f : 0.f; a.hi = f.flag(p.get("stayRight")) ? 1.f : 0.f;
                distanceFly(*o, a);
            } else {
                a.mode = 'R'; a.ax = f.num(p.get("targetAngle")); a.ay = f.num(p.get("speed"));
            }
            accels_.push_back(a);
            return false;
        }
        // GetColliderRange (decompiled): the BoxCollider2D's world bounds (offset transformed, size unscaled).
        // GetRandomObject (decompiled): GameObject.FindGameObjectsWithTag(withTag) (active objects only), one picked with
        // Random.Range; none -> storeResult null. Only Teleplane is exported as a tag (the one enemy FSMs use); others
        // find nothing [A].
        // SetTag (decompiled): GameObject.tag. Only Teleplane is a tag the runtime knows (GetRandomObject).
        // GetAngleToTarget (decompiled): Vector3.Angle(target - position (y = own when ignoreHeight), transform.forward).
        // A 2D object's forward is +z, perpendicular to any XY offset: 90, or 0 for a zero offset.
        if (!std::strcmp(type, "GetAngleToTarget")) {
            float sx, sy, tx = 0, ty = 0, tz = 0;
            if (!position(obj("gameObject"), sx, sy)) return true;
            const auto target = f.object(p.get("targetObject"));
            float ox, oy;
            const bool has = position(target, ox, oy);
            if (!has && !f.vec(p.get("targetPosition"), tx, ty, tz)) return true;
            if (has) { tx = ox; ty = oy; float px = 0, py = 0, pz = 0; if (f.vec(p.get("targetPosition"), px, py, pz)) { tx += px; ty += py; } }
            if (!given(p.get("ignoreHeight")) || f.flag(p.get("ignoreHeight"))) ty = sy;
            f.store(p.get("storeAngle"), (tx - sx) * (tx - sx) + (ty - sy) * (ty - sy) > 0 ? 90.f : 0.f);
            return true;
        }
        // SetBoxCollider2DSizeVector (decompiled): the box collider's size and offset when given, both in the object's
        // local space. A scene object's box is stored in world space around its pivot (stepFalls: the placed position, or
        // the current one with transformCollider); a pooled copy's around its origin. Writing the local offset as is put
        // Hornet 2's box 30 units under her, so her floor rays started below the arena floor and she fell out of the room.
        if (!std::strcmp(type, "SetBoxCollider2DSizeVector")) {
            if (auto* o = find(obj("gameObject1")); o && o->box.right > o->box.left) {
                float sx = 1, sy = 1; lossyScale(*o, sx, sy);
                const bool pooled = o->flags & 128;
                const float px = pooled ? 0.f : o->transformCollider ? o->x : o->initialX;
                const float py = pooled ? 0.f : o->transformCollider ? o->y : o->initialY;
                float cx = (o->box.left + o->box.right) * .5f, cy = (o->box.bottom + o->box.top) * .5f;
                float w = o->box.right - o->box.left, h = o->box.top - o->box.bottom, z = 0;
                if (given(p.get("size"))) { f.vec(p.get("size"), w, h, z); w *= std::fabs(sx); h *= std::fabs(sy); }
                if (given(p.get("offset"))) { float ox = 0, oy = 0; f.vec(p.get("offset"), ox, oy, z); cx = px + ox * sx; cy = py + oy * sy; }
                o->box = {cx - w * .5f, cy - h * .5f, cx + w * .5f, cy + h * .5f}; o->changed = true; ++revision_;
            }
            return true;
        }
        if (!std::strcmp(type, "BehaviourListAdd") || !std::strcmp(type, "BehaviourListRemove") || !std::strcmp(type, "SetLayer"))
            return true;
        if (!std::strcmp(type, "SetTag")) {
            if (auto* o = find(obj("gameObject"))) {
                const char* tag = f.text(p.get("tag"));
                if (tag && !std::strcmp(tag, "Teleplane")) o->mark |= 16; else o->mark &= std::uint8_t(~16u);
            }
            return true;
        }
        // SetDreamNailConvo (decompiled): EnemyDreamnailReaction.SetConvoTitle(title) when title is set.
        if (!std::strcmp(type, "SetDreamNailConvo")) {
            const char* title = f.text(p.get("title"));
            if (const auto o = obj("target"); o && title && *title) g.dreamNailConvo(o, title);
            return true;
        }
        // PreventInvincibleEffect (decompiled): target's HealthManager.SetPreventInvincibleEffect(preventEffect), then
        // Finish. The flag gates Invincible()'s clink: hero recoil, FreezeMoment, camera shake, block-hit effect and sound
        // (the events BLOCKED HIT / HIT still go out). Room-table HealthManagers do not model the clink, so only the
        // game's enemies take it.
        if (!std::strcmp(type, "PreventInvincibleEffect")) {
            if (const auto o = obj("target")) g.preventInvincibleEffect(o, f.flag(p.get("preventEffect")));
            return true;
        }
        // EnsurePersonalPoolCreatedInChildren (decompiled): PersonalObjectPool.CreateStartupPools on each pool in the
        // children that has not started, then Finish; PreSpawnCorpsesInChildren: EnemyDeathEffects.PreInstantiate on
        // each in the children, then Finish. Both only create instances ahead of their first use (inactive); the PSP
        // creates a pooled instance or corpse when it is used, so nothing an FSM or the player sees differs.
        // Ported as finishing at once. [no-op port]
        if (!std::strcmp(type, "EnsurePersonalPoolCreatedInChildren")) return true;
        // Same as above: corpse warm-up only. [no-op port]
        if (!std::strcmp(type, "PreSpawnCorpsesInChildren")) return true;
        // SpawnBlood (decompiled): GlobalPrefabDefaults.SpawnBlood at spawnPoint + position, one burst of the original
        // blood splatter (resources.assets 7991): round(spawnMin..spawnMax x amountMultiplier 1.3) particles, start speed
        // speedMin..speedMax x speedMultiplier 1.2 (GlobalPrefabDefaults resources.assets 26104), over the arc angleMin..
        // angleMax; colorOverride replaces the start colour. SpawnBloodTime: the same on the first update and then every
        // delay seconds, never finishing.
        if (!std::strcmp(type, "SpawnBloodTime")) {
            const float d = f.num(p.get("delay"));
            repeats_.push_back({&s, s.fsm.generation(), "SpawnBlood", p, d, d});
            return false;
        }
        if (!std::strcmp(type, "SpawnBlood")) {
            float x = 0, y = 0, vx = 0, vy = 0, vz = 0;
            if (const auto at = f.object(p.get("spawnPoint"))) position(at, x, y);
            f.vec(p.get("position"), vx, vy, vz);
            const auto c = p.get("colorOverride");
            float rgba[4] = {1, 1, 1, 1};
            const bool tint = given(c);
            if (tint) { const Rgba k = colorOf(f, c, {}); rgba[0] = k.r; rgba[1] = k.g; rgba[2] = k.b; rgba[3] = k.a; }
            const float a0 = f.num(p.get("angleMin")), a1 = f.num(p.get("angleMax"));
            particles_.blood(x + vx, y + vy, int(std::lround(float(f.integer(p.get("spawnMin"))) * 1.3f)),
                             int(std::lround(float(f.integer(p.get("spawnMax"))) * 1.3f)), f.num(p.get("speedMin")) * 1.2f,
                             f.num(p.get("speedMax")) * 1.2f, a0, a1 - a0, tint ? rgba : nullptr);
            return true;
        }
        // RunAway (decompiled DoChase), mode 'U': vx accelerates away from the target in x, clamped to speedMax; when
        // animateTurnAndRun is enabled it switches between the authored turn and run clips. LookAt2dGameObjectSmooth, mode 'Z': z turns by speed degrees an update toward the
        // target angle - rotationOffset, clamped at it. Both run until the state exits.
        if (!std::strcmp(type, "RunAway") || !std::strcmp(type, "LookAt2dGameObjectSmooth")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 0};
            if (type[0] == 'R') {
                a.mode = 'U'; a.ax = f.num(p.get("acceleration")); a.mx = f.num(p.get("speedMax")); a.target = f.object(p.get("target"));
                a.x = p.get("animateTurnAndRun").boolean(); a.clip = f.text(p.get("runAnimation")); a.clip2 = f.text(p.get("turnAnimation"));
                runAway(*o, a);
            } else {
                a.mode = 'Z'; a.ax = f.num(p.get("speed")); a.offset = f.num(p.get("rotationOffset")); a.target = f.object(p.get("targetObject"));
                lookAtSmooth(*o, a);
            }
            accels_.push_back(a);
            return false;
        }
        if (!std::strcmp(type, "GetRandomObject")) {
            const char* tag = f.text(p.get("withTag"));
            std::uint32_t found[256]; unsigned n = 0;
            if (tag && !std::strcmp(tag, "Teleplane"))
                for (const auto& o : objects_) if (o.teleplane() && o.active && !o.destroyed && n < 256) found[n++] = o.owner;
            f.storeObject(p.get("storeResult"), n ? found[std::min(n - 1, unsigned(random01() * float(n)))] : 0u);
            return true;
        }
        if (!std::strcmp(type, "GetColliderRange")) {
            if (const auto* o = find(obj("gameObject")); o && o->box.right > o->box.left) {
                const auto b = worldBox(*o);
                f.store(p.get("minX"), b.left); f.store(p.get("maxX"), b.right);
                f.store(p.get("minY"), b.bottom); f.store(p.get("maxY"), b.top);
            }
            return true;
        }
        // GetYDistance (decompiled): |owner.y - target.y| (everyFrame by default).
        if (!std::strcmp(type, "GetYDistance")) {
            float sx, sy, tx, ty;
            if (position(obj("gameObject"), sx, sy) && position(f.object(p.get("target")), tx, ty)) f.store(p.get("storeResult"), std::fabs(sy - ty));
            return true;
        }
        // SetCircleColliderRadius (decompiled): the CircleCollider2D's radius; the object's box keeps its centre and
        // becomes radius * |scale| on each side, and the circle (HRK1) takes radius * max |scale|.
        if (!std::strcmp(type, "SetCircleColliderRadius")) {
            if (auto* o = find(obj("gameObject")); o && o->box.right > o->box.left) {
                const float cx = (o->box.left + o->box.right) * .5f, cy = (o->box.bottom + o->box.top) * .5f;
                const float r = f.num(p.get("radius")), rx = r * std::fabs(o->scaleX ? o->scaleX : 1), ry = r * std::fabs(o->scaleY ? o->scaleY : 1);
                o->box = {cx - rx, cy - ry, cx + rx, cy + ry}; o->changed = true; ++revision_;
                if (Circle* c = circleOf(o->owner)) c->r = std::max(rx, ry);
            }
            return true;
        }
        // Tk2dSpriteSetScale (decompiled): tk2dBaseSprite.scale = scale when it differs (a missing sprite only warns);
        // everyframe repeats it in OnUpdate. The draw multiplies it into the object's scale where that scale is drawn
        // (room FSM animation bank, Greenpath actors); other baked art keeps its serialized scale [A].
        if (!std::strcmp(type, "Tk2dSpriteSetScale") || !std::strcmp(type, "Tk2dSpriteSetScale run")) {
            if (auto* o = find(obj("gameObject"))) {
                float x = o->spriteScaleX, y = o->spriteScaleY, z = 1; f.vec(p.get("scale"), x, y, z);
                if (x != o->spriteScaleX || y != o->spriteScaleY) { o->spriteScaleX = x; o->spriteScaleY = y; o->changed = true; ++revision_; }
            }
            if (!type[18] && p.get("everyframe").boolean()) repeats_.push_back({&s, s.fsm.generation(), "Tk2dSpriteSetScale run", p, 0.f, 0.f});
            return !p.get("everyframe").boolean();
        }
        // AddForce2dAsAngle (decompiled): AddForce2dV2's mode with force = speed * (cos, sin)(angle); the caps apply
        // only when set (IsNone here, unlike V2's null tests).
        // DistanceFlySmooth (decompiled), mode 'L': outside distance +- targetRadius of target + offset, a force of
        // accelerationForce along the clamped direction (away when closer than distance), speed clamped to speedMax;
        // inside the ring each axis is multiplied by deceleration toward 0.
        if (!std::strcmp(type, "AddForce2dAsAngle") || !std::strcmp(type, "DistanceFlySmooth")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 0};
            if (type[0] == 'A') {
                a.mode = 'F';
                const float r = f.num(p.get("angle")) * .0174532925f, v = f.num(p.get("speed"));
                a.ax = v * std::cos(r); a.ay = v * std::sin(r);
                if (given(p.get("maxSpeedX"))) a.capX = std::fabs(f.num(p.get("maxSpeedX")));
                if (given(p.get("maxSpeedY"))) a.capY = std::fabs(f.num(p.get("maxSpeedY")));
                if (given(p.get("maxSpeed"))) a.cap = std::fabs(f.num(p.get("maxSpeed")));
                addForce(*o, a);
                if (!p.get("everyFrame").boolean()) return true;
            } else {
                a.mode = 'L'; a.target = f.object(p.get("target")); a.offset = f.num(p.get("distance"));
                a.mx = f.num(p.get("speedMax")); a.ax = f.num(p.get("accelerationForce"));
                a.spread = f.num(p.get("targetRadius")); a.ay = f.num(p.get("deceleration"));
                float oz = 0; f.vec(p.get("offset"), a.px, a.py, oz);
                distanceFlySmooth(*o, a);
            }
            accels_.push_back(a);
            return false;
        }
        // AddTorque2d, SetAngularVelocity2d, SetVelocity2dIfFalse (decompiled, Assembly-CSharp): OnEnter does it once and
        // finishes unless everyFrame; with everyFrame OnFixedUpdate repeats it every 0.02 s step (sweep in update()).
        if (!std::strcmp(type, "AddTorque2d") || !std::strcmp(type, "SetAngularVelocity2d") || !std::strcmp(type, "SetVelocity2dIfFalse")) {
            spinAction(s, type, p, false);
            if (!p.get("everyFrame").boolean()) return true;
            spins_.push_back({&s, s.fsm.generation(), type, p});
            return false;
        }
        // LineCast2d (decompiled): Physics2D.Linecast from fromGameObject + fromPosition to toGameObject + toPosition;
        // storeDidHit, storeHitPoint, storeHitDistance (the fraction) and hitEvent on a hit. repeatInterval 0 finishes at
        // once; otherwise it casts again every repeatInterval frames while the state runs and never finishes (as RayCast2d,
        // frames at 60 per second). Only terrain can be hit: every shipped use masks layer 8 alone. storeHitObject /
        // storeHitNormal are not used by any shipped FSM.
        if (!std::strcmp(type, "LineCast2d") || !std::strcmp(type, "LineCast2d repeat")) {
            const bool again = type[10] != 0;
            float fx = 0, fy = 0, tx = 0, ty = 0, z = 0, ox, oy;
            f.vec(p.get("fromPosition"), fx, fy, z); f.vec(p.get("toPosition"), tx, ty, z);
            if (position(obj("fromGameObject"), ox, oy)) { fx += ox; fy += oy; }
            if (position(f.object(p.get("toGameObject")), ox, oy)) { tx += ox; ty += oy; }
            const float dx = tx - fx, dy = ty - fy, len = std::sqrt(dx * dx + dy * dy);
            float hit = 0;
            const bool did = len > 1e-5f && game_ && game_->terrainRay(fx, fy, dx / len, dy / len, len, hit) && hit <= len;
            f.store(p.get("storeDidHit"), did ? 1.f : 0.f);
            const int every = again ? 0 : f.integer(p.get("repeatInterval"));
            if (did) {
                f.storeVec(p.get("storeHitPoint"), fx + dx / len * hit, fy + dy / len * hit, 0);
                f.store(p.get("storeHitDistance"), hit / len);
                const int e = f.eventId(p.get("hitEvent"));
                if (e >= 0) {
                    if (!again && every <= 0) { defer(s, e, 0, true); return false; }
                    defer(s, e, 0, false);
                }
            }
            if (again || every <= 0) return true;
            repeats_.push_back({&s, s.fsm.generation(), "LineCast2d repeat", p, every / 60.f, 0.f});
            return false;
        }
        // DistanceWalk (decompiled DoWalk), mode 'Q': walks to keep |dx| to target within distance +- range; a direction
        // change waits ANIM_CHANGE_TIME (.6 s); from standstill it starts at random. ax speed, offset distance,
        // spread range, spreadOn movingRight, timer the change cooldown. The forward / back clips follow movement direction.
        if (!std::strcmp(type, "DistanceWalk")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 'Q'};
            a.x = p.get("changeAnimation").boolean(); a.y = p.get("spriteFacesRight").boolean();
            a.clip = f.text(p.get("forwardAnimation")); a.clip2 = f.text(p.get("backAnimation"));
            a.ax = f.num(p.get("speed")); a.offset = f.num(p.get("distance")); a.spread = f.num(p.get("range"));
            a.target = f.object(p.get("target"));
            distanceWalk(*o, a, 0); accels_.push_back(a);
            return false;
        }
        if (!std::strcmp(type, "WalkLeftRight")) {
            auto* o = find(obj("gameObject"));
            if (!o) return true;
            Accel a{&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 'W'};
            a.ax = given(p.get("walkSpeed")) ? f.num(p.get("walkSpeed")) : 4.f;
            a.x = p.get("spriteFacesLeft").boolean();
            a.lo = given(p.get("turnDelay")) ? f.num(p.get("turnDelay")) : 1.f;
            a.clip = f.text(p.get("walkAnimName")); a.clip2 = f.text(p.get("turnAnimName"));
            if (a.clip && !*a.clip) a.clip = nullptr;
            if (a.clip2 && !*a.clip2) a.clip2 = nullptr;
            // SetupStartingDirection: turn first when the scale faces away from startLeft / startRight, or at random
            // (Random.Range(0, 100) <= 50) when neither is set and keepDirection is off; then both are cleared.
            const bool left = f.flag(p.get("startLeft")), right = f.flag(p.get("startRight")), keep = f.flag(p.get("keepDirection"));
            if (o->scaleX < 0) a.spreadOn = (!a.x && right) || (a.x && left);
            else a.spreadOn = (a.x && right) || (!a.x && left);
            if (!left && !right && !keep && range(0, 100) <= 50) a.spreadOn = true;
            if (given(p.get("startLeft"))) f.store(p.get("startLeft"), 0.f);
            if (given(p.get("startRight"))) f.store(p.get("startRight"), 0.f);
            if (a.clip) { o->clip = a.clip; o->clipFrame = 0; ++o->clipPlays; clipsChanged_ = true; }
            walkLeftRight(*o, a, 0);
            accels_.push_back(a);
            return false;  // the Walk coroutine runs until the state exits
        }
        if (!std::strcmp(type, "GetComponent")) { f.storeObject(p.get("storeComponent"), obj("gameObject")); return true; }
        // ConstrainMovement (decompiled): each update the object moves at most xConstrain / yConstrain from where it was
        // the previous update (run each fixed step here); it never finishes.
        if (!std::strcmp(type, "ConstrainMovement")) {
            if (auto* o = find(obj("gameObject"))) {
                Accel a{&s, s.fsm.generation(), o->owner, f.num(p.get("xConstrain")), f.num(p.get("yConstrain")), 0, 0, false, false, 'K'};
                a.px = o->x; a.py = o->y; accels_.push_back(a);
            }
            return false;
        }
        if (!std::strcmp(type, "StartWalker")) {
            if (const auto o = obj("target"); o && game_)
                game_->walkerStart(o, given(p.get("walkRight")) ? (f.flag(p.get("walkRight")) ? 1 : -1) : 0);
            return true;
        }
        if (!std::strcmp(type, "StopWalker")) { if (const auto o = obj("target"); o && game_) game_->walkerStop(o); return true; }
        if (!std::strcmp(type, "SetWalkerFacing")) {
            if (const auto o = obj("target"); o && game_) {
                if (f.flag(p.get("randomStartDir"))) game_->walkerFacing(o, (f.draw() & 1) ? 1 : -1);
                else if (given(p.get("walkRight"))) game_->walkerFacing(o, f.flag(p.get("walkRight")) ? 1 : -1);
            }
            return true;
        }
        if (!std::strcmp(type, "FindAlertRange")) {
            f.storeObject(p.get("storeResult"), alertRangeOf(obj("target"), f.text(p.get("childName"))));
            return true;
        }
        if (typeId == FsmTable::ActionCheckAlertRange) {
            const auto r = f.object(p.get("alertRange"));
            f.store(p.get("storeResult"), r && heroInside(r) ? 1.f : 0.f);
            return true;
        }
        if (!std::strcmp(type, "CheckAlertRangeByName")) {
            const auto r = alertRangeOf(s.fsm.owner(), f.text(p.get("childName")));
            f.store(p.get("storeResult"), r && heroInside(r) ? 1.f : 0.f);
            return true;
        }
        if (typeId == FsmTable::ActionCheckCanSeeHero || typeId == FsmTable::ActionGetCanSeeHero) {
            const auto o = type[0] == 'C' ? s.fsm.owner() : f.object(p.get("lineOfSightDetector"));
            f.store(p.get("storeResult"), canSeeHero(o) ? 1.f : 0.f);
            return true;
        }
        if (!std::strcmp(type, "SetInvincible")) {
            if (auto* o = find(obj("target"))) {
                o->invincible = given(p.get("Invincible")) && f.flag(p.get("Invincible"));
                if (given(p.get("InvincibleFromDirection"))) enemyState(o->owner).invincibleFrom = f.integer(p.get("InvincibleFromDirection"));
            }
            return true;
        }
        if (!std::strcmp(type, "SetIsDead")) { if (auto* o = find(obj("target"))) o->dead = f.flag(p.get("setValue")); return true; }
        if (!std::strcmp(type, "SetHealthManagerReset")) {
            if (const auto o = obj("target")) enemyState(o).deathReset = f.flag(p.get("reset"));
            return true;
        }
        if (!std::strcmp(type, "SetRecoilSpeed")) {
            if (auto* recoil = recoilOf(obj("target"))) recoil->speedBase = f.num(p.get("newRecoilSpeed"));
            return true;
        }
        if (!std::strcmp(type, "SetRecoilFreeze")) {
            if (auto* recoil = recoilOf(obj("target"))) {
                recoil->flags = std::uint8_t((recoil->flags & ~1u) | unsigned(f.flag(p.get("freeze"))));
            }
            return true;
        }
        if (!std::strcmp(type, "GetHero")) { f.storeObject(p.get("storeResult"), hero); return true; }
        if (!std::strcmp(type, "FindChild")) {
            const auto parent = obj("gameObject"); const char* name = f.text(p.get("childName"));
            std::uint32_t found = 0;
            if (name && parent == kItemTute && !std::strcmp(name, "Charm Get Msg")) found = kItemMsg;
            else if (name && parent == kItemMsg) found = !std::strcmp(name, "Icon") ? kItemIcon : !std::strcmp(name, "Text") ? kItemText : 0;
            else for (auto& o : objects_) if (o.parent == parent && name && !std::strcmp(o.name, name)) { found = o.owner; break; }
            f.storeObject(p.get("storeResult"), found); return true;
        }
        if (!std::strcmp(type, "FindGameObject")) {
            const char* name = f.text(p.get("objectName"));
            const Object* o = name && *name ? findName(name) : nullptr;
            // Unity names an instantiated prefab "<name>(Clone)" (Blocker Can Roller? finds a live Spawn Roller v2): a
            // live pooled instance (flag 128 root) of that prefab.
            if (!o && name) if (const char* c = std::strstr(name, "(Clone)"); c && !c[7]) {
                const auto n = std::size_t(c - name);
                for (auto& x : objects_) if ((x.flags & 128) && !x.parent && x.active && !x.destroyed && !std::strncmp(x.name, name, n) && !x.name[n]) { o = &x; break; }
            }
            const char* tag = f.text(p.get("withTag"));
            if (!o && (!name || !*name) && tag && !std::strcmp(tag, "CameraParent")) { f.storeObject(p.get("store"), cameraParent); return true; }
            if (!o && (!name || !*name) && tag && *tag && std::strcmp(tag, "Untagged"))
                for (auto& candidate : objects_)
                    if (!candidate.destroyed && tagOf(candidate.owner) &&
                        !std::strcmp(tagOf(candidate.owner), tag)) { o = &candidate; break; }
            f.storeObject(p.get("store"), o ? o->owner : 0); return true;
        }
        if (!std::strcmp(type, "PreSpawnGameObjects")) {
            const auto prefab = f.assetRef(p.get("prefab"));
            const auto* asset = prefab.get("asset").string();
            const auto path = std::uint32_t(prefab.get("go").number());
            const int name = p.get("storeArray").get("var").stringId();
            const int count = f.integer(p.get("spawnAmount"));
            const int factor = p.get("spawnAmountMultiplier").valid() ? f.integer(p.get("spawnAmountMultiplier")) : 1;
            if (!asset || !path || name < 0 || count <= 0 || factor <= 0) return true;
            const auto requested = std::uint64_t(count) * unsigned(factor);
            PreparedArray next{&s, name, {}};
            for (const auto& spawn : spawns_) {
                if (spawn.path != path || std::strcmp(asset, spawn.asset)) continue;
                const auto* actor = find(spawn.owner);
                if (!actor || !(actor->flags & 128) || actor->active || reserved(spawn.owner)) continue;
                next.owners.push_back(spawn.owner);
                if (next.owners.size() == requested) break;
            }
            if (next.owners.size() != requested) { ++poolFull_; return true; }
            for (auto& entry : prepared_) if (entry.slot == &s && entry.name == name) {
                entry = std::move(next);
                return true;
            }
            prepared_.push_back(std::move(next));
            return true;
        }
        if (!std::strcmp(type, "GetNextPreSpawnedGameObject")) {
            const auto current = p.get("currentIndex");
            const int index = f.integer(current), name = p.get("storedArray").get("var").stringId();
            if (!f.ref(current) || index < 0) return true;
            for (const auto& entry : prepared_) if (entry.slot == &s && entry.name == name) {
                if (std::size_t(index) >= entry.owners.size()) break;
                const auto owner = entry.owners[std::size_t(index)];
                float px = 0, py = 0, pz = 0;
                const bool place = f.vec(p.get("spawnPosition"), px, py, pz);
                respawn(owner, place, px, py, true, f.owner());
                f.storeObject(p.get("storeObject"), owner);
                f.storeInt(current, index + 1);
                break;
            }
            return true;
        }
        if (!std::strcmp(type, "TrackSpawnedEnemiesAdd")) {
            const auto target = obj("Target"), enemy = obj("SpawnedEnemy");
            if (!find(target) || !enemy) return true;
            auto tracker = std::find_if(enemyTrackers_.begin(), enemyTrackers_.end(),
                                        [target](const EnemyTracker& entry) { return entry.owner == target; });
            if (tracker == enemyTrackers_.end()) {
                enemyTrackers_.push_back({target, {}, {}});
                tracker = enemyTrackers_.end() - 1;
            }
            if (f.flag(p.get("UsesEnemySpawner"))) tracker->spawners.push_back(enemy);
            else if (trackedHealth(enemy)) tracker->enemies.push_back(enemy);
            return true;
        }
        if (!std::strcmp(type, "TrackSpawnedEnemiesGetInfo")) {
            const auto target = obj("Target");
            for (const auto& tracker : enemyTrackers_) if (tracker.owner == target) {
                int alive = 0;
                for (auto enemy : tracker.enemies) if (const auto* hp = trackedHealth(enemy); hp && *hp > 0) ++alive;
                f.storeInt(p.get("TotalTracked"), int(tracker.enemies.size()));
                f.storeInt(p.get("TotalAlive"), alive);
                break;
            }
            return true;
        }
        if (!std::strcmp(type, "ActivateGameObject")) {
            const auto target = p.get("gameObject");
            const auto path = target.get("go");
            const auto local = std::uint32_t(path.number());
            auto owner = path.valid() && !target.get("asset").valid() && !target.get("file").valid() && find(local)
                ? local : obj("gameObject");
            if (owner == areaTitle) {
                if (!f.flag(p.get("activate"))) smallTitle_ = {};
                else if (smallTitle_.activated < 0) smallTitle_.activated = clock_;
                return true;
            }
            const bool activate = !given(p.get("activate")) || f.flag(p.get("activate"));
            if (auto* claim = poolClaim(owner)) {
                claim->parked = !activate;
                if (activate) { bindPoolClaim(*claim); return true; }
                if (!claim->owner) return true;
                owner = claim->owner;
            }
            if (activate) { if (const auto* targetObject = find(owner); targetObject && targetObject->dead) return true; }
            game_->enemyActive(owner, activate);
            activateFromAction(s, owner, activate, f.flag(p.get("recursive")),
                               p.get("resetOnExit").boolean());
            return true;
        }
        // ActivateAllChildren: SetActive on each direct child of the object (Infected Parent, Slam Effect).
        // CreateObject / SpawnObjectFromGlobalPool: a prefab with a scene twin restarts the twin; a pooled prefab
        // (tools/psp/room_prefab_pool.py, flag 128) takes its first free instance (inactive or recycled).
        if (!std::strcmp(type, "CreateObject") || !std::strcmp(type, "SpawnObjectFromGlobalPool")) {
            const auto g = p.get("gameObject");
            const auto prefab = f.assetRef(g);
            const char* asset = prefab.valid() ? prefab.get("asset").string() : nullptr;
            const auto prefabPath = prefab.valid() ? std::uint32_t(prefab.get("go").number()) : 0u;
            // A prefab named through a GameObject variable (SetGameObject of an asset reference: Blocker Control
            // Projectile = Spawn Roller v2): the variable holds 0x80000000 | path id; a pooled prefab with that path
            // spawns as if named directly.
            std::uint32_t path = asset ? prefabPath : 0;
            if (!asset && g.valid() && g.get("var").valid()) {
                const std::uint32_t v = f.object(g);
                // Path ids repeat across asset files (67: a spurt here, another prefab there): the spawner's own file first.
                if (v & 0x80000000u) {
                    const char* own = nullptr;
                    for (const auto& sp : spawns_) if (sp.owner == f.owner()) { own = sp.asset; break; }
                    for (const auto& sp : spawns_) if (sp.path == (v & 0x7fffffffu)) {
                        const bool same = own && !std::strcmp(sp.asset, own);
                        if (!asset || same) { asset = sp.asset; path = sp.path; }
                        if (!own || same) break;
                    }
                }
            }
            if (!asset) {  // no room prefab data: a game prefab (Knight pools), else presentation only (effects, messages)
                if (const int prefab = g.valid() ? int(g.get("go").number()) : 0) game_->spawnPrefab(prefab, f.object(p.get("spawnPoint")));
                return true;
            }
            // The item message (Charm Get Msg, or the charm tutorial frame holding one; Relic Get Msg, resources.assets
            // 4251, for trinkets, keys and the Tram Pass): drawn by the game.
            if ((!std::strcmp(asset, "sharedassets6.assets") && (path == 446 || path == 491)) ||
                (!std::strcmp(asset, "resources.assets") && path == 4251)) {
                itemMsg_ = ItemMsg{}; itemMsg_.serial = ++itemMsgSerial_; itemMsg_.started = clock_;
                f.storeObject(p.get("storeObject"), path == 491 ? kItemTute : kItemMsg);
                // Charm Tute Msg Init broadcasts CHARM MSG and SHOP REGION INACTIVE (Destroy: SHOP REGION ACTIVE).
                if (path == 491) { itemMsg_.tute = true; broadcast("CHARM MSG"); broadcast("SHOP REGION INACTIVE"); }
                return true;
            }
            // A native enemy prefab without a scene twin (an arena's Mosquito Summon): the game creates it, also when
            // the room pools copies of the prefab, so the native enemy is not replaced by an FSM-only copy.
            {
                bool twin = false;
                for (const auto& sp : spawns_) if (sp.path == path && !std::strcmp(sp.asset, asset)) {
                    const Object* inst = find(sp.owner);
                    if (!(inst && (inst->flags & 128))) { twin = true; break; }
                }
                if (!twin) {
                    float sx = 0, sy = 0;
                    const auto at = f.object(p.get("spawnPoint"));
                    if (at) position(at, sx, sy);
                    if (const auto h = game_->createEnemy(asset, path, sx, sy)) { trackSpawn(f.owner(), h); f.storeObject(p.get("storeObject"), h); return true; }
                }
            }
            if (!std::strcmp(type, "CreateObject"))
                for (const auto& sp : spawns_) if (sp.path == path && !std::strcmp(sp.asset, asset)) {
                    const Object* inst = find(sp.owner);
                    if (!inst || !(inst->flags & 128) || !inst->hasHealth() || !game_->enemyPrefab(inst->name)) break;
                    PoolClaim claim; claim.path = path; claim.asset = sp.asset; claim.spawner = f.owner();
                    const auto at = f.object(p.get("spawnPoint"));
                    float vx = 0, vy = 0, vz = 0;
                    if (at) position(at, claim.x, claim.y);
                    if (f.vec(p.get("position"), vx, vy, vz)) { claim.x += vx; claim.y += vy; }
                    if (!f.vec(p.get("rotation"), claim.angleX, claim.angleY, claim.angleZ))
                        if (const Object* q = at ? find(at) : nullptr) { claim.angleX = q->angleX; claim.angleY = q->angleY; claim.angleZ = q->angle; }
                    claim.handle = claimBase + std::uint32_t(poolClaims_.size());
                    poolClaims_.push_back(claim);
                    f.storeObject(p.get("storeObject"), claim.handle);
                    return true;
                }
            for (const auto& sp : spawns_) if (sp.path == path && !std::strcmp(sp.asset, asset)) {
                const Object* inst = find(sp.owner);
                const bool pooled = inst && (inst->flags & 128);
                if (pooled && (reserved(sp.owner) || (inst->active && !inst->destroyed))) continue;
                float sx = 0, sy = 0, vx = 0, vy = 0, vz = 0;
                const auto at = f.object(p.get("spawnPoint"));
                const bool hasSpawnPoint = at && position(at, sx, sy);
                const bool hasPosition = f.vec(p.get("position"), vx, vy, vz);
                const bool anchor = hasSpawnPoint, offset = hasPosition;
                respawn(sp.owner, anchor || offset || pooled, sx + vx, sy + vy, pooled, f.owner());
                if (pooled && find(sp.owner)->hasHealth() && game_->enemyPrefab(find(sp.owner)->name)) game_->enemyActive(sp.owner, true);
                // SpawnObjectFromGlobalPool.OnEnter (decompiled): Spawn(position, Quaternion.Euler(rotation)), rotation
                // being the action's when set, else the spawn point's eulerAngles, else Vector3.up.
                if (Object* o = pooled ? find(sp.owner) : nullptr) {
                    float rx = 0, ry = 0, rz = 0;
                    const Object* q = at ? find(at) : nullptr;
                    if (f.vec(p.get("rotation"), rx, ry, rz)) { o->angleX = rx; o->angleY = ry; o->angle = rz; }
                    else if (q) { o->angleX = q->angleX; o->angleY = q->angleY; o->angle = q->angle; }
                    else { o->angleX = 0; o->angleY = at ? 0.f : 1.f; o->angle = 0; }
                }
                f.storeObject(p.get("storeObject"), sp.owner);
                return true;
            }
            // Every pooled copy is alive, or the room holds no copy of the prefab: nothing spawns, and the stored object
            // must not point at a live copy (the turret's SetVelocityAsAngle would turn that spore around). Unity's
            // pool would make another copy: counted per prefab (path id; high bit set when the room has no copy at
            // all), so a check can tell what was not spawned.
            ++poolFull_;
            {
                bool any = false;
                for (const auto& sp : spawns_) if (sp.path == path && !std::strcmp(sp.asset, asset)) { any = true; break; }
                const std::uint32_t key = std::uint32_t(path) | (any ? 0u : 0x80000000u);
                bool seen = false;
                for (auto& q : poolFullBy_) if (q.first == key) { ++q.second; seen = true; }
                if (!seen && poolFullBy_.size() < 16) poolFullBy_.push_back({key, 1u});
            }
            f.storeObject(p.get("storeObject"), 0);
            return true;
        }
        // GetHP / SetHP / InstaDeath / CheckInvincibility (decompiled, build/psp/charm-actions-decomp.txt): the target's
        // HealthManager; nothing without one.
        // GetHPEveryFrame (decompiled): HealthManager.hp into storeValue on every update; it never finishes (Fungus2_05).
        // The generic repeat runs the one-shot GetHP each frame while the state runs.
        const bool repeatHp = !std::strcmp(type, "GetHPEveryFrame");
        const bool setHp = !std::strcmp(type, "SetHP");
        if (repeatHp || setHp || !std::strcmp(type, "GetHP")) {
            if (auto* target = find(obj("target"))) {
                int* hp = target->external ? g.sharedEnemyHp(target->owner) : nullptr;
                if (!hp && target->hasHealth()) hp = &target->hp;
                if (hp) {
                    if (setHp) *hp = f.integer(p.get("hp"));
                    else f.storeInt(p.get("storeValue"), *hp);
                }
            }
            if (repeatHp) repeats_.push_back({&s, s.fsm.generation(), "GetHP", p, 0.f, 0.f});
            return !repeatHp;
        }
        if (!std::strcmp(type, "InstaDeath")) {
            // An enemy the game carries (external body) dies too when its table has no HealthManager HP (Ceiling Dropper
            // Explode: InstaDeath on itself; it stayed in play after its explosion, Waterways_08 2026-12-07).
            if (auto* o = find(obj("target")); o && o->canDieInstantly()) kill(*o);
            return true;
        }
        if (!std::strcmp(type, "CheckInvincibility")) {
            if (const Object* o = find(obj("target")); o && o->hasHealth()) f.store(p.get("storeValue"), o->invincible ? 1.f : 0.f);
            return true;
        }
        // SetName (decompiled): the owner's GameObject.name (FindGameObject and PersistentBoolItem read it).
        if (!std::strcmp(type, "SetName")) {
            const char* n = f.text(p.get("name"));
            if (auto* o = find(obj("gameObject")); o && n) { std::strncpy(o->name, n, sizeof o->name - 1); o->name[sizeof o->name - 1] = 0; }
            return true;
        }
        // DetachChildren (decompiled): every child moves to the scene root, keeping its world position (object
        // positions here are world positions), so it no longer follows the parent's activity or destruction.
        // GetChildNum (decompiled): store = transform.GetChild(childIndex % childCount). Children are taken in object-table
        // order (owner id), which follows the scene file; [H] equal to Unity's sibling order (grass_control uses index 0,
        // its single particle child).
        // RayCast2d / RayCast2dV2 (decompiled): from the owner (+ fromPosition) along direction (rotated by the owner in
        // Space.Self), up to distance (<= 0: unlimited). The mask is ActionHelpers.LayerArrayToLayerMask (decompiled):
        // the listed layers, inverted with invertMask, and -5 (every layer but Ignore Raycast) when that is empty. Terrain
        // (layer 8) goes through the game's terrain ray; other layers test the room-table colliders and the hero box
        // (objectRay). Terrain hits carry no hit object or normal (the terrain query returns neither; no shipped FSM
        // stores them).
        // Stores didHit, hit point and distances; hitEvent on a hit. RayCast2d stores storeHitDistance = distance and
        // storeHitFraction = fraction; RayCast2dV2 stores storeHitDistance = fraction and storeDistance = distance
        // (decompiled; hit fraction with an unlimited ray is 0 here). storeHitObject / storeHitNormal are not used by any
        // shipped FSM. repeatInterval 0 finishes at once;
        // otherwise OnUpdate casts again every repeatInterval frames while the state runs and the action never
        // finishes (the Moss Walker's Wall / Edge Range rays, repeatInterval 3: cast only on entry, it walked into a
        // wall and never turned). Frames are taken at 60 per second [A].
        const bool rayRepeat = !std::strcmp(type, "RayCast2d repeat") || !std::strcmp(type, "RayCast2dV2 repeat");
        const bool rayV2 = !std::strncmp(type, "RayCast2dV2", 11);
        if (rayRepeat || !std::strcmp(type, "RayCast2d") || !std::strcmp(type, "RayCast2dV2")) {
            const auto go = obj("fromGameObject"); float x = 0, y = 0, z = 0, dx = 0, dy = 0;
            f.vec(p.get("fromPosition"), x, y, z);
            float ox, oy; const Object* o = find(go);
            if (position(go, ox, oy)) { x += ox; y += oy; }
            f.vec(p.get("direction"), dx, dy, z);
            if (o && f.integer(p.get("space")) == 1 && o->angle != 0) {
                const float a = o->angle * 3.14159265f / 180.f, c = std::cos(a), sn = std::sin(a);
                const float rx = dx * c - dy * sn, ry = dx * sn + dy * c; dx = rx; dy = ry;
            }
            const float len = std::sqrt(dx * dx + dy * dy), dist = f.num(p.get("distance"));
            std::uint32_t bits = 0; const auto mask = p.get("layerMask");
            for (unsigned i = 0; mask.at(i).valid(); ++i) bits |= 1u << (unsigned(int(mask.at(i).number())) & 31u);
            if (f.flag(p.get("invertMask"))) bits = ~bits;
            if (!bits) bits = ~4u;
            float hit = 0, nx = 0, ny = 0; std::uint32_t hitGo = 0;
            const float reach = dist > 0 ? dist : 1000.f;
            bool did = len > 0 && dist != 0 && (bits & 256u) && g.terrainRay(x, y, dx / len, dy / len, reach, hit);
            if (len > 0 && dist != 0 && (bits & ~256u)) {
                float oh; std::uint32_t og; float onx, ony;
                if (objectRay(x, y, dx / len, dy / len, did ? hit : reach, bits & ~256u, oh, og, onx, ony)) {
                    did = true; hit = oh; hitGo = og; nx = onx; ny = ony;
                }
            }
            f.store(p.get("storeDidHit"), did ? 1.f : 0.f);
            if (did) {
                f.storeObject(p.get("storeHitObject"), hitGo);
                if (hitGo) f.storeVec(p.get("storeHitNormal"), nx, ny, 0);
                f.storeVec(p.get("storeHitPoint"), x + dx / len * hit, y + dy / len * hit, 0);
                const float fraction = dist > 0 ? hit / dist : 0.f;
                if (rayV2) { f.store(p.get("storeDistance"), hit); f.store(p.get("storeHitDistance"), fraction); }
                else { f.store(p.get("storeHitDistance"), hit); f.store(p.get("storeHitFraction"), fraction); }
                const int e = f.eventId(p.get("hitEvent"));
                if (e >= 0) defer(s, e, 0, false);
            }
            if (rayRepeat) return true;
            const int every = f.integer(p.get("repeatInterval"));
            if (every <= 0) return true;
            repeats_.push_back({&s, s.fsm.generation(), rayV2 ? "RayCast2dV2 repeat" : "RayCast2d repeat", p, every / 60.f, 0.f});
            return false;
        }
        // TransformPoint (decompiled): storeResult = owner.TransformPoint(localPosition) (rotation, x scale).
        if (!std::strcmp(type, "TransformPoint")) {
            const auto go = obj("gameObject"); float x, y, lx = 0, ly = 0, lz = 0;
            if (!position(go, x, y)) return true;
            f.vec(p.get("localPosition"), lx, ly, lz);
            if (const Object* o = find(go)) {
                lx *= o->scaleX; const float a = o->angle * 3.14159265f / 180.f, c = std::cos(a), sn = std::sin(a);
                const float rx = lx * c - ly * sn, ry = lx * sn + ly * c; lx = rx; ly = ry;
            }
            f.storeVec(p.get("storeResult"), x + lx, y + ly, lz);
            return true;
        }
        // AddForce2d (decompiled): Rigidbody2D.AddForce(x, y | vector | vector3, forceMode); everyFrame repeats it each
        // fixed step. Force mode adds F/m * 0.02 per step, Impulse adds F/m at once. m is the body's Rigidbody2D mass
        // (HRB2); an object without a body record (a pooled prefab copy) takes 1.
        if (!std::strcmp(type, "AddForce2d")) {
            Object* o = find(obj("gameObject"));
            if (!o) return true;
            float fx = 0, fy = 0, fz = 0;
            if (!f.vec(p.get("vector"), fx, fy, fz)) f.vec(p.get("vector3"), fx, fy, fz);
            if (given(p.get("x"))) fx = f.num(p.get("x"));
            if (given(p.get("y"))) fy = f.num(p.get("y"));
            if (!(o->flags & 128)) setDriven(*o);
            if (const Body* b = body(o->owner); b && b->mass > 0) { fx /= b->mass; fy /= b->mass; }
            const bool impulse = int(p.get("forceMode").number(0)) == 1;
            if (p.get("everyFrame").boolean() && !impulse) {
                accels_.push_back({&s, s.fsm.generation(), o->owner, fx * fixedStep, fy * fixedStep, 1e9f, 1e9f, true, true});
                return false;
            }
            const float k = impulse ? 1.f : fixedStep;
            o->vx += fx * k; o->vy += fy * k; o->changed = true;
            return true;
        }
        // GetPersistentBool (decompiled): storeValue = the target PersistentBoolItem activated, saved per scene under the
        // GameObject name (RoomFsmGame::sceneBool).
        if (!std::strcmp(type, "GetPersistentBool")) {
            const Object* o = find(obj("target"));
            if (o) f.store(p.get("storeValue"), g.sceneBool(o->name) ? 1.f : 0.f);
            return true;
        }
        // StringSwitch (decompiled): the first compareTo entry equal to stringVariable sends its sendEvent; everyFrame
        // tests again on every update and never finishes.
        if (!std::strcmp(type, "StringSwitch") || !std::strcmp(type, "StringSwitch run")) {
            const bool keep = !type[12] && p.get("everyFrame").boolean();
            if (const char* v = f.text(p.get("stringVariable"))) {
                const auto cmp = p.get("compareTo"), evs = p.get("sendEvent");
                for (unsigned i = 0; i < cmp.size(); ++i) {
                    const char* c = f.text(cmp.at(i));
                    if (!c || std::strcmp(c, v)) continue;
                    const int e = f.eventId(evs.at(i));
                    if (e >= 0) { defer(s, e, 0, true); return false; }
                    break;
                }
            }
            if (keep) { repeats_.push_back({&s, s.fsm.generation(), "StringSwitch run", p, 0.f, 0.f}); return false; }
            return true;
        }
        // GetIsDead (decompiled): storeValue = HealthManager.GetIsDead() of the target (nothing without a HealthManager).
        if (!std::strcmp(type, "GetIsDead")) {
            if (const Object* o = find(obj("target")); o && o->hasHealth()) f.store(p.get("storeValue"), o->dead ? 1.f : 0.f);
            return true;
        }
        // SetGeoDrop (decompiled): HealthManager.SetGeoSmall/Medium/Large from the values that are not None.
        if (!std::strcmp(type, "SetGeoDrop")) {
            const auto target = obj("target");
            if (auto* claim = poolClaim(target)) {
                if (FsmInstance::given(p.get("smallGeo"))) { claim->geoSmall = f.integer(p.get("smallGeo")); claim->hasSmall = true; }
                if (FsmInstance::given(p.get("mediumGeo"))) { claim->geoMedium = f.integer(p.get("mediumGeo")); claim->hasMedium = true; }
                if (FsmInstance::given(p.get("largeGeo"))) { claim->geoLarge = f.integer(p.get("largeGeo")); claim->hasLarge = true; }
            } else if (auto* o = find(target); o && o->hasHealth()) {
                if (FsmInstance::given(p.get("smallGeo"))) o->geoSmall = f.integer(p.get("smallGeo"));
                if (FsmInstance::given(p.get("mediumGeo"))) o->geoMedium = f.integer(p.get("mediumGeo"));
                if (FsmInstance::given(p.get("largeGeo"))) o->geoLarge = f.integer(p.get("largeGeo"));
            }
            return true;
        }
        // SetSendKilledToObject (decompiled): HealthManager.SetSendKilledToObject(killedObject) unless None.
        if (!std::strcmp(type, "SetSendKilledToObject")) {
            if (auto* o = find(obj("target")); o && o->hasHealth() && FsmInstance::given(p.get("killedObject")))
                o->sendKilledTo = f.object(p.get("killedObject"));
            return true;
        }
        // FaceAngle (decompiled): localEulerAngles.z = atan2(velocity) in degrees + angleOffset; everyFrame repeats it
        // each fixed step (OnFixedUpdate).
        // FaceAngleV2 (decompiled) is FaceAngle with worldSpace choosing eulerAngles or localEulerAngles; Object::angle is
        // the world angle, so both set it (Hive_05 Bee Dropper: worldSpace).
        if (!std::strcmp(type, "FaceAngle") || !std::strcmp(type, "FaceAngleV2")) {
            if (auto* o = find(obj("gameObject"))) {
                const float off = f.num(p.get("angleOffset"));
                o->angle = faceAngle(*o, off); o->changed = true; ++revision_;
                if (p.get("everyFrame").boolean()) {
                    // Runs each fixed step through its Accel mode and never finishes (as the original). Returning
                    // 'finished' put it in the generic everyFrame repeat, which re-ran this handler every frame and
                    // appended another Accel each time.
                    accels_.push_back({&s, s.fsm.generation(), o->owner, 0, 0, 0, 0, false, false, 'f', off});
                    return false;
                }
            }
            return true;
        }
        // FaceDirection (decompiled): turns the owner to the side it moves on x; everyFrame keeps doing it (each fixed step
        // here; the original runs OnUpdate).
        if (!std::strcmp(type, "FaceDirection")) {
            if (auto* o = find(obj("gameObject"))) {
                Accel a{&s, s.fsm.generation(), o->owner, 0, 0, std::fabs(o->scaleX), 0, f.flag(p.get("spriteFacesRight")),
                        p.get("pauseBetweenTurns").boolean(), 'd', f.num(p.get("pauseTime"))};
                if (p.get("playNewAnimation").boolean()) a.clip = f.text(p.get("newAnimationClip"));
                faceDirection(*o, a, 0);
                if (p.get("everyFrame").boolean()) { accels_.push_back(a); return false; }  // see FaceAngle
            }
            return true;
        }
        // FaceObject (decompiled): objectA flips (localScale.x = +-|scale.x| at entry) to face objectB on x; on a change of
        // facing resetFrame restarts the current clip and playNewAnimation plays newAnimationClip. everyFrame repeats it
        // (OnUpdate; each fixed step here, as FaceDirection).
        if (!std::strcmp(type, "FaceObject")) {
            if (auto* o = find(obj("objectA"))) {
                Accel a{&s, s.fsm.generation(), o->owner, 0, 0, std::fabs(o->scaleX), 0, f.flag(p.get("spriteFacesRight")),
                        p.get("resetFrame").boolean(), 'o', 0, f.object(p.get("objectB"))};
                if (p.get("playNewAnimation").boolean()) a.clip = f.text(p.get("newAnimationClip"));
                faceObject(*o, a);
                if (p.get("everyFrame").boolean()) { accels_.push_back(a); return false; }  // see FaceAngle
            }
            return true;
        }
        // FireAtTarget (decompiled): velocity = speed toward target + position, the angle spread by Random.Range(-spread,
        // spread) when given; everyFrame repeats it each fixed step.
        if (!std::strcmp(type, "FireGrimmBall")) {
            const auto owner = f.object(p.get("storedObject"));
            if (auto* projectile = find(owner)) {
                for (const auto& ball : grimmBalls_) if (ball.owner == owner) return true;
                projectile->colliderOn = true;
                projectile->scaleX = projectile->scaleY = 1.f;
                grimmBalls_.push_back({owner, f.num(p.get("force")), f.num(p.get("tweenY")) + range(-.2f, .2f)});
            }
            return true;
        }
        if (!std::strcmp(type, "FireAtTarget")) {
            if (auto* o = find(obj("gameObject"))) {
                float px = 0, py = 0, pz = 0; f.vec(p.get("position"), px, py, pz);
                Accel a{&s, s.fsm.generation(), o->owner, f.num(p.get("speed")), 0, 0, 0, false, false, 't', 0,
                        f.object(p.get("target")), px, py, f.num(p.get("spread")), given(p.get("spread"))};
                fireAt(f, *o, a);
                if (p.get("everyFrame").boolean()) { accels_.push_back(a); return false; }  // see FaceAngle
            }
            return true;
        }
        // ChaseObjectGround (decompiled): DoChase on entry and every fixed step until the state exits. animateTurnAndRun
        // switches between the authored turn and run clips as velocity changes relative to the target.
        if (!std::strcmp(type, "ChaseObjectGround")) {
            if (auto* o = find(obj("gameObject"))) {
                Accel a{&s, s.fsm.generation(), o->owner, f.num(p.get("acceleration")), 0, f.num(p.get("speedMax")), 0, false, false,
                        'g', f.num(p.get("turnRange")), f.object(p.get("target"))};
                a.x = p.get("animateTurnAndRun").boolean(); a.clip = f.text(p.get("runAnimation")); a.clip2 = f.text(p.get("turnAnimation"));
                chaseGround(*o, a); accels_.push_back(a);
            }
            return false;
        }
        // ShakePositionV2 (decompiled): each frame (at most FpsLimit times a second) the target sits at its start position
        // + Extents * Random(-1,1) per axis, scaled by 1 - timer/Duration unless looping; after Duration it returns to the
        // start and sends StopEvent. On state exit it returns to the start. ConfigManager.CameraShakeMultiplier for
        // IsCameraShake is applied by the game to the camera offset (pause menu Camera Shake).
        if (!std::strcmp(type, "ShakePositionV2")) {
            auto* o = find(obj("Target")); if (!o) o = find(f.owner());
            if (!o) return true;
            Shake k{&s, s.fsm.generation(), o->owner, 0, 0, f.num(p.get("Duration")), 0, 0, 0, f.num(p.get("FpsLimit")), o->x, o->y,
                    f.flag(p.get("IsLooping")), f.eventId(p.get("StopEvent"))};
            float ez = 0; f.vec(p.get("Extents"), k.ex, k.ey, ez);
            if (!given(p.get("Duration"))) k.duration = 1;
            shakes_.push_back(k); shakeStep(shakes_.back(), 0);
            return false;
        }
        // CameraFadeOut / CameraFadeIn / CameraFadeInWithDelay (decompiled): an OnGUI full-screen colour lerp over time
        // (after delay). FadeOut sends finishEvent once time has passed and stays in its state; FadeIn sends it and
        // finishes after delay + time. Every CameraFade state pairs them with a Blanker Control FADE IN / FADE OUT of
        // the same length, which is what the game draws; the GUI overlay itself is not drawn [A].
        if (!std::strcmp(type, "CameraFadeOut") || !std::strcmp(type, "CameraFadeIn") || !std::strcmp(type, "CameraFadeInWithDelay")) {
            const bool out = type[10] == 'O';
            const float t = std::max(0.f, f.num(p.get("time"))) + (type[12] == 'W' || std::strstr(type, "Delay") ? std::max(0.f, f.num(p.get("delay"))) : 0.f);
            const int e = f.eventId(p.get("finishEvent"));
            if (out && e < 0) return false;  // no finish event: the overlay stays until the state exits
            defer(s, e, t, true);
            return false;
        }
        // SetFsmVector2 (decompiled): sets a Vector2 variable of the named FSM on the target (menu cursors).
        if (!std::strcmp(type, "SetFsmVector2")) {
            auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")));
            float x, y, z = 0;
            if (v && v->type == '3' && f.vec(p.get("setValue"), x, y, z)) { v->f = x; v->y = y; }
            return true;
        }
        // SetFsmStringReturn (decompiled): sets a string variable of the named FSM on the target, as SetFsmString.
        if (!std::strcmp(type, "SetFsmStringReturn")) {
            Slot* other = nullptr;
            auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")), &other);
            const char* t = f.text(p.get("setValue"));
            if (v && other) v->i = t ? other->fsm.table().find(t) : -1;
            return true;
        }
        // ConvertFloatToString (decompiled): float.ToString() (a given format string is not modelled [A]).
        if (!std::strcmp(type, "ConvertFloatToString")) {
            char b[32]; std::snprintf(b, sizeof b, "%g", f.num(p.get("floatVariable")));
            f.storeString(p.get("stringVariable"), b);
            return true;
        }
        // GetCurrentLanguageAsString (decompiled): Language.CurrentLanguage().ToString(); the port's text is English.
        if (!std::strcmp(type, "GetCurrentLanguageAsString")) { f.storeString(p.get("stringVariable"), "EN"); return true; }
        // CheckHeroLookingDown (decompiled): storeValue = HeroController cState.lookingDown, then lookingDownEvent or
        // notLookingDownEvent; everyFrame checks again on every update.
        if (!std::strcmp(type, "CheckHeroLookingDown") || !std::strcmp(type, "CheckHeroLookingDown run")) {
            const bool down = g.heroState("lookingDown");
            f.store(p.get("storeValue"), down ? 1.f : 0.f);
            const int e = f.eventId(p.get(down ? "lookingDownEvent" : "notLookingDownEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            if (!type[20] && f.flag(p.get("everyFrame"))) {
                repeats_.push_back({&s, s.fsm.generation(), "CheckHeroLookingDown run", p, 0.f, 0.f});
                return false;
            }
            return true;
        }
        // Menu UI the port draws natively (decompiled): sorting order, child mesh renderers, sprite reads, realtime jitter,
        // camera culling masks, re-parenting, TextMesh text, charm backboards, map marker menu and pan, button icons, the
        // processed language string and TextMeshPro bounds of the area title. No FSM-visible state the game reads back.
        if (!std::strcmp(type, "SetSpriteRendererOrder") || !std::strcmp(type, "SetSpriteRendererOrderRealtime") ||
            !std::strcmp(type, "GetSpriteRendererSprite") || !std::strcmp(type, "ObjectJitterRealtime") ||
            !std::strcmp(type, "SetMeshRendererChildren") || !std::strcmp(type, "SetCameraCullingMask") ||
            !std::strcmp(type, "SetTransformParent") || !std::strcmp(type, "SetTextMeshText") ||
            !std::strcmp(type, "FindCharmBackboard") || !std::strcmp(type, "SelectCharmBackboard") ||
            !std::strcmp(type, "GetCharmNum") || !std::strcmp(type, "GetCharmNumString") || !std::strcmp(type, "GetCharmString") ||
            !std::strcmp(type, "CloseMarkerMenu") || !std::strcmp(type, "OpenMarkerMenu") || !std::strcmp(type, "MapStopPan") ||
            !std::strcmp(type, "SetMenuButtonIconAction") || !std::strcmp(type, "GetLanguageStringProcessed") ||
            !std::strcmp(type, "GetMeshRendererBounds"))
            return true;
        // SetFsmVector3 (decompiled): sets a Vector3 variable of the named FSM on the target.
        if (!std::strcmp(type, "SetFsmVector3")) {
            Slot* other = nullptr;
            auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")), &other);
            float x, y, z;
            if (v && v->type == '3' && f.vec(p.get("setValue"), x, y, z)) { v->f = x; v->y = y; v->z = z; }
            return true;
        }
        // AccelerateVelocity (decompiled): every fixed step v += accel, clamped to +-maxSpeed, per given axis. The body
        // then moves by its velocity (Object::driven).
        if (!std::strcmp(type, "AccelerateVelocity")) {
            if (auto* o = find(obj("gameObject"))) {
                setDriven(*o);
                const bool ax = given(p.get("xAccel")), ay = given(p.get("yAccel"));
                accels_.push_back({&s, s.fsm.generation(), o->owner, ax ? f.num(p.get("xAccel")) : 0.f, ay ? f.num(p.get("yAccel")) : 0.f,
                                   f.num(p.get("xMaxSpeed")), f.num(p.get("yMaxSpeed")), ax, ay});
            }
            return false;
        }
        // CheckCollisionSide / CheckCollisionSideEnter (decompiled): 0.08-unit rays from the owner's collider sides each
        // physics step; a side touching terrain sends its event (Enter: only when the contact starts). Runs until the
        // state exits. The body falls under gravity meanwhile (Fungus1_30 Hornet Encounter In Air -> LANDED); gravityScale
        // is not exported and is taken as 1 [H]. Only terrain contacts are modelled; topHit/... bools are not stored.
        if (!std::strcmp(type, "CheckCollisionSide") || !std::strcmp(type, "CheckCollisionSideEnter")) {
            Object* o = find(s.fsm.owner());
            if (!o) return true;
            // A dynamic Rigidbody2D goes on falling, sliding and bouncing by itself (stepFalls); the action only watches it.
            // Taken over by the check, the Gruz Mother's body slid on at its landing speed, through the walls of the arena,
            // and burst outside: the fight never ended.
            if (Fall* body = o->external || o->driven ? nullptr : fallOf(o->owner); body && body->type == 0) body->awake = true;
            else if (!o->external) { setDriven(*o); if (!hasFall(o->owner)) o->gravity = 1; }
            SideCheck c{&s, s.fsm.generation(), o->owner, {f.eventId(p.get("topHitEvent")), f.eventId(p.get("rightHitEvent")),
                        f.eventId(p.get("bottomHitEvent")), f.eventId(p.get("leftHitEvent"))}, type[18] == 'E', {false, false, false, false},
                        {p.get("topHit"), p.get("rightHit"), p.get("bottomHit"), p.get("leftHit")}};
            for (const auto& other : sides_) if (other.go == c.go && other.gen == c.gen && other.event[2] == c.event[2]) return false;
            sides_.push_back(c);
            return false;
        }
        // IntCompareToBool (decompiled): equalBool / lessThanBool / greaterThanBool from integer1 vs integer2 (everyFrame repeats).
        if (!std::strcmp(type, "IntCompareToBool")) {
            const int a = f.integer(p.get("integer1")), b = f.integer(p.get("integer2"));
            f.store(p.get("equalBool"), a == b ? 1.f : 0.f);
            f.store(p.get("lessThanBool"), a < b ? 1.f : 0.f);
            f.store(p.get("greaterThanBool"), a > b ? 1.f : 0.f);
            return true;
        }
        // Tk2dSpriteGetColor (decompiled): color = the sprite's colour, here the object's drawn colour (opaque white for an
        // object no colour action has set).
        if (!std::strcmp(type, "Tk2dSpriteGetColor")) {
            const Object* o = find(obj("gameObject"));
            storeColor(f, p.get("color"), o ? drawnColor(*o) : Rgba{});
            return true;
        }
        // GetMaterialColor (decompiled): color = the renderer material's named colour (_Color); nothing when color is
        // None. Only a room-table object has a renderer here.
        if (!std::strcmp(type, "GetMaterialColor")) {
            if (const Object* o = find(obj("gameObject"))) storeColor(f, p.get("color"), drawnColor(*o));
            return true;
        }
        // SetColorValue (decompiled): colorVariable = color; everyFrame repeats it.
        if (!std::strcmp(type, "SetColorValue")) {
            const auto v = p.get("colorVariable");
            storeColor(f, v, colorOf(f, p.get("color"), colorOf(f, v, {})));
            return true;
        }
        // SetColorRGBA (decompiled): colorVariable with each of red / green / blue / alpha that is not None; everyFrame.
        if (!std::strcmp(type, "SetColorRGBA")) {
            const auto v = p.get("colorVariable");
            Rgba x = colorOf(f, v, {});
            if (given(p.get("red"))) x.r = f.num(p.get("red"));
            if (given(p.get("green"))) x.g = f.num(p.get("green"));
            if (given(p.get("blue"))) x.b = f.num(p.get("blue"));
            if (given(p.get("alpha"))) x.a = f.num(p.get("alpha"));
            storeColor(f, v, x);
            return true;
        }
        // GGCheckIfBossScene (decompiled): BossSceneController.IsBossScene picks bossSceneEvent, else regularSceneEvent.
        // The bridge selects the authored branch from the current session scene state.
        if (!std::strcmp(type, "GGCheckIfBossScene")) {
            const bool boss = g.bossScene();
            const int e = f.eventId(p.get(boss ? "bossSceneEvent" : "regularSceneEvent"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // GGCheckIfFirstBossScene (decompiled): BossSceneController.IsFirstBossScene picks the authored first-scene
        // event, otherwise the repeat-scene event, then finishes. The session tracks this per boss-scene entry.
        if (!std::strcmp(type, "GGCheckIfFirstBossScene")) {
            const int e = f.eventId(p.get(g.bossFirstScene() ? "trueEvent" : "falseEvent"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // GGWaitForBossSceneTransitionIn (decompiled): wait until BossSceneController's transition-in phase ends,
        // then finish. The bridge exposes the room transition phase rather than guessing a fixed delay.
        if (!std::strcmp(type, "GGWaitForBossSceneTransitionIn")) {
            if (g.bossTransitionIn()) return false;
            g.bossTransitionInComplete();
            return true;
        }
        // VibrationPlayerPlay / VibrationPlayerStop (decompiled): VibrationPlayer.Play / Stop, then Finish. The PSP has no
        // vibration motor, so nothing plays and no state changes. [no-op port]
        if (!std::strcmp(type, "VibrationPlayerPlay")) return true;
        // VibrationPlayerStop: as above. [no-op port]
        if (!std::strcmp(type, "VibrationPlayerStop")) return true;
        // StopVibrationV2 (decompiled): with no emission playing (none ever plays on the PSP) it stops nothing and
        // finishes at once. [no-op port]
        if (!std::strcmp(type, "StopVibrationV2")) return true;
        // SetInterpolateNone (decompiled): Rigidbody2D.interpolation = None, then Finish; render interpolation only, the
        // PSP draws bodies at their simulated position. [no-op port]
        if (!std::strcmp(type, "SetInterpolateNone")) return true;
        // PlayVibration (decompiled): plays the clip (nothing on the PSP); finishes when loopTime is None or below
        // Mathf.Epsilon, otherwise replays every loopTime and never finishes.
        if (!std::strcmp(type, "PlayVibration")) return !(given(p.get("loopTime")) && f.num(p.get("loopTime")) >= 1.401298e-45f);
        // PlayVibrationV2 (decompiled): loopAuto finishes at once; otherwise the same loopTime rule as PlayVibration.
        if (!std::strcmp(type, "PlayVibrationV2")) return f.flag(p.get("loopAuto")) || !(given(p.get("loopTime")) && f.num(p.get("loopTime")) >= 1.401298e-45f);
        if (!std::strcmp(type, "EndGGBossScene")) {
            g.endBossScene();
            return true;
        }
        // RandomlyFlipFloat (decompiled): storeResult *= -1 when Random.value >= 0.5.
        if (!std::strcmp(type, "RandomlyFlipFloat")) {
            if (auto* v = f.ref(p.get("storeResult"))) if (random01() >= .5f && v->type == 'f') v->f = -v->f;
            return true;
        }
        // SetFsmColor (decompiled): the colour variableName of the FSM fsmName on gameObject = setValue. An FSM outside
        // the room table (Deepnest_Spider_Town Control -> MainCamera CameraFade "Fade Colour") keeps it by variable name.
        if (!std::strcmp(type, "SetFsmColor")) {
            const char* name = f.text(p.get("variableName"));
            const int id = name ? table_->find(name) : -1;
            if (id < 0) return true;
            const Rgba x = colorOf(f, p.get("setValue"), {});
            if (FsmInstance* target = fsm(obj("gameObject"), f.text(p.get("fsmName")))) {
                if (FsmInstance::Var* var = target->variableById(id); var && var->type == 'c') writeVar(*var, x);
            } else setColor(id, x);
            return true;
        }
        // GameObjectCompareTag (decompiled): gameObject.CompareTag(tag), stored and trueEvent / falseEvent. The hero is
        // "Player", level objects in the table carry their HRC1 tag; pooled copies and the game's own objects compare
        // false [H].
        if (!std::strcmp(type, "GameObjectCompareTag")) {
            const char* tag = f.text(p.get("tag"));
            const char* own = tagOf(f.object(p.get("gameObject")));
            const bool same = own && tag && !std::strcmp(tag, own);
            f.store(p.get("storeResult"), same ? 1.f : 0.f);
            const int e = f.eventId(p.get(same ? "trueEvent" : "falseEvent"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // HasComponent (decompiled): GetComponent(component) on the target; store = found, then trueEvent / falseEvent
        // (a missing target is not found); everyFrame repeats it. HRC1 records the components shipped FSMs ask for
        // (BoxCollider2D, RestBenchTilt, DontClinkGates) on level objects; other names, pooled copies and the game's own
        // objects are not recorded and keep the accepted no-op [A]. removeOnExit is false in every use.
        if (!std::strcmp(type, "HasComponent") || !std::strcmp(type, "HasComponent run")) {
            const auto go = obj("gameObject");
            const char* name = f.text(p.get("component"));
            const unsigned bit = !name ? 0u : !std::strcmp(name, "BoxCollider2D") ? 1u : !std::strcmp(name, "RestBenchTilt") ? 2u :
                                 !std::strcmp(name, "DontClinkGates") ? 4u : 0u;
            const Object* o = go ? find(go) : nullptr;
            if (go && (!bit || !o || (o->flags & 128))) return true;
            const Comp* c = go ? comp(go) : nullptr;
            const bool has = c && (c->flags & bit);
            if (given(p.get("store"))) f.store(p.get("store"), has ? 1.f : 0.f);
            if (!type[12] && p.get("everyFrame").boolean()) repeats_.push_back({&s, s.fsm.generation(), "HasComponent run", p, 0.f, 0.f});
            const int e = f.eventId(p.get(has ? "trueEvent" : "falseEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return !p.get("everyFrame").boolean();
        }
        // BoxColliderOffset (decompiled): the target's BoxCollider2D.offset into offsetVector2 / offsetX / offsetY; everyFrame
        // repeats it. A target with no recorded box (HRC1) keeps the variables [A].
        if (!std::strcmp(type, "BoxColliderOffset") || !std::strcmp(type, "BoxColliderOffset run")) {
            if (const Comp* c = comp(obj("gameObject1")); c && (c->flags & 1)) {
                f.store(p.get("offsetX"), c->ox); f.store(p.get("offsetY"), c->oy); f.storeVec(p.get("offsetVector2"), c->ox, c->oy, 0);
            }
            if (!type[17] && p.get("everyFrame").boolean()) repeats_.push_back({&s, s.fsm.generation(), "BoxColliderOffset run", p, 0.f, 0.f});
            return !p.get("everyFrame").boolean();
        }
        // GetLanguageString (decompiled): storeValue = Language.Get(convName, sheetName) with <br> as a line break. The PSP
        // keeps no original text in tables: the value is the text pack key "@sheet/key", which a text draw resolves
        // (text::resolve) when it is shown. The <br> replacement belongs to that draw [A].
        // The item message's Icon and Text (see itemMsg): the game draws what they are set to.
        if (!std::strcmp(type, "SetSpriteRendererSprite") && obj("gameObject") == kItemIcon) {
            const auto sp = p.get("sprite");
            if (sp.valid() && sp.get("go").valid()) itemMsg_.icon = std::uint32_t(sp.get("go").number());
            return true;
        }
        if (!std::strcmp(type, "SetTextMeshProText") && obj("gameObject") == kItemText) {
            const char* t = f.text(p.get("textString"));
            std::snprintf(itemMsg_.text, sizeof itemMsg_.text, "%s", t ? t : "");
            return true;
        }
        // BeginRecoil (decompiled, build/psp/stub-actions-decomp.txt): Recoil.RecoilByDirection(GetCardinalDirection(
        // attackDirection), attackMagnitude) on the target's Recoil (HRR1), then Finish. Ready only: freezeInPlace freezes
        // it (Climber Control gets FREEZE IN PLACE); else, unless preventRecoilUp on an upward hit, it recoils at
        // recoilSpeedBase (SetRecoilSpeed replaces it) * magnitude for recoilDuration and its FSMs get the side event.
        if (!std::strcmp(type, "BeginRecoil")) {
            const int card = int(std::floor(f.num(p.get("attackDirection")) / 90.f + .5f)) & 3;
            beginRecoil(obj("target"), card, f.num(p.get("attackMagnitude")));
            return true;
        }
        // MoveLiftChain / StopLiftChain (decompiled LiftChain): GoUp / GoDown resume every tk2dSpriteAnimator of the chain
        // (its own and its children's) and play "Chain Up" / "Chain Down" when the direction changes; Stop pauses them.
        // The drawn chains follow through RoomFsmAnimation where the room bakes their clips.
        if (!std::strcmp(type, "MoveLiftChain") || !std::strcmp(type, "StopLiftChain")) {
            const auto chain = obj("target");
            if (!chain) return true;
            const bool move = type[0] == 'M';
            if (move && !given(p.get("goUp"))) return true;
            const int dir = move ? (f.flag(p.get("goUp")) ? 1 : -1) : 0;
            int* current = nullptr;
            for (auto& c : liftChains_) if (c.first == chain) current = &c.second;
            if (!current) { liftChains_.push_back({chain, 0}); current = &liftChains_.back().second; }
            const bool turn = move && *current != dir;
            for (auto& o : objects_) {
                bool under = o.owner == chain;
                for (const Object* q = &o; !under && q && q->parent; q = find(q->parent)) under = q->parent == chain;
                if (!under) continue;
                o.clipPaused = !move;
                if (turn) { o.clip = dir > 0 ? "Chain Up" : "Chain Down"; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }
            }
            if (move) *current = dir;
            return true;
        }
        // SetTextMeshProAlignment (decompiled): TextMeshPro.alignment = the one flag set (topLeft ... bottomJustified). Every
        // shipped use targets DialogueText, the conversation box (inspect_region Centre / Top Centre before a lore
        // tablet, Convo End back to top left): the game centres its lines for the centre column. No flag set (Inspection
        // Down) leaves the alignment as it is.
        if (!std::strcmp(type, "SetTextMeshProAlignment")) {
            static constexpr const char* centre[] = {"topCentre", "centreCentre", "bottomCentre"};
            static constexpr const char* other[] = {"topLeft", "topRight", "topJustified", "centreLeft", "centreRight",
                                                    "centreJustified", "bottomLeft", "bottomRight", "bottomJustified"};
            bool c = false, o = false;
            for (const char* k : centre) c = c || f.flag(p.get(k));
            for (const char* k : other) o = o || f.flag(p.get(k));
            if (c || o) game_->dialogueCentred(c);
            return true;
        }
        // ProjectileSquash (decompiled, build/psp/stub-actions2-decomp.txt): localScale = (1 + speed * stretchFactor / 100,
        // 1 - speed * stretchFactor / 100), x at least stretchMinX, y at most stretchMaxY, both times scaleModifier;
        // everyFrame repeats it (OnFixedUpdate; here each frame). Mines_35 Spell Get Orb stretches along its flight.
        if (!std::strcmp(type, "ProjectileSquash") || !std::strcmp(type, "ProjectileSquash run")) {
            if (auto* o = find(obj("gameObject"))) {
                const float v = std::sqrt(o->vx * o->vx + o->vy * o->vy) * f.num(p.get("stretchFactor")) * .01f;
                const float m = given(p.get("scaleModifier")) ? f.num(p.get("scaleModifier")) : 1.f;
                const float minX = given(p.get("stretchMinX")) ? f.num(p.get("stretchMinX")) : .5f;
                const float maxY = given(p.get("stretchMaxY")) ? f.num(p.get("stretchMaxY")) : 2.f;
                o->scaleX = std::max(minX, 1 + v) * m; o->scaleY = std::min(maxY, 1 - v) * m;
            }
            if (!type[16] && p.get("everyFrame").boolean()) {
                repeats_.push_back({&s, s.fsm.generation(), "ProjectileSquash run", p, 0.f, 0.f});
                return false;
            }
            return true;
        }
        // ShowGodfinderIcon (decompiled): GodfinderIcon.ShowIcon returns at once in boss rush mode or without the Godtuner
        // (PlayerData.hasGodfinder); otherwise it sets unlockedNewBossStatue and shows the HUD icon after delay. The boss
        // scene's own unlock check is not modelled [H]; the port has no Godtuner, so this only matters with that data.
        if (!std::strcmp(type, "ShowGodfinderIcon")) {
            if (g.playerBool("hasGodfinder") && !g.playerBool("bossRushMode")) g.setPlayerBool("unlockedNewBossStatue", true);
            return true;
        }
        // SetTrailRenderer (decompiled): TrailRenderer width / time; the PSP draws no TrailRenderer. [no-op port]
        if (!std::strcmp(type, "SetTrailRenderer")) return true;
        // GetPlayerDataString (decompiled): storeValue = PlayerData.GetString(stringName). A string the port does not
        // keep leaves the variable as it is.
        if (!std::strcmp(type, "GetPlayerDataString")) {
            const char* name = f.text(p.get("stringName"));
            if (const char* v = name ? game_->playerString(name) : nullptr) f.storeString(p.get("storeValue"), v);
            return true;
        }
        if (!std::strcmp(type, "SetPlayerDataString")) {
            const char* name = f.text(p.get("stringName"));
            const char* value = f.text(p.get("value"));
            if (name && *name) game_->setPlayerString(name, value ? value : "");
            return true;
        }
        if (!std::strcmp(type, "GetPlayerDataInt")) {
            const char* name = f.text(p.get("intName"));
            if (name && *name) f.storeInt(p.get("storeValue"), game_->playerInt(name));
            return true;
        }
        if (!std::strcmp(type, "SetPlayerDataInt")) {
            const char* name = f.text(p.get("intName"));
            if (name && *name) game_->setPlayerInt(name, f.integer(p.get("value")));
            return true;
        }
        if (!std::strcmp(type, "GetPlayerDataBool")) {
            const char* name = f.text(p.get("boolName"));
            if (name && *name) f.storeInt(p.get("storeValue"), game_->playerBool(name));
            return true;
        }
        if (!std::strcmp(type, "SetPlayerDataBool")) {
            const char* name = f.text(p.get("boolName"));
            if (name && *name) game_->setPlayerBool(name, f.flag(p.get("value")));
            return true;
        }
        if (!std::strcmp(type, "GetPlayerDataFloat")) {
            const char* name = f.text(p.get("floatName"));
            if (name && *name) f.store(p.get("storeValue"), game_->playerFloat(name));
            return true;
        }
        if (!std::strcmp(type, "SetPlayerDataFloat")) {
            const char* name = f.text(p.get("floatName"));
            if (name && *name) game_->setPlayerFloat(name, f.num(p.get("value")));
            return true;
        }
        if (!std::strcmp(type, "GetLanguageString")) {
            const char* sheet = f.text(p.get("sheetName")); const char* key = f.text(p.get("convName"));
            if (sheet && key && given(p.get("storeValue"))) {
                char buf[160]; std::snprintf(buf, sizeof buf, "@%s/%s", sheet, key);
                f.storeString(p.get("storeValue"), buf);
            }
            return true;
        }
        // GetTag (decompiled): storeResult = gameObject.tag; everyFrame repeats it. Level objects read their HRC1 tag, the
        // hero is "Player"; pooled copies and the game's own objects keep the variable [A].
        if (!std::strcmp(type, "GetTag") || !std::strcmp(type, "GetTag run")) {
            if (const char* tag = tagOf(f.object(p.get("gameObject")))) f.storeString(p.get("storeResult"), tag);
            if (!type[6] && p.get("everyFrame").boolean()) repeats_.push_back({&s, s.fsm.generation(), "GetTag run", p, 0.f, 0.f});
            return !p.get("everyFrame").boolean();
        }
        // IdleBuzz (decompiled): every fixed step the owner's velocity drifts by random accelerations (accelerationMax /
        // 2000, new ones every waitMin..waitMax s), turned back past roamingRange from its start, clamped to speedMax.
        if (!std::strcmp(type, "IdleBuzz")) {
            if (auto* o = find(obj("gameObject"))) {
                setDriven(*o);
                buzzes_.push_back({&s, s.fsm.generation(), o->owner, f.num(p.get("waitMin")), f.num(p.get("waitMax")),
                                   f.num(p.get("speedMax")), f.num(p.get("accelerationMax")), f.num(p.get("roamingRange")),
                                   f.num(p.get("roamingRange")), o->x, o->y, 0, 0, 0});
                buzz(buzzes_.back(), *o);
            }
            return false;
        }
        // IdleBuzzV2 / IdleBuzzV3 (decompiled, build/psp/enemy-actions-decomp.txt): IdleBuzz with roamingRangeX/Y and a
        // manualStartPos replacing the start position when given; V3 also draws accelerations from accelerationMin.
        if (!std::strcmp(type, "IdleBuzzV2") || !std::strcmp(type, "IdleBuzzV3")) {
            if (auto* o = find(obj("gameObject"))) {
                float sx = o->x, sy = o->y, sz = 0;
                if (given(p.get("manualStartPos"))) f.vec(p.get("manualStartPos"), sx, sy, sz);
                setDriven(*o);
                Buzz b{&s, s.fsm.generation(), o->owner, f.num(p.get("waitMin")), f.num(p.get("waitMax")),
                       f.num(p.get("speedMax")), f.num(p.get("accelerationMax")), f.num(p.get("roamingRangeX")),
                       f.num(p.get("roamingRangeY")), sx, sy, 0, 0, 0};
                if (type[9] == '3') b.accelMin = f.num(p.get("accelerationMin"));
                buzzes_.push_back(b);
                buzz(buzzes_.back(), *o);
            }
            return false;
        }
        // RandomInt (decompiled): storeResult = Random.Range(min, max [+1 when inclusiveMax]).
        if (!std::strcmp(type, "RandomInt")) {
            const int lo = f.integer(p.get("min")), hi = f.integer(p.get("max")) + (f.flag(p.get("inclusiveMax")) ? 1 : 0);
            f.store(p.get("storeResult"), float(hi > lo ? lo + int(f.draw() % unsigned(hi - lo)) : lo));
            return true;
        }
        // GetAngleToTarget2D (decompiled): atan2 from the owner to target (+ offset), degrees in [0, 360).
        if (!std::strcmp(type, "GetAngleToTarget2D")) {
            float sx, sy, tx, ty;
            if (position(obj("gameObject"), sx, sy) && position(f.object(p.get("target")), tx, ty)) {
                float a = std::atan2(ty + f.num(p.get("offsetY")) - sy, tx + f.num(p.get("offsetX")) - sx) * 180.f / 3.14159265f;
                while (a < 0) a += 360.f;
                f.store(p.get("storeAngle"), a);
            }
            return true;
        }
        // GameObjectIsVisible (decompiled): renderer.isVisible (seen by a camera). Taken as the object being shown and
        // inside the camera's view; the room host only knows shown [H].
        if (!std::strcmp(type, "GameObjectIsVisible")) {
            const Object* o = find(obj("gameObject"));
            const bool vis = o && o->shown() && activeInHierarchy(o->owner);
            f.store(p.get("storeResult"), vis ? 1.f : 0.f);
            const int e = f.eventId(p.get(vis ? "trueEvent" : "falseEvent"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // RandomFloatV2 (decompiled): storeResult = Random.Range(min, max) (everyFrame: each fixed step).
        if (!std::strcmp(type, "RandomFloatV2")) { f.store(p.get("storeResult"), range(f.num(p.get("min")), f.num(p.get("max")))); return true; }
        // SpawnObjectFromGlobalPoolOverTime / FlingObjectsFromGlobalPoolTime (decompiled): the one-shot spawn or fling
        // every frequency seconds; they never finish (the state leaves on another event).
        // SpawnObjectFromGlobalPoolOverTimeV2 (decompiled OnUpdate): timer += deltaTime; at frequency the timer resets and
        // one copy spawns at spawnPoint (+ position) with its rotation; then scale = Random.Range(scaleMin, scaleMax)
        // and, unless 1, localScale = (scale, scale, scale). Update only: at most one spawn per frame.
        if (!std::strcmp(type, "SpawnObjectFromGlobalPoolOverTimeV2")) {
            repeats_.push_back({&s, s.fsm.generation(), "SpawnObjectFromGlobalPoolOverTimeV2 run", p, f.num(p.get("frequency")), 0});
            return false;
        }
        if (!std::strcmp(type, "SpawnObjectFromGlobalPoolOverTimeV2 run")) {
            lastSpawned_ = 0;
            action(s, "SpawnObjectFromGlobalPool", p);
            if (Object* o = lastSpawned_ ? find(lastSpawned_) : nullptr) {
                const float scale = range(f.num(p.get("scaleMin")), f.num(p.get("scaleMax")));
                if (scale != 1.f) { o->scaleX = scale; o->scaleY = scale; o->changed = true; }
                // The rotation came with the spawn (SpawnObjectFromGlobalPool above).
            }
            return true;
        }
        if (!std::strcmp(type, "SpawnObjectFromGlobalPoolOverTime") || !std::strcmp(type, "FlingObjectsFromGlobalPoolTime")) {
            repeats_.push_back({&s, s.fsm.generation(), type[0] == 'S' ? "SpawnObjectFromGlobalPool" : "FlingObjectsFromGlobalPool", p,
                                f.num(p.get("frequency")), 0});
            return false;
        }
        // GetCurrentMusicCueName (decompiled): AudioManager.CurrentMusicCue's name; the PSP music has no cue objects [H].
        if (!std::strcmp(type, "GetCurrentMusicCueName")) { f.storeString(p.get("musicCueName"), ""); return true; }
        // CheckIsChineseBuild: the international build, so falseEvent (Abyss_19 Control Chinese? -> FINISHED).
        if (!std::strcmp(type, "CheckIsChineseBuild")) {
            const int e = f.eventId(p.get("falseEvent"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // ApplyMusicCue (decompiled): GameManager.AudioManager.ApplyMusicCue(musicCue, delayTime, transitionTime,
        // applySnapshot false), then Finish; a null cue only finishes. The cue is a direct {go, asset} or an Object
        // variable whose table default names it (Music Region Enter / Exit Music Cue), as TransitionToAudioSnapshot.
        // The platform plays it (tools/psp/export_music_cues.py, psp/src/room_audio.cpp).
        if (!std::strcmp(type, "ApplyMusicCue")) {
            const auto cp = p.get("musicCue");
            const auto ref = f.assetRef(cp);
            if (ref.valid() && ref.get("go").valid() && !fsmAudio().musicCue(audioClip(ref), f.num(p.get("delayTime")),
                                                                          f.num(p.get("transitionTime")))) ++audioMisses_;
            return true;
        }
        if (!std::strcmp(type, "SetAudioClip")) {
            const auto go = obj("gameObject");
            const auto cp = p.get("audioClip");
            const FsmAudioClip c = audioClip(f.assetRef(cp));
            if (go) {
                bool set = false;
                for (auto& o : clipOverrides_) if (o.first == go) { o.second = c; set = true; }
                if (!set) clipOverrides_.push_back({go, c});
            }
            return true;
        }
        // Presentation only (decompiled): GlowResponseEnd (GlowResponse.FadeEnd).
        if (!std::strcmp(type, "GlowResponseEnd"))
            return true;
        // PreSpawnCorpse (decompiled): EnemyDeathEffects.PreInstantiate() on the target, then Finish. It instantiates the
        // inactive corpse and journal message and creates the personal startup pools ahead of time; EnemyDeathEffects.
        // OnAwake already pre-instantiates the corpse, so death shows the same corpse either way. Only load timing
        // changes, which the PSP's preloaded room banks do not have. [no-op port]
        if (!std::strcmp(type, "PreSpawnCorpse")) return true;
        // CameraRepositionToHero (decompiled): CameraController.PositionToHero(false), the camera snaps onto the hero
        // (Dream_Guardian_* Control Start Fade, behind the fade). The game moves its camera (cameraToHero).
        if (!std::strcmp(type, "CameraRepositionToHero")) { game_->cameraToHero(); return true; }
        // FloatMultiplyV2 (decompiled): floatVariable *= multiplyBy (everyFrame repeats, in OnFixedUpdate when fixedUpdate
        // is set: FsmInstance::fixedRepeat; Attacks / Set Sharp Shadow Damage, False Knight Rise / Fall).
        if (!std::strcmp(type, "FloatMultiplyV2")) {
            if (auto* v = f.ref(p.get("floatVariable"))) { if (v->type == 'f') v->f *= f.num(p.get("multiplyBy")); else v->i = std::int32_t(float(v->i) * f.num(p.get("multiplyBy"))); }
            return true;
        }
        // GetNailDamage (decompiled): PlayerData nailDamage (Godhome bound nails do not exist on the PSP).
        if (!std::strcmp(type, "GetNailDamage")) { f.store(p.get("storeValue"), float(g.playerInt("nailDamage"))); return true; }
        // GetRandomChild (decompiled): storeResult = a direct child chosen with Random.Range(0, childCount); unchanged
        // without children.
        if (!std::strcmp(type, "GetRandomChild")) {
            const auto go = obj("gameObject"); std::uint32_t kids[64]; unsigned n = 0;
            const auto virtualGroup = std::find_if(virtualChildren_.begin(), virtualChildren_.end(),
                [&](const VirtualChildren& group) { return group.id == go; });
            if (virtualGroup != virtualChildren_.end()) {
                for (const auto& c : objects_) {
                    const auto length = virtualGroup->prefix.size();
                    if (!c.destroyed && !std::strncmp(c.name, virtualGroup->prefix.c_str(), length) &&
                        (c.name[length] == 0 || c.name[length] == ' ') && n < 64) kids[n++] = c.owner;
                }
            } else if (go) {
                for (const auto& c : objects_) if (c.parent == go && !c.destroyed && n < 64) kids[n++] = c.owner;
            }
            if (n) f.storeObject(p.get("storeResult"), kids[std::min(n - 1, unsigned(random01() * float(n)))]);
            return true;
        }
        if (!std::strcmp(type, "GetChildNum")) {
            const auto go = obj("gameObject"); std::uint32_t kids[64]; unsigned n = 0;
            if (go) for (const auto& c : objects_) if (c.parent == go && n < 64) kids[n++] = c.owner;
            const int i = f.integer(p.get("childIndex"));
            f.storeObject(p.get("store"), n ? kids[unsigned(i < 0 ? -i : i) % n] : 0);
            return true;
        }
        // SetParent (PlayMaker): transform.parent = parent; null makes the object a root and keeps its world position
        // (Moss Charger Init detaches its Attack Range and Range Grass so they stay put while it charges).
        // resetLocalPosition puts it on the new parent.
        // BoundsBoxCollider (Hollow Knight action, no decompiled source here [H]): stores the BoxCollider2D bounds size
        // in scaleVector2 / scaleX / scaleY. Moss Charger Init reads its Attack Range width (Attack Range Length) and
        // derives X Min / X Max from it; left at 0, Hero Beyond? always cancelled and it never emerged (2026-12-07).
        if (!std::strcmp(type, "BoundsBoxCollider")) {
            if (const auto* o = find(obj("gameObject1"))) {
                const auto b = worldBox(*o); const float w = b.right - b.left, h = b.top - b.bottom;
                f.store(p.get("scaleX"), w); f.store(p.get("scaleY"), h); f.storeVec(p.get("scaleVector2"), w, h, 0);
            }
            return true;
        }
        if (!std::strcmp(type, "SetParent")) {
            const auto go = obj("gameObject"), parent = obj("parent");
            if (auto* o = go ? find(go) : nullptr) {
                if (o->parent != parent) animHierarchyDirty_ = true;
                o->parent = parent; o->parentIndex = parent ? indexOf(objects_, parent) : -1; noteParent(std::size_t(findIndex(o->owner)));
                if (parent && f.flag(p.get("resetLocalPosition"))) if (const auto* q = find(parent)) { o->x = q->x; o->y = q->y; }
                o->changed = true; ++revision_;
            }
            return true;
        }
        // SetGravity2dScale (PlayMaker): Rigidbody2D.gravityScale. An enemy run on its FSM takes it as its gravity
        // (TutorialSession::syncFsmEnemiesOut: Moss Charger 0 while it bursts out, 1.5 in the air).
        if (!std::strcmp(type, "SetGravity2dScale")) {
            const float scale = f.num(p.get("gravityScale"));
            if (auto* o = find(obj("gameObject"))) o->gravity = scale;
            // The hero's own body: Spell Control turns gravity off with AffectedByGravity(false) in Fireball Antic and back
            // on with this action in Spell End; without it the hero floated after every cast.
            const auto body = obj("gameObject"); const auto* knight = find(body);
            if (body == hero || (knight && !knight->parent && !std::strcmp(knight->name, "Knight")))
                g.heroMessage("AffectedByGravity", scale != 0 ? 1.f : 0.f);
            return true;
        }
        if (!std::strcmp(type, "DetachChildren")) {
            const auto go = obj("gameObject");
            if (go) for (auto& c : objects_) if (c.parent == go) { c.parent = 0; c.parentIndex = -1; noteParent(std::size_t(findIndex(c.owner))); animHierarchyDirty_ = true; c.changed = true; ++revision_; }
            return true;
        }
        if (!std::strcmp(type, "ActivateAllChildren")) {
            const auto go = obj("gameObject"); const bool on = !given(p.get("activate")) || f.flag(p.get("activate"));
            if (go) for (const auto& child : objects_) if (child.parent == go && !child.destroyed) setActive(child.owner, on);
            return true;
        }
        // HUD Blanker (Crossroads_ShamanTemple Check Fall: black the screen, move the hero, fade back over 3 s).
        if (!std::strcmp(type, "SetSpriteRenderer") && obj("gameObject") == hudBlanker) { blankerOn_ = f.flag(p.get("active")); return true; }
        if (!std::strcmp(type, "SetMaterialColor") && obj("gameObject") == hudBlanker) {
            const auto c = p.get("color");
            blanker_ = colorOf(f, c, {}).a; blankerVar_ = -1;
            if (c.tag() == 7 && f.flag(p.get("everyFrame"))) { blankerVar_ = c.get("var").stringId(); blankerSlot_ = &s; blankerGen_ = s.fsm.generation(); }
            return true;
        }
        // SetMaterialColor on a room object: its material colour (white_light "fade and destroy" follows Colour).
        // SetTextMeshProColor (decompiled): TextMeshPro.color on the object, the same drawn colour. everyFrame repeats
        // both each frame until the state exits (color_fader / prompt FSM Up and Down: SetMaterialColor and
        // SetTextMeshProColor every frame on the colour an EaseColor moves), as the original OnUpdate does.
        if (!std::strcmp(type, "SetMaterialColor") || !std::strcmp(type, "SetMaterialColor run") ||
            !std::strcmp(type, "SetTextMeshProColor") || !std::strcmp(type, "SetTextMeshProColor run")) {
            const bool run = std::strstr(type, " run") != nullptr;
            if (auto* o = find(obj("gameObject"))) paint(*o, colorOf(f, p.get("color"), drawnColor(*o)));
            if (!run && p.get("everyFrame").boolean()) {
                repeats_.push_back({&s, s.fsm.generation(), type[3] == 'M' ? "SetMaterialColor run" : "SetTextMeshProColor run", p, 0.f, 0.f});
                return false;
            }
            return true;
        }
        // Tk2dSpriteTweenColor (decompiled): iTween.ValueTo on the owner, from the sprite colour to color, ping-pong, with
        // onupdate "updateSpriteColor". iTween.CallBack delivers it with GameObject.SendMessage(DontRequireReceiver), and
        // updateSpriteColor is a private method of the action, not of any component (Assembly-CSharp defines it only
        // there), so nothing receives it: the sprite colour never changes and the action never finishes. [no-op port]
        if (!std::strcmp(type, "Tk2dSpriteTweenColor")) return false;
        // Tk2dSpriteSetColor (decompiled): the sprite's colour = color, only when it differs; everyframe repeats it in
        // OnUpdate (the generic everyFrame repeat), else Finish. A target without a sprite (not in the room table) only
        // logs a warning in the original.
        if (!std::strcmp(type, "Tk2dSpriteSetColor")) {
            if (auto* o = find(obj("gameObject"))) paint(*o, colorOf(f, p.get("color"), drawnColor(*o)));
            return true;
        }
        // LerpTk2dSpriteColor (decompiled IL, Assembly-CSharp): OnEnter: sprite = GetSafe(Target)?.GetComponent<tk2dSprite>();
        // none -> Finish; else initialColor = sprite.color and DoAction(). OnUpdate: DoAction(). DoAction: t = State.StateTime /
        // LerpTime; sprite.color = Color.Lerp(initialColor, TargetColor, t) (Lerp clamps t to [0, 1]); Finish once !(t < 1).
        // False Knight FalseyControl "Death Head Land Chinese" (the Chinese-build death branch) fades the head to black.
        if (!std::strcmp(type, "LerpTk2dSpriteColor")) {
            Object* o = find(obj("Target"));
            if (!o || !o->renderer) return true;
            SpriteLerp l{&s, s.fsm.generation(), o->owner, drawnColor(*o), colorOf(f, p.get("TargetColor"), {}), f.num(p.get("LerpTime")), 0};
            if (spriteLerpStep(l)) return true;
            spriteLerps_.push_back(l);
            return false;
        }
        // SendHealthManagerDeathEvent (decompiled IL): go = target (the owner, or the given object); if go and its HealthManager
        // exist, HealthManager.SendDeathEvent() invokes the OnDeath delegate when set; then Finish. The only subscriber in
        // Assembly-CSharp is BossSceneController.Setup (Godhome boss scenes; the one add_OnDeath call in the assembly), so a
        // room HealthManager has none: the game hook receives the event for any subscriber the port adds.
        if (!std::strcmp(type, "SendHealthManagerDeathEvent")) {
            if (const Object* o = find(obj("target")); o && o->hasHealth()) g.healthManagerDeathEvent(o->owner);
            return true;
        }
        // SetDamageHeroAmount (HutongGames.PlayMaker.Actions): target's DamageHero.damageDealt = damageDealt, then Finish.
        // Kept on the object; contact damage from room-FSM objects is applied by the game's own hazards for now.
        if (!std::strcmp(type, "SetDamageHeroAmount")) {
            if (auto* o = find(obj("target"))) o->damageHero = f.integer(p.get("damageDealt"));
            return true;
        }
        // GetAxis (decompiled): store = Input.GetAxis(axisName) * multiplier (everyFrame by default).
        if (!std::strcmp(type, "GetAxis")) {
            const char* name = f.text(p.get("axisName"));
            if (name && *name) f.store(p.get("store"), g.axis(name) * (given(p.get("multiplier")) ? f.num(p.get("multiplier")) : 1.f));
            return true;
        }
        // GetColorRGBA (decompiled): store r, g, b, a of the colour (everyFrame repeats).
        if (!std::strcmp(type, "GetColorRGBA")) {
            const Rgba x = colorOf(f, p.get("color"), {});
            const float rgba[4] = {x.r, x.g, x.b, x.a};
            const char* out[4] = {"storeRed", "storeGreen", "storeBlue", "storeAlpha"};
            for (int i = 0; i < 4; ++i) f.store(p.get(out[i]), rgba[i]);
            return true;
        }
        // ColorInterpolate (decompiled): storeColor = colors[0], then it runs through colors over time (Color.Lerp between
        // neighbours), then colors[n - 1] and finishEvent. One colour: stored, finished.
        if (!std::strcmp(type, "ColorInterpolate")) {
            const auto v = p.get("storeColor"), cs = p.get("colors");
            unsigned n = 0; while (cs.at(n).valid()) ++n;
            if (n) storeColor(f, v, colorOf(f, cs.at(0), {}));
            if (v.tag() != 7 || n < 2) return true;
            const char* fin = eventName(f, p.get("finishEvent"));
            ColorEase e{&s, s.fsm.generation(), v.get("var").stringId(), colorOf(f, cs.at(0), {}), colorOf(f, cs.at(n - 1), {}),
                        f.num(p.get("time")), 0, fin && *fin ? fin : nullptr};
            e.list = cs; e.count = n;
            colorEases_.push_back(e);
            return false;
        }
        // AnyKey (decompiled): sendEvent on any button press while the state runs.
        if (!std::strcmp(type, "AnyKey")) {
            listen(s, Listener::Button, f.eventId(p.get("sendEvent")), 0,
                   RoomFsmGame::Up | RoomFsmGame::Down | RoomFsmGame::Left | RoomFsmGame::Right | RoomFsmGame::Jump |
                   RoomFsmGame::Attack | RoomFsmGame::Cast | RoomFsmGame::Inventory);
            return true;
        }
        // SceneAdditiveLoadConditional: preserve the original PlayerData gate before admitting the joined overlay.
        if (!std::strcmp(type, "SceneAdditiveLoadConditional")) {
            const char* scene = f.text(p.get("sceneNameToLoad"));
            const char* alternate = f.text(p.get("altSceneNameToLoad"));
            bool admit = true;
            const auto flag = [](FsmTable::Value value, bool fallback = false) {
                return value.boolean(value.number(fallback ? 1.f : 0.f) != 0);
            };
            const char* boolName = f.text(p.get("needsPlayerDataBool"));


            if (boolName && *boolName) admit = g.playerBool(boolName) == flag(p.get("playerDataBoolValue"));
            const char* intName = f.text(p.get("needsPlayerDataInt"));
            if (admit && intName && *intName)
                admit = (g.playerInt(intName) == f.integer(p.get("playerDataIntValue"))) == flag(p.get("isIntValue"), true);
            // saveStateData: once this scene was admitted, the extra tests are not asked again.
            const auto saved = p.get("saveStateData");
            const char* savedId = f.text(saved.get("id")); const char* savedScene = f.text(saved.get("sceneName"));
            const bool keepsState = savedId && *savedId && savedScene && *savedScene;
            const bool skipExtra = keepsState && g.sceneBoolIn(savedScene, savedId);
            const auto boolTests = p.get("extraBoolTests");
            for (unsigned i = 0; admit && !skipExtra && i < boolTests.size(); ++i) {
                const auto test = boolTests.at(i);
                const char* name = f.text(test.get("playerDataBool").valid() ? test.get("playerDataBool") : test.get("name"));
                if (name && *name) admit = g.playerBool(name) == flag(test.get("value"));
            }
            const auto intTests = p.get("extraIntTests");
            // The original asks the int tests only when there are at least two (extraIntTests.Length > 1).
            for (unsigned i = 0; admit && !skipExtra && intTests.size() > 1 && i < intTests.size(); ++i) {
                const auto test = intTests.at(i);
                const char* name = f.text(test.get("playerDataInt").valid() ? test.get("playerDataInt") : test.get("name"));
                const char* other = f.text(test.get("otherPlayerDataInt"));
                const int expected = other && *other ? g.playerInt(other) : f.integer(test.get("value"));
                if (name && *name) admit = additiveIntTest(f.integer(test.get("testType")), g.playerInt(name), expected);
            }
            // usePersistentBoolItem: the named object's saved state (Mines_18 / Battle Scene) keeps the boss away.
            if (admit && flag(p.get("usePersistentBoolItem"))) {
                const auto state = p.get("persistentBoolData");
                admit = !g.sceneBoolIn(f.text(state.get("sceneName")), f.text(state.get("id")));
            }
            const char* door = f.text(p.get("doorTrigger"));
            if (admit && door && *door) admit = g.enteredBy(door);
            if (admit && keepsState) g.setSceneBoolIn(savedScene, savedId);
            if (admit && scene && *scene) g.loadLevel(scene, true);
            else if (!admit && alternate && *alternate) g.loadLevel(alternate, true);

            return true;
        }
        // WaitForBossLoad (decompiled): send its event only after the conditional additive admission succeeds;
        // rejected loaders finish without notifying the boss FSM.
        if (!std::strcmp(type, "WaitForBossLoad")) {
            const int e = f.eventId(p.get("sendEvent"));
            if (e < 0) return true;
            if (g.bossLoadResult() < 0) return true;
            if (g.bossLoadResult() == 0) { defer(s, e, 0, true); return false; }
            defer(s, e, 0, true);
            return false;
        }
        // SetBattleScene (decompiled): HealthManager.SetBattleScene; enemies run natively on the PSP (no FSM state).
        // The link lives here (not on a room object) because the target is often a native enemy (Moss Knight,
        // Mosquito Summon's Enemy Obj); its death takes one off Battle Control / Battle Enemies (HealthManager.Die).
        if (!std::strcmp(type, "SetBattleScene")) {
            const auto enemy = obj("target"), scene = obj("battleScene");
            if (enemy && scene) linkBattle(enemy, scene);
            return true;
        }
        // EaseFloat (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.EaseFloat : EaseFsmAction): OnEnter sets
        // floatVariable = fromValue, percentage from reverse, delayTime = delay (0 when none). Each Update the delay
        // counts down, then runningTime += deltaTime (x speed when set), percentage = runningTime / time (1 - that
        // when reversed) and floatVariable = ease(from, to, percentage); past the end it is set to toValue (fromValue
        // when reversed) and the next Update finishes the action with finishEvent (sweep in update()).
        if (!std::strcmp(type, "EaseFloat")) {
            FloatEase e{&s, s.fsm.generation(), p.get("floatVariable")};
            e.hasVar = given(e.var); e.from = f.num(p.get("fromValue")); e.to = f.num(p.get("toValue"));
            e.time = f.num(p.get("time")); e.hasSpeed = given(p.get("speed")); if (e.hasSpeed) e.speed = f.num(p.get("speed"));
            e.delay = given(p.get("delay")) ? f.num(p.get("delay")) : 0.f;
            e.reverse = given(p.get("reverse")) && f.flag(p.get("reverse"));
            e.ease = p.get("easeType").valid() ? int(p.get("easeType").number()) : 21;
            const char* fin = eventName(f, p.get("finishEvent")); e.finish = fin && *fin ? fin : nullptr;
            if (e.hasVar) f.store(e.var, e.from);
            floatEases_.push_back(e);
            return false;
        }
        // ObjectJitter (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.ObjectJitter): OnEnter keeps the
        // target's position; every FixedUpdate it is set to start + Random.Range(-x, x) / (-y, y), or translated by
        // that much when allowMovement. It never finishes (sweep in update()'s fixed step); z is not drawn here.
        // ObjectJitterLocal (decompiled): OnEnter keeps transform.localPosition; every FixedUpdate localPosition = start +
        // Random.Range(-x, x) / (-y, y) / (-z, z), drawn in that order; it never finishes. A local offset reaches the
        // world turned by the parent's rotation and scaled by its lossy scale (the parent does not move meanwhile [A]).
        if (!std::strcmp(type, "ObjectJitterLocal")) {
            Jitter j{&s, s.fsm.generation(), obj("gameObject"), p};
            if (!j.go || !position(j.go, j.sx, j.sy)) return false;
            j.local = true;
            if (const Object* o = find(j.go)) {
                const Object* par = o->parent ? find(o->parent) : nullptr;
                if (par) {
                    const float a = par->angle * 3.14159265f / 180.f; j.pc = std::cos(a); j.ps = std::sin(a);
                    for (const Object* q = par; q; q = q->parent ? find(q->parent) : nullptr) { j.psx *= q->scaleX; j.psy *= q->scaleY; }
                }
            }
            jitters_.push_back(j);
            return false;
        }
        if (!std::strcmp(type, "ObjectJitter")) {
            Jitter j{&s, s.fsm.generation(), obj("gameObject"), p};
            if (!j.go || !position(j.go, j.sx, j.sy)) return false;
            j.move = given(p.get("allowMovement")) && f.flag(p.get("allowMovement"));
            jitters_.push_back(j);
            return false;
        }
        // TakeDamage (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.TakeDamage): HitTaker.Hit(Target,
        // HitInstance{Source = owner, AttackType, CircleDirection, DamageDealt, Direction, IgnoreInvulnerable,
        // MagnitudeMultiplier, MoveAngle, MoveDirection, Multiplier (1 when none), SpecialType}); HitTaker calls
        // IHitResponder.Hit on the target and its next two parents. The hero's spike damage stays with the room hazard
        // triggers (src/room.cpp): the hero is not an IHitResponder.
        if (!std::strcmp(type, "TakeDamage")) {
            RoomFsmGame::Hit h;
            h.source = f.owner(); h.attackType = f.integer(p.get("AttackType")); h.damage = f.integer(p.get("DamageDealt"));
            h.direction = f.num(p.get("Direction")); h.ignoreInvulnerable = f.flag(p.get("IgnoreInvulnerable"));
            h.magnitude = f.num(p.get("MagnitudeMultiplier"));
            h.multiplier = given(p.get("Multiplier")) ? f.num(p.get("Multiplier")) : 1.f;
            const bool circle = f.flag(p.get("CircleDirection"));
            std::uint32_t go = obj("Target");
            for (int depth = 0; go && go != hero && depth < 3; ++depth) {
                float dir = h.direction, tx, ty, sx, sy;
                // HitInstance.GetActualDirection: from the source to the target when CircleDirection.
                if (circle && position(go, tx, ty) && position(h.source, sx, sy)) dir = std::atan2(ty - sy, tx - sx) * 57.29578f;
                h.cardinal = ((int(std::lround(dir / 90.f)) % 4) + 4) % 4;  // Mathf.RoundToInt, NegSafeMod
                const bool game = g.hitObject(go, h);
                if (!game) tableHit(go, h);
                if (hitTraced_ < hitTrace_.size()) {  // test trace: every HitTaker call (frame, source, target, box)
                    HitRow r{frame_, h.source, go, h.attackType, h.damage, game};
                    for (const auto& e : enemyBodies_) if (e.owner == go) { r.box = e.box; break; }
                    hitTrace_[hitTraced_++] = r;
                }
                const Object* o = find(go); go = o ? o->parent : 0;
            }
            return true;
        }
        // SendEnemyMessage (decompiled): GO LEFT / GO RIGHT call Walker.RecieveGoMessage(-1 / +1) on Target; other events
        // do nothing here (the enemy_message FSM sends them itself with SendEventByName). Finishes at once.
        if (!std::strcmp(type, "SendEnemyMessage")) {
            const auto go = obj("Target"); const char* ev = f.text(p.get("EventString"));
            if (go && ev && game_) { if (!std::strcmp(ev, "GO LEFT")) game_->walkerGo(go, -1); else if (!std::strcmp(ev, "GO RIGHT")) game_->walkerGo(go, 1); }
            return true;
        }
        if (!std::strcmp(type, "EaseColor")) {
            const auto v = p.get("colorVariable");
            if (v.tag() == 7) { // FsmColor packs as [r, g, b, a] (tools/psp/export_gate_fsms.py).
                const char* fin = eventName(f, p.get("finishEvent"));
                colorEases_.push_back({&s, s.fsm.generation(), v.get("var").stringId(), colorOf(f, p.get("fromValue"), {}),
                                       colorOf(f, p.get("toValue"), {}), f.num(p.get("time")), 0, fin && *fin ? fin : nullptr});
                storeColor(f, v, colorEases_.back().from);
                // EaseFsmAction runs until the ease ends (white_light "fade and destroy": FINISHED -> DestroySelf).
                return false; }
            return true;
        }
        if (!std::strcmp(type, "SetVisibility")) {
            const auto target = obj("gameObject");
            if (auto* object = find(target)) {
                if (p.get("resetOnExit").boolean(true)) visibilityResets_.push_back({&s, target, object->visible});
                object->visible = f.flag(p.get("toggle")) ? !object->visible : f.flag(p.get("visible"));
                object->changed = true;
                ++revision_;
            }
            return true;
        }
        if (!std::strcmp(type, "SetMeshRenderer") || !std::strcmp(type, "SetSpriteRenderer")) {
            if (auto* o = find(obj("gameObject"))) { o->visible = f.flag(p.get("active")); o->changed = true; ++revision_; }
            return true;
        }
        // SetBoxColliderTrigger (decompiled): the target's BoxCollider2D.isTrigger = trigger, then Finish.
        if (!std::strcmp(type, "SetBoxColliderTrigger")) {
            if (auto* o = find(obj("gameObject"))) { o->trigger = f.flag(p.get("trigger")); o->changed = true; ++revision_; }
            return true;
        }
        if (!std::strcmp(type, "SetCollider")) {
            if (auto* o = find(obj("gameObject"))) {
                const bool on = !given(p.get("active")) || f.flag(p.get("active"));
                boxSwitch_ = {on ? o->owner : 0u, &s, s.fsm.generation()};
                auto* two = twoCollidersOf(o->owner); if (two) two->box = on;
                o->colliderOn = on || (two && two->circle); o->changed = true; ++revision_;
            }
            return true;
        }
        if (!std::strcmp(type, "SetBoxCollider2DSize")) {
            auto* o = find(obj("gameObject1"));
            if (o && given(p.get("width"))) {
                const float c = (o->box.left + o->box.right) * .5f, w = f.num(p.get("width")) * .5f;
                o->box.left = c - w; o->box.right = c + w;
            }
            return true;
        }
        if (!std::strcmp(type, "DestroySelf")) { destroy(f.owner(), f.flag(p.get("detachChildren"))); return true; }
        if (!std::strcmp(type, "DestroyObject")) { destroy(obj("gameObject"), f.flag(p.get("detachChildren"))); return true; }
        if (typeId == FsmTable::ActionGetPosition) {
            const auto go = obj("gameObject"); float x = 0, y = 0;
            if (go == hero) { const auto b = g.heroBox(); x = (b.left + b.right) * .5f; y = b.bottom + heroPivot; }
            else if (const auto* o = find(go)) { x = o->x; y = o->y + g.nativePositionOffsetY(go); }
            f.store(p.get("x"), x); f.store(p.get("y"), y); f.storeVec(p.get("vector"), x, y, 0); return true;
        }
        // SetPositionToObject (decompiled): the target's position plus each offset that is set.
        if (!std::strcmp(type, "SetPositionToObject")) {
            float x, y; const auto go = obj("gameObject");
            if (go && position(obj("targetObject"), x, y)) {
                if (FsmInstance::given(p.get("xOffset"))) x += f.num(p.get("xOffset"));
                if (FsmInstance::given(p.get("yOffset"))) y += f.num(p.get("yOffset"));
                float fromX = x, fromY = y; position(go, fromX, fromY);
                if (!game_->placeEnemy(go, x, y)) { place(go, x, y); if (go != hero) carryChildren(go, fromX, fromY); }
            }
            return true;
        }
        if (!std::strcmp(type, "GetPosition2D")) {
            float x = 0, y = 0; position(obj("gameObject"), x, y);
            f.store(p.get("x"), x); f.store(p.get("y"), y); f.storeVec(p.get("vector"), x, y, 0); return true;
        }
        if (!std::strcmp(type, "GetDistance")) {
            float ax, ay, bx, by;
            if (position(obj("gameObject"), ax, ay) && position(f.object(p.get("target")), bx, by))
                f.store(p.get("storeResult"), std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)));
            return true;
        }
        if (!std::strcmp(type, "DistanceBetweenPoints2D")) {
            float ax, ay, az, bx, by, bz;
            if (f.vec(p.get("point1"), ax, ay, az) && f.vec(p.get("point2"), bx, by, bz))
                f.store(p.get("distanceResult"), std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)));
            return true;
        }
        // GetVector2XY (decompiled): storeX / storeY from the vector (everyFrame repeats).
        if (!std::strcmp(type, "GetVector2XY")) {
            float x = 0, y = 0, z = 0;
            if (f.vec(p.get("vector2Variable"), x, y, z)) { f.store(p.get("storeX"), x); f.store(p.get("storeY"), y); }
            return true;
        }
        // GetMidPoint (decompiled): midPoint = halfway between the owner's and the target's positions (everyFrame
        // repeats); nothing is stored when either object is missing.
        if (!std::strcmp(type, "GetMidPoint")) {
            float ax, ay, bx, by;
            if (position(obj("gameObject"), ax, ay) && position(f.object(p.get("target")), bx, by))
                f.storeVec(p.get("midPoint"), ax + (bx - ax) / 2, ay + (by - ay) / 2, 0);
            return true;
        }
        if (!std::strcmp(type, "SetVector2XY")) {
            float x = 0, y = 0, z = 0;
            if (!f.vec(p.get("vector2Value"), x, y, z)) f.vec(p.get("vector2Variable"), x, y, z);
            if (given(p.get("x"))) x = f.num(p.get("x"));
            if (given(p.get("y"))) y = f.num(p.get("y"));
            f.storeVec(p.get("vector2Variable"), x, y, 0); return true;
        }
        if (!std::strcmp(type, "RecycleSelf")) { destroy(f.owner()); return true; }
        // The room is entered before its FSMs start; the event follows on the next tick.
        if (!std::strcmp(type, "WaitForFinishedEnteringScene")) { defer(s, f.eventId(p.get("sendEvent")), 0, false); return true; }
        if (typeId == FsmTable::ActionSetPosition) {
            const auto go = obj("gameObject");
            const Object* moved = go == hero ? nullptr : find(go);
            const float fromX = moved ? moved->x : 0, fromY = moved ? moved->y : 0;
            const bool gx = given(p.get("x")), gy = given(p.get("y"));
            // SetPosition (decompiled): vector (when set) is the new position, then each given axis replaces its part
            // (Radiance's Teleport Arrive moves the boss to its Destination vector; without it she stayed off screen).
            float vx = 0, vy = 0, vz = 0;
            const bool gv = given(p.get("vector")) && f.vec(p.get("vector"), vx, vy, vz);
            if (gv && go != hero) if (auto* o = find(go)) {
                const Object* parent = f.integer(p.get("space")) == 1 && o->parent ? find(o->parent) : nullptr;
                if (parent) toWorld(*parent, vx, vy, o->x, o->y); else { o->x = vx; o->y = vy; }
            }
            if (gv && go == hero && !gx && !gy) g.setHeroPosition(vx, vy - heroPivot);
            if (go == hero) {
                const auto b = g.heroBox();
                if (gx || gy) g.setHeroPosition(gx ? f.num(p.get("x")) : gv ? vx : (b.left + b.right) * .5f,
                                                gy ? f.num(p.get("y")) - heroPivot : gv ? vy - heroPivot : b.bottom);
            } else if (auto* o = find(go)) {
                // SetPosition (decompiled): space Self sets localPosition (each given axis replaces that axis of the
                // current local position), World the position. The False Knight hides its Head child at local y 150.
                const Object* parent = f.integer(p.get("space")) == 1 && o->parent ? find(o->parent) : nullptr;
                if (parent) {
                    float lx, ly; toLocal(*parent, o->x, o->y, lx, ly);
                    if (gx) lx = f.num(p.get("x"));
                    if (gy) ly = f.num(p.get("y"));
                    toWorld(*parent, lx, ly, o->x, o->y);
                } else { if (gx) o->x = f.num(p.get("x")); if (gy) o->y = f.num(p.get("y")); }
                carryChildren(go, fromX, fromY);
            }
            return true;
        }
        // The hero's x scale is -1 while it faces right.
        if (!std::strcmp(type, "GetScale")) {
            const auto go = obj("gameObject");
            const Object* o = find(go);
            f.store(p.get("xScale"), go == hero ? (g.heroFacingRight() ? -1.f : 1.f) : o ? o->scaleX : 1.f);
            f.store(p.get("yScale"), go != hero && o ? o->scaleY : 1.f);
            return true;
        }
        if (!std::strcmp(type, "SetScale")) {
            // SetScale (decompiled): each of x, y, z that is given replaces that axis of localScale.
            const auto go = obj("gameObject"); const bool gx = given(p.get("x")), gy = given(p.get("y"));
            if (go == hero) { if (gx) g.setHeroFacing(f.num(p.get("x")) < 0); return true; }
            if (auto* o = find(go)) { if (gx) o->scaleX = f.num(p.get("x")); if (gy) o->scaleY = f.num(p.get("y")); }
            return true;
        }
        // FlipScale (flipHorizontally): the Shamans turn to the hero this way; the baked draw follows scaleX.
        if (!std::strcmp(type, "FlipScale")) {
            const auto go = obj("gameObject");
            if (f.flag(p.get("flipHorizontally"))) {
                if (go == hero) g.setHeroFacing(!g.heroFacingRight());
                else if (auto* o = find(go)) o->scaleX = -o->scaleX;
            }
            return true;
        }
        // GGCheckBoundHeart / GGCheckBoundCharms (FSMUtility.CheckFsmStateAction) and GGCheckBoundSoul (decompiled): the
        // Godhome bindings (BossSequenceController.BoundShell / BoundCharms / BoundSoul) are only on inside a boss sequence,
        // which the port does not have, so falseEvent / unboundEvent.
        if (!std::strcmp(type, "GGCheckBoundHeart") || !std::strcmp(type, "GGCheckBoundCharms") || !std::strcmp(type, "GGCheckBoundSoul")) {
            const int e = f.eventId(p.get(type[12] == 'S' ? "unboundEvent" : "falseEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // GGCheckIfBossSequence (CheckFsmStateAction: BossSequenceController.IsInSequence) and CheckGGBossLevel
        // (BossSceneController.Instance's BossLevel, else notGG), decompiled: no Godhome boss sequence or boss scene on the
        // port, so falseEvent / notGG.
        if (!std::strcmp(type, "GGCheckIfBossSequence") || !std::strcmp(type, "CheckGGBossLevel")) {
            const int e = f.eventId(p.get(type[0] == 'G' ? "falseEvent" : "notGG"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // PlayParticleEmitter (decompiled): ParticleSystem.Play() when not playing and emit <= 0, Emit(emit) when emit > 0;
        // StopParticleEmitter: Stop() while playing; SetParticleEmission: enableEmission; SetParticleEmissionRate:
        // emissionRate, repeated every frame with everyFrame. Emitters come from the HRE1 section; an object without
        // one (presentation-only effects not exported) is left alone, as the original's GetComponent null check does.
        if (!std::strcmp(type, "PlayParticleEmitter")) {
            const auto go = obj("gameObject"); const int emit = given(p.get("emit")) ? f.integer(p.get("emit")) : 0;
            float px = 0, py = 0;
            if (emit > 0 && position(go, px, py)) particles_.place(go, px, py);
            particles_.play(go, emit);
            return true;
        }
        if (!std::strcmp(type, "StopParticleEmitter")) { particles_.stop(obj("gameObject")); return true; }
        if (!std::strcmp(type, "SetParticleEmission")) { particles_.emission(obj("gameObject"), f.flag(p.get("emission"))); return true; }
        if (!std::strcmp(type, "SetParticleEmissionRate") || !std::strcmp(type, "SetParticleEmissionRate set")) {
            particles_.emissionRate(obj("gameObject"), f.num(p.get("emissionRate")));
            if (type[23] || !p.get("everyFrame").boolean()) return true;
            repeats_.push_back({&s, s.fsm.generation(), "SetParticleEmissionRate set", p, 0.f, 0.f});
            return false;
        }
        // SetParticleEmissionSpeed (decompiled): ParticleSystem.startSpeed = emissionSpeed (a constant start speed);
        // everyFrame repeats it in OnUpdate.
        if (!std::strcmp(type, "SetParticleEmissionSpeed") || !std::strcmp(type, "SetParticleEmissionSpeed set")) {
            particles_.emissionSpeed(obj("gameObject"), f.num(p.get("emissionSpeed")));
            if (type[24] || !p.get("everyFrame").boolean()) return true;
            repeats_.push_back({&s, s.fsm.generation(), "SetParticleEmissionSpeed set", p, 0.f, 0.f});
            return false;
        }
        // PlayParticleEmitterInState (decompiled): OnEnter plays the target ParticleSystem when it is not playing, OnExit
        // stops it when it is; it never finishes. The exit is swept in update() before the particles step.
        if (!std::strcmp(type, "PlayParticleEmitterInState")) {
            if (const auto go = obj("gameObject")) { particles_.play(go); inState_.push_back({&s, s.fsm.generation(), go}); }
            return false;
        }
        // ForceHeroFootstepSound (decompiled): HeroController.ForceFootstepSound = forceFootstepSound, then Finish; OnExit
        // (the state ends, not the action) sets None when endOnStateExit (swept in update()).
        if (!std::strcmp(type, "ForceHeroFootstepSound")) {
            if (game_) game_->forceFootstepSound(f.integer(p.get("forceFootstepSound")));
            if (f.flag(p.get("endOnStateExit"))) footsteps_.push_back({&s, s.fsm.generation(), 0});
            return true;
        }
        if (!std::strcmp(type, "EnemyPusherIgnore")) {
            const auto target = obj("target"), other = obj("other");
            const auto* actor = find(target);
            if (!actor || !(actor->flags & 16) || !find(other)) return true;
            for (const auto& component : comps_) {
                if (!(component.flags & 8) || (component.owner != other && !childOf(component.owner, other))) continue;
                const auto* pusher = find(component.owner);
                if (!pusher || !activeInHierarchy(component.owner)) continue;
                if ((pusher->flags & 16) && !ignoresContact(target, component.owner))
                    ignoredPairs_.emplace_back(target, component.owner);
                break;
            }
            return true;
        }
        // SetDamageOverride (decompiled): the target's HealthManager.SetDamageOverride(damageOverride), then Finish.
        // A target without one in the room table is left alone.
        if (!std::strcmp(type, "SetDamageOverride")) {
            if (auto* o = find(obj("target"))) o->damageOverride = f.flag(p.get("damageOverride"));
            return true;
        }
        // GetNamedParent (decompiled): the nearest ancestor named parentName; a tag other than empty/Untagged must match
        // too (tagOf, as GetChild).
        if (!std::strcmp(type, "GetNamedParent")) {
            const char* name = f.text(p.get("parentName")); const char* tag = f.text(p.get("withTag"));
            const bool tagged = given(p.get("withTag")) && tag && *tag && std::strcmp(tag, "Untagged");
            std::uint32_t hit = 0;
            const Object* o = find(obj("gameObject"));
            for (int depth = 0; o && !hit && depth < 64; ++depth) {
                o = o->parent ? find(o->parent) : nullptr;
                if (!o || !name || std::strcmp(o->name, name)) continue;
                if (tagged) { const char* t = tagOf(o->owner); if (!t || std::strcmp(t, tag)) continue; }
                hit = o->owner;
            }
            f.storeObject(p.get("storeResult"), hit);
            return true;
        }
        // SendEventToGameObjectOptimized (decompiled): FSMUtility.SendEventToGameObject sends sendEvent to every FSM on the
        // target; everyFrame sends it again on every update and never finishes.
        if (!std::strcmp(type, "SendEventToGameObjectOptimized") || !std::strcmp(type, "SendEventToGameObjectOptimized run")) {
            const char* e = f.text(p.get("sendEvent"));
            if (e && *e) sendTo(e, obj("target"), false, nullptr);
            if (!type[30] && p.get("everyFrame").boolean()) {
                repeats_.push_back({&s, s.fsm.generation(), "SendEventToGameObjectOptimized run", p, 0.f, 0.f});
                return false;
            }
            return true;
        }
        // SetAnimatorBool (Mecanim parameter): decompiled, drawn only.
        if (!std::strcmp(type, "SetAnimatorBool")) return true;
        // GetRespawningHero (decompiled): variable = GameManager.RespawningHero.
        if (!std::strcmp(type, "GetRespawningHero")) { f.store(p.get("variable"), g.heroRespawning() ? 1.f : 0.f); return true; }
        // RunGarbageCollector (decompiled): GC.Collect, then finishEvent.
        if (!std::strcmp(type, "RunGarbageCollector")) {
            const int e = f.eventId(p.get("finishEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // SwitchOnPlatform (decompiled): the PSP is none of Standalone, Switch, PS4 or XB1, so the Other event.
        if (!std::strcmp(type, "SwitchOnPlatform")) {
            const int e = f.eventId(p.get("Other"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // SetAnimator (decompiled, build/psp/stub-actions-decomp.txt): Animator.enabled = active on the target. A clip
        // playing on it (HRA1) stops writing its curves while off and goes on from where it was when switched back.
        if (!std::strcmp(type, "SetAnimator")) {
            const auto go = obj("target"); const bool on = f.flag(p.get("active"));
            setAnimatorEnabled(go, on);
            return true;
        }
        // AnimatorPlay (decompiled): Animator.Play(stateName, layer, normalizedTime) on the object. A state whose clip is
        // in HRA1 (Ruins2_11_b Love Door Open) plays it from normalizedTime * length; other Animators (Greenpath
        // grass_control: those objects are inactive in the original scenes, so their FSMs never run) draw nothing here.
        if (!std::strcmp(type, "AnimatorPlayStateWait")) {
            const auto target = obj("target");
            const char* state = f.text(p.get("stateName"));
            for (const auto& clip : animClips_) if (target && clip.owner == target && state && !std::strcmp(state, clip.state)) {
                playMecanim(target, state);
                deferred_.push_back({&s, s.fsm.generation(), f.eventId(p.get("finishEvent")), 0, false, 0, 0, target});
                break;
            }
            return false;
        }
        if (!std::strcmp(type, "AnimatorPlay")) {
            playMecanim(obj("gameObject"), f.text(p.get("stateName")),
                         given(p.get("normalizedTime")) ? f.num(p.get("normalizedTime")) : 0.f);
            return !(p.get("everyFrame").boolean());
        }
        // CheckGeoCap (decompiled): the cap is 100 geo on the Low graphics tier, which the PSP stands in for.
        if (!std::strcmp(type, "CheckGeoCap")) {
            const bool cap = g.activeGeo() >= 100;
            f.store(p.get("StoreIsUnderCap"), cap ? 0.f : 1.f); f.store(p.get("StoreIsAtCap"), cap ? 1.f : 0.f);
            const int e = f.eventId(p.get(cap ? "IsAtCapEvent" : "IsUnderCapEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // SetVelocity (3D Rigidbody, decompiled) sets the same body velocity as SetVelocity2d here.
        if (!std::strcmp(type, "SetVelocity2d") || !std::strcmp(type, "SetVelocity")) {
            const auto go = obj("gameObject");
            if (go == hero) { if (given(p.get("x"))) g.setHeroVelocityX(f.num(p.get("x"))); return true; }
            if (auto* o = find(go)) {
                float x = o->vx, y = o->vy, z = 0; f.vec(p.get("vector"), x, y, z);
                if (given(p.get("x"))) x = f.num(p.get("x"));
                if (given(p.get("y"))) y = f.num(p.get("y"));
                o->vx = x; o->vy = y;
            }
            return true;
        }
        // FlingObject (decompiled): when the target exists, velocity = Random.Range(speedMin, speedMax) *
        // (cos, sin)(Random.Range(angleMin, angleMax) degrees), drawn in that order, then Finish. The body then falls and
        // bounces in stepFalls. Pooled prefab copies take their Rigidbody2D from the prefab export
        // (tools/psp/room_prefab_pool.py _fall); a target without any Rigidbody2D record has no body to fling.
        if (!std::strcmp(type, "FlingObject")) {
            const auto go = obj("flungObject");
            Object* o = go ? find(go) : nullptr;
            const float v = range(f.num(p.get("speedMin")), f.num(p.get("speedMax")));
            const float a = range(f.num(p.get("angleMin")), f.num(p.get("angleMax"))) * 3.14159265f / 180.f;
            if (o && fallOf(go)) { o->vx = v * std::cos(a); o->vy = v * std::sin(a); }
            return true;
        }
        // SetVelocityAsAngle (decompiled): velocity = speed * (cos, sin)(angle in degrees) (Shroom Turret Fire).
        if (!std::strcmp(type, "SetVelocityAsAngle")) {
            if (auto* o = find(obj("gameObject"))) {
                const float a = f.num(p.get("angle")) * 3.14159265f / 180.f, v = f.num(p.get("speed"));
                o->vx = v * std::cos(a); o->vy = v * std::sin(a);
            }
            return true;
        }
        // GetVelocity2d: a pooled instance's velocity (Spore Bomb Rotate By Speed); others read 0.
        if (!std::strcmp(type, "GetVelocity2d")) {
            const Object* o = find(obj("gameObject"));
            const float x = o ? o->vx : 0.f, y = o ? o->vy : 0.f;
            f.store(p.get("x"), x); f.store(p.get("y"), y); f.storeVec(p.get("vector"), x, y, 0);
            return true;
        }
        // GetSpeed2d (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.GetSpeed2d): storeResult =
        // rigidbody2d.linearVelocity.magnitude when storeResult is not none; everyFrame repeats it (Fluke Fly).
        if (!std::strcmp(type, "GetSpeed2d")) {
            if (const Object* o = find(obj("gameObject")); o && given(p.get("storeResult")))
                f.store(p.get("storeResult"), std::sqrt(o->vx * o->vx + o->vy * o->vy));
            return true;
        }
        // ChaseObjectV2 / DecelerateV2 (decompiled): run on enter and every FixedUpdate until the state exits; they
        // never finish themselves, so the state leaves by its other actions' events.
        if (!std::strcmp(type, "ChaseObjectV2") || !std::strcmp(type, "DecelerateV2")) {
            const bool chase = type[0] == 'C';
            Motor m{&s, s.fsm.generation(), obj("gameObject"), chase ? obj("target") : 0u, chase,
                    f.num(p.get(chase ? "speedMax" : "deceleration")), chase ? f.num(p.get("accelerationForce")) : 0.f,
                    chase ? f.num(p.get("offsetX")) : 0.f, chase ? f.num(p.get("offsetY")) : 0.f};
            if (!find(m.go)) return true;
            drive(m); motors_.push_back(m);
            return true;
        }
        // Rotate (decompiled) about z: angle += zAngle (per second when perSecond; everyFrame repeats).
        // SetRotation (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.SetRotation): euler = quaternion's
        // eulerAngles, else the vector, else the current (local for Space.Self, world otherwise) eulerAngles; each given
        // x/y/zAngle replaces its axis; then localEulerAngles (Self) or eulerAngles (World) = euler. everyFrame repeats it;
        // lateUpdate applies it in the same frame's late update and finishes there when not everyFrame, so it is applied
        // here and finishes. Unity keeps rotation = parent.rotation * localRotation whatever the scale, and eulerAngles
        // reads back in [0, 360) (Quaternion.Euler order: z, then x, then y).
        if (!std::strcmp(type, "SetRotation")) {
            Object* o = find(obj("gameObject"));
            if (!o) return true;
            const bool self = f.integer(p.get("space")) == 1;
            const Object* parent = o->parent ? find(o->parent) : nullptr;
            const Quat pq = parent ? eulerQuat(parent->angleX, parent->angleY, parent->angle) : Quat{};
            const Quat wq = eulerQuat(o->angleX, o->angleY, o->angle);
            float ex = 0, ey = 0, ez = 0;
            if (given(p.get("quaternion"))) {
                // An FsmQuaternion (literal [x, y, z, w] or variable), read like a colour; its eulerAngles.
                const Rgba qv = colorOf(f, p.get("quaternion"), Rgba{0, 0, 0, 1});
                quatEuler(Quat{qv.r, qv.g, qv.b, qv.a}, ex, ey, ez);
            } else if (!f.vec(p.get("vector"), ex, ey, ez)) quatEuler(self ? mul(inverse(pq), wq) : wq, ex, ey, ez);
            if (given(p.get("xAngle"))) ex = f.num(p.get("xAngle"));
            if (given(p.get("yAngle"))) ey = f.num(p.get("yAngle"));
            if (given(p.get("zAngle"))) ez = f.num(p.get("zAngle"));
            const Quat q = self ? mul(pq, eulerQuat(ex, ey, ez)) : eulerQuat(ex, ey, ez);
            quatEuler(q, o->angleX, o->angleY, o->angle);
            o->changed = true; ++revision_;
            return true;
        }
        // SetRandomRotation (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.SetRandomRotation): OnEnter reads
        // localEulerAngles, replaces each axis whose bool is true (Reset: all true) with Random.Range(0, 360) (the int
        // overload: 0..359 whole degrees), sets localEulerAngles and finishes. World = parent.rotation * local, as
        // SetRotation; draws in x, y, z order.
        if (!std::strcmp(type, "SetRandomRotation")) {
            Object* o = find(obj("gameObject"));
            if (!o) return true;
            const Object* parent = o->parent ? find(o->parent) : nullptr;
            const Quat pq = parent ? eulerQuat(parent->angleX, parent->angleY, parent->angle) : Quat{};
            float e[3] = {0, 0, 0};
            quatEuler(mul(inverse(pq), eulerQuat(o->angleX, o->angleY, o->angle)), e[0], e[1], e[2]);
            const char* axes[3] = {"x", "y", "z"};
            for (int k = 0; k < 3; ++k)
                if (!given(p.get(axes[k])) || f.flag(p.get(axes[k]))) e[k] = float(std::min(359, int(range(0.f, 360.f))));
            quatEuler(mul(pq, eulerQuat(e[0], e[1], e[2])), o->angleX, o->angleY, o->angle);
            o->changed = true; ++revision_;
            return true;
        }
        // PreBuildTK2DSprites (decompiled): tk2dSprite.ForceBuild() on the object's (and children's) sprites, then
        // Finish. It only builds the sprite mesh ahead of its first draw; the PSP draws sprites without tk2d meshes, so
        // there is no state to change. Ported as that: finish at once. [no-op port]
        if (!std::strcmp(type, "PreBuildTK2DSprites")) return true;
        // CallStaticMethod (decompiled) on IInitialisable.DoFullInit / DoFullInitForcePool (Deepnest_East_06 Hopper
        // Spawn): OnAwake + OnStart of each IInitialisable in the children (EnemyDeathEffects, PersonalObjectPool,
        // ScuttlerControl), then PersonalObjectPool.CreateIfRequired. All are guarded by hasAwaken / hasStarted and run
        // anyway from Unity's Awake / Start when the children activate; the call only moves pool and corpse allocation
        // earlier. The PSP enemies set up their death effects when bound, so nothing changes here. Any other static
        // method is reported unsupported.
        if (!std::strcmp(type, "CallStaticMethod")) {
            const char* cls = f.text(p.get("className")); const char* method = f.text(p.get("methodName"));
            if (cls && method && !std::strcmp(cls, "IInitialisable") && !std::strncmp(method, "DoFullInit", 10)) return true;
            if (std::find(unsupported_.begin(), unsupported_.end(), "CallStaticMethod") == unsupported_.end())
                unsupported_.push_back("CallStaticMethod");
            return true;
        }
        if (!std::strcmp(type, "Rotate")) {
            if (auto* o = find(obj("gameObject")); o && given(p.get("zAngle")))
                o->angle += f.num(p.get("zAngle")) * (p.get("perSecond").boolean() ? f.deltaTime() : 1.f);
            return true;
        }
        // SetCircleCollider / SetPolygonCollider (decompiled): the owner's CircleCollider2D / PolygonCollider2D.enabled.
        if (!std::strcmp(type, "SetCircleCollider") || !std::strcmp(type, "SetPolygonCollider")) {
            // An object with a box and a circle (Mega Jellyfish: Burst switches both on): the circle goes when Quirrel wounds
            // him and the box alone takes the nail. One switch for both left nothing to hit, so he could not be hurt.
            if (auto* o = find(obj("gameObject"))) {
                const bool on = !given(p.get("active")) || f.flag(p.get("active"));
                auto* two = twoCollidersOf(o->owner);
                if (!two && on && boxSwitch_.owner == o->owner && boxSwitch_.slot == &s && boxSwitch_.generation == s.fsm.generation()) {
                    twoColliders_.push_back({o->owner, true, true}); two = &twoColliders_.back();
                }
                if (two) two->circle = on;
                o->colliderOn = on || (two && two->box); o->changed = true; ++revision_;
            }
            return true;
        }
        if (!std::strcmp(type, "SetIsKinematic2d")) {
            const auto go = obj("gameObject");
            if (go == hero) g.setHeroKinematic(f.flag(p.get("isKinematic")));
            // Rigidbody2D.isKinematic of a table body (HRG1): kinematic bodies stop falling (Falling Barrel Break).
            else if (Fall* b = fallOf(go); b && b->type != 2) { b->type = f.flag(p.get("isKinematic")) ? 1 : 0; if (b->type == 0) b->awake = true; }
            return true;
        }
        // Translate in world space (the bench tilt and sit adjust move the hero once per state).
        // TranslateV2 (decompiled): the same, then clamped to yMin / yMax (Ruins lifts). Space.Self is taken as world
        // space (lift platforms are neither rotated nor scaled); fixed- and late-update variants run per frame.
        if (!std::strcmp(type, "Translate") || !std::strcmp(type, "TranslateV2")) {
            const auto go = obj("gameObject"); float dx = 0, dy = 0, dz = 0;
            f.vec(p.get("vector"), dx, dy, dz);
            if (given(p.get("x"))) dx = f.num(p.get("x"));
            if (given(p.get("y"))) dy = f.num(p.get("y"));
            if (p.get("perSecond").boolean()) { dx *= f.deltaTime(); dy *= f.deltaTime(); }
            float x, y;
            if (!position(go, x, y)) return true;
            const float fromX = x, fromY = y;
            x += dx; y += dy;
            if (type[9] == 'V') {
                if (given(p.get("yMin")) && y < f.num(p.get("yMin"))) y = f.num(p.get("yMin"));
                if (given(p.get("yMax")) && y > f.num(p.get("yMax"))) y = f.num(p.get("yMax"));
            }
            place(go, x, y);
            if (go != hero) carryChildren(go, fromX, fromY);
            return true;
        }
        if (!std::strcmp(type, "iTweenMoveTo") || !std::strcmp(type, "iTweenMoveBy")) {
            const auto go = obj("gameObject"); float x, y, tx = 0, ty = 0, tz = 0;
            // An object this table cannot move (an FsmBody enemy's own body, Acid Flyer Tween in Fungus1_09) still
            // takes iTween's delay + time: finishing at once made Tween Up -> Tween Down -> Reset Pos a transition loop.
            const auto hold = [&] {
                const float t = std::max(0.f, f.num(p.get("delay"))) + std::max(0.f, f.num(p.get("time")));
                if (t <= 0) return true;
                defer(s, -1, t, true);
                return false;
            };
            if (!position(go, x, y)) return hold();
            if (type[10] == 'B') {
                if (!f.vec(p.get("vector"), tx, ty, tz)) return hold();
                tx += x; ty += y;
            } else {
                const auto t = f.object(p.get("transformPosition")); float ox = 0, oy = 0;
                const bool anchor = t && position(t, ox, oy);
                if (!f.vec(p.get("vectorPosition"), tx, ty, tz)) { if (!anchor) return true; tx = ty = 0; }
                if (anchor) { tx += ox; ty += oy; }
            }
            float time = f.num(p.get("time")); const float delay = f.num(p.get("delay"));
            // iTween with no time and a speed: time = path length / speed (Acid Flyer Tween, Fungus1_09: Move Vector
            // (0, 2) at Speed 4 = .5 s). Reading time 0 placed it at once and looped Tween Up -> Tween Down -> Reset Pos.
            if (!given(p.get("time")) && given(p.get("speed")) && f.num(p.get("speed")) > 0)
                time = std::sqrt((tx - x) * (tx - x) + (ty - y) * (ty - y)) / f.num(p.get("speed"));
            if (time <= 0 && delay <= 0) { place(go, tx, ty); return true; }
            tweens_.push_back({&s, f.generation(), go, x, y, tx, ty, -delay, time, p.get("stopOnExit").boolean(true)});
            if (const char* fin = eventName(f, p.get("finishEvent")); fin && *fin) tweens_.back().finish = fin;
            return false;
        }
        // iTweenShakePosition (decompiled): iTween.ShakePosition jitters the object around its position for delay + time
        // and leaves it where it started; the action finishes on iTween's oncomplete (never while it loops). Position is
        // unchanged at the end, so only the duration is modelled here; the jitter itself is not drawn.
        // iTweenScaleTo (iTweenFsmAction, decompiled): the same oncomplete timing; the scale itself is not drawn (baked
        // art), and scaleX here is the facing sign, so the target scale is not applied.
        // iTweenRotateTo (decompiled, with iTween.GenerateRotateToTargets / ApplyRotateToTargets): the target is
        // vectorRotation plus transformRotation's euler angles (local ones for Space.Self); each axis is clerped to the
        // short way round from the current angles, then each euler axis eases from start to target (easeType, loopType,
        // delay; speed gives time = euler distance / speed) and is applied as the local rotation for Space.Self. Only the
        // parent's z rotation enters Space.Self, taken when the tween starts. Finishes as iTweenScaleBy does.
        if (!std::strcmp(type, "iTweenRotateTo") || !std::strcmp(type, "iTweenRotateBy")) {
            Object* o = find(obj("gameObject"));
            if (!o) return true;
            const bool self = f.integer(p.get("space")) == 1;
            float rx = 0, ry = 0, rz = 0;
            const bool by = !std::strcmp(type, "iTweenRotateBy");
            f.vec(p.get(by ? "vector" : "vectorRotation"), rx, ry, rz);
            if (!by) if (const Object* t = find(f.object(p.get("transformRotation")))) {
                const Object* tp = self && t->parent ? find(t->parent) : nullptr;
                rx += t->angleX; ry += t->angleY; rz += t->angle - (tp ? tp->angle : 0.f);
            }
            const Object* par = self && o->parent ? find(o->parent) : nullptr;
            const float pz = par ? par->angle : 0.f;
            ScaleTween w{&s, f.generation(), o->owner, wrap360(o->angleX), wrap360(o->angleY), 0, 0};
            w.fz = wrap360(o->angle - pz); w.base = pz; w.angle = true;
            if (by) {
                w.tx = w.fx + rx; w.ty = w.fy + ry; w.tz = w.fz + rz;
            } else {
                w.tx = clerpEnd(w.fx, rx); w.ty = clerpEnd(w.fy, ry); w.tz = clerpEnd(w.fz, rz);
            }
            const float dist = std::sqrt((w.tx - w.fx) * (w.tx - w.fx) + (w.ty - w.fy) * (w.ty - w.fy) + (w.tz - w.fz) * (w.tz - w.fz));
            w.time = given(p.get("speed")) ? (f.num(p.get("speed")) > 0 ? dist / f.num(p.get("speed")) : 0.f) : given(p.get("time")) ? f.num(p.get("time")) : 1.f;
            w.t = -std::max(0.f, f.num(p.get("delay")));
            w.ease = p.get("easeType").valid() ? int(p.get("easeType").number()) : 21;
            w.loop = p.get("loopType").valid() ? int(p.get("loopType").number()) : 0;
            w.stopOnExit = p.get("stopOnExit").boolean(true);
            w.finish = f.eventId(p.get("finishEvent"));
            w.keep = w.loop != 0 && p.get("loopDontFinish").boolean(true);
            scaleTweens_.push_back(w);
            return false;
        }
        if (!std::strcmp(type, "iTweenShakePosition")) {
            if (int(p.get("loopType").number()) != 0) return false;  // looping shake: runs until the state exits
            const float time = given(p.get("time")) ? f.num(p.get("time")) : 1.f, delay = f.num(p.get("delay"));
            defer(s, -1, std::max(0.f, delay) + std::max(0.f, time), true);
            return false;
        }
        // FadeColorFader (decompiled): ColorFader.Fade(up) on the target's ColorFader (or every one in its children) and
        // Finish at once; the fade runs on in the component. ColorFader's serialized colours and times are not in the
        // object table, so its defaults are used: down to alpha 0 over .5 s, up to alpha 1 over .4 s.
        if (!std::strcmp(type, "FadeColorFader")) {
            const auto go = obj("gameObject") ? obj("gameObject") : obj("target");
            const bool up = int(p.get("fadeType").number()) == 0, children = p.get("useChildren").boolean(true);
            for (auto& o : objects_) {
                if (o.destroyed || !o.renderer || !(o.owner == go || (children && childOf(o.owner, go)))) continue;
                Tween w{&s, f.generation(), o.owner, o.alpha, 0, up ? 1.f : 0.f, 0, 0, up ? .4f : .5f, false};
                w.fade = true; w.detached = true; tweens_.push_back(w);
            }
            return true;
        }
        // iTweenScaleBy (decompiled iTweenFsmAction + iTween.ScaleBy): from the current localScale to localScale * vector
        // over time (or vector-length / speed), after delay, through easeType; loopType 1 restarts, 2 ping-pongs; without
        // a loop it ends on the target and sends finishEvent then Finish; a loop with loopDontFinish never finishes.
        // stopOnExit stops it where it is when the state exits.
        // iTweenScaleTo: to vectorScale, plus transformScale's own localScale when that object is given.
        if (!std::strcmp(type, "iTweenScaleBy") || !std::strcmp(type, "iTweenScaleTo")) {
            Object* o = find(obj("gameObject"));
            if (!o) return true;
            const bool to = !std::strcmp(type, "iTweenScaleTo");
            float vx = 0, vy = 0, vz = 0; f.vec(p.get(to ? "vectorScale" : "vector"), vx, vy, vz);
            if (to) { if (const Object* like = find(f.object(p.get("transformScale")))) { vx += like->scaleX; vy += like->scaleY; } }
            else { vx *= o->scaleX; vy *= o->scaleY; }
            ScaleTween w{&s, f.generation(), o->owner, o->scaleX, o->scaleY, vx, vy};
            const float dist = std::sqrt((w.tx - w.fx) * (w.tx - w.fx) + (w.ty - w.fy) * (w.ty - w.fy));
            w.time = given(p.get("speed")) ? (f.num(p.get("speed")) > 0 ? dist / f.num(p.get("speed")) : 0.f) : given(p.get("time")) ? f.num(p.get("time")) : 1.f;
            w.t = -std::max(0.f, f.num(p.get("delay")));
            w.ease = p.get("easeType").valid() ? int(p.get("easeType").number()) : 21;
            w.loop = p.get("loopType").valid() ? int(p.get("loopType").number()) : 0;
            w.stopOnExit = p.get("stopOnExit").boolean(true);
            w.finish = f.eventId(p.get("finishEvent"));
            w.keep = w.loop != 0 && p.get("loopDontFinish").boolean(true);
            scaleTweens_.push_back(w);
            return false;
        }
        if (!std::strcmp(type, "iTweenFadeTo")) {
            auto* o = find(obj("gameObject")); if (!o) return true;
            const float to = f.num(p.get("alpha")), time = f.num(p.get("time")), delay = f.num(p.get("delay"));
            if (time <= 0 && delay <= 0) { o->alpha = to; o->changed = true; ++revision_; return true; }
            Tween w{&s, f.generation(), o->owner, o->alpha, 0, to, 0, -delay, time, p.get("stopOnExit").boolean(true)};
            w.fade = true; tweens_.push_back(w);
            // finishEvent (iTweenFsmAction oncomplete): Dream_Final_Boss Boss Control Flash Down waits for NEXT from
            // the White Fader fade before Knight Ready hands control back to the hero.
            if (const char* fin = eventName(f, p.get("finishEvent")); fin && *fin) tweens_.back().finish = fin;
            return false;
        }
        if (!std::strcmp(type, "GetParent")) {
            const Object* o = find(obj("gameObject")); f.storeObject(p.get("storeResult"), o ? o->parent : 0); return true;
        }
        // A destroyed object counts as null (Blocker's Roller Check, Cave Spikes' collider parent).
        if (!std::strcmp(type, "GameObjectIsNull")) {
            const auto go = obj("gameObject"); const Object* o = find(go);
            const bool none = !go || (o && o->destroyed);
            f.storeInt(p.get("storeResult"), none);
            const int e = f.eventId(p.get(none ? "isNull" : "isNotNull"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        if (!std::strcmp(type, "DestroyAllChildren")) {
            const auto go = obj("gameObject"); const bool off = f.flag(p.get("disable"));
            std::vector<std::uint32_t> kids;
            for (const auto& o : objects_) if (go && o.parent == go && !o.destroyed) kids.push_back(o.owner);
            for (auto k : kids) { if (off) setActive(k, false); else destroy(k); }
            return true;
        }
        // The hero stands at the room entry from the first frame; the event follows on the next one.
        // WaitForHeroInPosition (decompiled): sendEvent once HeroController.isHeroInPosition. The room's first update runs
        // before the hero is placed at the entry; sending it then let Dream Fall Catcher read the pre-entry hero Y < 0
        // and leave the dream rooms at once (Dream_Guardian_Hegemol/Lurien/Monomon, 2026-12-04).
        if (!std::strcmp(type, "WaitForHeroInPosition")) {
            const int e = f.eventId(p.get("sendEvent")); if (e < 0) return true;
            if (g.heroInPosition()) { defer(s, e, 0, true); return false; }
            heroWaits_.push_back({&s, s.fsm.generation(), e, 0, true}); return false;
        }
        if (!std::strcmp(type, "GetName")) {
            const auto go = obj("gameObject"); const Object* o = find(go);
            f.storeString(p.get("storeName"), go == hero ? "Knight" : o ? o->name : nullptr); return true;
        }
        // GetLayer (decompiled): storeResult = gameObject.layer; nothing stored for a null object. The hero is layer 9
        // (Player); other objects ask the game, which returns -1 when the layer is not in its data.
        if (!std::strcmp(type, "GetLayer")) {
            const auto go = obj("gameObject"); if (!go) return true;
            const int layer = go == hero ? 9 : layerOf(go);
            if (layer >= 0) f.storeInt(p.get("storeResult"), layer);
            return true;
        }
        // CompareNames (decompiled): trueEvent when name contains any of strings, else falseEvent; an empty or None
        // name sends nothing.
        if (!std::strcmp(type, "CompareNames")) {
            const char* n = f.text(p.get("name")); if (!n || !*n) return true;
            const auto list = p.get("strings"); bool hit = false;
            for (unsigned i = 0; list.valid() && i < list.size() && !hit; ++i) {
                const char* v = f.text(list.at(i)); hit = v && std::strstr(n, v);
            }
            const int e = f.eventId(p.get(hit ? "trueEvent" : "falseEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // CheckSendEventLimit (decompiled): with a LimitSendEvents on the owner, falseEvent when this target was already
        // sent to since its monitored collider last changed, else trueEvent; without the component always trueEvent.
        if (!std::strcmp(type, "CheckSendEventLimit")) {
            const auto go = obj("gameObject"); if (!go) return true;
            const int added = g.limitSendEvents(f.owner(), go);  // -1: no LimitSendEvents on the owner
            const int e = f.eventId(p.get(added == 0 ? "falseEvent" : "trueEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        // The scene event arrives next frame, so an equal/not-equal event is not overtaken by FINISHED.
        if (!std::strcmp(type, "CheckSceneName")) {
            const char* n = f.text(p.get("sceneName")); const char* cur = g.sceneName();
            defer(s, f.eventId(p.get(n && cur && !std::strcmp(n, cur) ? "equalEvent" : "notEqualEvent")), 0, true);
            return false;
        }
        if (!std::strcmp(type, "AddEventRegister")) {
            if (const char* event = f.text(p.get("eventName"))) addEventRegister(f.owner(), event);
            return true;
        }
        if (!std::strcmp(type, "SendEventToRegister")) {
            if (const char* event = f.text(p.get("eventName"))) { sendEventRegister(event); g.eventRegister(event); }
            return true;
        }
        // tk2d.
        // Tk2dPlayAnimationV2 (Hollow Knight): Play(clip) like Tk2dPlayAnimation, except that with doNotResetCurrentClip
        // the clip already playing keeps running instead of restarting (Fungus3_39 Moss Knight Fat, 2026-12-07).
        // Tk2dSpriteSetId (decompiled): SetSprite(collection, ORSpriteName) when the name is not empty, else
        // SetSprite(collection, spriteID) when it differs from the current id; then Finish. A null collection keeps the
        // sprite's own. The chosen sprite reaches the draw as a one-frame clip "#<name>" ("#<id>" for an id) of the
        // object's room-fsm-anims entry (tools/room_fsm_animation.py sprite_frames), so the baked draw swaps to it.
        if (!std::strcmp(type, "Tk2dSpriteSetId")) {
            if (auto* o = find(obj("gameObject"))) {
                const char* name = f.text(p.get("ORSpriteName"));
                std::string key = name && *name ? std::string("#") + name : "#" + std::to_string(f.integer(p.get("spriteID")));
                if (name && *name ? true : o->clip != key) { o->clip = key; o->clipFrame = 0; ++o->clipPlays; clipsChanged_ = true; }
            }
            return true;
        }
        if (!std::strcmp(type, "Tk2dPauseAnimation")) {
            if (auto* actor = find(obj("gameObject"))) actor->clipPaused = p.get("pause").valid() ? p.get("pause").boolean() : true;
            return true;
        }
        if (!std::strcmp(type, "Tk2dStopAnimation")) {
            if (auto* actor = find(obj("gameObject"))) actor->clipPaused = true;
            return true;
        }
        auto animationEvent = [&](std::uint32_t owner, int event, float seconds) {
            defer(s, event, seconds, true);
            if (const auto* actor = find(owner)) {
                deferred_.back().animator = owner;
                deferred_.back().play = actor->clipPlays;
            }
        };
        if (!std::strcmp(type, "Tk2dPlayAnimation") || !std::strcmp(type, "Tk2dPlayAnimationWithEvents") ||
            !std::strcmp(type, "Tk2dPlayAnimationV2")) {
            const auto go = obj("gameObject"); const char* clip = f.text(p.get("clipName"));
            if (!clip) return true;
            const bool keep = type[17] == 'V' && f.flag(p.get("doNotResetCurrentClip"));
            if (go == hero) g.heroAnimation(clip);
            else if (auto* o = find(go)) { if (o->clipPaused || !(keep && o->clip == clip)) { o->clipPaused = false; o->clip = clip; o->clipFrame = 0; ++o->clipPlays; clipsChanged_ = true; } }
            if (type[17] != 'W') return true;
            // animationTriggerEvent fires on the clip's first trigger frame (tk2d AnimationEventTriggered), the
            // complete event at its end; the first to arrive finishes the action (the other is dropped with the state).
            bool waits = false;
            const int trig = f.eventId(p.get("animationTriggerEvent"));
            if (trig >= 0) { const float at = g.clipTriggerSeconds(go, clip, -1); if (at >= 0) { animationEvent(go, trig, at); waits = true; } }
#if !defined(__PSP__) && !defined(__3DS__)
            // Host report HKPSP_TRIGGERS: an FSM waits for a frame trigger the clip's bank does not have.
            if (trig >= 0 && !waits && std::getenv("HKPSP_TRIGGERS")) { const auto* who = find(go);
                std::fprintf(stderr, "no_clip_trigger scene=%s object=%s clip=%s fsm=%s state=%s\n", g.sceneName(), who ? who->name : "?", clip, f.name(), f.state()); }
#endif
            const int done = f.eventId(p.get("animationCompleteEvent"));
            if (done >= 0) { animationEvent(go, done, g.clipSeconds(go, clip)); waits = true; }
            return !waits;
        }
        // Tk2dWatchAnimationEvents: the same events for the clip already playing, timed from where it is now.
        if (!std::strcmp(type, "Tk2dWatchAnimationEvents")) {
            const auto go = obj("gameObject"); const Object* o = find(go);
            const char* clip = o ? o->clip.c_str() : "";
            const float in = o ? clipElapsed(*o) : 0;
            bool waits = false;
            const int trig = f.eventId(p.get("animationTriggerEvent"));
            if (trig >= 0) { const float at = g.clipTriggerSeconds(go, clip, in); if (at >= 0) { animationEvent(go, trig, std::max(0.f, at - in)); waits = true; } }
#if !defined(__PSP__) && !defined(__3DS__)
            // Host report HKPSP_TRIGGERS: an FSM waits for a frame trigger the clip's bank does not have.
            if (trig >= 0 && !waits && std::getenv("HKPSP_TRIGGERS")) { const auto* who = find(go);
                std::fprintf(stderr, "no_clip_trigger scene=%s object=%s clip=%s fsm=%s state=%s\n", g.sceneName(), who ? who->name : "?", clip, f.name(), f.state()); }
#endif
            const int done = f.eventId(p.get("animationCompleteEvent"));
            if (done >= 0) { animationEvent(go, done, std::max(0.f, g.clipSeconds(go, clip) - in)); waits = true; }
            return !waits;
        }
        // Turn waits read the sprite frame; the PSP has no per-frame tk2d state here, so the turn counts as done.
        if (!std::strcmp(type, "Tk2dSpriteGetId")) { f.storeInt(p.get("spriteID"), 0); return true; }
        // Tk2dPlayFrame (decompiled, Assembly-CSharp HutongGames.PlayMaker.Actions.Tk2dPlayFrame): OnEnter
        // tk2dSpriteAnimator.PlayFromFrame(frame), then Finish. PlayFromFrame replays the current clip (the default
        // clip when none has played yet) from that frame; the drawn animation restarts there (clipFrame).
        if (!std::strcmp(type, "Tk2dPlayFrame")) {
            const auto go = obj("gameObject"); const int frame = f.integer(p.get("frame"));
            if (go != hero) if (auto* o = find(go)) {
                o->clipPaused = false;
                o->clipFrame = std::uint32_t(frame > 0 ? frame : 0); ++o->clipPlays; clipsChanged_ = true;
                o->clipOffset = o->clipFrame ? std::max(0.f, g.clipFrameSeconds(go, o->clip.c_str(), o->clipFrame)) : 0.f;
            }
            return true;
        }
        // Triggers and input (Trigger2DType: 0 enter, 1 stay, 2 exit).
        if (!std::strcmp(type, "Trigger2dEvent")) {
            // Only the hero is a collider here: a trigger waiting for another tag (Dream Dialogue's "Dream Attack",
            // the dream nail slash) must not fire when the hero walks in. It did, and the Shaman's dream talk took
            // control of the hero at the gate and opened an empty conversation (user 2026-12-01).
            const char* tag = f.text(p.get("collideTag"));
            if (tag && !std::strcmp(tag, "Nail Attack")) { listen(s, Listener::Nail, f.eventId(p.get("sendEvent")), f.owner(), 0); return true; }
            if (tag && !std::strcmp(tag, "Dream Attack")) { listen(s, Listener::DreamNail, f.eventId(p.get("sendEvent")), f.owner(), 0); return true; }
            const int kind = int(p.get("trigger").number());
            const auto lk = kind == 0 ? Listener::Enter : kind == 1 ? Listener::Stay : Listener::Exit;
            enemyListen(s, lk, f.eventId(p.get("sendEvent")), f.owner(), tag, f.text(p.get("collideLayer")), p.get("storeCollider"));
            if (!heroTag(f, p.get("collideTag"))) return true;
            listen(s, lk, f.eventId(p.get("sendEvent")), f.owner(), 0);
            return true;
        }
        // ReceivedDamage (decompiled): while the state runs, a collider entering or staying on the owner whose tag
        // matches (empty: any) and whose fsmName FSM has damageDealt > 0 is stored and sendEvent fires. The only
        // damaging collider of the hero here is the nail slash (damages_enemy); spells and enemy attacks are not
        // room colliders yet, so other tags never fire.
        if (!std::strcmp(type, "ReceivedDamage")) {
            const char* tag = f.text(p.get("collideTag"));
            if (tag && *tag && std::strcmp(tag, "Nail Attack")) return true;
            f.storeObject(p.get("storeGameObject"), nailDamager);
            listen(s, Listener::Nail, f.eventId(p.get("sendEvent")), f.owner(), 0);
            return true;
        }
        // GetXDistance (decompiled): |owner.x - target.x| (everyFrame by default).
        if (!std::strcmp(type, "GetXDistance")) {
            const auto a = obj("gameObject"), b = obj("target");
            const auto x = [&](std::uint32_t go, float& out) {
                if (go == hero) { const auto h = g.heroBox(); out = (h.left + h.right) / 2; return true; }
                const Object* o = find(go); if (!o) return false; out = o->x; return true;
            };
            float ax, bx; if (a && b && x(a, ax) && x(b, bx)) f.store(p.get("storeResult"), ax > bx ? ax - bx : bx - ax);
            return true;
        }
        if (!std::strcmp(type, "GetRotation")) {
            // World eulerAngles of a 2D object: only Z is read (Geo Rock's Angle picks its recoil direction).
            const Object* o = find(obj("gameObject"));
            f.store(p.get("zAngle"), o ? o->angle : 0.f);
            if (given(p.get("xAngle"))) f.store(p.get("xAngle"), 0.f);
            if (given(p.get("yAngle"))) f.store(p.get("yAngle"), 0.f);
            return true;
        }
        // SpawnRandomObjectsV2 (decompiled): Instantiate spawnMin..spawnMax copies at spawnPoint + position with origin
        // variation and fling them, the same rule as FlingObjectsFromGlobalPool (Deepnest_10 Geo Splash).
        // SpawnRandomObjects (decompiled): the same, with one originVariation for x and y.
        // FlingFlashingGeo (decompiled) is FlingObjectsFromGlobalPool for geo that flashes: same spawn and fling.
        if (!std::strcmp(type, "FlingObjectsFromGlobalPool") || !std::strcmp(type, "SpawnRandomObjectsV2") ||
            !std::strcmp(type, "FlingFlashingGeo") ||
            !std::strcmp(type, "SpawnRandomObjects")) {
            const bool single = !std::strcmp(type, "SpawnRandomObjects");
            const auto go = p.get("gameObject");
            const char* asset = go.valid() ? go.get("asset").string() : nullptr;
            const int prefab = go.valid() ? int(go.get("go").number()) : 0;
            const auto at = obj("spawnPoint"); const Object* o = at ? find(at) : nullptr;
            float x = o ? o->x : 0, y = o ? o->y : 0, z = 0;
            float px, py, pz; if (f.vec(p.get("position"), px, py, pz)) { x += px; y += py; (void)z; }
            const int lo = f.integer(p.get("spawnMin")), hi = f.integer(p.get("spawnMax"));
            const int n = hi > lo ? lo + int(f.draw() % unsigned(hi - lo + 1)) : lo;
            if (asset && prefab && n > 0 && !flingRoomPool(asset, prefab, x, y, n,
                        f.num(p.get("speedMin")), f.num(p.get("speedMax")), f.num(p.get("angleMin")), f.num(p.get("angleMax")),
                        f.num(p.get(single ? "originVariation" : "originVariationX")),
                        f.num(p.get(single ? "originVariation" : "originVariationY"))))
                g.fling(asset, prefab, x, y, n, f.num(p.get("speedMin")), f.num(p.get("speedMax")), f.num(p.get("angleMin")),
                        f.num(p.get("angleMax")), f.num(p.get(single ? "originVariation" : "originVariationX")),
                        f.num(p.get(single ? "originVariation" : "originVariationY")));
            return true;
        }
        // FlingObjectsFromGlobalPoolVel (decompiled): Random.Range(spawnMin, spawnMax + 1) instances at spawnPoint (+
        // position, or position alone without a spawn point), each moved by Random.Range(-originVariationX/Y, ...) and
        // given velocity (Random.Range(speedMinX, speedMaxX), Random.Range(speedMinY, speedMaxY)).
        if (!std::strcmp(type, "FlingObjectsFromGlobalPoolVel")) {
            const auto go = p.get("gameObject");
            const char* asset = go.valid() ? go.get("asset").string() : nullptr;
            const int prefab = go.valid() ? int(go.get("go").number()) : 0;
            if (!asset || !prefab) return true;
            float x = 0, y = 0, px = 0, py = 0, pz = 0;
            const bool at = position(f.object(p.get("spawnPoint")), x, y);
            if (f.vec(p.get("position"), px, py, pz)) { if (at) { x += px; y += py; } else { x = px; y = py; } }
            const int lo = f.integer(p.get("spawnMin")), hi = f.integer(p.get("spawnMax"));
            const int n = hi >= lo ? lo + int(f.draw() % unsigned(hi - lo + 1)) : lo;
            const float ox = f.num(p.get("originVariationX")), oy = f.num(p.get("originVariationY"));
            for (int i = 0; i < n; ++i) {
                const float sx = x + range(-ox, ox), sy = y + range(-oy, oy);
                g.flingVelocity(asset, prefab, sx, sy, range(f.num(p.get("speedMinX")), f.num(p.get("speedMaxX"))),
                                range(f.num(p.get("speedMinY")), f.num(p.get("speedMaxY"))));
            }
            return true;
        }
        // CreatePoolObjects (decompiled): amount copies of the prefab at the pool's position (+ position), each moved
        // by Random.Range(-originVariation, originVariation), parented to the pool, inactive when deactivate.
        if (!std::strcmp(type, "CreatePoolObjects")) {
            const auto go = p.get("gameObject");
            const char* asset = go.valid() ? go.get("asset").string() : nullptr;
            const int prefab = go.valid() ? int(go.get("go").number()) : 0, n = f.integer(p.get("amount"));
            if (const auto pool = obj("pool"); pool && asset && prefab && n > 0)
                poolFills_.push_back({pool, asset, prefab, n, f.num(p.get("originVariationX")), f.num(p.get("originVariationY"))});
            return true;
        }
        // FlingObjects (decompiled OnEnter): every child of the container with a Rigidbody2D gets linearVelocity
        // speed * (cos, sin)(angle), speed = Random.Range(speedMin, speedMax), angle = Random.Range(angleMin, angleMax)
        // degrees, then moves by adjustPosition (randomisePosition: Random.Range(-x, x), Random.Range(-y, y)); children
        // without one are skipped (FK Floor Break flings its rubble).
        if (!std::strcmp(type, "FlingObjects")) {
            const auto parent = obj("containerObject");
            if (!parent) return true;
            float ax = 0, ay = 0, az = 0; const bool adjust = f.vec(p.get("adjustPosition"), ax, ay, az);
            const bool randomise = f.flag(p.get("randomisePosition"));
            const float s0 = f.num(p.get("speedMin")), s1 = f.num(p.get("speedMax"));
            const float a0 = f.num(p.get("angleMin")), a1 = f.num(p.get("angleMax"));
            std::vector<std::uint32_t> kids;
            for (const auto& o : objects_) if (o.parent == parent && !o.destroyed) kids.push_back(o.owner);
            for (const auto k : kids) {
                Fall* b = fallOf(k); Object* o = find(k);
                if (!b || !o) continue;
                const float speed = range(s0, s1), angle = range(a0, a1) * .017453293f;
                o->vx = speed * std::cos(angle); o->vy = speed * std::sin(angle);
                if (b->type == 0) b->awake = true;
                if (adjust) {
                    if (randomise) place(k, o->x + range(-ax, ax), o->y + range(-ay, ay));
                    else place(k, o->x + ax, o->y + ay);
                }
            }
            return true;
        }
        // SpawnFromPool (decompiled): spawnMin..spawnMax times a random child of the pool is activated, moved by
        // adjustPosition and given a fling velocity. Room objects have no rigidbodies on the PSP, so the velocity is
        // not simulated; activity and the position change are.
        if (!std::strcmp(type, "SpawnFromPool")) {
            const bool pool = type[0] == 'S';
            const auto parent = obj(pool ? "pool" : "containerObject");
            if (!parent) return true;
            float ax = 0, ay = 0, az = 0; const bool adjust = f.vec(p.get("adjustPosition"), ax, ay, az);
            const bool randomise = !pool && f.flag(p.get("randomisePosition"));
            std::vector<Object*> kids;
            for (auto& o : objects_) if (o.parent == parent && !o.destroyed) kids.push_back(&o);
            const auto move = [&](Object& o) {
                if (!adjust) return;
                float dx = ax, dy = ay;
                if (randomise) { dx = ax * (2 * float(f.draw() % 10001) / 10000 - 1); dy = ay * (2 * float(f.draw() % 10001) / 10000 - 1); }
                place(o.owner, o.x + dx, o.y + dy);
            };
            if (pool) {
                const int lo = f.integer(p.get("spawnMin")), hi = f.integer(p.get("spawnMax"));
                const int n = hi > lo ? lo + int(f.draw() % unsigned(hi - lo + 1)) : lo;
                for (int i = 0; i < n && !kids.empty(); ++i) {
                    Object& o = *kids[f.draw() % kids.size()];
                    o.active = true; hierarchyChanged(); o.changed = true; ++revision_; move(o);
                }
                int left = n; float px = 0, py = 0; position(parent, px, py);
                for (auto& fill : poolFills_) if (fill.pool == parent && fill.count > 0 && left > 0) {
                    const int k = fill.count < left ? fill.count : left; fill.count -= k; left -= k;
                    g.fling(fill.asset, fill.prefab, px + ax, py + ay, k, f.num(p.get("speedMin")), f.num(p.get("speedMax")),
                            f.num(p.get("angleMin")), f.num(p.get("angleMax")), fill.varX, fill.varY);
                }
            } else for (auto* o : kids) move(*o);
            return true;
        }
        // LoadLevel (decompiled): SceneManager.LoadScene(levelName) (Single), then loadedEvent. Single loads go through the
        // game's scene transition (no gate); additive loads have no PSP counterpart, so failedEvent, as for a scene that
        // cannot be streamed [A].
        if (!std::strcmp(type, "LoadLevel")) {
            const char* level = f.text(p.get("levelName"));
            const bool additive = p.get("additive").boolean();
            if (!level || !*level || additive) {
                const int e = f.eventId(p.get("failedEvent"));
                if (e >= 0) { defer(s, e, 0, true); return false; }
                return true;
            }
            g.sceneTransition(f.owner(), level, "", 0);
            const int e = f.eventId(p.get("loadedEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        if (!std::strcmp(type, "BeginSceneTransition")) {
            const char* scene = f.text(p.get("sceneName")); const char* gate = f.text(p.get("entryGateName"));
            if (scene && *scene) g.sceneTransition(f.owner(), scene, gate ? gate : "", f.num(p.get("entryDelay")));
            return true;
        }
        // The layer variant: only the hero's layer (9, Player) has a collider here; other layers never enter.
        // collideTag "HeroBox": the Knight's damage box (Spore Bomb Chase), the hero's box here.
        if (!std::strcmp(type, "Trigger2dEventLayer")) {
            // The other collider must carry collideTag (when set) and be on collideLayer (when set). The hero's
            // colliders: the Knight (tag Player, layer 9) and its HeroBox; the nail slash (tag Nail Attack); the
            // terrain (layer 8) and enemy bodies (layer 11): the Falling Barrel breaks on all of them.
            const char* tag = f.text(p.get("collideTag"));
            const int layer = int(p.get("collideLayer").number(-1));
            const bool anyTag = !tag || !*tag;
            const int kind = int(p.get("trigger").number());
            const auto lk = kind == 0 ? Listener::Enter : kind == 1 ? Listener::Stay : Listener::Exit;
            if (tag && !std::strcmp(tag, "Nail Attack") && layer < 0) {
                f.storeObject(p.get("storeCollider"), nailDamager);
                listen(s, Listener::Nail, f.eventId(p.get("sendEvent")), f.owner(), 0);
                return true;
            }
            if (anyTag && layer == 8) {
                if (kind == 0) listen(s, Listener::Terrain, f.eventId(p.get("sendEvent")), f.owner(), 0);
                return true;
            }
            if (anyTag && layer == 11) {
                enemyListen(s, lk, f.eventId(p.get("sendEvent")), f.owner(), nullptr, "Enemies", p.get("storeCollider"));
                return true;
            }
            const bool heroBox = tag && !std::strcmp(tag, "HeroBox"), player = tag && !std::strcmp(tag, "Player");
            if (!(heroBox || ((player || anyTag) && layer == 9) ||
                  (anyTag && layer == 20) || (player && layer < 0))) return true;  // 20: the layer of HeroBox
            f.storeObject(p.get("storeCollider"), hero);
            listen(s, kind == 0 ? Listener::Enter : kind == 1 ? Listener::Stay : Listener::Exit,
                   f.eventId(p.get("sendEvent")), f.owner(), 0);
            return true;
        }
        // SendTrigger2DEvent (decompiled) is the same with sendEvent an FsmEvent (Town Check Hero Head -> Parent).
        if (!std::strcmp(type, "SendTrigger2DEventByName") || !std::strcmp(type, "SendTrigger2DEvent")) {
            if (!heroTag(f, p.get("collideTag"))) return true;
            const char* e = eventName(f, p.get("sendEvent")); const auto t = p.get("eventTarget");
            const int target = int(t.get("target").number(0)); const int kind = int(p.get("trigger").number());
            if (!e || !t.valid() || target < 0 || target > 3) return true;
            Listener l{kind == 0 ? Listener::Enter : kind == 1 ? Listener::Stay : Listener::Exit, &s, s.fsm.generation(), -1,
                       f.owner(), 0, !p.get("initialEnter").boolean() && heroInside(f.owner())};
            if (target == 0) {
                l.event = table_->find(e);
                if (l.event >= 0) listeners_.push_back(l);
                return true;
            }
            l.forward = e;
            l.forwardGo = t.get("sceneOwner").valid() ? std::uint32_t(t.get("sceneOwner").number()) : f.object(t.get("go"));
            l.forwardChildren = t.get("children").boolean();
            l.forwardFsm = f.text(t.get("fsmName")); listeners_.push_back(l);
            return true;
        }
        // CheckTrackTriggerCount (decompiled): the target's TrackTriggerObjects.InsideCount against count (test); on
        // success successEvent. Without the component it only logs an error and finishes. With everyFrame a failed test
        // keeps the action and OnFixedUpdate re-tests each step (sweep in update()); otherwise it finishes.
        // The event arrives next frame: sent at once, a state that re-enters itself on it recursed without end
        // (Crossroads_ShamanTemple with its terrain FSMs, stack overflow 2026-11-29).
        if (!std::strcmp(type, "CheckTrackTriggerCount")) {
            const auto go = obj("target");
            if (!tracking(go)) return true;
            if (trackTest(f, go, p)) { const int e = f.eventId(p.get("successEvent")); if (e >= 0) defer(s, e, 0, false); return true; }
            if (!p.get("everyFrame").boolean()) return true;
            trackChecks_.push_back({&s, s.fsm.generation(), go, p});
            return false;
        }
        // AddTrackTrigger (decompiled): adds a TrackTriggerObjects (ignoreLayers empty) unless the target has one.
        if (!std::strcmp(type, "AddTrackTrigger")) {
            const auto go = obj("target");
            if (go && !trackFind(go)) tracks_.push_back({go, 0u});
            return true;
        }
        if (!std::strcmp(type, "ListenForMenuActions")) {
            checkMenuInput(s, p);
            if (p.get("stateEntryOnly").boolean()) return true;
            menuInputs_.push_back({&s, s.fsm.generation(), p});
            return false;
        }
        // ListenFor* (decompiled ListenForCast): on entry and every frame until the state exits (once with
        // stateEntryOnly), unless activeBool is false: wasPressed, wasReleased, isPressed and isNotPressed events, and
        // isPressedBool. QuickCast has no PSP binding. Events arrive next frame, as for the other listeners [A].
        if (!std::strncmp(type, "ListenFor", 9)) {
            const unsigned b = buttonOf(type + 9);
            unsigned h = 0;
            if (!g.heldButtons(h)) { listen(s, Listener::Button, f.eventId(p.get("wasPressed")), 0, b); return true; }
            checkInput(s, p, b);
            if (p.get("stateEntryOnly").boolean()) return true;
            inputs_.push_back({&s, s.fsm.generation(), p, b});
            return false;
        }
        if (!std::strcmp(type, "GetButtonDown")) {
            const char* b = f.text(p.get("buttonName"));
            listen(s, Listener::Button, f.eventId(p.get("sendEvent")), 0, b ? buttonOf(b) : 0);
            return true;
        }
        if (!std::strcmp(type, "ShowPromptMarker")) {
            const char* label = f.text(p.get("labelName"));
            promptLabel_ = label ? label : "";
            prompt_ = f.owner();
            return true;
        }
        if (!std::strcmp(type, "HidePromptMarker")) { if (prompt_ == f.owner()) prompt_ = 0; return true; }
        // Other FSMs' variables.
        // The charm message (Normal Msg / Tute: SetFsmInt Charm Msg ID on Charm Get Msg): its own FSM shows that charm's
        // icon (CharmIconList) and CHARM_NAME_<id>; the game draws them from the id.
        // The yes/no box's price (toll machines, stag stations: SetFsmInt Toll Cost on DialogueTextYN): the box charges
        // it when the player answers yes, and answers no when the geo is short (conversationAnswer's caller).
        if (!std::strcmp(type, "SetFsmInt")) {
            const char* target = p.get("gameObject").valid() ? p.get("gameObject").get("var").string() : nullptr;
            const char* var = f.text(p.get("variableName"));
            if (target && !std::strcmp(target, "DialogueTextYN") && var && !std::strcmp(var, "Toll Cost")) {
                ynCost_ = f.integer(p.get("setValue"));
                return true;
            }
        }
        if (!std::strcmp(type, "SetFsmInt") && obj("gameObject") == kItemMsg) {
            const char* var = f.text(p.get("variableName"));
            if (var && !std::strcmp(var, "ID")) {
                itemMsg_.charm = f.integer(p.get("setValue"));
                std::snprintf(itemMsg_.text, sizeof itemMsg_.text, "@UI/CHARM_NAME_%d", itemMsg_.charm);
            }
            return true;
        }
        if (!std::strcmp(type, "SetFsmBool") || !std::strcmp(type, "SetFsmInt") || !std::strcmp(type, "SetFsmFloat") ||
            !std::strcmp(type, "SetFsmString") || !std::strcmp(type, "SetFsmGameObject")) {
            if (obj("gameObject") == areaTitle) {
                const char* fsmName = f.text(p.get("fsmName"));
                const char* variable = f.text(p.get("variableName"));
                const auto value = p.get("setValue");
                if (!variable || (fsmName && *fsmName && std::strcmp(fsmName, "Area Title Control"))) return true;
                if (type[6] == 'B') {
                    if (!std::strcmp(variable, "Visited")) smallTitle_.visited = f.flag(value);
                    if (!std::strcmp(variable, "Display Right")) smallTitle_.right = f.flag(value);
                } else if (type[6] == 'S' && !std::strcmp(variable, "Area Event")) {
                    const char* event = f.text(value);
                    smallTitle_.falseKnight = event && !std::strcmp(event, "FALSE_KNIGHT");
                }
                return true;
            }
            if (!std::strcmp(type, "SetFsmFloat") && obj("gameObject") == hudBlanker) {
                if (const char* n = f.text(p.get("variableName"))) g.hudBlankerFloat(n, f.num(p.get("setValue")));
                return true;
            }
            if (!std::strcmp(type, "SetFsmFloat") && obj("gameObject") == hudBlankerWhite) {
                if (const char* n = f.text(p.get("variableName"))) g.hudBlankerWhiteFloat(n, f.num(p.get("setValue")));
                return true;
            }
            Slot* other = nullptr;
            auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")), &other);
            if (!v) return true;
            const auto value = p.get("setValue");
            // GameObject variables hold the object id (the same value storeObject writes).
            if (type[6] == 'G') v->i = std::int32_t(f.object(value));
            else if (type[6] == 'S') { const char* t = f.text(value); v->i = t ? other->fsm.table().find(t) : -1; }
            else if (v->type == 'f') v->f = f.num(value);
            else v->i = type[6] == 'B' ? f.flag(value) : f.integer(value);
            return true;
        }
        if (!std::strcmp(type, "GetEventSender")) { f.storeObject(p.get("sentByGameObject"), sender_); return true; }
        if ((!std::strcmp(type, "GetFsmInt") || !std::strcmp(type, "GetFsmFloat")) && obj("gameObject") == nailDamager) {
            const char* v = f.text(p.get("variableName"));
            if (v && !std::strcmp(v, "attackType")) f.store(p.get("storeValue"), float(attackType_));
            else if (v && !std::strcmp(v, "direction")) f.store(p.get("storeValue"), attackDirection_);
            return true;
        }
        // SetProperty (PlayMaker): FsmProperty.SetValue sets TargetTypeName.PropertyName by reflection. Every use in the
        // shipped rooms (soul totems, 19 SpriteRenderer and 2 BoxCollider2D) serializes an empty PropertyName, which
        // PlayMaker cannot resolve, so it sets nothing; "enabled" on a renderer or collider is applied when named.
        if (!std::strcmp(type, "SetProperty")) {
            const auto t = p.get("targetProperty");
            const char* prop = t.get("property").string(); const char* comp = t.get("type").string();
            if (!prop || std::strcmp(prop, "enabled") || !comp) return true;
            auto* o = find(f.object(t.get("object"))); if (!o) o = find(f.owner());
            if (!o) return true;
            const bool on = f.flag(t.get("b"));
            if (std::strstr(comp, "Renderer")) o->visible = on; else if (std::strstr(comp, "Collider")) o->colliderOn = on; else return true;
            o->changed = true; ++revision_;
            return true;
        }
        // SendMessageByTag (decompiled): FindGameObjectsWithTag(tag), SendMessage(message) on each; finishes at once.
        if (!std::strcmp(type, "SendMessageByTag")) {
            const char* tag = f.text(p.get("tag")); const char* msg = f.text(p.get("message"));
            if (tag && msg && !std::strcmp(msg, "EndRubble")) {
                for (auto index : rubble_) {
                    auto& rubble = falls_[index];
                    const char* ownerTag = tagOf(rubble.owner);
                    if (ownerTag && !std::strcmp(ownerTag, tag) && activeInHierarchy(rubble.owner)) endRubble(rubble.owner);
                }
            } else if (tag && msg) g.messageByTag(tag, msg);
            return true;
        }
        // GetFsmString (PlayMaker): another FSM's string variable into storeValue (everyFrame repeats). The id is
        // interned in the owning FSM, so the text is read there and interned again here.
        if (!std::strcmp(type, "GetFsmString")) {
            Slot* owner = nullptr;
            const auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")), &owner);
            if (v && owner && v->type == 's') f.storeString(p.get("storeValue"), owner->fsm.stringOf(v->i));
            return true;
        }
        // GetFsmGameObject (decompiled): storeValue = the GameObject variable of the named FSM on the target (object ids
        // are stored as ints here); everyFrame reads it again on every update and never finishes.
        if (!std::strcmp(type, "GetFsmGameObject") || !std::strcmp(type, "GetFsmGameObject run")) {
            const auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")));
            if (v) f.storeObject(p.get("storeValue"), std::uint32_t(v->i));
            if (!type[16] && p.get("everyFrame").boolean()) {
                repeats_.push_back({&s, s.fsm.generation(), "GetFsmGameObject run", p, 0.f, 0.f});
                return false;
            }
            return true;
        }
        // GetGrandparent (decompiled): storeResult = the parent's parent (none without one).
        if (!std::strcmp(type, "GetGrandparent")) {
            std::uint32_t gp = 0;
            if (const Object* o = find(obj("gameObject"))) if (const Object* q = find(o->parent)) gp = q->parent;
            f.storeObject(p.get("storeResult"), gp);
            return true;
        }
        // GetChild (decompiled): the first direct child named childName; a tag other than empty/Untagged must also match
        // (tagOf: level objects' HRC1 tags; pooled copies carry none).
        if (!std::strcmp(type, "GetChild")) {
            const auto go = obj("gameObject"); const char* name = f.text(p.get("childName"));
            const char* tag = f.text(p.get("withTag"));
            const bool tagged = tag && *tag && std::strcmp(tag, "Untagged");
            std::uint32_t hit = 0;
            if (go && name && *name)
                for (const auto& c : objects_) {
                    if (c.parent != go || c.destroyed || std::strcmp(c.name, name)) continue;
                    if (tagged) { const char* t = tagOf(c.owner); if (!t || std::strcmp(t, tag)) continue; }
                    hit = c.owner; break;
                }
            if (!hit && name && *name) {
                std::string prefix(name);
                if (!prefix.empty() && prefix.back() == 's') prefix.pop_back();
                unsigned matches = 0; std::uint32_t virtualId = 0;
                for (const auto& c : objects_) {
                    const auto length = prefix.size();
                    if (!c.destroyed && !std::strncmp(c.name, prefix.c_str(), length) &&
                        (c.name[length] == 0 || c.name[length] == ' ')) {
                        if (!virtualId) virtualId = 0xf0000000u | std::uint32_t(virtualChildren_.size() + 1);
                        ++matches;
                    }
                }
                if (matches >= 2) {
                    virtualChildren_.push_back({virtualId, std::move(prefix)});
                    hit = virtualId;
                }
            }
            f.storeObject(p.get("storeResult"), hit);
            return true;
        }
        // Vector3Compare (decompiled): equal when |x1-x2|, |y1-y2| and |z1-z2| are all within tolerance.
        if (!std::strcmp(type, "Vector3Compare")) {
            float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
            if (!f.vec(p.get("vector3Variable1"), ax, ay, az) || !f.vec(p.get("vector3Variable2"), bx, by, bz)) return true;
            const float t = f.num(p.get("tolerance"));
            const bool eq = std::abs(ax - bx) <= t && std::abs(ay - by) <= t && std::abs(az - bz) <= t;
            const int e = f.eventId(p.get(eq ? "equal" : "notEqual"));
            if (e < 0) return true;
            defer(s, e, 0, true);
            return false;
        }
        // SelectRandomString (decompiled): storeString = strings[ActionHelpers.GetRandomWeightedIndex(weights)].
        if (!std::strcmp(type, "SelectRandomString")) {
            const auto strs = p.get("strings"), ws = p.get("weights");
            const unsigned n = strs.size();
            float total = 0;
            for (unsigned i = 0; i < n; ++i) total += std::max(0.f, f.num(ws.at(i)));
            if (!n || total <= 0) return true;
            float r = random01() * total; unsigned pick = n - 1;
            for (unsigned i = 0; i < n; ++i) { const float w = std::max(0.f, f.num(ws.at(i))); if (r < w) { pick = i; break; } r -= w; }
            f.storeString(p.get("storeString"), f.text(strs.at(pick)));
            return true;
        }
        // GetChildCount (decompiled): storeResult = transform.childCount of the target.
        if (!std::strcmp(type, "GetChildCount")) {
            const auto go = obj("gameObject"); int n = 0;
            if (go) for (const auto& c : objects_) n += c.parent == go && !c.destroyed;
            if (go) f.storeInt(p.get("storeResult"), n);
            return true;
        }
        if (!std::strcmp(type, "GetOwner")) {
            f.storeObject(p.get("storeGameObject"), f.owner());
            return true;
        }
        // SetGameObjectSelf (decompiled): variable = the target object when it exists (everyFrame repeats it).
        if (!std::strcmp(type, "SetGameObjectSelf")) {
            if (const auto go = obj("gameObject")) f.storeObject(p.get("variable"), go);
            return true;
        }
        // GetTagCount (decompiled): GameObject.FindGameObjectsWithTag(tag).Length, active objects only. The game counts
        // the tags it owns (Knight Hatchling); otherwise the hero for "Player" plus the active table objects (level ones
        // and live pooled copies) whose HRC1 tag matches. Native enemies and the game's own objects are not counted.
        if (!std::strcmp(type, "GetTagCount")) {
            const char* tag = f.text(p.get("tag"));
            int n = tag ? g.tagCount(tag) : 0;
            if (tag && n < 0) {
                n = !std::strcmp(tag, "Player") ? 1 : 0;
                for (const auto& o : objects_) {
                    if (o.destroyed || !activeInHierarchy(o.owner)) continue;
                    const char* t = tagOf(o.owner);
                    if (t && !std::strcmp(t, tag)) ++n;
                }
            }
            f.storeInt(p.get("storeResult"), n);
            return true;
        }
        if (!std::strcmp(type, "GetFsmBool") || !std::strcmp(type, "GetFsmInt") || !std::strcmp(type, "GetFsmFloat")) {
            const auto* v = remote(obj("gameObject"), f.text(p.get("fsmName")), f.text(p.get("variableName")));
            if (v) f.store(p.get("storeValue"), v->type == 'f' ? v->f : float(v->i));
            return true;
        }
        // Component methods.
        if (!std::strcmp(type, "CallMethodProper")) {
            const char* behaviour = f.text(p.get("behaviour")); const char* method = f.text(p.get("methodName"));
            if (!behaviour || !method) return true;
            const auto args = p.get("parameters");
            if (!std::strcmp(behaviour, "SceneManager") && !std::strcmp(method, "GetDarknessLevel")) {
                f.storeInt(p.get("storeResult"), g.sceneDarkness());
                return true;
            }
            if (!std::strcmp(method, "StartConversation")) {
                // Literal parameters carry "s"; Dream Dialogue passes FSM variables (Convo Name, Sheet Name).
                const char* key = args.at(0).get("s").string(); const char* sheet = args.at(1).get("s").string();
                if (!key) key = f.text(args.at(0));
                if (!sheet) sheet = f.text(args.at(1));
                const auto target = p.get("gameObject");
                const char* var = target.valid() ? target.get("var").string() : nullptr;
                convo_ = &s;
                if (var && !std::strcmp(var, "DialogueTextYN")) g.conversationYN(sheet ? sheet : "", key ? key : "");
                else g.conversation(sheet ? sheet : "", key ? key : "");
                return true;
            }
            if (g.call(behaviour, method, f, p)) return true;
            if (!std::strcmp(method, "CanTalk") || !std::strcmp(method, "CanInput") || !std::strcmp(method, "CanInspect")) { f.storeInt(p.get("storeResult"), 1); return true; }
            if (!std::strcmp(method, "GetState")) { f.storeInt(p.get("storeResult"), g.heroState(args.at(0).get("s").string())); return true; }
            if (!std::strcmp(method, "RelinquishControl")) { g.heroControl(false); return true; }
            if (!std::strcmp(method, "RegainControl")) { g.heroControl(true); return true; }
            if (!std::strcmp(method, "FaceLeft") || !std::strcmp(method, "FaceRight")) { g.setHeroFacing(method[4] == 'R'); return true; }
            const std::string miss = std::string("CallMethodProper ") + behaviour + "." + method;
            if (std::find(unsupported_.begin(), unsupported_.end(), miss) == unsupported_.end()) unsupported_.push_back(miss);
            return true;
        }
        if (!std::strcmp(type, "CreateUIMsgGetItem")) { g.itemMessage(f.owner()); return true; }
        // LoadLevel (decompiled): failedEvent and Finish when the level cannot be streamed; otherwise LoadScene (Single
        // or Additive; async waits on the operation and sends loadedEvent when done), then loadedEvent and Finish.
        // dontDestroyOnLoad keeps the owner's root across the load: the port rebuilds the room, so it is not kept [A].
        // Its only users, the stag stations' Stag Control (Cinematic_Stag_travel), are disabled for the native ride.
        if (!std::strcmp(type, "LoadLevel")) {
            const char* level = f.text(p.get("levelName"));
            const bool ok = level && *level && g.loadLevel(level, p.get("additive").boolean());
            const int id = f.eventId(p.get(ok ? "loadedEvent" : "failedEvent"));
            if (id < 0) return true;
            defer(s, id, 0, true); return false;
        }
        // A landing on the ground (collideTag "TileMap" or Terrain layer 8: Knight Cutscene Animator) arrives on
        // the next frame. Other collisions are with enemies the room host does not simulate (Cave Spikes,
        // EnemyDetector): sending them every frame looped those FSMs each frame (PPSSPP temple timing 2026-11-30).
        // GetCollision2dInfo (decompiled): stores Fsm.Collision2DInfo's object, speed, contact and normal, and nothing
        // while that is null. The runtime keeps the owner's last terrain contact (contact2d: side checks, landings,
        // external bodies' side hits): its point and normal are stored; the hit object is terrain, which no FSM
        // variable can hold, and the relative speed is not simulated, so those stay as they are. With no contact yet,
        // as in the original, nothing is stored (Cliffs_03 lift_platform Check: Normal Y 0, so FINISHED back to Idle).
        if (!std::strcmp(type, "GetCollision2dInfo")) {
            for (const auto& c : contacts2d_) if (c.go == s.fsm.owner()) {
                f.storeVec(p.get("contactPoint"), c.px, c.py, 0);
                f.storeVec(p.get("contactNormal"), c.nx, c.ny, 0);
                break;
            }
            return true;
        }
        if (!std::strcmp(type, "Collision2dEvent") || !std::strcmp(type, "Collision2dEventLayer")) {
            // An enemy the game runs on this FSM (external body): its native body reports terrain contacts through
            // sideHit, which sends this event while the state runs (Mozzie Lunging: HIT WALL -> Pull Out).
            if (Object* o = find(s.fsm.owner()); o && o->external) {
                const int e = f.eventId(p.get("sendEvent"));
                SideCheck c{&s, s.fsm.generation(), o->owner, {e, e, e, e}, true, {false, false, false, false}};
                for (const auto& other : sides_) if (other.go == c.go && other.gen == c.gen && other.event[2] == c.event[2]) return true;
                sides_.push_back(c);
                return true;
            }
            const char* tag = f.text(p.get("collideTag"));
            const bool ground = (tag && !std::strcmp(tag, "TileMap")) || (given(p.get("collideLayer")) && f.integer(p.get("collideLayer")) == 8);
            if (ground) {
                // A body still in flight meets the terrain later (Mage Orb: Chase Hero -> Impact pause).
                if (const Fall* body = fallOf(s.fsm.owner()); body && !body->touching && int(p.get("collision").number()) == 0) {
                    listen(s, Listener::Terrain, f.eventId(p.get("sendEvent")), s.fsm.owner(), 0);
                    return true;
                }
                // A landing: the ground's normal points up, the contact is under the owner.
                float x = 0, y = 0; const auto go = s.fsm.owner(); position(go, x, y);
                const Object* o = find(go);
                contact2d(go, 0, 1, x, o && o->box.right > o->box.left ? y - (o->initialY - o->box.bottom) : y);
                defer(s, f.eventId(p.get("sendEvent")), 0, false);
            }
            return true;
        }
        // SendMessage (Unity GameObject.SendMessage) to the hero runs HeroController.<FunctionName>(parameter); the
        // FunctionCall is exported as {function, parameterType, value}. Other receivers are presentation (below).
        // In the Knight table (knight-fsms.bin) the hero is the root object named Knight: Spell Control sends TakeMP,
        // SetMPCharge... to its own owner.
        const auto isHero = [&](std::uint32_t go) {
            if (go == hero) return true;
            const Object* o = find(go); return o && !o->parent && !std::strcmp(o->name, "Knight");
        };
        if (!std::strcmp(type, "SendMessage") || !std::strcmp(type, "SendMessageV2")) {
            const auto call = p.get("functionCall");
            const auto target = obj("gameObject");
            if (const char* fn = call.get("function").string()) {
                // GameObject.SendMessage only calls MonoBehaviour methods; GameObject.SetActive is not one, so in the
                // original this message has no receiver (the IK Control Roar Start sends it to its own boss, which keeps
                // fighting). Activating or deactivating the object here stopped Lost Kin at its roar.
                if (!std::strcmp(fn, "SetActive")) return true;
                if (!std::strcmp(fn, "BuildFromMasterList")) {
                    for (std::size_t index = 0; index < masterStock_.size(); ++index) {
                        if (masterStock_[index].owner != target) continue;
                        for (auto& binding : shopBindings_) if (binding.first == target) {
                            binding.second = index;
                            return true;
                        }
                        shopBindings_.emplace_back(target, index);
                        return true;
                    }
                }
                if (target == gameManager) {
                    using Message = RoomFsmGame::ManagerMessage;
                    if (!std::strcmp(fn, "StoryRecord_visited")) return true;
                    if (!std::strcmp(fn, "CountCharms")) return true;
                    if (!std::strcmp(fn, "AddToDreamPlantList")) { g.managerMessage(Message::AddDreamPlant); return true; }
                    if (!std::strcmp(fn, "SaveGame")) { g.managerMessage(Message::Save); return true; }
                    if (!std::strcmp(fn, "ResetSemiPersistentItems")) { g.managerMessage(Message::ResetSemiPersistent); return true; }
                    if (!std::strcmp(fn, "SetCurrentMapZoneAsRespawn")) { g.managerMessage(Message::SetRespawnZone); return true; }
                    if (!std::strcmp(fn, "TimePasses")) { g.managerMessage(Message::TimePasses); return true; }
                }
            }
            if (const char* fn = call.get("function").string(); fn && !std::strcmp(fn, "StopBounce")) {
                if (auto* body = fallOf(obj("gameObject"))) body->bounceStopped = true;
                return true;
            }
            if (const char* fn = call.valid() ? call.get("function").string() : nullptr;
                fn && !std::strcmp(fn, "EndRubble")) {
                endRubble(obj("gameObject"));
                return true;
            }
        }
        if (!std::strcmp(type, "SendMessage") && isHero(obj("gameObject"))) {
            const auto call = p.get("functionCall");
            const bool handled = call.valid() && g.heroMessage(call.get("function").string(), f.num(call.get("value")));
            if (call.valid() && !handled) {
                const char* fn = call.get("function").string();
                if (fn && *fn && std::find(unsupported_.begin(), unsupported_.end(), fn) == unsupported_.end()) unsupported_.push_back(fn);
            }
            return true;
        }
        // SendMessage / SendMessageV2 to anything else (decompiled FunctionCall through GameObject.SendMessage). The
        // receiver's method runs: GameManager.FreezeMoment(int) (False Knight Stun Effect: type 4) slows time. Any other
        // function is reported as unsupported ("SendMessage" then the function name) instead of passing silently.
        if ((!std::strcmp(type, "SendMessage") || !std::strcmp(type, "SendMessageV2")) && !isHero(obj("gameObject"))) {
            const auto call = p.get("functionCall");
            const char* fn = call.valid() ? call.get("function").string() : nullptr;
            if (fn && !std::strcmp(fn, "FreezeMoment") && g.freezeMoment(int(f.num(call.get("value"))))) return true;
            if (fn && (!std::strcmp(fn, "ColorReturnNeutral") || !std::strcmp(fn, "SetWindy") ||
                       !std::strcmp(fn, "SetNotWindy") || !std::strcmp(fn, "TriggerStartVideo"))) return true;
            if (fn && std::find(unsupported_.begin(), unsupported_.end(), fn) == unsupported_.end()) unsupported_.push_back(fn);
            return true;
        }
        // SendMessageV2 (decompiled): the same FunctionCall through GameObject.SendMessage, from OnUpdate (sent here on enter,
        // one frame early); shipped rooms use only delivery 0 on the hero (AddMPCharge, SoulGain). everyFrame repeats it.
        if ((!std::strcmp(type, "SendMessageV2") || !std::strcmp(type, "SendMessageV2 run")) && isHero(obj("gameObject"))) {
            const auto call = p.get("functionCall");
            const bool handled = call.valid() && g.heroMessage(call.get("function").string(), f.num(call.get("value")));
            if (call.valid() && !handled) {
                const char* fn = call.get("function").string();
                if (fn && *fn && std::find(unsupported_.begin(), unsupported_.end(), fn) == unsupported_.end()) unsupported_.push_back(fn);
            }
            if (!type[13] && p.get("everyFrame").boolean()) repeats_.push_back({&s, s.fsm.generation(), "SendMessageV2 run", p, 0.f, 0.f});
            return !p.get("everyFrame").boolean();
        }
        if (!std::strcmp(type, "SendMessage") || !std::strcmp(type, "SendMessageV2")) {
            const char* fn = p.get("functionCall").get("function").string();
            if (fn && *fn && std::find(unsupported_.begin(), unsupported_.end(), fn) == unsupported_.end())
                unsupported_.push_back(fn);
            return true;
        }
        // Audio actions (decompiled, build/psp/audio-actions-decomp.txt) call the platform through hk3ds::fsmAudio().
        // A clip is the table's {go, asset} reference; a bare {go} (not yet named by the exporter) plays nothing.
        // TransitionToAudioSnapshot (decompiled): snapshot.TransitionTo(transitionTime) and Finish. The snapshot is a
        // direct {go, asset} or an Object variable (Door Control's Music / Atmos / Enviro Snapshot, Snapshot On Death)
        // whose table default names it.
        if (!std::strcmp(type, "TransitionToAudioSnapshot")) {
            const auto sp = p.get("snapshot");
            const auto ref = f.assetRef(sp);
            // A None snapshot (an unset Door Control Atmos / Music / Enviro Snapshot) only finishes: OnEnter transitions
            // when snapshot.Value is an AudioMixerSnapshot, else nothing.
            if (!ref.valid() || !ref.get("go").valid()) return true;
            if (!fsmSnapshot(audioClip(ref), f.num(p.get("transitionTime")))) ++audioMisses_;
            return true;
        }
        // AudioPlayInState (decompiled): the target's AudioSource Play when it is not playing, volume = volume unless
        // None; OnExit Stop (swept in update()); it never finishes. The source's clip, loop and volume come from HRS1.
        if (!std::strcmp(type, "AudioPlayInState")) {
            const auto go = obj("gameObject");
            if (const Source* src = source(go)) {
                const float volume = given(p.get("volume")) ? f.num(p.get("volume")) : src->volume;
                if (!fsmAudio().playing(go)) {
                    float x = 0, y = 0; const bool at = position(go, x, y);
                    if (!fsmAudio().play({src->asset, src->pathId}, go, volume, 1.f, src->loop, false, x, y, at)) ++audioMisses_;
                } else fsmAudio().setVolume(go, volume);
                audioInState_.push_back({&s, s.fsm.generation(), go});
            }
            return false;
        }
        if (!std::strcmp(type, "AudioPlay") || !std::strcmp(type, "AudioPlaySimple") || !std::strcmp(type, "AudioPlayV2")) {
            const auto owner = obj("gameObject");
            if (!owner) return true;
            const auto ref = f.assetRef(p.get("oneShotClip"));
            const auto clip = audioClip(ref);
            const auto* src = source(owner);
            const bool overrideVolume = given(p.get("volume"));
            float x = 0, y = 0; const bool at = position(owner, x, y);
            if (ref.get("go").number() != 0) {
                if (!clip.valid() || !fsmAudio().play(clip, owner, overrideVolume ? f.num(p.get("volume")) : 1.f,
                                                      1.f, false, true, x, y, at)) ++audioMisses_;
            } else if (src) {
                const bool restart = !std::strcmp(type, "AudioPlay");
                const bool playing = fsmAudio().playing(owner);
                const float volume = overrideVolume ? f.num(p.get("volume")) : src->volume;
                if (!playing || restart) {
                    if (playing) fsmAudio().stop(owner);
                    FsmAudioClip own{src->asset, src->pathId};
                    for (const auto& o : clipOverrides_) if (o.first == owner) own = o.second;
                    if (!own.valid() || !fsmAudio().play(own, owner, volume, 1.f, src->loop, false, x, y, at)) ++audioMisses_;
                } else if (overrideVolume) fsmAudio().setVolume(owner, volume);
            }
            if (src && !std::strcmp(type, "AudioPlay")) {
                audioWaits_.push_back({&s, s.fsm.generation(), owner, f.eventId(p.get("finishedEvent"))});
                return false;
            }
            return true;
        }
        if (!std::strcmp(type, "AudioPlayerOneShot") || !std::strcmp(type, "AudioPlayerOneShotSingle") ||
            !std::strcmp(type, "AudioPlayRandom")) {
            const bool player = !std::strncmp(type, "AudioPlayerOneShot", 18);
            if (player && !playNow_) {
                const float delay = f.num(p.get("delay"));
                if (delay < 0) return false;
                if (delay > 0) { delayedPlays_.push_back({&s, s.fsm.generation(), type, p, delay}); return false; }
            }
            // AudioPlayerOneShot*: a spawned Audio Player at spawnPoint plays it; the others use the object's AudioSource.
            const std::uint32_t owner = player ? f.object(p.get("spawnPoint")) : obj("gameObject");
            FsmAudioClip clip;
            float volume = 1, pitch = 1;
            if (!std::strcmp(type, "AudioPlayerOneShotSingle")) {
                clip = audioClip(p.get("audioClip"));
                pitch = range(f.num(p.get("pitchMin")), f.num(p.get("pitchMax")));
                if (given(p.get("volume"))) volume = f.num(p.get("volume"));
            } else if (!std::strcmp(type, "AudioPlayerOneShot") || !std::strcmp(type, "AudioPlayRandom")) {
                // ActionHelpers.GetRandomWeightedIndex(weights), then Random.Range(pitchMin, pitchMax).
                const auto clips = p.get("audioClips"), ws = p.get("weights");
                float total = 0; for (unsigned i = 0; i < clips.size(); ++i) total += f.num(ws.at(i));
                if (total > 0) {
                    float r = range(0, total);
                    for (unsigned i = 0; i < clips.size(); ++i) { r -= f.num(ws.at(i)); if (r < 0 || i + 1 == clips.size()) { clip = audioClip(clips.at(i)); break; } }
                }
                pitch = range(f.num(p.get("pitchMin")), f.num(p.get("pitchMax")));
                if (player && given(p.get("volume"))) volume = f.num(p.get("volume"));
            }
            if (owner && clip.valid()) {
                float x = 0, y = 0;
                const bool at = position(owner, x, y);
                // The spawned player's AudioSource sets the distance gain (include/fsm_audio.hpp audioPlayerActor);
                // only Audio Player Actor is 3D, the 2D/UI/NoDestroy players neither fade nor pan.
                const FsmAudioClip ap = player ? audioClip(p.get("audioPlayer")) : FsmAudioClip{};
                const bool actor = ap.valid() && ap.pathId == audioPlayerActor && !std::strcmp(ap.asset, "resources.assets");
                if (!fsmAudio().play(clip, owner, volume, pitch, false, true, x, y, at && (!player || actor),
                                     actor ? &audioPlayerActorRolloff : nullptr)) ++audioMisses_;
            }
            return true;
        }
        if (!std::strcmp(type, "AudioStop")) {
            if (const auto o = obj("gameObject")) {
                fsmAudio().stop(o);
                for (auto& src : sources_) if (src.owner == o) src.stopped = true;
            }
            return true;
        }
        if (!std::strcmp(type, "SetAudioPitch")) {
            if (const auto o = obj("gameObject"); o && given(p.get("pitch"))) fsmAudio().setPitch(o, f.num(p.get("pitch")));
            return true;
        }
        if (!std::strcmp(type, "SetAudioVolume")) {
            if (const auto o = obj("gameObject"); o && given(p.get("volume"))) fsmAudio().setVolume(o, f.num(p.get("volume")));
            return true;
        }
        // FadeAudio: volume = startVolume on enter, then towards endVolume over time; endVolume on exit.
        if (!std::strcmp(type, "FadeAudio")) {
            if (const auto o = obj("gameObject")) {
                fsmAudio().setVolume(o, f.num(p.get("startVolume")));
                fsmAudio().fade(o, f.num(p.get("endVolume")), f.num(p.get("time")));
            }
            return true;
        }
        // Presentation the FSM's state does not depend on: sound, particles, colours, spawned effects, text meshes.
        if (!std::strcmp(type, "AudioPlayerOneShot") || !std::strcmp(type, "AudioPlayerOneShotSingle") ||
            !std::strcmp(type, "AudioPlay") || !std::strcmp(type, "AudioPlayV2") || !std::strcmp(type, "AudioPlaySimple") ||
            !std::strcmp(type, "AudioStop") ||
            !std::strcmp(type, "SetAudioPitch") ||
            // Colours, text meshes, audio variants, rumble and jitter: drawn or heard, never read back by logic.
            
            !std::strcmp(type, "AudioPlayRandom") || !std::strcmp(type, "SetAudioVolume") ||
            !std::strcmp(type, "FadeAudio") ||
            !std::strcmp(type, "SetMaterialColor") || !std::strcmp(type, "EaseColor") ||
            // FadeGroupDown/Up (FadeGroup renderers): no FSM state (decompiled).
            !std::strcmp(type, "FadeGroupDown") || !std::strcmp(type, "FadeGroupUp") ||
            !std::strcmp(type, "SpawnObjectFromGlobalPool") || !std::strcmp(type, "CreateObject") ||
            !std::strcmp(type, "SendMessage") ||
             ((!std::strcmp(type, "AddComponent") || !std::strcmp(type, "DestroyComponent")) &&
                 f.text(p.get("component")) && !std::strcmp(f.text(p.get("component")), "BounceShroom")) ||
            !std::strcmp(type, "SetTextMeshProText") || !std::strcmp(type, "SetSpriteRendererSprite") ||
            !std::strcmp(type, "GetVelocity2d") ||
            false)
            return true;
        if (!std::strcmp(type, "CheckCurrentMapZone")) {
            const char* zone = f.text(p.get("mapZone"));
            const char* scene = g.sceneName();
            const bool dream = scene && (std::strstr(scene, "Dream") || std::strstr(scene, "dream"));
            const bool equal = zone && !std::strcmp(zone, "DREAM_WORLD") ? dream : false;
            const int e = f.eventId(p.get(equal ? "equalEvent" : "notEqualEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        if (!std::strcmp(type, "GetAudioVolume")) { f.store(p.get("storeResult"), 1.f); return true; }
        if (!std::strcmp(type, "GameObjectHasChildren")) {
            const auto target = obj("gameObject"); bool has = false;
            for (const auto& child : objects_) if (!child.destroyed && child.parent == target) { has = true; break; }
            const int e = f.eventId(p.get(has ? "trueEvent" : "falseEvent"));
            if (e >= 0) { defer(s, e, 0, true); return false; }
            return true;
        }
        if (!std::strcmp(type, "FindClosest")) {
            const auto origin = obj("gameObject"); const Object* from = find(origin); const char* tag = f.text(p.get("tag"));
            const Object* closest = nullptr; float best = std::numeric_limits<float>::max();
            if (from) for (const auto& candidate : objects_) if (!candidate.destroyed && (!tag || !*tag || (tagOf(candidate.owner) && !std::strcmp(tagOf(candidate.owner), tag)))) {
                const float dx = candidate.x - from->x, dy = candidate.y - from->y, d = dx * dx + dy * dy;
                if (d < best) { best = d; closest = &candidate; }
            }
            f.storeObject(p.get("storeResult"), closest ? closest->owner : 0); return true;
        }
        if (!std::strcmp(type, "SetSpecialDeath")) { if (auto* target = find(obj("target"))) target->specialDeath = f.flag(p.get("hasSpecialDeath")); return true; }
        if (!std::strcmp(type, "FinishFSM")) { s.fsm.stop(); return true; }
        if (!std::strcmp(type, "SetSpawnJarContents")) { return true; }
        if (std::find(unsupported_.begin(), unsupported_.end(), type) == unsupported_.end()) unsupported_.push_back(type);
        return true;
    }

    std::unique_ptr<FsmTable> table_;
    std::vector<std::unique_ptr<Slot>> slots_;
    struct MasterStock { std::uint32_t owner; std::vector<ShopItemRef> items; };
    std::vector<MasterStock> masterStock_;
    std::vector<std::pair<std::uint32_t, std::size_t>> shopBindings_;
    struct VirtualChildren { std::uint32_t id; std::string prefix; };
    std::vector<VirtualChildren> virtualChildren_;
    ChunkedArray<Object> objects_;
    ChunkedArray<Authored> initial_;
    std::vector<unsigned> pooledIds_, waveIds_;
    bool clipsChanged_ = true, moversChanged_ = true;
    std::vector<unsigned> movers_;       // indices in objects_ that move by their own velocity
    std::vector<Slot*> fixedSlots_;      // FSMs with an action that repeats in FixedUpdate
    std::vector<Slot*> persistent_;      // FSMs with a saved "Activated" or a geo rock's "Hits"
    void setDriven(Object& o) { if (!o.driven) { o.driven = true; moversChanged_ = true; } }
    double clock_ = 0;  // runtime seconds (update), for clip times
    // Handles of the item message and its children; far above scene and pooled object ids.
    static constexpr std::uint32_t kItemMsg = 0x7ff00001u, kItemTute = 0x7ff00002u, kItemIcon = 0x7ff00003u,
                                   kItemText = 0x7ff00004u;
    ItemMsg itemMsg_;
    unsigned itemMsgSerial_ = 0;
    // Time into the current clip: from its start frame (PlayFromFrame) plus the runtime clock since that play.
    // Unity quaternions for SetRotation: Quaternion.Euler(x, y, z) = Ry * Rx * Rz, and its eulerAngles back in [0, 360).
    struct Quat { float x = 0, y = 0, z = 0, w = 1; };
    static Quat mul(const Quat& a, const Quat& b) {
        return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    }
    static Quat inverse(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
    // q * v * q^-1 (Transform.TransformDirection: rotation only).
    static void rotateVector(const Quat& q, float& x, float& y, float& z) {
        const float tx = 2 * (q.y * z - q.z * y), ty = 2 * (q.z * x - q.x * z), tz = 2 * (q.x * y - q.y * x);
        const float rx = x + q.w * tx + (q.y * tz - q.z * ty), ry = y + q.w * ty + (q.z * tx - q.x * tz),
                    rz = z + q.w * tz + (q.x * ty - q.y * tx);
        x = rx; y = ry; z = rz;
    }
    static Quat eulerQuat(float x, float y, float z) {
        const float d = .00872664626f;  // half a degree in radians
        const Quat qx{std::sin(x * d), 0, 0, std::cos(x * d)}, qy{0, std::sin(y * d), 0, std::cos(y * d)},
                   qz{0, 0, std::sin(z * d), std::cos(z * d)};
        return mul(mul(qy, qx), qz);
    }
    static float wrap360(float a) { a = std::fmod(a, 360.f); if (a < 0) a += 360.f; return a >= 360.f ? 0.f : a; }
    static void quatEuler(const Quat& q, float& x, float& y, float& z) {
        const float r = 57.2957795f, s = 2 * (q.w * q.x - q.y * q.z);
        if (std::fabs(s) < .99999f) {
            x = std::asin(s) * r;
            y = std::atan2(2 * (q.w * q.y + q.x * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) * r;
            z = std::atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.x * q.x + q.z * q.z)) * r;
        } else {  // x at +-90: y and z turn about the same axis; Unity puts it all in y
            x = s > 0 ? 90.f : -90.f;
            y = std::atan2(2 * (q.w * q.y - q.x * q.z), 1 - 2 * (q.y * q.y + q.z * q.z)) * r; z = 0;
        }
        x = wrap360(x); y = wrap360(y); z = wrap360(z);
    }
    std::vector<Listener> listeners_;
    std::vector<Deferred> deferred_;
    std::vector<Tween> tweens_, tweenScratch_;
    std::vector<Deferred> dueScratch_;
    std::vector<Listener> heardScratch_;
    std::vector<std::string> unsupported_;
    std::vector<std::uint32_t> disabled_;
    RoomFsmGame* game_ = nullptr;
    int ynCost_ = 0;
    Slot* convo_ = nullptr;
    std::uint32_t prompt_ = 0;
    std::string promptLabel_;
    std::uint32_t sender_ = 0;  // the object that sent the event being handled (GetEventSender)
    int attackType_ = 0; float attackDirection_ = 0;
    struct Spawn { char asset[48] = {}; std::uint32_t path = 0, owner = 0; };
    std::vector<Spawn> spawns_;
    struct CorpseLink { std::uint32_t enemy = 0, owner = 0, flags = 0; float x = 0, y = 0, speed = 0; };
    std::vector<CorpseLink> corpseLinks_;
public:
    // The script class of the original corpse prefab: what it does after the enemy's death besides falling.
    enum class CorpseKind : std::uint8_t { Plain, Chunker, StunChunker, FungusExplode, GoopExplode, SpineBurst };
    struct CorpseRun { std::uint32_t owner = 0, enemy = 0, steam = 0, flame = 0; float age = 0, settle = 0; bool landed = false, done = false;
        CorpseKind kind = CorpseKind::Plain; std::uint8_t stage = 0; std::uint32_t stun = 0, antic = 0, gas = 0, gasBox = 0, chunks = 0, effects = 0, spines = 0, lines = 0;
        float stunLeft = 0, wait = 0, x = 0, y = 0, vx = 0, vy = 0; };
    const std::vector<CorpseRun>& corpseRuns() const { return corpseRuns_; }
    bool heroTouches(std::uint32_t owner) { return game_ && heroInside(owner); }
private:
    std::vector<CorpseRun> corpseRuns_;
    std::vector<PoolVisual> poolVisuals_;
    struct PoolBullet {
        std::uint32_t owner = 0, audioId = 0;
        std::array<float, 6> settings{};
        char audio[48]{};
        unsigned phase = 0, impactFrame = 0;
        float scale = 1;
        double remaining = 0;
    };
    std::vector<PoolBullet> bullets_;
    struct PoolZap { unsigned serial = 0, phase = 0; float timer = 0; };
    std::vector<std::uint32_t> zapOwners_;
    std::unordered_map<std::uint32_t, PoolZap> zapStates_;
    struct PoolOrb {
        std::uint32_t owner = 0, flags = 0;
        std::array<float, 6> settings{};
        float speed = 0, acceleration = 0, scale = 1, remaining = 0;
        unsigned phase = 0;
    };
    std::vector<PoolOrb> orbs_;
    bool flingRoomPool(const char* asset, int path, float x, float y, int count, float speedMin, float speedMax,
                   float angleMin, float angleMax, float variationX, float variationY) {
        if (path == 7254 && !std::strcmp(asset, "resources.assets")) {
            bool matched = false;
            for (const auto& spawn : spawns_) {
                if (spawn.path != unsigned(path) || std::strcmp(spawn.asset, asset)) continue;
                auto* object = find(spawn.owner);
                auto* body = fallOf(spawn.owner);
                if (!object || !body || !(object->flags & 128)) continue;
                matched = true;
                if (object->active && !object->destroyed) continue;
                const float sx = x + range(-variationX, variationX), sy = y + range(-variationY, variationY);
                respawn(spawn.owner, true, sx, sy, true, 0);
                const float speed = range(speedMin, speedMax), angle = range(angleMin, angleMax) * .01745329252f;
                object->vx = std::cos(angle) * speed; object->vy = std::sin(angle) * speed;
                body->awake = true;
                if (--count == 0) return true;
            }
            if (matched) poolFull_ += unsigned(count);
            return matched;
        }
        if (orbs_.empty()) return false;
        bool matched = false;
        for (const auto& spawn : spawns_) {
            if (spawn.path != unsigned(path) || std::strcmp(spawn.asset, asset)) continue;
            for (auto& orb : orbs_) {
                if (orb.owner != spawn.owner) continue;
                matched = true;
                if (orb.phase != 0) break;
                const float sx = x + range(-variationX, variationX), sy = y + range(-variationY, variationY);
                respawn(orb.owner, true, sx, sy, true, 0);
                auto* object = find(orb.owner);
                if (!object) break;
                const float speed = range(speedMin, speedMax), angle = range(angleMin, angleMax) * .01745329252f;
                object->vx = std::cos(angle) * speed; object->vy = std::sin(angle) * speed;
                orb.phase = 1; orb.speed = 0; orb.scale = range(orb.settings[4], orb.settings[5]);
                if (--count == 0) return true;
                break;
            }
        }
        if (matched) poolFull_ += unsigned(count);
        return matched;
    }
    void stepOrbs(float dt) {
        float heroX, heroY;
        position(hero, heroX, heroY);
        for (auto& orb : orbs_) {
            if (orb.phase == 0 || orb.phase == 4) continue;
            auto* object = find(orb.owner);
            if (!object || object->destroyed || !object->active) continue;
            if (orb.phase == 3) {
                orb.remaining -= dt;
                if (orb.remaining <= .000001f) {
                    if (orb.flags & 2) { setActive(orb.owner, false); orb.phase = 4; }
                    else { destroy(orb.owner); orb.phase = 0; }
                }
                continue;
            }
            if (orb.phase == 1 && std::hypot(object->vx, object->vy) < 2.5f) orb.phase = 2;
            if (orb.phase == 2) {
                const float dx = heroX - object->x, dy = heroY - object->y, distance = std::hypot(dx, dy);
                if (distance < .8f) {
                    orb.phase = 3; orb.remaining = .4f;
                    object->vx = object->vy = 0; object->visible = false;
                    object->changed = true; ++revision_;
                    for (auto& emitter : particles_.emitters())
                        if (childOf(emitter.owner, orb.owner)) particles_.play(emitter.owner);
                    if (orb.flags & 1) game_->heroMessage("AddMPCharge", 2);
                    continue;
                }
                orb.speed = std::min(30.f, orb.speed + orb.acceleration);
                orb.acceleration += .07f;
                object->vx = dx * (orb.speed / distance); object->vy = dy * (orb.speed / distance);
            }
            const float stretch = std::hypot(object->vx, object->vy) * orb.settings[1] * .01f;
            object->angle = std::atan2(object->vy, object->vx) * 57.2957795f;
            object->scaleX = orb.scale * std::min(1 + stretch, orb.settings[3]);
            object->scaleY = orb.scale * std::max(1 - stretch, orb.settings[2]);
            object->changed = true; ++revision_;
        }
    }
    void impactBullet(PoolBullet& bullet, Object& object, float angle) {
        bullet.phase = 1;
        bullet.impactFrame = frame_;
        bullet.remaining = bullet.settings[5];
        object.angle = angle;
        object.scaleX = object.scaleY = bullet.scale;
        object.vx = object.vy = 0;
        if (Fall* fall = fallOf(bullet.owner)) { fall->type = 1; fall->spin = 0; }
        object.clip = "Impact"; object.clipFrame = 0; ++object.clipPlays; clipsChanged_ = true;
        object.changed = true; ++revision_;
        if (bullet.audioId && !fsmAudio().play({bullet.audio, bullet.audioId}, bullet.owner,
                1.f, 1.f, false, true, object.x, object.y, true)) ++audioMisses_;
    }
    std::uint32_t lastSpawned_ = 0;  // the pooled instance the last spawn took (SpawnObjectFromGlobalPoolOverTimeV2 scale)
    // Colour variables by name (alpha only; what the HUD Blanker reads) and the EaseColor actions driving them.
    // finish: the action's finishEvent (EaseFsmAction sends it, then Finish()); nullptr for none.
    // A colour: r, g, b, a (Unity Color; opaque white is a sprite's colour before any action).
    struct Rgba { float r = 1, g = 1, b = 1, a = 1; };
    // list / count: ColorInterpolate's colours when more than two (else the ease runs from -> to).
    struct ColorEase { Slot* slot; unsigned gen; int var; Rgba from, to; float time, t; const char* finish = nullptr;
                       FsmTable::Value list{}; unsigned count = 0; };
    struct FloatEase { Slot* slot; unsigned gen; FsmTable::Value var; float from = 0, to = 0, time = 0, speed = 1, delay = 0,
                       run = 0, result = 0; int ease = 21; const char* finish = nullptr;
                       bool hasVar = false, hasSpeed = false, reverse = false, start = true, running = false, finished = false,
                       finishAct = false, finishNext = false; };
    std::vector<FloatEase> floatEases_, floatEaseScratch_;
    // EaseFsmAction's easing functions (decompiled), by EaseType: 0 easeInQuad .. 20 easeInOutCirc, 21 linear,
    // 22 spring, 23 bounce, 24-26 easeIn/Out/InOutBack, 27 elastic.
    static float easeCurve(int type, float start, float end, float v) {
        const float pi = 3.14159265f, c = 1.70158f;
        switch (type) {
        case 0: end -= start; return end * v * v + start;
        case 1: end -= start; return -end * v * (v - 2.f) + start;
        case 2: v /= .5f; end -= start; if (v < 1.f) return end / 2.f * v * v + start; v -= 1.f; return -end / 2.f * (v * (v - 2.f) - 1.f) + start;
        case 3: end -= start; return end * v * v * v + start;
        case 4: v -= 1.f; end -= start; return end * (v * v * v + 1.f) + start;
        case 5: v /= .5f; end -= start; if (v < 1.f) return end / 2.f * v * v * v + start; v -= 2.f; return end / 2.f * (v * v * v + 2.f) + start;
        case 6: end -= start; return end * v * v * v * v + start;
        case 7: v -= 1.f; end -= start; return -end * (v * v * v * v - 1.f) + start;
        case 8: v /= .5f; end -= start; if (v < 1.f) return end / 2.f * v * v * v * v + start; v -= 2.f; return -end / 2.f * (v * v * v * v - 2.f) + start;
        case 9: end -= start; return end * v * v * v * v * v + start;
        case 10: v -= 1.f; end -= start; return end * (v * v * v * v * v + 1.f) + start;
        case 11: v /= .5f; end -= start; if (v < 1.f) return end / 2.f * v * v * v * v * v + start; v -= 2.f; return end / 2.f * (v * v * v * v * v + 2.f) + start;
        case 12: end -= start; return -end * std::cos(v * (pi / 2.f)) + end + start;
        case 13: end -= start; return end * std::sin(v * (pi / 2.f)) + start;
        case 14: end -= start; return -end / 2.f * (std::cos(pi * v) - 1.f) + start;
        case 15: end -= start; return end * std::pow(2.f, 10.f * (v - 1.f)) + start;
        case 16: end -= start; return end * (-std::pow(2.f, -10.f * v) + 1.f) + start;
        case 17: v /= .5f; end -= start; if (v < 1.f) return end / 2.f * std::pow(2.f, 10.f * (v - 1.f)) + start; v -= 1.f; return end / 2.f * (-std::pow(2.f, -10.f * v) + 2.f) + start;
        case 18: end -= start; return -end * (std::sqrt(1.f - v * v) - 1.f) + start;
        case 19: v -= 1.f; end -= start; return end * std::sqrt(1.f - v * v) + start;
        case 20: v /= .5f; end -= start; if (v < 1.f) return -end / 2.f * (std::sqrt(1.f - v * v) - 1.f) + start; v -= 2.f; return end / 2.f * (std::sqrt(1.f - v * v) + 1.f) + start;
        case 21: return start + (end - start) * std::min(1.f, std::max(0.f, v));  // Mathf.Lerp clamps t
        case 22: v = std::min(1.f, std::max(0.f, v));
            v = (std::sin(v * pi * (.2f + 2.5f * v * v * v)) * std::pow(1.f - v, 2.2f) + v) * (1.f + 1.2f * (1.f - v));
            return start + (end - start) * v;
        case 23: end -= start;
            if (v < .36363637f) return end * (7.5625f * v * v) + start;
            if (v < .72727275f) { v -= .54545456f; return end * (7.5625f * v * v + .75f) + start; }
            if (double(v) < 0.9090909090909091) { v -= .8181818f; return end * (7.5625f * v * v + .9375f) + start; }
            v -= 21.f / 22.f; return end * (7.5625f * v * v + 63.f / 64.f) + start;
        case 24: end -= start; return end * v * v * ((c + 1.f) * v - c) + start;
        case 25: end -= start; v -= 1.f; return end * (v * v * ((c + 1.f) * v + c) + 1.f) + start;
        case 26: { const float n = c * 1.525f; end -= start; v /= .5f; if (v < 1.f) return end / 2.f * (v * v * ((n + 1.f) * v - n)) + start;
            v -= 2.f; return end / 2.f * (v * v * ((n + 1.f) * v + n) + 2.f) + start; }
        case 27: { end -= start; if (v == 0.f) return start; if (v == 1.f) return start + end;
            const float period = .3f, shift = period / 4.f;  // num4 == 0 -> num4 = end, num3 = num2 / 4
            return end * std::pow(2.f, -10.f * v) * std::sin((v - shift) * (pi * 2.f) / period) + end + start; }
        }
        return start;
    }
    struct Jitter { Slot* slot; unsigned gen; std::uint32_t go; FsmTable::Value p; float sx = 0, sy = 0; bool move = false;
                    bool local = false; float pc = 1, ps = 0, psx = 1, psy = 1; };  // local: ObjectJitterLocal, parent turn and scale
    // A Rigidbody2D's rotation (HRB1 section of room-objects.bin): inertia as Box2D computes it, angular damping, flags
    // 1 FreezeRotation, 2 kinematic, 4 static, 8 not simulated; w (Rigidbody2D.angularVelocity, deg/s), the torque
    // AddTorque (Force) queued for the next step, and the Box2D sleep timer. Kept apart from Object: few bodies.
    struct Body { std::uint32_t owner = 0; float inertia = 1, damping = 0, mass = 1, w = 0, torque = 0, sleep = 0; std::uint8_t flags = 0; };
    std::vector<Body> bodiesInit_, bodies_;
    std::array<RoomFsmGame::EnemyBody, 64> enemyBodies_{};
    std::array<int, 64> enemyLayers_{};  // layerOf(enemyBodies_[i].owner), filled with the list each step
    struct HitRow { unsigned frame = 0; std::uint32_t source = 0, target = 0; int type = 0, damage = 0; bool game = false; RoomFsmGame::Box box{}; };
    std::array<HitRow, 48> hitTrace_{}; unsigned hitTraced_ = 0;
    void enemyListen(Slot& s, Listener::Kind kind, int event, std::uint32_t object, const char* tag, const char* layer,
                     FsmTable::Value store) {
        if (event < 0 || (tag && *tag) || !game_) return;
        if (layer && *layer && std::strcmp(layer, "Enemies")) return;  // LayerMask.NameToLayer: only Enemies (11) here
        const int own = layerOf(object);
        if (own < 0 || !layersCollide(own, 11)) return;
        if (!s.takesDamage && !s.enemyMessage) return;
        Listener l{kind, &s, s.fsm.generation(), event, object, 0, false};
        l.enemies = true; l.enemyLayer = layer && *layer ? 11 : -1; l.store = store;
        listeners_.push_back(std::move(l));
        if (!contact(object)) contacts_.push_back({object, {}, {}});
    }
    // Trigger contacts of a trap's collider with enemy colliders, as Physics2D keeps them: a contact begins when the
    // two first overlap and lasts until they part, whatever the FSM listening to it does. Kept for every trigger object
    // that had an enemy listener in this room visit; updated once per frame (update()).
    struct Contact { std::uint32_t object; std::vector<std::uint32_t> prev, now; };
    std::vector<Contact> contacts_;
    struct EntryEvent { unsigned slot, event; };
    struct DreamDetector { std::uint32_t owner, detector; bool inside, started, subscribed; };
    struct DreamPlatform {
        std::uint32_t owner = 0, animator = 0, outer = 0, inner = 0, flags = 0;
        unsigned outerMask = 0, innerMask = 0;
        bool visible = false, outerReady = false, innerReady = false;
        Contact outerBodies{}, innerBodies{};
    };
    std::vector<DreamPlatform> dreamPlatforms_;
    struct PlatformAudio { std::uint32_t owner, flags, pathId; char asset[32]; float volume; };
    std::vector<PlatformAudio> dreamAudio_, flipAudio_;
    void playFlipAudio(std::uint32_t owner, unsigned event) {
        const auto cue = std::find_if(flipAudio_.begin(), flipAudio_.end(), [&](const PlatformAudio& record) {
            return record.owner == owner && (record.flags & ~2u) == event;
        });
        if (cue == flipAudio_.end()) return;
        float x = 0.f, y = 0.f;
        const bool positional = (cue->flags & 2u) && position(owner, x, y);
        if (!fsmAudio().play({cue->asset, cue->pathId}, owner, cue->volume, 1.f,
                             false, true, x, y, positional)) ++audioMisses_;
    }
    void showDreamPlatform(DreamPlatform& platform, bool visible) {
        if (platform.visible == visible) return;
        platform.visible = visible;
        if (auto* animator = find(platform.animator)) {
            animator->clip = visible ? "Show" : "Hide";
            animator->clipFrame = 0;
            ++animator->clipPlays; clipsChanged_ = true;
        }
        playMecanim(platform.animator, visible ? "Show" : "Hide");
        const auto cue = std::find_if(dreamAudio_.begin(), dreamAudio_.end(), [&](const PlatformAudio& record) {
            return record.owner == platform.owner && bool(record.flags & 1u) == visible;
        });
        if (cue != dreamAudio_.end()) {
            float x = 0.f, y = 0.f;
            const bool positional = (cue->flags & 2u) && position(platform.owner, x, y);
            if (!fsmAudio().play({cue->asset, cue->pathId}, platform.owner, cue->volume, range(.85f, 1.15f),
                                 false, true, x, y, positional)) ++audioMisses_;
        }
    }
    unsigned dreamTriggerMask(std::uint32_t owner) {
        if (!owner) return 0;
        const auto* trigger = find(owner);
        if (!trigger || !trigger->colliderOn || !activeInHierarchy(owner)) return 0;
        const auto box = worldBox(*trigger);
        const auto body = game_->heroBox(), interaction = game_->heroTriggerBox();
        const int layer = layerOf(owner);
        return unsigned(layersCollide(layer, 9) && overlap(box, body) && outlineTouches(*trigger, body)) |
            (unsigned(layersCollide(layer, 20) && overlap(box, interaction) && outlineTouches(*trigger, interaction)) << 1);
    }
    bool dreamBodyTransition(Contact& contact, unsigned count, bool entering) {
        if (!contact.object) return false;
        touching(contact, count);
        const auto& before = entering ? contact.prev : contact.now;
        const auto& after = entering ? contact.now : contact.prev;
        const bool changed = std::any_of(after.begin(), after.end(), [&](std::uint32_t owner) {
            return std::find(before.begin(), before.end(), owner) == before.end();
        });
        contact.prev.swap(contact.now);
        return changed;
    }
    void stepDreamPlatforms() {
        if (dreamPlatforms_.empty()) return;
        const unsigned count = game_->enemyBodies(enemyBodies_.data(), unsigned(enemyBodies_.size()));
        for (unsigned index = 0; index < count; ++index) enemyLayers_[index] = layerOf(enemyBodies_[index].owner);
        for (auto& platform : dreamPlatforms_) {
            if (!activeInHierarchy(platform.owner)) {
                platform.outerMask = platform.innerMask = 0;
                platform.outerBodies.prev.clear();
                platform.innerBodies.prev.clear();
                continue;
            }
            if (platform.flags & 1u) { showDreamPlatform(platform, true); continue; }
            const unsigned outer = dreamTriggerMask(platform.outer), inner = dreamTriggerMask(platform.inner);
            platform.outerReady |= !(platform.flags & 2u) || game_->heroInPosition();
            platform.innerReady |= !(platform.flags & 4u) || game_->heroInPosition();
            const bool enemyExited = dreamBodyTransition(platform.outerBodies, count, false);
            const bool enemyEntered = dreamBodyTransition(platform.innerBodies, count, true);
            if (platform.outerReady && ((platform.outerMask & ~outer) || enemyExited)) showDreamPlatform(platform, false);
            if (platform.innerReady && ((inner & ~platform.innerMask) || enemyEntered)) showDreamPlatform(platform, true);
            platform.outerMask = outer;
            platform.innerMask = inner;
        }
    }
    std::vector<DreamDetector> dreamDetectors_;
    bool dreamPromptSeen_ = false;
    void stepDreamDetectors() {
        for (auto& link : dreamDetectors_) {
            if (!link.started && activeInHierarchy(link.owner)) {
                link.started = true;
                link.subscribed = game_->playerBool("hasDreamNail");
            }
            if (!link.subscribed) continue;
            const auto* detector = find(link.detector);
            const bool inside = detector && detector->trigger && layersCollide(layerOf(link.detector), 9) &&
                heroInside(link.detector) && outlineTouches(*detector, game_->heroBox());
            const bool entered = inside && !link.inside;
            link.inside = inside;
            if (entered && !dreamPromptSeen_) {
                dreamPromptSeen_ = true;
                game_->setPlayerBool("seenDreamNailPrompt", true);
                broadcast("REMINDER DREAM NAIL");
            }
        }
    }
    struct EntryTrigger { Contact contact; unsigned first, count; bool heroInside; };
    std::vector<EntryEvent> entryEvents_;
    std::vector<EntryTrigger> entryTriggers_;
    struct KillEvent { std::uint32_t owner, receiver, slot; std::string name; bool dispatching; };
    struct EventRegistration { std::uint32_t owner; std::string event; };
    std::vector<EventRegistration> eventRegisters_;
    std::vector<KillEvent> killEvents_;
    void sendKillEvent(const char* name) {
        auto event = std::lower_bound(killEvents_.begin(), killEvents_.end(), name,
            [](const KillEvent& record, const char* text) { return record.name < text; });
        for (; event != killEvents_.end() && event->name == name; ++event) {
            if (event->dispatching) continue;
            event->dispatching = true;
            if (event->slot == 0xffffffffu) sendTo(event->receiver, name);
            else if (event->slot < slots_.size()) {
                auto& slot = *slots_[event->slot];
                if (slot.started && runnable(slot)) slot.fsm.send(name);
            }
            if (activeInHierarchy(event->owner)) {
                RoomFsmGame::Hit hit;
                hit.attackType = 1;
                hit.damage = 9999;
                hit.ignoreInvulnerable = true;
                hit.magnitude = 0.f;
                if (!game_->hitObject(event->owner, hit)) tableHit(event->owner, hit);
            }
            event->dispatching = false;
        }
    }
    void stepEntryTriggers() {
        if (entryTriggers_.empty()) return;
        const unsigned count = game_->enemyBodies(enemyBodies_.data(), unsigned(enemyBodies_.size()));
        for (unsigned index = 0; index < count; ++index) enemyLayers_[index] = layerOf(enemyBodies_[index].owner);
        const auto bounds = game_->heroBox();
        for (auto& entry : entryTriggers_) {
            auto& contact = entry.contact;
            const auto* object = find(contact.object);
            const bool enabled = object && object->trigger && object->colliderOn && activeInHierarchy(contact.object);
            const bool inside = enabled && game_->heroInPosition() && layersCollide(layerOf(contact.object), 9) &&
                overlap(bounds, worldBox(*object)) && outlineTouches(*object, bounds);
            unsigned entered = inside && !entry.heroInside;
            entry.heroInside = inside;
            if (enabled) touching(contact, count);
            else contact.now.clear();
            for (auto owner : contact.now)
                if (std::find(contact.prev.begin(), contact.prev.end(), owner) == contact.prev.end()) ++entered;
            contact.prev.swap(contact.now);
            for (unsigned hit = 0; hit < entered; ++hit) {
                for (unsigned index = entry.first; index < entry.first + entry.count; ++index) {
                    const auto& event = entryEvents_[index];
                    auto& slot = *slots_[event.slot];
                    if (slot.started && runnable(slot)) slot.fsm.sendId(int(event.event));
                }
            }
        }
    }
    struct MsgTrigger { std::uint32_t object; const char* event; };
    std::vector<MsgTrigger> msgTriggers_;
    // HRP1: world outline (x, y pairs in outlinePoints_) at the exported pose; it follows the object's move since.
    struct Outline { std::uint32_t owner; unsigned first, count; };
    // HRK1: world radius of each circle collider; circles_ is this visit's copy (SetCircleColliderRadius changes it).
    struct Circle { std::uint32_t owner; float r; };
    std::vector<Circle> circlesInit_, circles_;
    Circle* circleOf(std::uint32_t owner) {
        auto it = std::lower_bound(circles_.begin(), circles_.end(), owner, [](const Circle& c, std::uint32_t o) { return c.owner < o; });
        return it != circles_.end() && it->owner == owner ? &*it : nullptr;
    }
    // A circle (centred on its object's world box, the circle's AABB) against a box: the nearest box point within r +
    // skin. Box2D gives the box's polygon a 0.01 skin; the circle has none.
    bool circleTouches(const Object& t, float r, const RoomFsmGame::Box& b) const {
        const auto w = worldBox(t);
        const float cx = (w.left + w.right) * .5f, cy = (w.bottom + w.top) * .5f;
        const float nx = std::clamp(cx, b.left, b.right) - cx, ny = std::clamp(cy, b.bottom, b.top) - cy, k = r + .01f;
        return nx * nx + ny * ny <= k * k;
    }
    std::vector<Outline> outlines_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> extraColliders_;  // HRX1 (owner, collider), sorted
    // Components and tags FSMs ask about (HRC1): flags 1 BoxCollider2D, 2 RestBenchTilt, 4 DontClinkGates; tag is m_Tag.
    struct Comp { std::uint32_t owner = 0; std::uint16_t tag = 0; std::uint8_t flags = 0; float ox = 0, oy = 0; };
    std::vector<Comp> comps_;
    struct Lifecycle { std::uint32_t owner, animator; unsigned firstTarget, targets; std::uint16_t flags; };
    struct FsmActivator {
        std::uint32_t owner = 0;
        bool staggered = false, active = false;
        unsigned next = 0;
        std::vector<unsigned> slots;
    };
    std::vector<Lifecycle> lifecycle_;
    std::vector<FsmActivator> fsmActivators_;
    std::vector<std::uint32_t> awakenTargets_;
    struct ParticleLifecycle {
        std::uint32_t owner;
        EnemyParticles::Emitter* emitter;
        bool recycle, activated = false;
    };
    std::vector<ParticleLifecycle> particleLifecycle_;
    std::vector<std::uint32_t> boundsLifecycle_;
    struct WalkArea { std::uint32_t owner; bool inside; };
    std::vector<WalkArea> walkAreas_;
    struct ConveyorZone { std::uint32_t owner; std::uint16_t flags; float speed, overrideSpeed; bool inside; };
    std::vector<ConveyorZone> conveyorZones_;
    struct ConveyorPassenger {
        std::uint32_t owner;
        float speed = 0;
        std::vector<std::uint32_t> contacts, next;
    };
    std::vector<ConveyorPassenger> conveyorPassengers_;
    struct SlopePlatform {
        std::uint32_t owner;
        std::array<float, 4> profile;
        int fixture = -1;
        float authoredY = 0.f, fixtureOffset = 0.f;
    };
    std::vector<SlopePlatform> slopePlatforms_;
    enum class DropPhase { Unstarted, Idle, Delay, Drop, Down, Raise };
    struct DropPlatform {
        std::uint32_t owner, animator, collider, strike, path;
        std::array<std::array<char, 32>, 3> clips;
        DropPhase phase;
        float remaining;
        bool wasOnTop;
    };
    std::vector<DropPlatform> dropPlatforms_;
    enum class FlipPhase { Start, Idle, Glimmer, Shake, DownFirst, DownSecond, Down, UpFirst, UpSecond };
    struct FlipPlatform {
        std::uint32_t owner, animator, strike, top, bottom, crystal, crystalHit;
        FlipPhase phase = FlipPhase::Start;
        float remaining = 0.f;
        bool wasTouching = false;
        std::uint32_t nailSerial = 0;
    };
    std::vector<FlipPlatform> flipPlatforms_;
    struct BridgePart {
        std::uint32_t owner, animator, fenceAnim, fenceRenderer, source, fenceSource;
        float riseAt = 0.f, bakedZ = 0.f;
        unsigned phase = 0;
        bool hasDepth = false;
    };
    struct Bridge {
        std::uint32_t owner, collider;
        std::array<char, 32> key;
        std::vector<BridgePart> sections;
        char soundAsset[32]{};
        std::uint32_t soundPath = 0;
        float soundVolume = 0.f, soundPitchMin = 1.f, soundPitchMax = 1.f;
        bool soundPositional = false;
        float elapsed = 0.f;
        std::size_t pending = 0;
        bool activated = false, opening = false, roaring = false;
    };
    std::vector<Bridge> bridges_;
    void playBridgeClip(std::uint32_t owner, const char* clip) {
        auto& object = *find(owner);
        object.clip = clip;
        object.clipFrame = 0;
        ++object.clipPlays; clipsChanged_ = true;
    }
    void showBridgeFence(const BridgePart& section, const char* clip) {
        find(section.fenceRenderer)->visible = true;
        ++revision_;
        playBridgeClip(section.fenceAnim, clip);
    }
    void setBridgeCollider(const Bridge& bridge, bool enabled) {
        auto& object = *find(bridge.collider);
        object.colliderOn = enabled;
        object.changed = true;
        ++revision_;
    }
    void playComponentSource(std::uint32_t owner) {
        if (const auto* clip = source(owner)) {
            float x = 0.f, y = 0.f;
            const bool positional = position(owner, x, y);
            fsmAudio().stop(owner);
            if (!fsmAudio().play({clip->asset, clip->pathId}, owner, clip->volume, 1.f,
                                 clip->loop, false, x, y, positional)) ++audioMisses_;
        }
    }
    struct ComponentStrike { std::uint32_t owner; std::array<float, 3> offset; };
    std::vector<ComponentStrike> componentStrikes_;
    void playComponentStrike(const Object& object) {
        const auto record = std::lower_bound(componentStrikes_.begin(), componentStrikes_.end(), object.owner,
            [](const ComponentStrike& strike, std::uint32_t owner) { return strike.owner < owner; });
        if (record != componentStrikes_.end() && record->owner == object.owner)
            game_->componentNailStrike(object.x + record->offset[0], object.y + record->offset[1], record->offset[2]);
    }
    void setBridgeDepth(const BridgePart& section, float z) {
        if (!section.hasDepth) return;
        const float delta = z - section.bakedZ;
        for (const auto owner : {section.animator, section.fenceAnim, section.fenceRenderer})
            find(owner)->drawDepthOffset = delta;
    }
    void startBridges() {
        if (bridgeRoarLocked()) game_->bridgeRumble(false);
        for (auto& bridge : bridges_) {
            if (bridge.roaring && source(bridge.owner)) fsmAudio().stop(bridge.owner);
            bridge.activated = game_->playerBool(bridge.key.data());
            bridge.pending = 0;
            bridge.opening = bridge.roaring = false;
            bridge.elapsed = 0.f;
            setBridgeCollider(bridge, bridge.activated);
            if (bridge.activated) playBridgeClip(bridge.owner, "Lever Activated");
            for (auto& section : bridge.sections) {
                section.phase = 0;
                setBridgeDepth(section, bridge.activated ? .001f : .036f);
                if (!bridge.activated) continue;
                playBridgeClip(section.animator, "Bridge Activated");
                showBridgeFence(section, "Fence Activated");
            }
        }
    }
    void stepBridges() {
        for (auto& bridge : bridges_) {
            if (!bridge.activated) {
                auto& lever = *find(bridge.owner);
                if (!activeInHierarchy(bridge.owner) || !lever.colliderOn || !lever.trigger ||
                    !game_->nailOverlapSerial(worldBox(lever))) continue;
                bridge.activated = bridge.opening = true;
                bridge.pending = bridge.sections.size();
                game_->setPlayerBool(bridge.key.data(), true);
                playComponentStrike(lever);
                if (bridge.soundPath && !fsmAudio().play({bridge.soundAsset, bridge.soundPath}, bridge.owner,
                        bridge.soundVolume, range(bridge.soundPitchMin, bridge.soundPitchMax), false, true,
                        lever.x, lever.y, bridge.soundPositional)) ++audioMisses_;
                game_->enemyDeathFreeze();
                game_->cameraParentEvent("EnemyKillShake");
                playBridgeClip(bridge.owner, "Lever Hit");
                setBridgeCollider(bridge, true);
                for (auto& section : bridge.sections) {
                    const auto& pivot = *find(section.owner);
                    section.riseAt = .35f + .1f * std::hypot(pivot.x - lever.x, pivot.y - lever.y);
                }
            } else if (bridge.pending || bridge.opening) {
                bridge.elapsed += fixedStep;
                if (bridge.opening && !bridge.roaring && bridge.elapsed >= .1f) {
                    const bool alreadyRoaring = bridgeRoarLocked();
                    bridge.roaring = true;
                    if (!alreadyRoaring) game_->bridgeRumble(true);
                    playComponentSource(bridge.owner);
                }
                if (bridge.opening && bridge.elapsed >= 3.35f) {
                    bridge.opening = bridge.roaring = false;
                    if (source(bridge.owner)) fsmAudio().stop(bridge.owner);
                    if (!bridgeRoarLocked()) game_->bridgeRumble(false);
                }
                for (auto& section : bridge.sections) {
                    if (section.phase == 0 && bridge.elapsed >= section.riseAt) {
                        section.phase = 1;
                        setBridgeDepth(section, .001f);
                        playBridgeClip(section.animator, "Bridge Rise");
                        playComponentSource(section.source);
                    } else if (section.phase == 1 && bridge.elapsed >= section.riseAt + 2.5f) {
                        section.phase = 2;
                        --bridge.pending;
                        showBridgeFence(section, "Fence Rise");
                        playComponentSource(section.fenceSource);
                    }
                }
            }
        }
    }
    struct CentipedeSection { std::uint32_t owner; bool left = false; };
    struct Centipede {
        std::uint32_t owner, entry, exit, entryDust, exitDust;
        float speed, wait, dx, dy, entryX, entryY, exitDot, elapsed;
        bool started, burrowing;
        float audioVolume = 0.f, audioPitch = 1.f;
        std::int32_t damage;
        unsigned hazard;
        bool shadow, highBounce;
        std::uint32_t pogoSerial;
        std::vector<CentipedeSection> sections;
    };
    std::vector<Centipede> centipedes_;
    void stepCentipedes() {
        const auto visibility = [&](Object& object, bool visible) {
            if (object.visible == visible) return;
            object.visible = visible;
            ++revision_;
        };
        for (auto& actor : centipedes_) {
            if (!activeInHierarchy(actor.owner)) continue;
            auto& head = *find(actor.owner);
            const auto project = [&](float x, float y) { return x * actor.dx + y * actor.dy; };
            if (!actor.started) {
                const float radians = head.angle * .017453292519943295f;
                actor.dx = std::cos(radians);
                actor.dy = std::sin(radians);
                const auto* entry = find(actor.entry);
                const auto* exit = find(actor.exit);
                actor.entryX = entry ? entry->x : head.x - actor.dx * 12.f;
                actor.entryY = entry ? entry->y : head.y - actor.dy * 12.f;
                actor.exitDot = exit ? project(exit->x, exit->y) : project(head.x, head.y) + 6.f;
                const auto attachDustToMarker = [&](std::uint32_t id, const Object* marker) {
                    if (auto* dust = find(id)) {
                        if (dust->parent) animHierarchyDirty_ = true;
                        dust->parent = 0;
                        dust->parentIndex = -1;
                        noteParent(std::size_t(findIndex(dust->owner)));
                        if (marker) { dust->x = marker->x; dust->y = marker->y; }
                    }
                };
                attachDustToMarker(actor.entryDust, entry);
                attachDustToMarker(actor.exitDust, exit);
                particles_.play(actor.entryDust);
                particles_.stop(actor.exitDust);
                visibility(head, true);
                actor.started = true;
            }
            const float oldX = head.x, oldY = head.y;
            head.x += actor.dx * actor.speed * fixedStep;
            head.y += actor.dy * actor.speed * fixedStep;
            if (!actor.burrowing && project(head.x, head.y) > actor.exitDot) {
                actor.burrowing = true;
                actor.elapsed = 0.f;
                particles_.play(actor.exitDust);
                visibility(head, false);
            } else if (actor.burrowing && (actor.elapsed += fixedStep) > actor.wait) {
                actor.burrowing = false;
                head.x = actor.entryX - actor.dx * 2.6f;
                head.y = actor.entryY - actor.dy * 2.6f;
                actor.audioVolume = 0.f;
                particles_.play(actor.entryDust);
                particles_.stop(actor.exitDust);
                visibility(head, true);
            }
            if (head.collider && !(head.flags & 128)) {
                const float dx = head.x - oldX, dy = head.y - oldY;
                head.box.left += dx; head.box.right += dx;
                head.box.bottom += dy; head.box.top += dy;
            }
            actor.audioVolume = std::min(1.f, actor.audioVolume + fixedStep * 1.5f);
            if (actor.highBounce && head.colliderOn && head.collider) {
                const auto serial = game_->downwardNailOverlapSerial(worldBox(head));
                if (serial && serial != actor.pogoSerial) {
                    actor.pogoSerial = serial;
                    game_->highNailBounce();
                }
            }
            const int damage = head.damageHero >= 0 ? head.damageHero : actor.damage;
            if (actor.hazard && damage > 0 && head.colliderOn && head.collider) {
                const auto hero = game_->heroBox();
                if (overlap(hero, worldBox(head)) && outlineTouches(head, hero))
                    game_->contactDamage(damage, actor.hazard, head.x, actor.shadow);
            }
            const float entryDot = project(actor.entryX, actor.entryY);
            for (auto& section : actor.sections) {
                auto& object = *find(section.owner);
                object.x += head.x - oldX;
                object.y += head.y - oldY;
                const float along = project(object.x, object.y);
                if (!section.left && along > actor.exitDot) {
                    section.left = true;
                    visibility(object, false);
                } else if (section.left && along > entryDot - 1.75f && along < actor.exitDot) {
                    section.left = false;
                    visibility(object, true);
                }
            }
        }
    }
    void stepFlipPlatforms() {
        for (auto& flip : flipPlatforms_) {
            if (!activeInHierarchy(flip.owner)) continue;
            auto* animator = find(flip.animator);
            const auto play = [&](FlipPhase phase, const char* clip, float wait = -1.f) {
                animator->clip = clip;
                animator->clipFrame = 0;
                ++animator->clipPlays; clipsChanged_ = true;
                flip.phase = phase;
                flip.remaining = wait >= 0.f ? wait : game_->clipCompletionSeconds(flip.animator, clip, 0);
                if (flip.remaining < 0.f) flip.remaining = game_->clipSeconds(flip.animator, clip);
            };
            const auto* fixture = find(flip.owner);
            const bool touching = fixture->solid() && game_->heroTouchesTerrain(fixture->collider);
            const bool entered = touching && !flip.wasTouching;
            flip.wasTouching = touching;
            if (entered && (flip.phase == FlipPhase::Start || flip.phase == FlipPhase::Idle || flip.phase == FlipPhase::Glimmer)) {
                if (flip.strike) setActive(flip.strike, true);
                playFlipAudio(flip.owner, 0);
                play(FlipPhase::Shake, "Shake Up", .5f);
                continue;
            }
            if (flip.phase == FlipPhase::Shake) animator->x = animator->initialX + range(-.1f, .1f);
            const auto nailSerial = [&] {
                const auto* spikes = find(flip.top);
                return spikes && activeInHierarchy(flip.top) && spikes->colliderOn && spikes->trigger
                    ? game_->nailOverlapSerial(worldBox(*spikes)) : 0u;
            };
            if (flip.phase == FlipPhase::Down) {
                const auto serial = nailSerial();
                if (serial && serial != flip.nailSerial) {
                    playComponentStrike(*find(flip.owner));
                    particles_.play(flip.crystalHit);
                    game_->cameraParentEvent("EnemyKillShake");
                    playFlipAudio(flip.owner, 4);
                    playFlipAudio(flip.owner, 1);
                    play(FlipPhase::UpFirst, "Flip Up 1N");
                    continue;
                }
                flip.nailSerial = serial;
            }
            flip.remaining -= fixedStep;
            if (flip.remaining > 1e-5f) continue;
            switch (flip.phase) {
                case FlipPhase::Start:
                case FlipPhase::Glimmer: play(FlipPhase::Idle, "Idle Up", range(2.f, 5.f)); break;
                case FlipPhase::Idle: play(FlipPhase::Glimmer, "Glimmer Up", game_->clipSeconds(flip.animator, "Glimmer Up")); break;
                case FlipPhase::Shake:
                    animator->x = animator->initialX;
                    particles_.play(flip.crystal);
                    play(FlipPhase::DownFirst, "Flip Down 1"); break;
                case FlipPhase::DownFirst:
                    particles_.stop(flip.crystal);
                    play(FlipPhase::DownSecond, "Flip Down 2"); break;
                case FlipPhase::DownSecond:
                    if (flip.top) setActive(flip.top, true);
                    if (flip.bottom) setActive(flip.bottom, false);
                    flip.nailSerial = nailSerial();
                    play(FlipPhase::Down, "Idle Down", 4.f); break;
                case FlipPhase::Down: playFlipAudio(flip.owner, 1); play(FlipPhase::UpFirst, "Flip Up 1"); break;
                case FlipPhase::UpFirst: play(FlipPhase::UpSecond, "Flip Up 2"); break;
                case FlipPhase::UpSecond:
                    if (flip.top) setActive(flip.top, false);
                    if (flip.bottom) setActive(flip.bottom, true);
                    play(FlipPhase::Idle, "Idle Up", range(2.f, 5.f)); break;
            }
        }
    }
    struct LiftPlatform {
        std::uint32_t owner, first, second;
        unsigned tick = 0;
        bool wasHit = false;
    };
    std::vector<LiftPlatform> liftPlatforms_;
    void stepLiftPlatforms() {
        for (auto& lift : liftPlatforms_) {
            const auto* fixture = find(lift.owner);
            if (!activeInHierarchy(lift.owner)) continue;
            const bool hit = fixture->solid() && game_->heroHitsLift(fixture->collider);
            const bool entered = hit && !lift.wasHit;
            lift.wasHit = hit;
            if (!lift.tick && !entered) continue;
            constexpr unsigned half = 6;
            const unsigned displacement = lift.tick <= half ? lift.tick : 2 * half - lift.tick;
            const float distance = float(displacement) * fixedStep * .75f;
            auto* first = find(lift.first);
            auto* second = find(lift.second);
            first->y = first->initialY - distance;
            second->y = second->initialY - distance;
            lift.tick = lift.tick == 2 * half ? 0 : lift.tick + 1;
        }
    }
    void setDropCollider(const DropPlatform& platform, bool enabled) {
        if (auto* object = find(platform.collider); object && object->colliderOn != enabled) {
            object->colliderOn = enabled;
            object->changed = true;
            ++revision_;
        }
    }
    float playDropClip(const DropPlatform& platform, unsigned clip) {
        const char* name = platform.clips[clip].data();
        auto* animator = find(platform.animator);
        animator->clip = name;
        animator->clipFrame = 0;
        ++animator->clipPlays; clipsChanged_ = true;
        return game_->clipCompletionSeconds(platform.animator, name, 0);
    }
    void stepDropPlatforms() {
        for (auto& platform : dropPlatforms_) {
            if (!activeInHierarchy(platform.owner)) continue;
            if (platform.phase == DropPhase::Unstarted) {
                playDropClip(platform, 0);
                setDropCollider(platform, true);
                platform.phase = DropPhase::Idle;
            }
            if (platform.phase == DropPhase::Idle) {
                const bool onTop = solidInHierarchy(*find(platform.collider)) && game_->heroOnTerrain(platform.path);
                if (onTop && !platform.wasOnTop) {
                    if (platform.strike) setActive(platform.strike, true);
                    platform.phase = DropPhase::Delay;
                    platform.remaining = .7f;
                }
                platform.wasOnTop = onTop;
                continue;
            }
            platform.remaining -= fixedStep;
            if (platform.remaining > 1e-5f) continue;
            switch (platform.phase) {
                case DropPhase::Delay:
                    setDropCollider(platform, false);
                    platform.phase = DropPhase::Drop;
                    platform.remaining = playDropClip(platform, 1);
                    break;
                case DropPhase::Drop:
                    platform.phase = DropPhase::Down;
                    platform.remaining = 1.5f;
                    break;
                case DropPhase::Down:
                    platform.phase = DropPhase::Raise;
                    platform.remaining = playDropClip(platform, 2);
                    break;
                case DropPhase::Raise:
                    playDropClip(platform, 0);
                    setDropCollider(platform, true);
                    platform.phase = DropPhase::Idle;
                    platform.wasOnTop = false;
                    break;
                default: break;
            }
        }
    }
    void stepSlopePlatforms() {
        if (slopePlatforms_.empty()) return;
        const auto bounds = game_->heroBox();
        const float heroX = (bounds.left + bounds.right) * .5f;
        for (auto& slope : slopePlatforms_) {
            auto* object = find(slope.owner);
            if (!object || !activeInHierarchy(slope.owner)) continue;
            const auto& profile = slope.profile;
            const float time = std::clamp((heroX - profile[0]) / (profile[1] - profile[0]), 0.f, 1.f);
            const float height = profile[2] + time * (profile[3] - profile[2]);
            object->y = height;
            const float offset = height - slope.authoredY;
            if (slope.fixture >= 0 && offset != slope.fixtureOffset) {
                game_->moveSlopeCollider(unsigned(slope.fixture), offset - slope.fixtureOffset);
                slope.fixtureOffset = offset;
            }
        }
    }
    void stepConveyorPassengers(float dt) {
        if (conveyorZones_.empty()) return;
        for (auto& passenger : conveyorPassengers_) {
            auto* object = find(passenger.owner);
            if (!object || !object->colliderOn || !activeInHierarchy(passenger.owner)) {
                passenger.contacts.clear();
                passenger.speed = 0;
                continue;
            }
            auto bounds = worldBox(*object);
            if (!(object->flags & 128)) {
                const float dx = object->x - object->initialX, dy = object->y - object->initialY;
                bounds.left += dx; bounds.right += dx; bounds.bottom += dy; bounds.top += dy;
            }
            passenger.next.clear();
            for (const auto& zone : conveyorZones_) {
                if (!(zone.flags & 1024) || !game_->heroInPosition()) continue;
                const auto* trigger = find(zone.owner);
                if (trigger && trigger->trigger && trigger->colliderOn && activeInHierarchy(zone.owner) &&
                    layersCollide(layerOf(zone.owner), layerOf(passenger.owner)) &&
                    overlap(bounds, worldBox(*trigger)) && outlineTouches(*trigger, bounds))
                    passenger.next.push_back(zone.owner);
            }
            for (const auto& zone : conveyorZones_) {
                const bool before = std::binary_search(passenger.contacts.begin(), passenger.contacts.end(), zone.owner);
                const bool now = std::binary_search(passenger.next.begin(), passenger.next.end(), zone.owner);
                if (before != now) passenger.speed = now ? zone.speed : 0.f;
            }
            passenger.contacts.swap(passenger.next);
            if (passenger.speed != 0) {
                object->x += passenger.speed * dt;
                object->changed = true;
                ++revision_;
            }
        }
    }
    float conveyorSpeed_ = 0;
    void stepConveyorZones() {
        if (conveyorZones_.empty()) return;
        const auto bounds = game_->heroBox();
        bool insideZone = false, onBelt = false, changed = false;
        float verticalSpeed = 0;
        for (auto& zone : conveyorZones_) {
            const auto* trigger = find(zone.owner);
            const bool belt = (zone.flags & 4096) != 0;
            const bool inside = trigger && trigger->colliderOn && activeInHierarchy(zone.owner) &&
                (belt ? game_->heroTouchesTerrain(trigger->collider) :
                    trigger->trigger && (!(zone.flags & 1024) || game_->heroInPosition()) &&
                    overlap(bounds, worldBox(*trigger)) && outlineTouches(*trigger, bounds));
            const bool vertical = (zone.flags & 8192) != 0;
            if (inside && vertical) verticalSpeed = zone.speed;
            if (inside && !vertical && (zone.flags & 1024)) insideZone = true;
            if (inside && !vertical && belt) onBelt = true;
            if (inside == zone.inside) continue;
            zone.inside = inside; changed = true;
            if (!inside) continue;
            if (!vertical && (zone.flags & 5120)) conveyorSpeed_ = zone.speed;
            if (zone.flags & 2048) conveyorSpeed_ = zone.overrideSpeed;
        }
        if (changed) {
            game_->setHeroConveyorZone(insideZone, conveyorSpeed_);
            game_->setHeroConveyorBelt(onBelt);
            game_->setHeroVerticalConveyor(verticalSpeed);
        }
    }
    void stepWalkAreas() {
        if (walkAreas_.empty()) return;
        const auto heroBounds = game_->heroBox();
        for (auto& area : walkAreas_) {
            const auto* trigger = find(area.owner);
            const bool inside = trigger && trigger->trigger && trigger->colliderOn &&
                activeInHierarchy(area.owner) && overlap(heroBounds, worldBox(*trigger)) &&
                outlineTouches(*trigger, heroBounds);
            if (inside == area.inside) continue;
            area.inside = inside;
            game_->setHeroWalkZone(inside);
        }
    }
    struct AnimationLifecycle {
        std::uint32_t owner, animator, plays = 0;
        float remaining = -1.f;
        bool active = false;
    };
    std::vector<AnimationLifecycle> animationLifecycle_;
    void updateAnimationLifecycle(float dt) {
        for (auto& entry : animationLifecycle_) {
            auto* object = find(entry.animator);
            if (!object || !activeInHierarchy(entry.owner)) { entry.active = false; continue; }
            if (!entry.active) {
                entry.active = true;
                object->clipFrame = 0;
                ++object->clipPlays; clipsChanged_ = true;
            }
            if (entry.plays != object->clipPlays) {
                entry.plays = object->clipPlays;
                entry.remaining = game_->clipCompletionSeconds(entry.animator, object->clip.c_str(), object->clipFrame);
            } else if (entry.remaining >= 0 && !object->clipPaused) {
                entry.remaining = std::max(0.f, entry.remaining - dt);
            }
            if (entry.remaining == 0) {
                entry.active = false;
                deactivateLifecycle(entry.owner);
            }
        }
    }
    void deactivateLifecycle(std::uint32_t owner) {
        setActive(owner, false);
        for (auto& object : objects_) {
            if (object.collider && childOf(object.owner, owner)) object.changed = true;
        }
    }
    // Rigidbody2D fall of level objects with a body (HRG1): gravity, terrain contact, friction and ObjectBounce.
    std::vector<unsigned> rubble_;
    struct Fall { std::uint32_t owner = 0; float gravity = 1, bounce = 0, threshold = 1; std::uint8_t type = 0, flags = 0, type0 = 0;
                  float spin = 0, angularDrag = 0, freeDamping = -1;  // colliderless SoulOrb: HRPO damping
                  bool awake = false, touching = false, grounded = false, bounceStopped = false; int steps = 0; float lastX = 0, lastY = 0, dirX = 0, dirY = 0, speed = 0, rest = 0;
                  unsigned firstKid = 0, kids = 0;
                  int rubbleTicks = 0; bool rubbleInside = false, rubbleEnded = false; };
    std::vector<Fall> falls_;
    std::vector<std::uint32_t> fallKids_;
    std::vector<std::uint32_t> terrainEnter_;  // bodies whose fall touched the terrain this step
    // RayCast2d against room-table colliders on the layers in bits (and the hero box for layer 9): the nearest entry
    // into an enabled collider's world box within reach. Triggers count (Physics2DSettings m_QueriesHitTriggers true); a
    // box the ray starts inside is skipped (m_QueriesStartInColliders false). The normal is the entered face's.
    bool objectRay(float x, float y, float ux, float uy, float reach, std::uint32_t bits, float& dist, std::uint32_t& go,
                   float& nx, float& ny) {
        bool any = false; dist = reach;
        // Layers that occur among the room's colliders, worked out once per visit: a mask none of them is on (the
        // crystal beam's Orbit Shield, with no Dreamshield here) skips the scan.
        if (!layerBitsReady_) {
            layerBits_ = 0; layerBitsReady_ = true;
            for (const auto& o : objects_) if (o.flags & 16) { const int l = layerOf(o.owner); if (l >= 0 && l <= 31) layerBits_ |= 1u << unsigned(l); }
        }
        const auto test = [&](const RoomFsmGame::Box& b, std::uint32_t who) {
            if (x > b.left && x < b.right && y > b.bottom && y < b.top) return;
            float t0 = 0, t1 = dist, ex = 0, ey = 0;
            const float pos[2] = {x, y}, dir[2] = {ux, uy}, lo[2] = {b.left, b.bottom}, hi[2] = {b.right, b.top};
            for (int k = 0; k < 2; ++k) {
                if (std::fabs(dir[k]) < 1e-8f) { if (pos[k] < lo[k] || pos[k] > hi[k]) return; continue; }
                float ta = (lo[k] - pos[k]) / dir[k], tb = (hi[k] - pos[k]) / dir[k], n = -1;
                if (ta > tb) { std::swap(ta, tb); n = 1; }
                if (ta > t0) { t0 = ta; ex = k == 0 ? n : 0; ey = k == 1 ? n : 0; }
                if (tb < t1) t1 = tb;
                if (t0 > t1) return;
            }
            if (t0 > dist) return;
            any = true; dist = t0; go = who; nx = ex; ny = ey;
        };
        if (bits & layerBits_) for (const auto& o : objects_) {
            if (!(o.flags & 16) || !o.solid()) continue;
            const int l = layerOf(o.owner);
            if (l < 0 || l > 31 || !((bits >> unsigned(l)) & 1u) || !activeInHierarchy(o.owner)) continue;
            test(worldBox(o), o.owner);
        }
        if ((bits & 512u) && game_) test(game_->heroBox(), hero);
        return any;
    }
    std::uint32_t layerBits_ = 0; bool layerBitsReady_ = false;  // objectRay
    struct TwoColliders { std::uint32_t owner = 0; bool box = false, circle = false; };
    struct BoxSwitch { std::uint32_t owner = 0; const Slot* slot = nullptr; unsigned generation = 0; };
    std::vector<TwoColliders> twoColliders_;
    BoxSwitch boxSwitch_;
    TwoColliders* twoCollidersOf(std::uint32_t owner) {
        for (auto& t : twoColliders_) if (t.owner == owner) return &t;
        return nullptr;
    }
    Fall* fallOf(std::uint32_t owner) {
        auto it = std::lower_bound(falls_.begin(), falls_.end(), owner, [](const Fall& b, std::uint32_t o) { return b.owner < o; });
        return it != falls_.end() && it->owner == owner ? &*it : nullptr;
    }
    // Room entry: bodies take their serialized gravityScale. A dynamic Rigidbody2D starts awake (Unity's default
    // sleeping mode StartAwake), so a body authored above the ground falls and settles before it sleeps (Deepnest_26b's
    // Shiny Item sits 3 units above the floor and lands where the hero reaches its Inspect Region); a body already
    // resting sleeps after .5 s.
    void resetFalls() {
        fallKids_.clear();
        corpseRuns_.clear();
        rubble_.clear();
        // Which falling bodies each object hangs under, found from the object upwards: asking every object for every
        // body (childOf) took 1.3 s of a room change on a PSP-1000. Same order as before: by body, then by row.
        std::vector<std::pair<std::uint16_t, std::uint32_t>> kids;
        ensureParents();
        std::vector<std::uint16_t> fallRow(objects_.size(), 0xffff);
        std::vector<std::uint16_t> searched;  // no row of its own, or a second record of one object
        for (std::size_t n = 0; n < falls_.size(); ++n) {
            if (falls_[n].type != 0) continue;
            const int row = falls_[n].owner && resolvedOwner(falls_[n].owner) == falls_[n].owner ? findIndex(falls_[n].owner) : -1;
            if (row >= 0 && fallRow[std::size_t(row)] == 0xffff) fallRow[std::size_t(row)] = std::uint16_t(n);
            else searched.push_back(std::uint16_t(n));
        }
        for (std::size_t i = 0; i < objects_.size(); ++i) {
            if (!objects_[i].parent) continue;
            const auto owner = objects_[i].owner;
            bool loose = false; std::size_t at = i;
            const auto first = kids.size();
            for (int depth = 0; depth < 64; ++depth) {
                const auto up = up_[at];
                if (up == noParent) break;
                if (up == looseParent) { loose = true; break; }
                if (fallRow[up] != 0xffff) kids.push_back({fallRow[up], owner});
                at = up;
            }
            if (loose) {
                kids.resize(first);
                for (std::size_t n = 0; n < falls_.size(); ++n)
                    if (falls_[n].type == 0 && childOf(owner, falls_[n].owner)) kids.push_back({std::uint16_t(n), owner});
            } else for (const auto n : searched) if (childOf(owner, falls_[n].owner)) kids.push_back({n, owner});
        }
        std::stable_sort(kids.begin(), kids.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::size_t kid = 0;
        for (auto& b : falls_) {
            b.rubbleTicks = 0; b.rubbleInside = b.rubbleEnded = false;
            if (b.flags & 4) rubble_.push_back(unsigned(&b - falls_.data()));
            b.firstKid = unsigned(fallKids_.size());
            for (; kid < kids.size() && kids[kid].first == unsigned(&b - falls_.data()); ++kid) fallKids_.push_back(kids[kid].second);
            b.kids = unsigned(fallKids_.size()) - b.firstKid;
            b.touching = b.bounceStopped = false; b.steps = 0; b.speed = b.rest = 0;
            Object* o = find(b.owner);
            if (o) o->gravity = b.gravity;
            b.awake = b.type == 0 && o && b.gravity != 0;
            if (b.awake) { b.lastX = o->x; b.lastY = o->y; }
        }
    }
    void endRubble(std::uint32_t owner) {
        auto* record = fallOf(owner);
        if (record && (record->flags & 4) && !record->rubbleEnded && !record->rubbleTicks) record->rubbleTicks = 250;
    }
    void stepRubble() {
        if (rubble_.empty()) return;
        const auto bounds = game_->heroTriggerBox();
        constexpr int heroBoxLayer = 20;
        for (auto index : rubble_) {
            auto& record = falls_[index];
            if (record.rubbleEnded) continue;
            auto* object = find(record.owner);
            if (!object) continue;
            if (record.rubbleTicks && !--record.rubbleTicks) {
                record.rubbleEnded = true;
                object->vx = object->vy = 0.f;
                object->colliderOn = false;
                object->changed = true;
                if (auto* physics = body(record.owner)) physics->flags |= 2;
                ++revision_;
                continue;
            }
            const bool inside = object->colliderOn && activeInHierarchy(record.owner) &&
                layersCollide(layerOf(record.owner), heroBoxLayer) && overlap(bounds, worldBox(*object));
            const bool entered = inside && !record.rubbleInside;
            record.rubbleInside = inside;
            if (!entered || record.type != 0) continue;
            auto* physics = body(record.owner);
            if (!physics || (physics->flags & (2 | 4 | 8))) continue;
            const float scale = fixedStep / (physics->mass > 0.f ? physics->mass : 1.f);
            object->vx += (int(random01() * 200.f) - 100) * scale;
            object->vy += int(random01() * 40.f) * scale;
            physics->torque += int(random01() * 100.f) - 50;
        }
    }
    // A level object the room runtime moved by (dx, dy): its collider bounds (world space for scene objects) and every
    // descendant (Transform children: an item's Inspect Region and Prompt Marker) move with it.
    void carry(Object& o, const Fall& b, float dx, float dy) {
        if (dx == 0 && dy == 0) return;
        const auto shift = [&](Object& x, bool self) {
            if (!self) { x.x += dx; x.y += dy; }
            x.initialX += dx; x.initialY += dy;
            if (x.box.right > x.box.left) { x.box.left += dx; x.box.right += dx; x.box.bottom += dy; x.box.top += dy; }
            x.changed = true;
        };
        shift(o, true);
        for (unsigned i = 0; i < b.kids; ++i) if (Object* c = find(fallKids_[b.firstKid + i])) shift(*c, false);
        ++revision_;
    }
    // One physics step for every awake dynamic level body the room runtime moves itself (not the game's actors, not
    // driven or pooled objects): v.y += gravity * gravityScale * h; the move is swept along x, then y, against the
    // terrain from the collider's sides (Box2D's 2-unit translation cap per step); a side that hits stops there. On a
    // contact that starts (OnCollisionEnter2D) with ObjectBounce (decompiled) and its sampled speed above
    // speedThreshold, the velocity becomes Reflect(sampled direction, normal) * speed * bounceFactor *
    // Random.Range(.8, 1.2) (and BOUNCE is sent when sendFSMEvent); otherwise the normal component stops, and on the
    // ground Coulomb friction (default material 0.4 [H]) slows the slide. A body still for .5 s sleeps until it
    // gets a velocity again. A body woken by a velocity starts here; resting ones never pay for it.
    // Corpse (decompiled): it falls with "Death Air", plays "Death Land" on the ground, and one second later its steam
    // stops; the flame stops five seconds after the start. A corpse with an FSM of its own (bosses) is the FSM's.
    void startCorpse(std::uint32_t owner, std::uint32_t enemy) {
        for (auto* s : slotsOf(owner)) if (s->fsm.owner() == owner) return;
        corpseRuns_.erase(std::remove_if(corpseRuns_.begin(), corpseRuns_.end(), [&](const CorpseRun& r) { return r.owner == owner; }), corpseRuns_.end());
        CorpseRun run; run.owner = owner; run.enemy = enemy;
        if (const Object* o = find(owner)) run.kind = corpseKind(o->name);
        for (const auto& c : objects_) if (c.parent == owner) {
            if (!std::strcmp(c.name, "Corpse Steam")) run.steam = c.owner;
            else if (!std::strcmp(c.name, "Corpse Flame")) run.flame = c.owner;
            else if (!std::strcmp(c.name, "Stun Steam")) run.stun = c.owner;
            else if (!std::strcmp(c.name, "Antic Steam")) run.antic = c.owner;
            else if (!std::strcmp(c.name, "Gas Attack")) run.gas = c.owner;
            else if (!std::strcmp(c.name, "Gas Hit Box")) run.gasBox = c.owner;
            else if (!std::strcmp(c.name, "Chunks")) run.chunks = c.owner;
            else if (!std::strcmp(c.name, "Effects")) run.effects = c.owner;
            else if (!std::strcmp(c.name, "Spine Hit")) run.spines = c.owner;
            else if (!std::strcmp(c.name, "Lines")) run.lines = c.owner;
        }
        // These systems wait for their moment (Play in the script), whatever the pool left running.
        for (const auto waiting : {run.antic, run.gas}) if (waiting) particles_.stop(waiting);
        if (auto* f = fallOf(owner)) f->grounded = false;
        if (Object* o = find(owner); o && run.kind == CorpseKind::StunChunker) {
            // DeathStun: held in the air and shaken for .75 s, then it goes on with the speed it had.
            run.stunLeft = .75f; run.x = o->x; run.y = o->y; run.vx = o->vx; run.vy = o->vy; o->vx = o->vy = 0;
            if (run.stun) particles_.play(run.stun);
        } else if (run.stun) particles_.stop(run.stun);
        corpseClip(owner, "Death Air");
        corpseRuns_.push_back(run);
    }
    void corpseClip(std::uint32_t owner, const char* clip) {
        if (Object* o = find(owner)) { o->clip = clip; o->clipFrame = 0; ++o->clipPlays; o->changed = clipsChanged_ = true; ++revision_; }
    }
    // Classes of the original corpse prefabs (Corpse and its subclasses); every other corpse is a plain Corpse.
    static CorpseKind corpseKind(const char* name) {
        static constexpr struct { const char* name; CorpseKind kind; } kinds[] = {
            {"Corpse Mushroom Brawler", CorpseKind::StunChunker}, {"Corpse Mawlek Turret", CorpseKind::StunChunker},
            {"Corpse Heavy Mantis", CorpseKind::Chunker}, {"Corpse Spitting Zombie", CorpseKind::Chunker}, {"Corpse Zombie Hive", CorpseKind::Chunker},
            {"Corpse Zombie Fung", CorpseKind::FungusExplode}, {"Corpse_Mossman_Shaker", CorpseKind::FungusExplode},
            {"Corpse Angry Buzzer", CorpseKind::GoopExplode}, {"Corpse Bursting Bouncer", CorpseKind::GoopExplode},
            {"Corpse Garden Zombie", CorpseKind::SpineBurst}};
        for (const auto& k : kinds) if (!std::strncmp(name, k.name, std::strlen(k.name))) return k.kind;
        return CorpseKind::Plain;
    }
    void corpseShake(const Object& o) {
        float cx = 0, cy = 0;
        if (game_ && game_->cameraCenter(cx, cy) && onScreen(o, cx, cy, 0)) game_->cameraParentEvent("EnemyKillShake");
    }
    void corpseHide(std::uint32_t owner) { if (Object* o = find(owner)) { o->visible = false; o->changed = true; ++revision_; } }
    void corpseStill(std::uint32_t owner, float x, float y, float jitter) {
        if (Object* o = find(owner)) { o->x = x + (jitter > 0 ? range(-jitter, jitter) : 0.f); o->y = y; o->vx = o->vy = 0; o->changed = true; ++revision_; }
    }
    void corpseShow(std::uint32_t child, float x, float y) {
        if (!child) return;
        place(child, x, y); particles_.place(child, x, y); setActive(child, true);
        for (const auto& c : objects_) if (c.parent == child) { place(c.owner, x, y); particles_.place(c.owner, x, y); }
    }
    // CorpseChunker.LandEffects: blood, shake, the splat effects, the pieces fly (15..20, 60..120 degrees), the body is gone.
    void corpseChunks(const CorpseRun& run) {
        const Object* o = find(run.owner); if (!o) return;
        const float x = o->x, y = o->y;
        particles_.blood(x, y, 39, 39, 6.f, 36.f, 60.f, 60.f, nullptr);
        corpseShake(*o); corpseShow(run.effects, x, y); corpseShow(run.chunks, x, y);
        if (run.chunks) for (auto& c : objects_) if (c.parent == run.chunks && !c.destroyed) {
            Fall* b = fallOf(c.owner); if (!b) continue;
            const float speed = range(15.f, 20.f), angle = range(60.f, 120.f) * .017453293f;
            c.vx = speed * std::cos(angle); c.vy = speed * std::sin(angle);
            if (b->type == 0) { b->awake = true; b->touching = b->grounded = false; b->steps = 0; b->rest = 0; b->lastX = c.x; b->lastY = c.y; }
        }
        corpseHide(run.owner);
    }
    // The coroutines after the landing (CorpseFungusExplode, CorpseGoopExplode, CorpseSpineBurst DoLandEffects).
    void corpseAfterLanding(CorpseRun& run) {
        if (run.stage == 0 || run.stage > 4) return;
        const bool shaking = run.stage == 2 && run.kind != CorpseKind::SpineBurst;
        corpseStill(run.owner, run.x, run.y, shaking ? .1f : 0.f);
        if ((run.wait -= fixedStep) > 0) return;
        const Object* o = find(run.owner); if (!o) { run.stage = 5; return; }
        if (run.stage == 1) {
            run.stage = 2;
            if (run.kind == CorpseKind::SpineBurst) { run.wait = .9f; corpseClip(run.owner, "Burst Antic"); return; }
            if (run.flame) particles_.stop(run.flame);
            run.wait = run.kind == CorpseKind::GoopExplode ? .7f : .9f;
            if (const auto steam = run.kind == CorpseKind::GoopExplode ? run.steam : run.antic) { particles_.place(steam, run.x, run.y); particles_.play(steam); }
        } else if (run.stage == 2) {
            corpseShake(*o);
            if (run.kind == CorpseKind::SpineBurst) {
                run.stage = 5; corpseClip(run.owner, "Burst"); corpseShow(run.spines, run.x, run.y); corpseShow(run.lines, run.x, run.y); return;
            }
            if (run.kind == CorpseKind::GoopExplode) { run.stage = 5; if (run.steam) particles_.stop(run.steam); corpseHide(run.owner); return; }
            if (run.antic) particles_.stop(run.antic);
            if (run.gas) { particles_.place(run.gas, run.x, run.y); particles_.play(run.gas); }
            corpseShow(run.gasBox, run.x, run.y); run.stage = 3; run.wait = .4f;
        } else if (run.stage == 3) { corpseHide(run.owner); run.stage = 4; run.wait = .4f; }
        else { if (run.gasBox) setActive(run.gasBox, false); run.stage = 5; }
    }
    void stepCorpses() {
        for (auto& run : corpseRuns_) {
            if (run.done && run.age >= 5 && (run.stage == 0 || run.stage > 4)) continue;
            if (run.stunLeft > 0) {
                run.stunLeft -= fixedStep; corpseStill(run.owner, run.x, run.y, run.stunLeft > 0 ? .15f : 0.f);
                if (run.stunLeft > 0) continue;
                if (Object* o = find(run.owner)) { o->vx = run.vx; o->vy = run.vy; }
                if (auto* f = fallOf(run.owner)) { f->awake = true; f->grounded = false; f->rest = 0; }
                if (run.stun) particles_.stop(run.stun);
                continue;
            }
            run.age += fixedStep;
            corpseAfterLanding(run);
            if (!run.landed) {
                const auto* f = fallOf(run.owner);
                if (f ? f->grounded : run.age >= .5f) { 
                    run.landed = true; run.settle = 1; corpseClip(run.owner, "Death Land");
                    if (run.kind == CorpseKind::Chunker || run.kind == CorpseKind::StunChunker) corpseChunks(run);
                    else if (run.kind != CorpseKind::Plain) {
                        run.stage = 1; run.wait = 1;
                        if (const Object* o = find(run.owner)) { run.x = o->x; run.y = o->y; }
                    }
                }
            } else if (!run.done && (run.settle -= fixedStep) <= 0) {
                run.done = true;
                if (run.steam && run.kind != CorpseKind::GoopExplode) particles_.stop(run.steam);
                if (run.flame) particles_.stop(run.flame);
            }
            if (run.flame && run.age >= 5) { particles_.stop(run.flame); run.flame = 0; }
        }
    }
    // CheckCollisionSide(Enter): side events of a moving body against the terrain (top, right, bottom, left).
    struct SideCheck { Slot* slot; unsigned gen; std::uint32_t go; int event[4]; bool enter, touching[4]; FsmTable::Value hit[4]{}; };
    // The object had an enabled collider in the original data and play switched it off.
    static bool colliderSwitchedOff(const Object& o) { return (o.flags & 16) && !o.colliderOn; }
    // CheckCollisionSide on a body stepFalls moves: three rays of .08 from each side of its collider (corner, middle, corner),
    // none on a side the body leaves faster than that.
    void watchSides(SideCheck& c, const Object& o) {
        if (o.box.right <= o.box.left || !game_ || colliderSwitchedOff(o)) return;
        const float ox = (o.flags & 128) ? 0.f : o.initialX, oy = (o.flags & 128) ? 0.f : o.initialY;
        const auto w = o.transformCollider ? worldBox(o) : RoomFsmGame::Box{o.box.left - ox + o.x, o.box.bottom - oy + o.y, o.box.right - ox + o.x, o.box.top - oy + o.y};
        constexpr float inset = .05f, dir[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
        const float midX = (w.left + w.right) * .5f, midY = (w.bottom + w.top) * .5f;
        const float halfX = std::max(0.f, midX - w.left - .03f), halfY = std::max(0.f, midY - w.bottom - .03f);
        game_->ignoreOwnColliders(o.owner, true);
        for (int k = 0; k < 4; ++k) {
            bool touch = false;
            if ((dir[k][0] * o.vx + dir[k][1] * o.vy) * fixedStep > -.08f) for (int side = -1; side < 2 && !touch; ++side) {
                const float sx = dir[k][0] ? midX + dir[k][0] * (midX - w.left - inset) : midX + side * halfX;
                const float sy = dir[k][1] ? midY + dir[k][1] * (midY - w.bottom - inset) : midY + side * halfY;
                float hit = 0;
                touch = game_->terrainRay(sx, sy, dir[k][0], dir[k][1], .08f + inset, hit);
            }
            if (touch && c.event[k] >= 0 && !(c.enter && c.touching[k])) {
                contact2d(o.owner, -dir[k][0], -dir[k][1], midX + dir[k][0] * (midX - w.left), midY + dir[k][1] * (midY - w.bottom));
                defer(*c.slot, c.event[k], 0, false);
            }
            c.touching[k] = touch;
            if (c.hit[k].valid()) c.slot->fsm.store(c.hit[k], touch ? 1.f : 0.f);
        }
        game_->ignoreOwnColliders(o.owner, false);
    }
    void stepFalls() {
        constexpr float h = fixedStep, skin = .01f, friction = .4f, maxMove = 2.f;
        for (auto& b : falls_) {
            if (b.type == 2 || b.rubbleEnded) continue;
            Object* o = find(b.owner);
            if (!o || !o->active || o->destroyed || o->external || o->driven) continue;
            if (b.type == 1) {
                if (!(o->flags & 128) && (o->vx != 0 || o->vy != 0)) {
                    // Its children go with it (the hit areas of Elder Hu's falling rings).
                    const float fromX = o->x, fromY = o->y;
                    place(o->owner, o->x + o->vx * h, o->y + o->vy * h);
                    carryChildren(o->owner, fromX, fromY);
                }
                continue;
            }
            if (!b.awake) {
                if (o->vx == 0 && o->vy == 0) continue;
                b.awake = true; b.touching = false; b.lastX = o->x; b.lastY = o->y; b.steps = 0; b.rest = 0;
            }
            // ObjectBounce.FixedUpdate: every fourth step the motion since the last sample and the body speed.
            if (b.flags & 1) {
                if (b.steps >= 3) {
                    b.dirX = o->x - b.lastX; b.dirY = o->y - b.lastY; b.lastX = o->x; b.lastY = o->y;
                    b.speed = std::sqrt(o->vx * o->vx + o->vy * o->vy); b.steps = 0;
                } else ++b.steps;
            }
            o->vy += gravityY * o->gravity * h;
            if (b.freeDamping >= 0) {
                const float drag = 1.f / (1.f + h * b.freeDamping);
                o->vx *= drag; o->vy *= drag;
                o->x += o->vx * h; o->y += o->vy * h;
                continue;
            }
            const bool box = o->box.right > o->box.left;
            // A level object's box is where it was placed; a pooled copy's is around its origin.
            const float bx = (o->flags & 128) ? 0.f : o->initialX, by = (o->flags & 128) ? 0.f : o->initialY;
            const auto transformed = o->transformCollider ? worldBox(*o) : o->box;
            const float pivotX = o->transformCollider ? o->x : bx, pivotY = o->transformCollider ? o->y : by;
            const float ext[4] = {box ? transformed.top - pivotY : 0, box ? transformed.right - pivotX : 0,
                                  box ? pivotY - transformed.bottom : 0, box ? pivotX - transformed.left : 0};
            float mx = o->vx * h, my = o->vy * h;
            const float len = std::sqrt(mx * mx + my * my);
            if (len > maxMove) { mx *= maxMove / len; my *= maxMove / len; }
            // A collider switched off in play meets nothing: the beaten Crystal Guardian leaps out through the ceiling (Escape:
            // SetCollider false); held under it he never got away, and the gates of the arena stayed shut.
            const bool passes = colliderSwitchedOff(*o);
            bool contact = false; float nx = 0, ny = 0;
            const auto sweep = [&](int axis, float d) {
                if (d == 0) return;
                if (passes) { if (axis) o->y += d; else o->x += d; return; }
                const float s = d > 0 ? 1.f : -1.f;
                const float e = axis ? (s > 0 ? ext[0] : ext[2]) : (s > 0 ? ext[1] : ext[3]);
                // Start inside the body: one that rests on a floor or overlaps it a little is held, not dropped through.
                const float inset = std::min(.1f, std::max(0.f, e)), from = e - inset;
                // Across the move the ray leaves the middle of the collider: a pivot at floor level (Shockwave Wave: its box
                // starts .32 above it) met the floor itself, and the wave died where the club struck.
                const float midX = (ext[1] - ext[3]) * .5f, midY = (ext[0] - ext[2]) * .5f;
                const float sx = o->x + (axis ? midX : s * from), sy = o->y + (axis ? s * from : midY);
                float hit = 0;
                if (game_ && game_->terrainRay(sx, sy, axis ? 0.f : s, axis ? s : 0.f, std::fabs(d) + inset + 2 * skin, hit)) {
                    const float move = std::max(0.f, hit - inset - 2 * skin);
                    if (axis) { o->y += s * move; ny = -s; } else { o->x += s * move; nx = -s; }
                    contact = true;
                } else if (axis) o->y += d; else o->x += d;
            };
            const float x0 = o->x, y0 = o->y;
            if (game_) game_->ignoreOwnColliders(o->owner, true);
            sweep(0, mx); sweep(1, my);
            if (game_) game_->ignoreOwnColliders(o->owner, false);
            o->changed = true; ++revision_;
            if (!(o->flags & 128)) carry(*o, b, o->x - x0, o->y - y0);
            if (contact) {
                if ((b.flags & 1) && !b.bounceStopped && !b.touching && b.speed > b.threshold) {
                    const float dl = std::sqrt(b.dirX * b.dirX + b.dirY * b.dirY);
                    const float dx = dl > 0 ? b.dirX / dl : 0.f, dy = dl > 0 ? b.dirY / dl : 0.f;
                    const float nl = std::sqrt(nx * nx + ny * ny), ux = nx / nl, uy = ny / nl;
                    const float dot = dx * ux + dy * uy;
                    float rx = dx - 2 * dot * ux, ry = dy - 2 * dot * uy;
                    const float rl = std::sqrt(rx * rx + ry * ry);
                    if (rl > 0) { rx /= rl; ry /= rl; }
                    const float k = b.speed * b.bounce * range(.8f, 1.2f);
                    o->vx = rx * k; o->vy = ry * k;
                    if (b.flags & 2) sendTo(o->owner, "BOUNCE");
                } else {
                    if (nx != 0) o->vx = 0;
                    if (ny != 0) {
                        o->vy = 0;
                        if (ny > 0) {
                            const float dv = friction * -gravityY * o->gravity * h;
                            o->vx = std::fabs(o->vx) <= dv ? 0.f : o->vx - (o->vx > 0 ? dv : -dv);
                        }
                    }
                }
            }
            if (contact && !b.touching) {
                terrainEnter_.push_back(o->owner);
                contact2d(o->owner, nx, ny, o->x, o->y);
                for (auto& bullet : bullets_) if (bullet.owner == o->owner && bullet.phase == 0) {
                    impactBullet(bullet, *o, ny > 0 ? 0.f : ny < 0 ? 180.f : nx > 0 ? 270.f : 90.f);
                    break;
                }
            }
            // Rotation (DebrisParticle / PushableRubble torque): Box2D integrates the angle and applies angular drag
            // w *= 1 / (1 + h * drag). The fall has no rotating contact solver: a landing stops the spin [approximation].
            if (b.spin != 0) {
                o->angle += b.spin * h; o->changed = true;
                b.spin *= 1 / (1 + h * b.angularDrag);
                if (contact && ny > 0) b.spin = 0;
            }
            b.touching = contact; b.grounded = contact && ny > 0;
            if (o->vx * o->vx + o->vy * o->vy > 1e-4f) b.rest = 0;
            else if ((b.rest += h) >= .5f) { b.awake = false; o->vx = o->vy = 0; b.spin = 0; }
        }
    }
    const Comp* comp(std::uint32_t owner) const {
        auto it = std::lower_bound(comps_.begin(), comps_.end(), owner, [](const Comp& c, std::uint32_t o) { return c.owner < o; });
        return it != comps_.end() && it->owner == owner ? &*it : nullptr;
    }
    // The tag of a table object (Untagged without a record), the hero's "Player"; pooled copies carry their prefab's tag
    // when their table was built with it (room_prefab_pool._comp). nullptr for the game's own objects.
    const char* tagOf(std::uint32_t go) {
        if (go == hero) return "Player";
        const Object* o = go ? find(go) : nullptr;
        if (!o) return nullptr;
        const Comp* c = comp(go);
        if ((o->flags & 128) && !c) return nullptr;
        return unityTagName(c ? c->tag : 0);
    }
    std::vector<float> outlinePoints_;
    // Area overlap of the trigger's outline with a box (Physics2D trigger contact; the outline may be concave): an edge
    // crosses a box edge, an outline point is inside the box, or the box centre is inside the outline. Objects without
    // an outline have an exact AABB (unrotated box) and pass.
    // Box2D gives every polygon shape a skin (b2_polygonRadius, Physics2D defaultContactOffset 0.01); two shapes touch
    // once their gap is below the sum of both, 0.02 for the trap's polygon and the enemy's box. Measured in the original
    // player (tools/unity_thorn_contact_probe.cs.txt): Fungus3_05 Thorn Collider (1) vs the Mantis Heavy Flyer's box
    // touches from a gap of 0.0203 (Distance 0.0012 no contact, -0.0008 contact). The box is grown by it (square corners).
    bool outlineTouches(const Object& t, RoomFsmGame::Box b) const {
        {
            auto c = std::lower_bound(circles_.begin(), circles_.end(), t.owner, [](const Circle& x, std::uint32_t o) { return x.owner < o; });
            if (c != circles_.end() && c->owner == t.owner) return circleTouches(t, c->r, b);
        }
        constexpr float skin = .02f;
        b.left -= skin; b.bottom -= skin; b.right += skin; b.top += skin;
        auto it = std::lower_bound(outlines_.begin(), outlines_.end(), t.owner, [](const Outline& o, std::uint32_t w) { return o.owner < w; });
        if (it == outlines_.end() || it->owner != t.owner) return true;
        const float dx = t.x - t.initialX, dy = t.y - t.initialY;
        const float* q = outlinePoints_.data() + 2 * std::size_t(it->first);
        const unsigned n = it->count;
        const auto px = [&](unsigned i) { return q[2 * i] + dx; };
        const auto py = [&](unsigned i) { return q[2 * i + 1] + dy; };
        const float bx[4] = {b.left, b.right, b.right, b.left}, by[4] = {b.bottom, b.bottom, b.top, b.top};
        const auto cross = [](float ax, float ay, float bx_, float by_, float cx, float cy) { return (bx_ - ax) * (cy - ay) - (by_ - ay) * (cx - ax); };
        for (unsigned i = 0; i < n; ++i) {
            const float x0 = px(i), y0 = py(i), x1 = px((i + 1) % n), y1 = py((i + 1) % n);
            // An edge whose own bounds miss the box can neither cross it nor have an end inside it.
            if (std::max(x0, x1) < b.left || std::min(x0, x1) > b.right || std::max(y0, y1) < b.bottom || std::min(y0, y1) > b.top) continue;
            if (x0 >= b.left && x0 <= b.right && y0 >= b.bottom && y0 <= b.top) return true;
            for (int k = 0; k < 4; ++k) {
                const float ux = bx[k], uy = by[k], vx = bx[(k + 1) & 3], vy = by[(k + 1) & 3];
                const float d1 = cross(x0, y0, x1, y1, ux, uy), d2 = cross(x0, y0, x1, y1, vx, vy);
                const float d3 = cross(ux, uy, vx, vy, x0, y0), d4 = cross(ux, uy, vx, vy, x1, y1);
                if (((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0))) return true;
            }
        }
        const float cx = (b.left + b.right) * .5f, cy = (b.bottom + b.top) * .5f;
        bool in = false;  // even-odd ray cast
        for (unsigned i = 0, j = n - 1; i < n; j = i++)
            if ((py(i) > cy) != (py(j) > cy) && cx < (px(j) - px(i)) * (cy - py(i)) / (py(j) - py(i)) + px(i)) in = !in;
        return in;
    }
    Contact* contact(std::uint32_t object) {
        for (auto& c : contacts_) if (c.object == object) return &c;
        return nullptr;
    }
    void touching(Contact& c, unsigned count) {
        c.now.clear();
        const Object* t = find(c.object);
        if (!t || !t->active || !t->colliderOn || t->destroyed || !activeInHierarchy(c.object)) return;
        const int own = layerOf(c.object);
        // The same tests as before in a cheaper order (all are pure): the trigger's box once per step, the body layers
        // from the step's list, and the AABB reject first (PSP-1000 2026-12-08: almost every trigger x body pair fails it).
        const RoomFsmGame::Box box = worldBox(*t);
        for (unsigned i = 0; i < count; ++i) {
            const auto& e = enemyBodies_[i];
            // A collider never meets itself: every worm hit itself as it came out (36 TakeDamage in one frame, 60 ms on a PSP-1000).
            if (e.owner == c.object || !overlap(box, e.box) || ignoresContact(c.object, e.owner)) continue;
            const int el = enemyLayers_[i];
            if (el >= 0 && layersCollide(own, el) && outlineTouches(*t, e.box)) c.now.push_back(e.owner);
        }
    }
    // OnTriggerStay2D / Enter2D / Exit2D of each enemy collider, one callback per contact per frame. A callback goes to
    // each FSM's Trigger2dEvent of its kind in the FSM's state at that moment (one that a state change earlier in this
    // frame registered too), at most once per FSM; collideLayer filters the collider.
    void enemyCallback(const Contact& c, Listener::Kind kind, std::uint32_t go) {
        std::array<const Slot*, 16> served{}; unsigned servedCount = 0;
        for (std::size_t i = 0; i < listeners_.size(); ++i) {
            Listener& l = listeners_[i];  // index: firing may register more listeners
            if (!l.enemies || l.object != c.object || l.kind != kind || l.gen != l.slot->fsm.generation() || !runnable(*l.slot)) continue;
            if (l.enemyLayer >= 0 && layerOf(go) != l.enemyLayer) continue;
            if (std::find(served.begin(), served.begin() + servedCount, l.slot) != served.begin() + servedCount) continue;
            if (servedCount < served.size()) served[servedCount++] = l.slot;
            Slot* slot = l.slot; const int event = l.event; const auto store = l.store;
            slot->fsm.storeObject(store, go); slot->fsm.sendId(event);
        }
    }
    void enemyCallbacks() {
        const auto has = [](const std::vector<std::uint32_t>& v, std::uint32_t x) { return std::find(v.begin(), v.end(), x) != v.end(); };
        for (const auto& c : contacts_) {
            for (auto go : c.now) {
                if (!has(c.prev, go)) enemyCallback(c, Listener::Enter, go);
                enemyCallback(c, Listener::Stay, go);
            }
            for (auto go : c.prev) if (!has(c.now, go)) enemyCallback(c, Listener::Exit, go);
        }
    }
    // A HealthManager the game does not run (room-table hp, room-health.bin): the same TakeDamage events and hp as
    // nailHit; its evasion and recoil are not modelled for these objects.
    void tableHit(std::uint32_t go, const RoomFsmGame::Hit& h) {
        Object* o = find(go);
        // hp < 0 marks an object with no HealthManager; a hasSpecialDeath one goes below 0 and stays hittable.
        if (!o || !o->hasHealth() || o->dead || h.damage <= 0) return;
        if (o->invincible) { sendTo(go, "BLOCKED HIT"); sendTo(h.source, "HIT LANDED"); return; }
        sendTo(h.source, "DEALT DAMAGE");
        if (h.attackType == int(AttackType::Acid) && o->ignoreAcid) return;
        sendTo(go, "HIT"); sendTo(h.source, "HIT LANDED"); sendTo(go, "TOOK DAMAGE");
        beginRecoil(go, h.cardinal & 3, h.magnitude);
        const float d = float(h.damage) * h.multiplier;
        o->hp = std::max(-50, o->hp - (o->damageOverride ? 1 : int(std::nearbyint(d))));  // RoundToInt: to even; SubtractHealth
        // HealthManager.Die (decompiled IL): ZERO HP to the object's FSMs first; with hasSpecialDeath a NonFatalHit and no
        // death (isDead stays false: False Knight Head opens its stun), else the object dies.
        if (o->hp <= 0) { sendTo(go, "ZERO HP"); if (!o->specialDeath) kill(*o, &h.direction); }
    }
    // GameObject.m_Layer by owner (HRL1), sorted; a table object without an entry is on layer 0 (Default). Objects
    // outside the table (pool instances, the game's own) ask the game.
    std::vector<std::pair<std::uint32_t, std::uint8_t>> layers_;
    int layerOf(std::uint32_t go) {
        if (go == hero) return 9;
        if (!layers_.empty() && find(go)) {
            auto it = std::lower_bound(layers_.begin(), layers_.end(), std::make_pair(go, std::uint8_t(0)));
            return it != layers_.end() && it->first == go ? it->second : 0;
        }
        return game_ ? game_->objectLayer(go) : -1;
    }
    Body* body(std::uint32_t owner) {
        auto it = std::lower_bound(bodies_.begin(), bodies_.end(), owner, [](const Body& b, std::uint32_t o) { return b.owner < o; });
        return it != bodies_.end() && it->owner == owner ? &*it : nullptr;
    }
    struct Spin { Slot* slot; unsigned gen; const char* type; FsmTable::Value p; };
    std::vector<Spin> spins_, spinScratch_;
    // One DoAddTorque / DoSetVelocity (decompiled). AddTorque(torque, ForceMode2D.Force) adds to the torque the next
    // step applies (w += h torque / I); ForceMode2D.Impulse (1) changes w at once (w += torque / I). Rigidbody2D
    // angularVelocity is in degrees per second. SetVelocity2dIfFalse sets angularVelocity 3 with the velocity.
    void spinAction(Slot& s, const char* type, FsmTable::Value p, bool fixed) {
        auto& f = s.fsm;
        const auto go = f.object(p.get("gameObject"));
        Body* b = body(go);
        if (type[0] == 'A') {
            if (!b || (b->flags & (2 | 4)) || !given(p.get("torque"))) return;  // kinematic / static: no torque
            const float t = f.num(p.get("torque"));
            if (int(p.get("forceMode").number()) == 1) b->w += t / b->inertia * 57.2957795f; else b->torque += t;
            b->sleep = 0;
        } else if (type[3] == 'A') {
            if (b && given(p.get("angularVelocity"))) { b->w = f.num(p.get("angularVelocity")); b->sleep = 0; }
        } else if (auto* o = find(go); o && !f.flag(p.get("checkBool"))) {
            float vx = o->vx, vy = o->vy, vz = 0;
            if (given(p.get("vector"))) f.vec(p.get("vector"), vx, vy, vz);
            if (given(p.get("x"))) vx = f.num(p.get("x"));
            if (given(p.get("y"))) vy = f.num(p.get("y"));
            o->vx = vx; o->vy = vy; if (!(o->flags & 128)) setDriven(*o);
            if (b) { b->w = 3; b->sleep = 0; }
        }
        (void)fixed;
    }
    // One Box2D step (b2Island::Solve, h = 0.02) of each body's rotation: dynamic bodies w += h torque / I, then
    // w *= 1 / (1 + h angularDamping); FreezeRotation keeps w 0; the rotation per step is clamped to
    // Physics2DSettings m_MaxRotationSpeed 360 degrees; angle += h w. Sleep (m_TimeToSleep 0.5, m_LinearSleepTolerance
    // 0.01, m_AngularSleepTolerance 2 deg/s): a body under both tolerances for 0.5 s sleeps and its velocities are
    // zeroed; a body the game moves itself (external: FsmBody, native enemies) keeps its own linear motion and only
    // its rotation stops.
    void stepBodies() {
        constexpr float h = fixedStep, maxStep = 360.f;
        for (auto& b : bodies_) {
            Object* o = find(b.owner);
            if (!o || !o->active || o->destroyed || (b.flags & (4 | 8))) { b.torque = 0; continue; }
            if (b.flags & 1) b.w = 0;
            else {
                if (!(b.flags & 2)) {
                    b.w += h * b.torque / b.inertia * 57.2957795f;
                    b.w *= 1.f / (1.f + h * b.damping);
                }
                if (std::fabs(b.w * h) > maxStep) b.w = (b.w < 0 ? -maxStep : maxStep) / h;
            }
            b.torque = 0;
            if (b.w != 0) { o->angle = wrap360(o->angle + h * b.w); o->changed = true; ++revision_; }
            if (b.flags & 2) continue;  // kinematic bodies do not sleep on their own here
            const float v2 = o->vx * o->vx + o->vy * o->vy;
            if (b.w * b.w > 4.f || v2 > .0001f) b.sleep = 0;
            else if ((b.sleep += h) >= .5f) {
                b.w = 0; b.sleep = 0;
                if (!o->external) { o->vx = 0; o->vy = 0; }
            }
        }
    }
    std::vector<Jitter> jitters_, jitterScratch_;
    struct ScaleTween { Slot* slot; unsigned gen; std::uint32_t go; float fx, fy, tx, ty; float time = 1, t = 0; int ease = 21, loop = 0, finish = -1;
                        bool stopOnExit = true, keep = false, back = false;
                        float fz = 0, tz = 0, base = 0; bool angle = false; };  // angle: iTweenRotateTo (x, y, z eulers)
    std::vector<ScaleTween> scaleTweens_, scaleTweenScratch_;  // iTweenScaleBy, iTweenRotateTo
    // iTween.clerp(start, end, 1): end moved by 360 so the turn from start takes the short way.
    static float clerpEnd(float a, float b) { const float d = b - a; return d < -180.f ? a + (360.f - a + b) : d > 180.f ? a - (360.f - b + a) : b; }
    struct InState { Slot* slot; unsigned gen; std::uint32_t go; };
    // TrackTriggerObjects: (owner, ignoreLayers mask) of each object that has one; tracksInit_ from the table ('HRT1'),
    // tracks_ for this visit (AddTrackTrigger adds). A table without the section (exported before it) treats every
    // object as tracking, as the port did before.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> tracksInit_, tracks_;
    bool haveTracks_ = false;
    struct TrackCheck { Slot* slot; unsigned gen; std::uint32_t go; FsmTable::Value p; };
    std::vector<TrackCheck> trackChecks_;
    const std::pair<std::uint32_t, std::uint32_t>* trackFind(std::uint32_t go) const {
        for (const auto& t : tracks_) if (t.first == go) return &t;
        return nullptr;
    }
    bool tracking(std::uint32_t go) const { return go && (!haveTracks_ || trackFind(go)); }
    // TrackTriggerObjects.InsideCount: the hero and the enemy bodies whose collider overlaps the trigger, on a layer the
    // trigger's layer collides with and not in ignoreLayers. A disabled or inactive trigger counts nothing (OnDisable).
    int trackCount(std::uint32_t go) {
        const Object* t = find(go);
        if (!t || !t->active || !t->colliderOn || t->destroyed || !activeInHierarchy(go)) return 0;
        const auto* tr = trackFind(go); const std::uint32_t ignore = tr ? tr->second : 0u;
        const int own = layerOf(go);
        const auto counts = [&](int layer) { return layer >= 0 && layer < 32 && !(ignore >> layer & 1u) && layersCollide(own, layer); };
        int n = counts(9) && heroInside(go) ? 1 : 0;
        if (game_) {
            const RoomFsmGame::Box box = worldBox(*t);
            const unsigned k = game_->enemyBodies(enemyBodies_.data(), unsigned(enemyBodies_.size()));
            for (unsigned i = 0; i < k; ++i) {
                const auto& e = enemyBodies_[i];
                if (e.owner != go && overlap(box, e.box) && !ignoresContact(go, e.owner) && counts(layerOf(e.owner)) && outlineTouches(*t, e.box)) ++n;
            }
        }
        return n;
    }
    // CheckTrackTriggerCount.CheckCount: test (IntTest) 0 Equal, 1 LessThan, 2 MoreThan, 3 LessThanOrEqual,
    // 4 MoreThanOrEqual. Taken as Equal, Fungus1_32's Darkness Region (Out: MoreThan 0 -> ENTER, Enter:
    // LessThanOrEqual 0 -> EXIT) flipped ENTER / EXIT every frame with the hero outside (2026-12-06).
    bool trackTest(FsmInstance& f, std::uint32_t go, FsmTable::Value p) {
        const int inside = trackCount(go), n = f.integer(p.get("count"));
        switch (f.integer(p.get("test"))) {
        case 0: return inside == n;
        case 1: return inside < n;
        case 2: return inside > n;
        case 3: return inside <= n;
        case 4: return inside >= n;
        default: return false;
        }
    }
    std::vector<InState> inState_;  // PlayParticleEmitterInState
    struct DelayedSend { Slot* slot; unsigned gen; std::string event; int target; std::uint32_t go; bool children;
                         std::string fsmName; bool named; float time; bool finish; bool excludeSelf = false; };
    std::vector<DelayedSend> delayedSends_;  // SendEvent* with delay
    struct PendingDestroy { std::uint32_t owner; bool detachChildren; };
    std::vector<PendingDestroy> pendingDestroys_;
    std::vector<InState> footsteps_;  // ForceHeroFootstepSound with endOnStateExit
    std::vector<InState> audioInState_;  // AudioPlayInState
    struct AudioWait { Slot* slot; unsigned gen; std::uint32_t go; int event; bool checked = false; };
    struct DelayedPlay { Slot* slot; unsigned gen; const char* type; FsmTable::Value p; float time; };
    std::vector<AudioWait> audioWaits_;
    std::vector<DelayedPlay> delayedPlays_;
    bool playNow_ = false;
    std::vector<std::pair<std::uint32_t, FsmAudioClip>> clipOverrides_;
    // AudioSource of a table object (HRS1): its clip (AudioSource.m_Resource), loop, playOnAwake and volume.
    struct Source { std::uint32_t owner = 0; char asset[33] = {}; std::uint32_t pathId = 0; bool loop = false, playOnAwake = false, stopped = false; float volume = 1; };
    std::vector<Source> sources_;
    struct InfectedHit {
        RoomFsms* room = nullptr;
        std::uint32_t owner = 0;
        unsigned lastFrame = ~0u;
        float x = 0, y = 0;
        bool noBlood = false, positional = false, armoured = false, blackKnight = false;
        bool shade = false, ghost = false, uninfected = false, noFlashEvent = false;
        char audioAsset[33]{};
        std::uint32_t audioPath = 0;
        float pitchMin = 1, pitchMax = 1, volume = 1;
        Spawn glow{}, puff{};
        Spawn slashes[3]{};
        char extraAsset[33]{};
        std::uint32_t extraPath = 0;
        float extraPitchMin = 1, extraPitchMax = 1, extraVolume = 1;
    };
    std::vector<InfectedHit> infectedHits_;
    static void acceptedReceiverHit(void* context, const NailHit& hit, const NailContact* contact) {
        auto& receiver = *static_cast<InfectedHit*>(context);
        auto& room = *receiver.room;
        if (contact) room.syncHitPosition(receiver.owner);
        if (contact && hit.type == AttackType::Nail && room.game_) {
            if (const auto* object = room.find(receiver.owner))
                room.game_->nailImpact({object->x, object->y}, {receiver.x, receiver.y}, hit.direction);
        }
        if (hit.type != AttackType::RuinsWater) receiver.room->infectedHit(receiver, hit.direction);
        if (const auto* object = room.find(receiver.owner); object && object->external)
            room.recoilFromHit(receiver.owner, hit);
    }
    Object* spawnHitEffect(std::uint32_t spawner, const Spawn& prefab, float x, float y) {
        if (!prefab.path) return nullptr;
        for (const auto& spawn : spawns_) {
            if (spawn.path != prefab.path || std::strcmp(spawn.asset, prefab.asset)) continue;
            auto* target = find(spawn.owner);
            if (!target || reserved(spawn.owner) || (target->active && !target->destroyed)) continue;
            respawn(spawn.owner, true, x, y, true, spawner);
            return target;
        }
        return nullptr;
    }
    void infectedHit(InfectedHit& receiver, Strike direction) {
        if (receiver.lastFrame == frame_) return;
        receiver.lastFrame = frame_;
        const auto* object = find(receiver.owner);
        if (!object) return;
        if (!receiver.armoured && !receiver.noFlashEvent) sendTo("DAMAGE FLASH", receiver.owner, true, nullptr);
        const auto play = [&](FsmAudioClip clip, float volume, float minPitch, float maxPitch) {
            if (clip.valid() && !fsmAudio().play(clip, receiver.owner, volume, range(minPitch, maxPitch),
                    false, true, object->x, object->y, receiver.positional,
                    receiver.positional ? &audioPlayerActorRolloff : nullptr)) ++audioMisses_;
        };
        play({receiver.audioAsset, receiver.audioPath}, receiver.volume, receiver.pitchMin, receiver.pitchMax);
        if (receiver.shade) play({receiver.extraAsset, receiver.extraPath}, receiver.extraVolume,
                                receiver.extraPitchMin, receiver.extraPitchMax);
        if (receiver.shade || receiver.ghost || receiver.uninfected) {
            const float x = object->x + receiver.x, y = object->y + receiver.y;
            const unsigned cardinal = unsigned(direction);
            spawnHitEffect(receiver.owner, receiver.glow, x, y);
            if (auto* puff = spawnHitEffect(receiver.owner, receiver.puff, x, y)) {
                constexpr float ghostAngles[] = {-22.5f, 160, 70, -110};
                constexpr float uninfectedAngles[] = {-45, -225, 45, 225};
                if (receiver.shade) {
                    puff->angleX = cardinal >= 2 ? -90 : 0;
                    puff->angleY = direction == Strike::Left ? -90 : 90;
                    puff->angle = 0;
                } else puff->angle = receiver.ghost ? ghostAngles[cardinal] : uninfectedAngles[cardinal];
            }
            constexpr float angles[] = {0, 180, 90, 270};
            for (unsigned group = 0; group < 2; ++group) {
                const int count = 2 + int(random01() < .5f);
                for (int copy = 0; copy < count; ++copy) {
                    auto* slash = spawnHitEffect(receiver.owner, receiver.slashes[group], x, y);
                    if (!slash) continue;
                    const float speed = range(receiver.uninfected && group == 1 ? 10.f : 20.f, 35.f);
                    const float angle = range(angles[cardinal] - 40, angles[cardinal] + 40) * .017453293f;
                    slash->vx = speed * std::cos(angle);
                    slash->vy = speed * std::sin(angle);
                }
            }
            if (receiver.shade) {
                constexpr float low[] = {-30, -30, 60, -120}, high[] = {30, 30, 120, -60};
                for (int copy = 0; copy < 3; ++copy) if (auto* slash = spawnHitEffect(receiver.owner, receiver.slashes[2], x, y)) {
                    slash->scaleX = range(1, 1.75f) * (direction == Strike::Left ? -1 : 1);
                    slash->angle = range(low[cardinal], high[cardinal]);
                }
            }
            return;
        }
        const bool offsetPuff = receiver.armoured || receiver.blackKnight;
        float offsetX = receiver.x, offsetY = receiver.y, offsetZ = 0;
        if (!offsetPuff) {
            offsetX *= object->scaleX;
            offsetY *= object->scaleY;
            rotateVector(eulerQuat(object->angleX, object->angleY, object->angle), offsetX, offsetY, offsetZ);
        }
        if (!receiver.armoured) spawnHitEffect(receiver.owner, receiver.glow, object->x + offsetX, object->y + offsetY);
        if (auto* puff = spawnHitEffect(receiver.owner, receiver.puff, object->x + (offsetPuff ? offsetX : 0),
                                      object->y + (offsetPuff ? offsetY : 0))) {
            puff->angleY = 90; puff->angle = 270;
            switch (direction) {
            case Strike::Right: puff->angleX = receiver.armoured ? 180 : 0; break;
            case Strike::Left: puff->angleX = receiver.armoured ? 0 : 180; break;
            case Strike::Up: puff->angleX = 270; break;
            case Strike::Down: puff->angleX = -72.5f; puff->angleY = -180; puff->angle = -180; break;
            }
        }
        if (receiver.armoured && receiver.glow.path) {
            constexpr const char* events[] = {"ARMOUR HIT R", "ARMOUR HIT L", "ARMOUR HIT U", "ARMOUR HIT D"};
            sendTo(receiver.glow.path, events[unsigned(direction)]);
        }
        if (receiver.noBlood) return;
        const float x = object->x + receiver.x, y = object->y + receiver.y;
        const auto burst = [&](int minCount, int maxCount, float minSpeed, float maxSpeed, float minAngle, float maxAngle) {
            particles_.blood(x, y, int(std::lround(minCount * 1.3f)), int(std::lround(maxCount * 1.3f)),
                             minSpeed * 1.2f, maxSpeed * 1.2f, minAngle, maxAngle - minAngle, nullptr);
        };
        switch (direction) {
        case Strike::Right: burst(3, 4, 10, 15, 120, 150); burst(8, 15, 10, 25, 30, 60); break;
        case Strike::Left: burst(3, 4, 10, 15, 30, 60); burst(8, 10, 15, 25, 120, 150); break;
        case Strike::Up: burst(8, 10, 20, 30, 80, 100); break;
        case Strike::Down: burst(4, 5, 15, 25, 140, 180); burst(4, 5, 15, 25, 360, 400); break;
        }
    }
    const Source* source(std::uint32_t go) const { for (const auto& x : sources_) if (x.owner == go) return &x; return nullptr; }
    EnemyParticles particles_;
    struct PoolRoot { std::uint32_t owner; float x, y; };
    std::vector<PoolRoot> poolRootScratch_;
    unsigned poolFull_ = 0;
    std::vector<std::pair<std::uint32_t, unsigned>> poolFullBy_;
    std::vector<ColorEase> colorEases_, colorEaseScratch_;
    // LerpTk2dSpriteColor while its state runs: time is State.StateTime (from the state's entry).
    struct SpriteLerp { Slot* slot; unsigned gen; std::uint32_t go; Rgba from, to; float time, t; };
    std::vector<SpriteLerp> spriteLerps_, spriteLerpScratch_;
    // DoAction: true once the action finished (t >= 1, or a NaN from LerpTime 0 fails t < 1 as in C#).
    bool spriteLerpStep(SpriteLerp& l) {
        const float k = l.t / l.time;
        if (Object* o = find(l.go)) paint(*o, lerp(l.from, l.to, k < 0.f ? 0.f : k > 1.f ? 1.f : k));
        return !(k < 1.f);
    }
    // Colour variables of FSMs outside the room table (SetFsmColor to MainCamera CameraFade), by variable name.
    std::vector<std::pair<int, Rgba>> colors_;
    float blanker_ = 0; bool blankerOn_ = false; int blankerVar_ = -1; Slot* blankerSlot_ = nullptr; unsigned blankerGen_ = 0;
    struct SmallTitle {
        double activated = -1;
        bool visited = false, right = false, falseKnight = false;
    } smallTitle_;
    void setColor(int var, Rgba x) { for (auto& c : colors_) if (c.first == var) { c.second = x; return; } colors_.push_back({var, x}); }
    static Rgba lerp(Rgba a, Rgba b, float k) { return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k}; }
    static void writeVar(FsmInstance::Var& v, Rgba x) { v.f = x.r; v.y = x.g; v.z = x.b; v.w = x.a; }
    // A literal FsmColor [r, g, b, a]; missing channels keep the fallback's.
    static Rgba literal(FsmTable::Value c, Rgba fallback) {
        float* ch[4] = {&fallback.r, &fallback.g, &fallback.b, &fallback.a};
        for (unsigned i = 0; i < 4; ++i) if (c.at(i).valid()) *ch[i] = float(c.at(i).number());
        return fallback;
    }
    // A colour variable of this FSM by name id; one the FSM does not declare falls back to the by-name store.
    Rgba readColor(FsmInstance& f, int var, Rgba fallback) {
        if (const auto* v = f.variableById(var); v && v->type == 'c') return {v->f, v->y, v->z, v->w};
        for (const auto& c : colors_) if (c.first == var) return c.second;
        return fallback;
    }
    void writeColor(FsmInstance& f, int var, Rgba x) {
        if (auto* v = f.variableById(var); v && v->type == 'c') writeVar(*v, x); else if (var >= 0) setColor(var, x);
    }
    // An FsmColor parameter: a variable ({"var"}), None ({"none"}: the fallback) or a literal [r, g, b, a].
    Rgba colorOf(FsmInstance& f, FsmTable::Value c, Rgba fallback) {
        if (c.tag() == 7) { const int id = c.get("var").stringId(); return id >= 0 ? readColor(f, id, fallback) : fallback; }
        return c.tag() == 6 ? literal(c, fallback) : fallback;
    }
    void storeColor(FsmInstance& f, FsmTable::Value c, Rgba x) {
        if (c.tag() == 7) { const int id = c.get("var").stringId(); if (id >= 0) writeColor(f, id, x); }
    }
    // The colour an object is drawn with (its sprite / material colour).
    static Rgba drawnColor(const Object& o) { return {o.red, o.green, o.blue, o.alpha}; }
    void paint(Object& o, Rgba x) {
        if (x.r == o.red && x.g == o.green && x.b == o.blue && x.a == o.alpha) return;
        o.red = x.r; o.green = x.g; o.blue = x.b; o.alpha = x.a; o.changed = true; ++revision_;
    }
    static constexpr float fixedStep = .02f;  // Time.fixedDeltaTime
    float fixed_ = 0;
    std::vector<Motor> motors_, motorScratch_;
    static float faceAngle(const Object& o, float offset) { return std::atan2(o.vy, o.vx) * 57.2957795f + offset; }
    struct Accel { Slot* slot; unsigned gen; std::uint32_t go; float ax, ay, mx, my; bool x, y;
        // mode 'f': FaceAngle everyFrame (angle from velocity + offset); 't': FireAtTarget everyFrame (speed in ax).
        char mode = 0; float offset = 0; std::uint32_t target = 0; float px = 0, py = 0, spread = 0; bool spreadOn = false;
        const char* clip = nullptr;
        // ChaseObject spread (timer, reset time, min, max) / AddForce2dV2 caps (x, y, magnitude; < 0 = none).
        float timer = 0, reset = 0, lo = 0, hi = 0, capX = -1, capY = -1, cap = -1;
        const char* clip2 = nullptr;  // WalkLeftRight's turn clip
    };
    // ChaseObjectGround (decompiled DoChase): outside turnRange of the target, vx += or -= acceleration toward it,
    // clamped to +-speedMax; inside it the velocity is left alone.
    void chaseGround(Object& o, Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        if (!(o.x < tx - a.offset) && !(o.x > tx + a.offset)) return;
        const bool toward = o.x < tx;
        o.vx += toward ? a.ax : -a.ax;
        if (a.x) {
            const bool away = toward ? o.vx < 0 : o.vx > 0, along = toward ? o.vx > 0 : o.vx < 0;
            if (away && !a.y) { playClip(o, a.clip2); a.y = true; }
            if (along && a.y) { playClip(o, a.clip); a.y = false; }
        }
        if (o.vx > a.mx) o.vx = a.mx;
        if (o.vx < -a.mx) o.vx = -a.mx;
        if (!(o.flags & 128)) setDriven(o);
    }
    // FaceDirection (decompiled DoFace), mode 'd': scale.x = +-|start scale.x| by the sign of velocity.x (x > 0 faces
    // right; 0 counts as left), the sprite facing right when spriteFacesRight. A turn arms pauseTimer = pauseTime
    // (ax holds the timer, offset pauseTime, mx |scale.x|, x spriteFacesRight, y pauseBetweenTurns) and plays clip.
    void faceDirection(Object& o, Accel& a, float dt) {
        if (a.ax > 0 && a.y) { a.ax -= dt; return; }
        const bool right = o.vx > 0;
        const float want = (right == a.x) ? a.mx : -a.mx;
        if (o.scaleX == want) return;
        a.ax = a.offset; o.scaleX = want; o.changed = true; ++revision_;
        if (a.clip) { o.clip = a.clip; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }
    }
    // FaceObject.DoFace, mode 'o': mx the entry |scale.x|, x spriteFacesRight, y resetFrame, target objectB.
    void faceObject(Object& o, const Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        const bool towardRight = o.x < tx;
        const float want = (towardRight == a.x) ? a.mx : -a.mx;
        if (std::fabs(o.scaleX - want) <= 1e-6f * std::fmax(1.f, std::fabs(want))) return;  // Mathf.Approximately
        o.scaleX = want; o.changed = true; ++revision_;
        if (a.y) { o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }                     // PlayFromFrame(0): the current clip restarts
        if (a.clip) { o.clip = a.clip; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }
    }
    static float clampAbs(float v, float m) { return v > m ? m : v < -m ? -m : v; }
    // ChaseObject (decompiled DoBuzz), mode 'C': each axis accelerates toward target + spread (re-drawn every
    // spreadResetTime when targetSpread > 0), clamped to +-speedMax. ax acceleration, mx speedMax, spread targetSpread.
    void chaseObject(Object& o, Accel& a, float dt) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        if (a.spread > 0) {
            if (a.timer >= a.reset) { a.px = range(-a.spread, a.spread); a.py = range(-a.spread, a.spread); a.timer = 0; a.reset = range(a.lo, a.hi); }
            else a.timer += dt;
        }
        o.vx = clampAbs(o.vx + (o.x < tx + a.px ? a.ax : -a.ax), a.mx);
        o.vy = clampAbs(o.vy + (o.y < ty + a.py ? a.ax : -a.ax), a.mx);
        if (!(o.flags & 128)) setDriven(o);
    }
    // DistanceFly (decompiled), mode 'D': beyond distance (offset) toward the target, inside it away; targetsHeight (y)
    // holds target.y + height (py) instead. ax acceleration, mx speedMax.
    void distanceFly(Object& o, const Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        const bool far = std::sqrt((o.x - tx) * (o.x - tx) + (o.y - ty) * (o.y - ty)) > a.offset;
        // DistanceFlyV2: stayLeft / stayRight (lo / hi) override the x direction beyond 1 unit of the target.
        if (a.lo > 0 && o.x > tx + 1) o.vx -= a.ax;
        else if (a.hi > 0 && o.x < tx - 1) o.vx += a.ax;
        else o.vx += (o.x < tx) == far ? a.ax : -a.ax;
        if (!a.y) o.vy += (o.y < ty) == far ? a.ax : -a.ax;
        else { if (o.y < ty + a.py) o.vy += a.ax; if (o.y > ty + a.py) o.vy -= a.ax; }
        o.vx = clampAbs(o.vx, a.mx); o.vy = clampAbs(o.vy, a.mx);
        if (!(o.flags & 128)) setDriven(o);
    }
    // WalkLeftRight (decompiled Walk / Turn coroutines), mode 'W': ax walkSpeed, x spriteFacesLeft, lo turnDelay,
    // hi nextTurnTime, timer the clock, reset the turn time left (> 0 while turning), spreadOn shouldTurn, clip walk,
    // clip2 turn. Walking sets vx = walkSpeed * Direction; on the ground a terrain wall ahead (ray from half a unit
    // above the collider's bottom, half its width + .1) or no floor ahead (1 unit down from .1 past its front) turns it,
    // at most once per turnDelay. A turn stops it for the turn clip's length, then flips scale.x and walks again.
    bool walkRay(float x, float y, float dx, float dy, float len) { float hit = 0; return game_ && game_->terrainRay(x, y, dx, dy, len, hit) && hit <= len; }
    void walkLeftRight(Object& o, Accel& a, float dt) {
        a.timer += dt;
        if (a.reset > 0) {
            o.vx = 0;
            if ((a.reset -= dt) > 0) return;
            o.scaleX = -o.scaleX; o.changed = true; ++revision_;
            if (a.clip) { o.clip = a.clip; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }
            return;
        }
        const float dir = (o.scaleX < 0 ? -1.f : 1.f) * (a.x ? -1.f : 1.f);
        o.vx = a.ax * dir;
        if (!(o.flags & 128)) setDriven(o);
        const auto b = worldBox(o);
        const float cx = (b.left + b.right) * .5f, w = b.right - b.left, bottom = b.bottom + .5f;
        const bool grounded = walkRay(cx, bottom, 0, -1, 1);
        const bool wall = walkRay(cx, bottom, dir, 0, w * .5f + .1f);
        const bool noFloor = !walkRay(cx + (w * .5f + .1f) * dir, bottom, 0, -1, 1);
        if (a.spreadOn || (grounded && (wall || noFloor) && a.timer >= a.hi)) {
            a.spreadOn = false; a.hi = a.timer + a.lo;
            o.vx = 0;
            a.reset = a.clip2 && game_ ? game_->clipSeconds(o.owner, a.clip2) : 0;
            if (a.clip2) { o.clip = a.clip2; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true; }
            if (a.reset <= 0) { a.reset = 1e-6f; }
        }
    }
    void distanceFlySmooth(Object& o, const Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        tx += a.px; ty += a.py;
        const float d = std::sqrt((o.x - tx) * (o.x - tx) + (o.y - ty) * (o.y - ty));
        if (!(d > a.offset - a.spread) || !(d < a.offset + a.spread)) {
            float vx = tx - o.x, vy = ty - o.y; const float len = std::sqrt(vx * vx + vy * vy);
            if (len > 1) { vx /= len; vy /= len; }
            vx *= a.ax; vy *= a.ax;
            if (d < a.offset) { vx = -vx; vy = -vy; }
            o.vx += vx * fixedStep; o.vy += vy * fixedStep;  // AddForce, mass 1
            const float v = std::sqrt(o.vx * o.vx + o.vy * o.vy);
            if (v > a.mx && v > 0) { o.vx *= a.mx / v; o.vy *= a.mx / v; }
        } else {
            const auto slow = [&](float& c) { if (c < 0) { c *= a.ay; if (c > 0) c = 0; } else if (c > 0) { c *= a.ay; if (c < 0) c = 0; } };
            slow(o.vx); slow(o.vy);
        }
        if (!(o.flags & 128)) setDriven(o);
    }
    void distanceWalk(Object& o, Accel& a, float dt) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        if (a.timer > 0) a.timer -= dt;
        const float d = std::fabs(o.x - tx);
        float vx = o.vx;
        if (d > a.offset + a.spread) {
            if (o.x < tx) { if (!a.spreadOn && a.timer <= 0) { vx = a.ax; a.spreadOn = true; a.timer = .6f; } }
            else if (a.spreadOn && a.timer <= 0) { vx = -a.ax; a.timer = .6f; }
        } else if (d < a.offset - a.spread) {
            if (o.x < tx) { if (a.spreadOn && a.timer <= 0) { vx = -a.ax; a.timer = .6f; } }
            else if (!a.spreadOn && a.timer <= 0) { vx = a.ax; a.spreadOn = true; a.timer = .6f; }
        }
        if (o.vx > -.1f && o.vx < .1f) { if (random01() > .5f) { vx = a.ax; a.spreadOn = true; } else vx = -a.ax; }
        o.vx = vx;
        if (!(o.flags & 128)) setDriven(o);
        if (a.x) {
            const bool ahead = a.y == a.spreadOn;
            playClip(o, (o.scaleX > 0) == ahead ? a.clip : a.clip2);
        }
    }
    void playClip(Object& o, const char* name) {
        if (!name || !*name || (o.clip == name && !o.clipPaused)) return;
        o.clip = name; o.clipFrame = 0; ++o.clipPlays; clipsChanged_ = true;
        o.clipPaused = false; o.changed = true; ++revision_;
    }
    void runAway(Object& o, Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        const bool left = o.x < tx;
        o.vx += left ? -a.ax : a.ax;
        if (a.x) {
            if ((left ? o.vx < 0 : o.vx > 0) && !a.y) { playClip(o, a.clip2); a.y = true; }
            if ((left ? o.vx > 0 : o.vx < 0) && a.y) { playClip(o, a.clip); a.y = false; }
        }
        if (o.vx > a.mx) o.vx = a.mx;
        if (o.vx < -a.mx) o.vx = -a.mx;
        if (!(o.flags & 128)) setDriven(o);
    }
    void lookAtSmooth(Object& o, const Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        float want = std::atan2(ty - o.y, tx - o.x) * 57.2957795f;
        while (want < 0) want += 360.f;
        want -= a.offset;
        float z = std::fmod(o.angle, 360.f); if (z < 0) z += 360.f;
        if (z < want) { z += a.ax; if (z > want) z = want; }
        if (z > want) { z -= a.ax; if (z < want) z = want; }
        o.angle = z; o.changed = true;
    }
    static void decelerateXY(Object& o, const Accel& a) {
        const auto slow = [](float& v, float k) { if (v < 0) { v *= k; if (v > 0) v = 0; } else if (v > 0) { v *= k; if (v < 0) v = 0; } if (v < .001f && v > -.001f) v = 0; };
        if (a.x) slow(o.vx, a.ax);
        if (a.y) slow(o.vy, a.ay);
    }
    // RotateTo: Rotate(speed * dt) toward targetAngle the shorter way, clamped at it (localEulerAngles in [0, 360)).
    static void rotateTo(Object& o, const Accel& a, float dt) {
        float z = std::fmod(o.angle, 360.f); if (z < 0) z += 360.f;
        const float d = a.ax - z;
        if (d < 0 ? d < -180.f : !(d > 180.f)) { z += a.ay * dt; if (z > a.ax) z = a.ax; }
        else { z -= a.ay * dt; if (z < a.ax) z = a.ax; }
        o.angle = z; o.changed = true;
    }
    // Decelerate (decompiled), mode 'S': each axis moves toward 0 by deceleration (ax), never past it.
    static void decelerate(Object& o, const Accel& a) {
        const auto slow = [&](float& v) { if (v < 0) { v += a.ax; if (v > 0) v = 0; } else if (v > 0) { v -= a.ax; if (v < 0) v = 0; } };
        slow(o.vx); slow(o.vy);
    }
    // AddForce2dV2 (decompiled), mode 'F': AddForce (mass 1: velocity += force * fixed step; atPosition's torque is not
    // simulated), then the x, y and magnitude caps when the action has them.
    // AddForce2dV2.DoAddForce (decompiled): rb2d.AddForce(force) (ForceMode2D.Force) only queues the force; the caps
    // (maxSpeedX / maxSpeedY / maxSpeed: never null after ActionData.GetFsmFloat, so a None field clamps with its
    // serialized Value) act on linearVelocity at once. The physics step then adds force / mass x h (queued forces, applied
    // in update()'s fixed step after the FixedUpdate actions). OnEnter and the same step's OnFixedUpdate both queue.
    void addForce(Object& o, const Accel& a) {
        queueForce(o.owner, a.ax, a.ay);
        if (a.capX >= 0) o.vx = clampAbs(o.vx, a.capX);
        if (a.capY >= 0) o.vy = clampAbs(o.vy, a.capY);
        if (a.cap >= 0) { const float v = std::sqrt(o.vx * o.vx + o.vy * o.vy); if (v > a.cap && v > 0) { o.vx *= a.cap / v; o.vy *= a.cap / v; } }
        if (!(o.flags & 128)) setDriven(o);
    }
    void fireAt(FsmInstance& f, Object& o, const Accel& a) {
        float tx, ty; if (!position(a.target, tx, ty)) return;
        float deg = std::atan2(ty + a.py - o.y, tx + a.px - o.x) * 57.2957795f;
        if (a.spreadOn) deg += a.spread * (2 * float(f.draw() % 10001) / 10000 - 1);
        const float r = deg * .0174532925f;
        o.vx = a.ax * std::cos(r); o.vy = a.ax * std::sin(r);
        if (!(o.flags & 128)) setDriven(o);
    }
    std::vector<Accel> accels_, accelScratch_;
    // Rigidbody2D forces queued this fixed step (AddForce2dV2), integrated before the bodies move: v += F / mass x h,
    // mass from the body section (HRB2; a body without a record or from an HRB1 table counts as mass 1).
    struct Force { std::uint32_t owner; float fx, fy; };
    std::vector<Force> forces_;
    void queueForce(std::uint32_t owner, float fx, float fy) {
        for (auto& q : forces_) if (q.owner == owner) { q.fx += fx; q.fy += fy; return; }
        forces_.push_back({owner, fx, fy});
    }
    struct InputListen { Slot* slot; unsigned gen; FsmTable::Value p; unsigned button; };
    std::vector<InputListen> inputs_, inputScratch_;
    struct MenuInputListen { Slot* slot; unsigned gen; FsmTable::Value p; };
    std::vector<MenuInputListen> menuInputs_, menuInputScratch_;
    unsigned held_ = 0, released_ = 0;
    void checkInput(Slot& s, FsmTable::Value p, unsigned b) {
        auto& f = s.fsm;
        if (FsmInstance::given(p.get("activeBool")) && !f.flag(p.get("activeBool"))) return;
        const auto fire = [&](const char* k) { const int e = f.eventId(p.get(k)); if (e >= 0) defer(s, e, 0, false); };
        const bool down = b && (held_ & b);
        if (b && (pressed_ & b)) fire("wasPressed");
        if (b && (released_ & b)) fire("wasReleased");
        fire(down ? "isPressed" : "isNotPressed");
        if (FsmInstance::given(p.get("isPressedBool"))) f.store(p.get("isPressedBool"), down ? 1.f : 0.f);
    }
    void checkMenuInput(Slot& s, FsmTable::Value p) {
        auto& f = s.fsm;
        if (FsmInstance::given(p.get("activeBool")) && !f.flag(p.get("activeBool"))) return;
        const auto fire = [&](const char* k) { const int e = f.eventId(p.get(k)); if (e >= 0) defer(s, e, 0, false); };
        if (pressed_ & RoomFsmGame::Jump) fire("submitPressed");
        if (!(p.get("ignoreAttack").boolean()) && (pressed_ & RoomFsmGame::Attack)) fire("cancelPressed");
    }
    struct Shake { Slot* slot; unsigned gen; std::uint32_t go; float ex, ey, duration, timer, clock, next, fps, sx, sy; bool loop; int stop;
                   bool done = false; };
    std::vector<Shake> shakes_;
    // One ShakePositionV2 update; returns false once it has finished (back at the start, StopEvent sent).
    bool shakeStep(Shake& k, float dt) {
        Object* o = find(k.go); if (!o) return false;
        k.timer += dt; k.clock += dt;
        if (k.fps > 0) { if (k.clock < k.next) return true; k.next = k.clock + 1 / k.fps; }
        const float scale = k.loop ? 1.f : std::max(0.f, std::min(1.f, 1 - k.timer / k.duration));
        const auto r = [&] { return 2 * float(k.slot->fsm.draw() % 10001) / 10000 - 1; };
        const float rx = r(), ry = r(); (void)r();
        o->x = k.sx + k.ex * rx * scale; o->y = k.sy + k.ey * ry * scale; o->changed = true;
        if (!k.loop && k.timer > k.duration) {
            o->x = k.sx; o->y = k.sy;
            if (k.stop >= 0) defer(*k.slot, k.stop, 0, true);
            return false;
        }
        return true;
    }
    void shake(float dt) {
        for (std::size_t i = 0; i < shakes_.size();) {
            auto& k = shakes_[i];
            const bool live = k.gen == k.slot->fsm.generation() && runnable(*k.slot);
            if (live && shakeStep(k, dt)) { ++i; continue; }
            if (!live) if (auto* o = find(k.go)) { o->x = k.sx; o->y = k.sy; }
            shakes_.erase(shakes_.begin() + std::ptrdiff_t(i));
        }
    }
    // CreatePoolObjects copies of a prefab parented to a pool (chest geo, Crossroads_09 floor debris): not room objects,
    // so SpawnFromPool hands them to the game's fling (RoomFsmGame::fling) from the pool's position.
    struct PoolFill { std::uint32_t pool; const char* asset; int prefab, count; float varX, varY; };
    std::vector<PoolFill> poolFills_;
    std::vector<Deferred> heroWaits_;  // WaitForHeroInPosition until the hero is placed
    std::vector<SideCheck> sides_, sideScratch_;
    // The last 2D collision contact of an object (Fsm.Collision2DInfo for GetCollision2dInfo): the surface normal and
    // contact point of the terrain contact that sent its collision event (side checks, landings, external bodies).
    struct Contact2d { std::uint32_t go; float nx, ny, px, py; };
    std::vector<Contact2d> contacts2d_;
    // Recoil components (HRR1) and their state (Recoil.cs, decompiled in build/psp/enemy-bridge-decomp.txt):
    // state 0 Ready, 1 Frozen, 2 Recoiling.
    struct RecoilComp { RoomFsms* room = nullptr; std::uint32_t owner = 0; float speedBase = 15, duration = .5f; std::uint8_t flags = 0;
                        int state = 0; float remaining = 0, speed = 0, dx = 0, dy = 0, originX = 0, originY = 0; bool sweeping = false; };
    std::vector<RecoilComp> recoilsInit_, recoils_;
    // Mecanim clips (HRA1) and the ones playing: AnimatorPlay starts a state's clip on its Animator, which then
    // writes the curves (local position of a root object, GameObject active of its children) every frame until
    // the clip ends (non-looping clips hold their last value) or SetAnimator switches the Animator off.
    struct AnimSeg { float t, a, b, c, d; };
    struct AnimCurve { std::uint32_t target = 0; std::uint8_t kind = 0; unsigned first = 0, count = 0; };
    struct AnimClip { std::uint32_t owner = 0; char state[32] = {}; float length = 0; unsigned firstCurve = 0, curves = 0; };
    struct AnimPlay { std::uint32_t owner; unsigned clip; float t; bool on; bool active = false; };
    std::vector<AnimSeg> animSegs_; std::vector<AnimCurve> animCurves_; std::vector<AnimClip> animClips_;
    std::vector<AnimPlay> animPlays_;
    struct MovingDamage { std::uint32_t owner; std::uint8_t amount, type; bool shadow;
                          float x = 0, y = 0; RoomFsmGame::Box box{};  // where the object and its collider were loaded
                          bool bound = false; };                              // by addObjectDamage
    std::vector<MovingDamage> movingDamage_;
    void stepMovingDamage() {
        if (movingDamage_.empty() || game_->heroRespawning()) return;
        const auto body = game_->heroBox(), hurtbox = game_->heroTriggerBox();
        for (const auto& damage : movingDamage_) {
            const auto& hero = damage.type == 1 ? body : hurtbox;  // spikes and acid meet HeroBox, as the room's own records do
            const auto* object = find(damage.owner);
            if (!object || !object->colliderOn || (!damage.bound && !object->trigger)) continue;
            auto box = worldBox(*object);
            // A level object an FSM places keeps the collider box of its first place: the box follows the object here.
            if (damage.bound && !(object->flags & 128) &&
                std::fabs((box.right - box.left) - (damage.box.right - damage.box.left)) < .01f &&
                std::fabs((box.top - box.bottom) - (damage.box.top - damage.box.bottom)) < .01f) {
                const float dx = object->x - damage.x, dy = object->y - damage.y;
                box = {damage.box.left + dx, damage.box.bottom + dy, damage.box.right + dx, damage.box.top + dy};
            }
            if (!overlap(hero, box) || !activeInHierarchy(damage.owner) || !outlineTouches(*object, hero)) continue;
            const int amount = object->damageHero < 0 ? damage.amount : object->damageHero;
            if (amount > 0) game_->contactDamage(amount, damage.type, object->x, damage.shadow);
        }
    }
    std::vector<std::pair<std::uint32_t, unsigned>> animChildren_;
    bool animHierarchyDirty_ = true;
    void playMecanim(std::uint32_t owner, const char* state, float normalizedTime = 0.f) {
        for (unsigned index = 0; owner && state && index < animClips_.size(); ++index) {
            const auto& clip = animClips_[index];
            if (clip.owner != owner || std::strcmp(clip.state, state)) continue;
            const AnimPlay play{owner, index, std::max(0.f, normalizedTime) * clip.length, true};
            auto previous = std::find_if(animPlays_.begin(), animPlays_.end(),
                [owner](const AnimPlay& running) { return running.owner == owner; });
            if (previous == animPlays_.end()) animPlays_.push_back(play);
            else *previous = play;
            animApply(play);
            break;
        }
    }
    std::vector<std::pair<std::uint32_t, int>> liftChains_;  // LiftChain.currentDirection per chain (0 none, 1 up, -1 down)
    float animValue(const AnimCurve& c, float t) const {
        const AnimSeg* g = &animSegs_[c.first];
        for (unsigned i = 1; i < c.count && animSegs_[c.first + i].t <= t; ++i) g = &animSegs_[c.first + i];
        const float d = t - g->t;
        return ((g->a * d + g->b) * d + g->c) * d + g->d;
    }
    static void animTranslate(Object& object, float dx, float dy) {
        if (!(object.flags & 128) && object.collider) {
            object.box.left += dx; object.box.right += dx;
            object.box.bottom += dy; object.box.top += dy;
        }
    }
    void carryPooledChildren(std::uint32_t owner, float dx, float dy, unsigned depth = 0) {
        if (depth == 64) return;
        const auto first = std::lower_bound(animChildren_.begin(), animChildren_.end(), std::make_pair(owner, 0u));
        for (auto child = first; child != animChildren_.end() && child->first == owner; ++child) {
            auto& descendant = objects_[child->second];
            if ((descendant.flags & 128) && descendant.parent && descendant.vx == 0 && descendant.vy == 0) {
                descendant.x += dx; descendant.y += dy;
            }
            carryPooledChildren(descendant.owner, dx, dy, depth + 1);
        }
    }
    void animTranslateChildren(std::uint32_t owner, float dx, float dy, unsigned depth = 0) {
        if (depth == 64) return;
        const auto first = std::lower_bound(animChildren_.begin(), animChildren_.end(), std::make_pair(owner, 0u));
        for (auto child = first; child != animChildren_.end() && child->first == owner; ++child) {
            auto& descendant = objects_[child->second];
            if (descendant.destroyed) continue;
            animTranslate(descendant, dx, dy);
            descendant.x += dx; descendant.y += dy;
            animTranslateChildren(descendant.owner, dx, dy, depth + 1);
        }
    }
    void refreshHierarchy() {
        if (animHierarchyDirty_) {
            animChildren_.clear();
            for (unsigned index = 0; index < objects_.size(); ++index) {
                if (objects_[index].parent) animChildren_.emplace_back(objects_[index].parent, index);
            }
            std::sort(animChildren_.begin(), animChildren_.end());
            animHierarchyDirty_ = false;
        }
    }
    // An FSM moved a Transform (SetPosition, SetPositionToObject, Translate): its children keep their local position
    // ("Fly Spawn" brings Gruz Mother's flies from under the room to her corpse). The game moves an enemy's children.
    void carryChildren(std::uint32_t owner, float fromX, float fromY) {
        const Object* o = find(owner);
        if (!o || o->external) return;
        const float dx = o->x - fromX, dy = o->y - fromY;
        if (dx == 0.f && dy == 0.f) return;
        refreshHierarchy();
        animTranslateChildren(owner, dx, dy);
    }
    void animPlace(Object& object, float x, float y) {
        const float dx = x - object.x, dy = y - object.y;
        if (dx == 0.f && dy == 0.f) return;
        refreshHierarchy();
        animTranslate(object, dx, dy);
        object.x = x; object.y = y;
        animTranslateChildren(object.owner, dx, dy);
    }
    void animApply(const AnimPlay& a) {
        const AnimClip& c = animClips_[a.clip];
        const float t = std::min(a.t, c.length);
        float px = 0, py = 0; bool hx = false, hy = false; std::uint32_t root = 0;
        for (unsigned i = 0; i < c.curves; ++i) {
            const AnimCurve& v = animCurves_[c.firstCurve + i];
            const float x = animValue(v, t);
            if (v.kind == 0) { px = x; hx = true; root = v.target; }
            else if (v.kind == 1) { py = x; hy = true; root = v.target; }
            else if (v.kind == 3) setActive(v.target, x > .5f);
            else if (v.kind == 4 || v.kind == 5) {
                if (auto* object = find(v.target)) {
                    if (v.kind == 4) animPlace(*object, object->initialX + x, object->y);
                    else animPlace(*object, object->x, object->initialY + x);
                }
            } else if (v.kind == 6) {
                if (auto* object = find(v.target)) {
                    float localY = object->y;
                    if (i + 1 < c.curves) {
                        const auto& next = animCurves_[c.firstCurve + i + 1];
                        if (next.target == v.target && next.kind == 7) localY = animValue(next, t);
                    }
                    float worldX = x, worldY = localY;
                    if (const auto* parent = find(object->parent)) toWorld(*parent, x, localY, worldX, worldY);
                    animPlace(*object, worldX, worldY);
                }
            } else if (auto* object = find(v.target)) {
                if (v.kind == 8) object->scaleX = x;
                else if (v.kind == 9) object->scaleY = x;
                else if (v.kind == 10 && object->visible != (x > .5f)) {
                    object->visible = x > .5f; object->changed = true; ++revision_;
                } else if (v.kind == 11) {
                    const auto frame = static_cast<unsigned>(std::clamp(x, 0.f, 63.f));
                    if (object->clip != "@mecanim" || object->clipFrame != frame) {
                        object->clip = "@mecanim"; object->clipFrame = frame; ++object->clipPlays; clipsChanged_ = true;
                    }
                    object->clipPaused = true;
                }
            }
        }
        if (root && (hx || hy)) if (Object* o = find(root)) animPlace(*o, hx ? px : o->x, hy ? py : o->y);
    }
    void animStep(float dt) {
        for (auto& a : animPlays_) {
            const auto& clip = animClips_[a.clip];
            if (clip.state[0] == '@') {
                if (!activeInHierarchy(a.owner)) { a.active = false; continue; }
                if (!a.on) continue;
                if (!a.active) { a.active = true; a.t = 0; animApply(a); continue; }
                if (clip.length > 0 && !std::strcmp(clip.state, "@default-loop")) {
                    a.t = std::fmod(a.t + dt, clip.length); animApply(a); continue;
                }
            }
            if (!a.on || a.t > clip.length) continue;
            a.t += dt; animApply(a);
        }
    }
    RecoilComp* recoilOf(std::uint32_t go) {
        const auto it = std::lower_bound(recoils_.begin(), recoils_.end(), go,
            [](const RecoilComp& recoil, std::uint32_t owner) { return recoil.owner < owner; });
        return it != recoils_.end() && it->owner == go ? &*it : nullptr;
    }
    // Recoil.UpdatePhysics for one fixed step: Frozen holds the body still; Recoiling sweeps it along the attack
    // direction at recoilSpeed against terrain (Sweep, layer 8), stopping the sweep at the first hit.
    void syncHitPosition(std::uint32_t owner) {
        auto* object = find(owner);
        Vec2 position;
        if (!object || !object->external || !game_ || !game_->sharedEnemyPosition(owner, position)) return;
        const float dx = position.x - object->x, dy = position.y - object->y;
        object->x = position.x; object->y = position.y;
        object->box.left += dx; object->box.right += dx;
        object->box.bottom += dy; object->box.top += dy;
        syncRecoilBounds(owner, position.x, position.y);
    }
    static void acceptedRecoilHit(void* context, const NailHit& hit, const NailContact* contact) {
        const auto& recoil = *static_cast<const RecoilComp*>(context);
        if (contact) recoil.room->syncHitPosition(recoil.owner);
        recoil.room->recoilFromHit(recoil.owner, hit);
    }
    void recoilFromHit(std::uint32_t owner, const NailHit& hit) {
        const int card = hit.direction == Strike::Right ? 0 : hit.direction == Strike::Up ? 1 :
                         hit.direction == Strike::Left ? 2 : 3;
        beginRecoil(owner, card, hit.recoilMultiplier);
    }
    void beginRecoil(std::uint32_t owner, int card, float magnitude) {
        auto* recoil = recoilOf(owner);
        if (!recoil || recoil->state != 0) return;
        if (recoil->flags & 1) {
            recoil->state = 1; recoil->remaining = recoil->duration;
            if (auto* object = find(owner)) { object->vx = 0; object->vy = 0; }
            sendToFsm(owner, "Climber Control", "FREEZE IN PLACE");
        } else if (card != 1 || !(recoil->flags & 2)) {
            static constexpr float direction[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
            static constexpr const char* side[4] = {"HIT RIGHT", "HIT UP", "HIT LEFT", "HIT DOWN"};
            recoil->state = 2; recoil->speed = recoil->speedBase * magnitude; recoil->sweeping = true;
            recoil->remaining = recoil->duration; recoil->dx = direction[card][0]; recoil->dy = direction[card][1];
            if (card == 0 || card == 2) sendTo(owner, "RECOIL HORIZONTAL");
            sendTo(owner, side[card]);
        }
    }
    void recoilStep(RecoilComp& r, float dt) {
        if (r.state == 0) return;
        Object* o = find(r.owner);
        if (!o || o->destroyed || o->dead || !activeInHierarchy(r.owner)) { r.state = 0; return; }
        if (r.state == 1) { o->vx = 0; o->vy = 0; }
        else if (r.sweeping) {
            const auto box = o->external ? o->box : worldBox(*o);
            const float pivotX = o->external ? r.originX : (o->flags & 128) ? o->x : o->initialX;
            const float pivotY = o->external ? r.originY : (o->flags & 128) ? o->y : o->initialY;
            const bool haveBox = box.right > box.left && box.top > box.bottom;
            const float halfX = haveBox ? (box.right - box.left) * .5f : 0.f;
            const float halfY = haveBox ? (box.top - box.bottom) * .5f : 0.f;
            const float centerX = haveBox ? (box.left + box.right) * .5f - pivotX : 0.f;
            const float centerY = haveBox ? (box.bottom + box.top) * .5f - pivotY : 0.f;
            constexpr float skin = .1f;
            float distance = r.speed * dt;
            if (game_ && distance > 0) for (int ray = -1; ray <= 1; ++ray) {
                const float x = o->x + centerX + halfX * (r.dx + ray * std::abs(r.dy)) - r.dx * skin;
                const float y = o->y + centerY + halfY * (r.dy + ray * std::abs(r.dx)) - r.dy * skin;
                float hit;
                if (game_->terrainRay(x, y, r.dx, r.dy, distance + skin, hit)) {
                    r.sweeping = false;
                    distance = std::max(0.f, std::min(distance, hit - skin));
                }
            }
            if (distance > 0) { o->x += r.dx * distance; o->y += r.dy * distance; }
        }
        r.remaining -= dt;
        if (r.remaining <= 0) r.state = 0;  // CancelRecoil
    }
    void contact2d(std::uint32_t go, float nx, float ny, float px, float py) {
        for (auto& c : contacts2d_) if (c.go == go) { c = {go, nx, ny, px, py}; return; }
        contacts2d_.push_back({go, nx, ny, px, py});
    }
    std::uint32_t rng_ = 0x9e3779b9u;  // RandomlyFlipFloat, IdleBuzz (Random.value / Random.Range)
    float random01() { rng_ = rng_ * 1664525u + 1013904223u; return float(rng_ >> 8) / 16777216.f; }
    float range(float a, float b) { return a + (b - a) * random01(); }
    // An AudioClip reference as the tables carry it: {go: pathId, asset: "sharedassetsN.assets"}.
    static FsmAudioClip audioClip(FsmTable::Value v) {
        FsmAudioClip c;
        if (!v.valid() || !v.get("asset").valid()) return c;
        c.asset = v.get("asset").string(); c.pathId = std::uint32_t(v.get("go").number());
        return c;
    }
    unsigned audioMisses_ = 0;  // clip plays the platform did not admit (diagnostics)
    // IdleBuzz (decompiled): a body drifting around its start point (Fungus3_archive_02 zap drift).
    struct Buzz { Slot* slot; unsigned gen; std::uint32_t go; float waitMin, waitMax, speedMax, accelMax, rangeX, rangeY, sx, sy, ax, ay, wait,
                   accelMin = 0; };
    std::vector<Buzz> buzzes_, buzzScratch_;
    // ...OverTime / ...Time spawners (decompiled): every frequency seconds while the state runs, the one-shot action again.
    struct Repeat { Slot* slot; unsigned gen; const char* type; FsmTable::Value p; float frequency, timer; };
    std::vector<Repeat> repeats_, repeatScratch_;
    void buzz(Buzz& b, Object& o) {
        const float lo[2] = {b.sx - b.rangeX, b.sy - b.rangeY}, hi[2] = {b.sx + b.rangeX, b.sy + b.rangeY}, pos[2] = {o.x, o.y};
        float* v[2] = {&o.vx, &o.vy}; float* a[2] = {&b.ax, &b.ay};
        for (int k = 1; k >= 0; --k) {  // y first, as the original
            if (pos[k] < lo[k]) { if (*v[k] < 0) { *a[k] = b.accelMax / 2000.f; *v[k] /= 1.125f; b.wait = range(b.waitMin, b.waitMax); } }
            else if (pos[k] > hi[k] && *v[k] > 0) { *a[k] = -b.accelMax / 2000.f; *v[k] /= 1.125f; b.wait = range(b.waitMin, b.waitMax); }
        }
        if (b.wait <= 1e-6f) {
            for (int k = 1; k >= 0; --k)
                // IdleBuzzV3: Random.Range(accelerationMin, max) / (-max, accelerationMin); the others use 0 there.
                *a[k] = (pos[k] < lo[k] ? range(b.accelMin, b.accelMax) : pos[k] > hi[k] ? range(-b.accelMax, b.accelMin)
                                                    : range(-b.accelMax, b.accelMax)) / 2000.f;
            b.wait = range(b.waitMin, b.waitMax);
        }
        if (b.wait > 1e-6f) b.wait -= fixedStep;
        for (int k = 0; k < 2; ++k) { *v[k] += *a[k]; if (*v[k] > b.speedMax) *v[k] = b.speedMax; if (*v[k] < -b.speedMax) *v[k] = -b.speedMax; }
    }
    static constexpr float gravityY = -60.f;  // Physics2DSettings m_Gravity (globalgamemanagers)
    std::uint32_t revision_ = 1;  // bumped whenever an object's activity, renderer, collider or alpha changes
    unsigned pressed_ = 0;
};

}  // namespace hk3ds
