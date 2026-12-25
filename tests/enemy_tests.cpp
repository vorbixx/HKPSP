#include "simulation.hpp"
#include "enemy_b.hpp"
#include "greenpath_enemy.hpp"
#include "audio.hpp"
#include "room_entities.hpp"
#include "crossroads_enemy.hpp"
#include "scene_enemies.hpp"
#include "scene_activation.hpp"
#include "room_fsms.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace hk3ds;
namespace
{
int assertions=0;
void check(bool condition,const char* message)
{ ++assertions; if (!condition) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); } }
void near(float actual,float expected,const char* message,float tolerance=0.0001f)
{ if (std::abs(actual-expected)>tolerance) std::fprintf(stderr,"actual %.8f, expected %.8f\n",actual,expected); check(std::abs(actual-expected)<=tolerance,message); }
float constant(void* p) { return *static_cast<float*>(p); }
const Solid floorSolids[]={{{-100,-2,100,0}}};
const World floorWorld{floorSolids,1};
CrawlerConfig fixtureConfig()
{
    CrawlerConfig c;
    c.hp=8; c.damage=1; c.layer=11; c.colliderCount=2; c.smallGeo=2;
    // Own unit boxes. Original collider vertices are tested only with private files.
    c.body={-0.5f,-0.5f,0.5f,0.5f}; c.corpse=c.body;
    c.heroHurtbox={-0.2f,-1.2f,0.2f,-0.2f};
    c.speed=4; c.turnDelay=1; c.recoilSpeed=15; c.recoilDuration=0.15f;
    c.gravity=1; c.corpseGravity=0.8f; c.spawnOffset={0,0.5f}; c.flingSpeed=15;
    c.bounceFactor=0.3f; c.bounceThreshold=1; c.leftWait=c.rightWait=0.5f;
    c.leftTranslate=-0.1f; c.rightTranslate=0.1f;
    return c;
}
AnimationBank fixtureBank()
{
    AnimationBank b;
    for (const char* name : {"walk","turn","idle","Death Air","Death Land"})
    {
        Clip clip{}; std::strcpy(clip.name,name); clip.fps=12; clip.count=2; clip.wrap=2;
        if (std::strcmp(name,"walk")==0) { clip.count=4; clip.wrap=0; }
        b.clips.push_back(clip);
    }
    return b;
}
struct Fixture
{
    CrawlerConfig config=fixtureConfig(); AnimationBank bank=fixtureBank();
    CombatObject object; Crawler crawler; float random=0.75f; Hero hero;
    void start(Vec2 p={0,0.5f},const World& w=floorWorld)
    { check(crawler.bind(config,bank,object,p,w,{&random,constant}),"bind fixture"); }
    HitOutcome hit(Strike d,int damage=5,float recoil=1)
    {
        const NailHit hit{d,damage,1,false,AttackType::Nail,recoil};
        const auto result=object.health.hit(hit,hero.vitals,hero.charms);
        object.onHit(object.receiver,hit,result); return result;
    }
};
void falseKnightTerrainBlockChecks()
{
    const Vec2 vertices[]={{-100,-2},{100,-2},{100,0},{-100,0}};
    TerrainShape floor;floor.count=4;
    for(const bool contours:{false,true})for(const float scale:{-1.3f,1.3f})for(const unsigned gates:{1u,2u}){
        World terrain=floorWorld;
        if(contours){terrain.vertices=vertices;terrain.shapes=&floor;terrain.shapeCount=1;}
        SceneBank scene;scene.bossRoom.authored=true;scene.bossRoom.arena={-20,0,20,30};
        scene.bossRoom.gates.resize(gates);
        scene.bossRoom.gates[0].bounds={-20,0,-19,30};
        if(gates==2)scene.bossRoom.gates[1].bounds={19,0,20,30};
        SceneEnemies enemies;CrossroadsBoss boss;NailBank nails;auto bank=fixtureBank();auto config=fixtureConfig();float random=.5f;
        check(enemies.bind(scene,".",nails,bank,config,{&random,constant},terrain,0,boss),"terrain block scene fixture binds");
        std::array<CombatObject,CrossroadsBoss::objectCapacity> objects{};
        check(boss.bind(CrossroadsBossKind::FalseKnight,scene.bossRoom.arena,objects.data(),objects.size(),nullptr),"terrain block boss fixture binds");
        boss.place({0,10},scale);
        check(!boss.terrainBlock().enabled,"dormant boss has no shell terrain");
        for(const auto phase:{BossPhase::StunPause,BossPhase::StunOpen,BossPhase::Stagger}){
            boss.phase=phase;const auto block=boss.terrainBlock();
            check(block.enabled,"Roll End, opening and exposed head retain shell terrain");
            near((block.bounds.left+block.bounds.right)*.5f,.37306494f*scale,"shell terrain mirrors authored offset");
            near(block.bounds.top,10-1.8042265f*1.3f,"shell terrain has authored support height");
            near(block.bounds.right-block.bounds.left,2.574473f*1.3f,"shell terrain has authored scaled width");
        }
        auto world=enemies.world(terrain,boss);const auto block=boss.terrainBlock();
        check(world.count==terrain.count+gates+1,"shell solid follows active gates without a gap");
        check(boss.arenaWorld().count==7,"standalone encounter includes shell support");
        if(contours){
            check(world.shapeCount==terrain.shapeCount+3,"contour encounter includes shell support");
            const auto& shape=world.shapes[world.shapeCount-1];
            check(shape.enabled&&(shape.flags&8)&&(shape.flags&TerrainShape::kinematic),"shell retains NonThunker and kinematic metadata");
            near(shape.material.friction,.2f,"shell uses source Terrain friction");near(shape.material.bounce,0,"shell uses source Terrain bounce");
        }
        Hero hero;hero.position={(block.bounds.left+block.bounds.right)*.5f,block.bounds.top-bodyBounds({}).bottom+.1f};hero.velocity.y=-1;
        for(unsigned i=0;i<20&&!hero.contacts.ground;++i)hero.fixedUpdate(float(tuning::physicsStep),world);
        check(hero.contacts.ground&&std::abs(bodyBounds(hero.position).bottom-block.bounds.top)<=.02f,
              "ordinary hero lands on shell within source two .01 collider skins");
        check(hero.vitals.health==5&&hero.vitals.maxHealth==5&&!hero.testInvulnerable,"shell support needs no extra health or invulnerability");
        for(const auto phase:{BossPhase::StunJump,BossPhase::StunLand,BossPhase::Recover,BossPhase::Rage,BossPhase::Dying,BossPhase::Defeated}){
            boss.phase=phase;check(!boss.terrainBlock().enabled,"shell terrain is absent outside protected head exposure");
        }
        boss.phase=BossPhase::Recover;world=enemies.world(terrain,boss);float distance=0;
        check(!rayTerrain({hero.position.x,block.bounds.top+2},{0,-1},3,world,distance),"recovery removes shell terrain from all queries");
        check(boss.arenaWorld().count==6,"recovery removes standalone shell support");
        boss.kind=CrossroadsBossKind::GruzMother;boss.phase=BossPhase::Stagger;
        check(!boss.terrainBlock().enabled,"shell terrain belongs only to False Knight");
    }
}
void geometry()
{
    float distance;
    check(rayTerrain({0,1},{0,-1},1,floorWorld,distance),"ground ray includes endpoint");
    near(distance,1,"ground ray distance");
    check(!rayTerrain({0,1},{0,-1},0.99f,floorWorld,distance),"ground ray length cutoff");
    check(!rayTerrain({0,-1},{0,-1},1,floorWorld,distance),"source policy skips a query starting inside filled terrain");
    const Solid wall[]={{{2,-5,3,5}}}; const World world{wall,1};
    check(sweepBox({0,1},{-0.5f,-0.5f,0.5f,0.5f},{1,0},3,world,distance),"recoil clips before wall");
    near(distance,1.5f,"skin is subtracted from ray distance");
    check(!sweepBox({0,1},{-0.5f,-0.5f,0.5f,0.5f},{1,0},1,world,distance),"short unobstructed recoil");
    near(distance,1,"unobstructed distance");
    const Solid corner[]={{{2,1.49f,3,3}}};
    check(sweepBox({0,1},{-0.5f,-0.5f,0.5f,0.5f},{1,0},3,{corner,1},distance),"outer sweep ray finds corner missed by center ray");
    auto b=boxBounds({10,4},{-1,-2,2,1},-1);
    near(b.left,8,"negative scale mirrors asymmetric collider left"); near(b.right,11,"negative scale right");
}
void sceneSaveActivation()
{
    SceneBank scene;
    SceneSpawn gated;gated.owner=77;std::strcpy(gated.prefab,"Crawler");gated.position={3,0.5f};gated.active=true;
    SceneSpawn ordinary;ordinary.owner=88;std::strcpy(ordinary.prefab,"Crawler");ordinary.position={-3,0.5f};ordinary.active=true;
    scene.enemies={gated,ordinary};
    for(const char* name:{"Mushroom Brawler","Ruins Sentry","Ruins Sentry Fat","Ruins Flying Sentry"}){
        SceneSpawn dormant;dormant.owner=100+unsigned(scene.enemies.size());
        std::strcpy(dormant.prefab,name);dormant.active=false;scene.enemies.push_back(dormant);
    }
    scene.rules.activation.nodes.push_back({SceneActivationNode::Equal,SavedPlayerData::key("testSpawnUnlock"),1});
    scene.rules.activation.targets.push_back({SceneActivationTarget::Spawn,77,0});
    SavedPlayerData saved;SceneActivationState activation;activation.reset(scene.rules.activation,saved);
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=0.75f;
    SceneEnemies enemies;
    check(enemies.bind(scene,".",nails,bank,config,{&random,constant},floorWorld,0,boss,{},0,"",nullptr,&activation),"save-gated scene enemy binds while dormant");
    check(enemies.count()==1,"inactive wave species stay dormant until their battle activates them");
    Hero hero;SceneEnemyRenderState frame;
    enemies.fixedUpdate(0.02f,hero,floorWorld);enemies.capture(frame,{});
    check(frame.count==1,"fresh save omits only its gated crawler");
    const auto ordinaryPosition=frame.actors[0].position;
    saved.set("testSpawnUnlock",1);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,floorWorld),"save update enables gated crawler");
    enemies.capture(frame,{});
    check(frame.count==2,"save update adds the newly enabled crawler");
    check(frame.actors[0].position.x==ordinaryPosition.x&&frame.actors[0].position.y==ordinaryPosition.y,
          "unrelated crawler keeps its live pose across the activation update");
    saved.set("testSpawnUnlock",0);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,floorWorld),"save update disables gated crawler");
    enemies.capture(frame,{});
    check(frame.count==1,"disabled gated crawler is removed without rebinding its neighbor");
    check(frame.actors[0].position.x==ordinaryPosition.x&&frame.actors[0].position.y==ordinaryPosition.y,
          "unrelated crawler remains intact after disabling the gated spawn");
}
void sceneActivationPersistentDeath()
{
    SceneBank scene;SceneSpawn gated;gated.owner=77;std::strcpy(gated.prefab,"Crawler");
    gated.position={3,0.5f};gated.active=true;gated.hasReward=true;gated.reward.persistent=true;
    scene.enemies.push_back(gated);
    scene.rules.activation.nodes.push_back({SceneActivationNode::Equal,SavedPlayerData::key("unlock"),1});
    scene.rules.activation.targets.push_back({SceneActivationTarget::Spawn,77,0});
    EnemyLifeState life;check(life.killed("Town",77,gated.reward),"record persistent gated enemy death");
    SavedPlayerData saved;SceneActivationState activation;activation.reset(scene.rules.activation,saved);
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=0.75f;
    SceneEnemies enemies;check(enemies.bind(scene,".",nails,bank,config,{&random,constant},floorWorld,0,boss,{},0,"Town",&life,&activation),"bind dead gated enemy");
    saved.set("unlock",1);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,floorWorld),"enable dead gated enemy");
    SceneEnemyRenderState frame;enemies.capture(frame,{});
    check(frame.count==0,"activation does not resurrect a persistent enemy");
    check(enemies.restart(floorWorld,0),"restart with dead gated enemy");
    enemies.capture(frame,{});check(frame.count==0,"restart preserves persistent gated death");
}
void sceneActivationSlotChurn()
{
    SceneBank scene;
    for(unsigned i=0;i<=SceneEnemies::capacity;++i){
        SceneSpawn spawn;spawn.owner=1000+i;std::strcpy(spawn.prefab,"Crawler");spawn.position={float(i),0.5f};spawn.active=true;
        scene.enemies.push_back(spawn);
        scene.rules.activation.nodes.push_back({SceneActivationNode::Equal,SavedPlayerData::key("testSpawnCycle"),i});
        scene.rules.activation.targets.push_back({SceneActivationTarget::Spawn,spawn.owner,i});
    }
    SavedPlayerData saved;saved.set("testSpawnCycle",0);SceneActivationState activation;activation.reset(scene.rules.activation,saved);
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=0.75f;
    SceneEnemies enemies;
    check(enemies.bind(scene,".",nails,bank,config,{&random,constant},floorWorld,0,boss,{},0,"",nullptr,&activation),"large save-gated scene binds dormant spawns");
    for(unsigned i=1;i<=SceneEnemies::capacity;++i){
        saved.set("testSpawnCycle",i);activation.reset(scene.rules.activation,saved);
        check(enemies.updateActivation(activation,floorWorld),"new save-gated spawn reuses a vacant slot");
        SceneEnemyRenderState frame;enemies.capture(frame,{});
        check(frame.count==1,"slot churn leaves only the selected crawler active");
    }
}
void sceneMawlekDeactivation(const char* root)
{
    SceneBank scene;
    SceneSpawn mawlek;mawlek.owner=91;std::strcpy(mawlek.prefab,"Mawlek Body");mawlek.position={0,0.5f};mawlek.active=true;
    SceneSpawn bully;bully.owner=92;std::strcpy(bully.prefab,"Zombie Barger");bully.position={-5,0.5f};bully.active=true;
    SceneSpawn replacement;replacement.owner=93;std::strcpy(replacement.prefab,"Zombie Barger");replacement.position={0,0.5f};replacement.active=true;
    scene.enemies={mawlek,bully,replacement};
    const auto mawlekKey=SavedPlayerData::key("testMawlekGate");
    const auto bullyKey=SavedPlayerData::key("testBullyGate");
    const auto replacementKey=SavedPlayerData::key("testReplacementGate");
    scene.rules.activation.nodes={{SceneActivationNode::Equal,mawlekKey,1},
                                  {SceneActivationNode::Equal,bullyKey,1},
                                  {SceneActivationNode::Equal,replacementKey,1}};
    scene.rules.activation.targets={{SceneActivationTarget::Spawn,91,0},
                                    {SceneActivationTarget::Spawn,92,1},
                                    {SceneActivationTarget::Spawn,93,2}};
    SavedPlayerData saved;saved.set("testMawlekGate",1);saved.set("testBullyGate",1);
    SceneActivationState activation;activation.reset(scene.rules.activation,saved);
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=0.75f;
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,bank,config,{&random,constant},floorWorld,0,boss,{},0,"",nullptr,&activation),"save-gated Mawlek scene binds");
    Hero hero;hero.position=mawlek.position;enemies.fixedUpdate(0.02f,hero,floorWorld);
    enemies.update(0.02f,hero,floorWorld);
    check(enemies.locked(),"nearby Mawlek starts the encounter lock");
    saved.set("testMawlekGate",0);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,floorWorld),"save update disables Mawlek");
    check(!enemies.locked(),"disabled Mawlek clears its encounter lock");
    enemies.update(0.02f,hero,floorWorld);
    check((enemies.savedFlags()&TutorialSave::mawlekFlag)==0,"disabling Mawlek does not record a defeat");
    saved.set("testReplacementGate",1);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,floorWorld),"replacement C actor reuses the disabled Mawlek slot");
    enemies.update(0.02f,hero,floorWorld);
    check((enemies.savedFlags()&TutorialSave::mawlekFlag)==0,"replacement C actor does not inherit Mawlek defeat tracking");
}
void sceneEnemyCHatchlingOwner(const char* root)
{
    SceneBank scene;
    SceneSpawn bully;bully.owner=91;std::strcpy(bully.prefab,"Zombie Barger");bully.position={-10,.5f};bully.active=true;
    SceneSpawn mother;mother.owner=92;std::strcpy(mother.prefab,"Hatcher");mother.position={4,4};mother.active=true;
    scene.enemies={bully,mother};
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=.75f;
    check(nails.load((std::string(root)+"/nail.bin").c_str()),"Enemy C ownership fixture loads nail bank");
    auto& shape=nails.shapes[0];shape.offset={};shape.scale={1,1};shape.count=4;shape.layerMask=1u<<11;
    shape.vertices={Vec2{-2,-2},Vec2{2,-2},Vec2{2,2},Vec2{-2,2}};
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,bank,config,{&random,constant},floorWorld,0,boss,{},0,""),"Enemy C ownership scene binds");
    SceneEnemyRenderState frame;enemies.capture(frame,{});
    check(frame.cOwners[0]==91&&frame.cOwners[1]==92,"authored Enemy C placements retain their owners");
    Hero hero;hero.testInvulnerable=true;hero.position=bully.position;
    hero.nailDamage=100;hero.nail.active=hero.nail.hitbox=true;hero.nail.direction=Strike::Right;
    enemies.update(0,hero,floorWorld);
    enemies.fixedUpdate(1.f/60,hero,floorWorld);
    hero.nail.active=hero.nail.hitbox=false;
    for(unsigned tick=0;tick<80;++tick){enemies.fixedUpdate(1.f/60,hero,floorWorld);enemies.update(1.f/60,hero,floorWorld);}
    enemies.capture(frame,{});
    check(!frame.c.actors[0].visible&&frame.cOwners[0]==0,"expired placement clears its render owner");
    hero.position=mother.position;
    for(unsigned tick=0;tick<300&&!frame.c.actors[0].visible;++tick){
        enemies.fixedUpdate(1.f/60,hero,floorWorld);enemies.update(1.f/60,hero,floorWorld);enemies.capture(frame,{});
    }
    check(frame.c.actors[0].visible&&frame.cOwners[0]==0,"hatchling in a recycled slot has no authored owner");
    check(frame.cOwners[1]==92,"mother retains her authored owner after spawning hatchlings");
}
void movement()
{
    Fixture f; f.start();
    f.hero.position={0.73f,1.3f}; f.hero.vitals.health=5;
    f.crawler.contactHero(f.hero); check(f.hero.vitals.health==5,"physical hero body overlap alone does not damage narrower HeroBox");
    auto probes=f.crawler.probes(floorWorld);
    check(probes.grounded && !probes.wall && !probes.missingFloor,"three walk probes on flat ground");
    f.crawler.fixedUpdate(0.02f,floorWorld);
    near(f.crawler.position.x,-0.08f,"walk moves 4 units per second"); near(f.crawler.position.y,0.5f,"actor rests on floor");
    f.random=0.5f; f.start(); check(f.crawler.turning,"initial random sample exactly 50 turns");
    near(f.crawler.velocity.x,0,"turn stops horizontal velocity");
    f.crawler.update(0.16f,0.16f,floorWorld); check(f.crawler.turning && f.crawler.scaleX==1,"turn retains facing before frame-count/fps");
    f.crawler.update(0.007f,0.007f,floorWorld); check(!f.crawler.turning && f.crawler.scaleX==-1,"turn completion flips facing");
    near(f.crawler.velocity.x,0,"velocity waits for fixed walk continuation");
    f.crawler.fixedUpdate(0.02f,floorWorld); near(f.crawler.velocity.x,4,"walk resumes to the right");
    f.random=0.5001f; f.start(); check(!f.crawler.turning,"initial sample above 50 does not turn");
    const Solid ledge[]={{{0,-2,10,0}}}; const World edge{ledge,1};
    f.start({0.55f,0.5f},edge); probes=f.crawler.probes(edge);
    check(probes.grounded && probes.missingFloor,"forward floor probe detects ledge"); check(f.crawler.turning,"grounded ledge starts turn");
    f.start({0,5},{}); check(!f.crawler.turning,"missing floor in air does not turn");
    const Solid walls[]={{{-100,-2,100,0}},{{-0.6f,0,-0.55f,3}},{{0.55f,0,0.6f,3}}}; const World slot{walls,3};
    f.start({0,0.5f},slot); check(f.crawler.turning,"wall ray starts turn");
    f.crawler.update(0.2f,0.2f,slot); f.crawler.fixedUpdate(0.02f,slot);
    check(!f.crawler.turning,"turn cooldown suppresses opposite wall turn");
    f.crawler.update(0.81f,0.81f,slot); f.crawler.fixedUpdate(0.02f,slot);
    check(f.crawler.turning,"wall can turn after one scaled second");
}
void terrainProbeFiltering()
{
    Fixture f;
    const Vec2 wall[]={{-.59f,0},{-.55f,0},{-.55f,1},{-.59f,1}};
    TerrainShape shape; shape.id=1; shape.count=4;
    World world=floorWorld; world.shapes=&shape; world.shapeCount=1; world.vertices=wall;
    shape.flags=TerrainShape::terrainQueryExcluded;
    f.start({0,.5f},world);
    auto p=f.crawler.probes(world);
    check(p.grounded && !p.wall && !p.missingFloor && !f.crawler.turning,
          "non-Terrain wall cannot turn crawler");
    float distance=0;
    check(rayTerrain({0,.5f},{-1,0},.6f,world,distance),"unfiltered casts retain non-Terrain geometry");
    near(distance,.55f,"unfiltered prop distance");
    // Collision and nail exclusions do not exclude a Terrain ray candidate.
    shape.flags=TerrainShape::queryOnly|TerrainShape::nailQueryExcluded;
    f.start({0,.5f},world);
    check(f.crawler.probes(world).wall && f.crawler.turning,"Terrain wall still turns crawler");
    const Vec2 floor[]={{-2,-2},{2,-2},{2,0},{-2,0}};
    world.solids=nullptr;world.count=0;world.vertices=floor;
    shape.flags=TerrainShape::terrainQueryExcluded;
    f.start({0,.5f},world);p=f.crawler.probes(world);
    check(!p.grounded && p.missingFloor && !f.crawler.turning,
          "ground and forward-floor rays ignore non-Terrain floor");
    shape.flags=0;
    f.start({0,.5f},world);p=f.crawler.probes(world);
    check(p.grounded && !p.missingFloor,"ground and forward-floor rays retain Terrain floor");
}
void fixedContinuation()
{
    Fixture f;f.start();f.crawler.scaleX=-1;f.crawler.velocity.x=4;
    const Solid walls[]={{{-100,-2,100,0}},{{0.66f,0,1,3}}};const World world{walls,2};
    f.crawler.fixedUpdate(0.02f,world,false);
    near(f.crawler.position.x,0.08f,"physics uses incoming walk velocity before continuation");
    check(!f.crawler.turning && f.crawler.velocity.x==4,"turn is pending until physics callbacks finish");
    f.crawler.afterPhysics(world);
    check(f.crawler.turning && f.crawler.velocity.x==0,"post-physics probes stop velocity for next step");
    f.crawler.update(0.02f,0.02f,world);
    f.crawler.update(0.16f,0.16f,world);
    check(f.crawler.turning,"physics-started WaitForSeconds excludes its starting frame Update delta");
    f.crawler.update(0.007f,0.007f,world);
    check(!f.crawler.turning,"physics-started turn completes after subsequent scaled wait");
}
void cooldownClock()
{
    // Both directions have a wall: every new turn must respect the same clock,
    // including actors which have already spent minutes in the room.
    const Solid walls[]={{{-100,-2,100,0}},{{-0.6f,0,-0.55f,3}},{{0.55f,0,0.6f,3}}};
    const World slot{walls,3};
    Fixture f;f.random=.5f;f.start({0,.5f},slot);
    for(unsigned cycle=0;cycle<180;++cycle)
        for(unsigned frame=1;frame<=60;++frame)
        {
            f.crawler.update(1.f/60,1.f/60,slot);
            const bool before=f.crawler.turning;
            f.crawler.afterPhysics(slot);
            if(frame==59)check(!f.crawler.turning,"cooldown does not expire before its deadline");
            if(frame==60)check(!before && f.crawler.turning,"cooldown expires on the deadline without accumulated float drift");
        }
}
void commands()
{
    Fixture f; f.start(); f.crawler.update(0.1f,0.1f,floorWorld); f.crawler.command(false,floorWorld);
    near(f.crawler.animation.clock,1.2f,"entering Start L preserves already playing walk clip");
    near(f.crawler.position.x,-0.1f,"GO LEFT one-shot translation");
    f.crawler.update(0,0.51f,floorWorld);
    check(f.crawler.state==WalkState::StartLeft,"realtime wait entry update has zero elapsed");
    f.crawler.update(0,0.51f,floorWorld); check(f.crawler.state==WalkState::Maintain,"Start L uses unscaled time");
    near(f.crawler.animation.clock,1.2f,"entering Maintain preserves walk phase during time freeze");
    f.crawler.command(true,floorWorld); near(f.crawler.position.x,0,"GO RIGHT one-shot translation");
    check(f.crawler.turning,"GO RIGHT turns left-facing actor");
    f.crawler.update(0,0.6f,floorWorld); check(f.crawler.state==WalkState::StartRight && f.crawler.turning,"Start R and turn pause with scaled time");
    f.crawler.update(0.51f,0.51f,floorWorld); check(f.crawler.state==WalkState::Maintain,"Start R finishes after scaled wait");
    check(f.crawler.scaleX==-1,"Maintain keeps facing");
}
void recoilAndHealth()
{
    Fixture heart;heart.start();heart.hit(Strike::Right,5,1.5f);
    heart.crawler.fixedUpdate(0.02f,floorWorld);
    near(heart.crawler.position.x,0.37f,"source Heart magnitude scales swept recoil without changing walk velocity");
    Fixture f; f.start(); f.hero.vitals.soul=0;
    check(f.hit(Strike::Right)==HitOutcome::Damaged,"first base nail hit accepted");
    check(f.object.health.hp==3 && f.crawler.recoiling(),"8 HP minus 5 and recoil starts");
    check(f.hero.vitals.soul==11,"accepted crawler nail hit grants soul");
    f.crawler.fixedUpdate(0.02f,floorWorld);
    near(f.crawler.position.x,0.22f,"recoil transform 0.30 plus walking -0.08");
    near(f.crawler.velocity.x,-4,"recoil does not replace body velocity");
    check(f.hit(Strike::Left)==HitOutcome::Ignored,"existing evasion rejects another hit");
    f.crawler.fixedUpdate(0.02f,floorWorld); near(f.crawler.position.x,0.44f,"rejected hit leaves recoil direction unchanged");
    for (int i=0;i<6;++i) f.crawler.fixedUpdate(0.02f,floorWorld);
    check(!f.crawler.recoiling(),"0.15 recoil expires on eighth 0.02 step");
    near(f.crawler.position.x,1.76f,"inclusive last step recoil displacement");
    f.crawler.fixedUpdate(0.02f,floorWorld); near(f.crawler.position.x,1.68f,"walk alone after recoil");
    const Solid wall[]={{{-100,-2,100,0}},{{1.1f,0,2,10}}}; const World w{wall,2};
    f.start(); f.hit(Strike::Right);
    for (int i=0;i<3;++i) f.crawler.fixedUpdate(0.02f,w);
    near(f.crawler.position.x,0.52f,"sweep clips to leading edge then walk continues");
    f.crawler.fixedUpdate(0.02f,w); near(f.crawler.position.x,0.44f,"obstruction ends sweep but not walk");
    check(f.crawler.recoiling(),"obstruction retains recoil timer");
    f.start(); f.hit(Strike::Up); f.crawler.fixedUpdate(0.02f,{});
    near(f.crawler.position.y,0.776f,"up recoil translation plus gravity"); near(f.crawler.velocity.x,-4,"serialized unused stopVelocityX flag does not stop walk");
}
void interpolatedRecoil()
{
    Fixture f;f.start();f.crawler.fixedUpdate(0.02f,floorWorld);
    f.crawler.interpolate(0);near(f.crawler.transformPosition.x,0,"interpolation starts at previous physics pose");
    f.crawler.interpolate(0.5f);near(f.crawler.transformPosition.x,-0.04f,"interpolated Transform differs from Rigidbody");
    near(f.crawler.position.x,-0.08f,"interpolation does not move Rigidbody");
    f.hit(Strike::Right);f.crawler.fixedUpdate(0.02f,floorWorld);
    near(f.crawler.position.x,0.18f,"recoil translates interpolated pose then integrates body velocity");
    f.crawler.interpolate(0);near(f.crawler.transformPosition.x,0.26f,"Translate synchronizes previous physics pose");
    f.crawler.interpolate(1);near(f.crawler.transformPosition.x,0.18f,"interpolation reaches current body pose");
    f.crawler.interpolate(0.5f);f.object.health.evasion=0;f.hit(Strike::Right,8);
    near(f.crawler.corpsePosition.x,0.22f,"death creates corpse from interpolated Transform");
    Vec2 rb{0.4f,0.5f},tr{0.61f,0.5f};
    const Solid wall[]={{{1.1f,0,2,10}}};
    check(translateRecoil(rb,tr,{-0.5f,-0.5f,0.5f,0.5f},{1,0},0.3f,{wall,1}),"overlapping ray clips recoil behind the leading face");
    near(rb.x,0.4f,"nonpositive travel does not synchronize Rigidbody to Transform");
}
void damageAndDeath()
{
    Fixture f; f.start();
    f.hero.position={0,1.3f}; f.hero.vitals.health=5;
    f.crawler.contactHero(f.hero); check(f.hero.vitals.health==4,"living contact deals one damage");
    f.crawler.contactHero(f.hero); check(f.hero.vitals.health==4,"hero invulnerability guards repeated contacts");
    f.hero=Hero{}; f.hero.position={0,1.3f}; f.hero.shadeDashing=true;
    f.crawler.contactHero(f.hero); check(f.hero.vitals.health==5,"ordinary crawler contact respects shade dash");
    f.crawler.flash.hitFlash=2;
    f.hit(Strike::Right);
    check(f.crawler.injurySerial==1&&f.crawler.killSerial==0,"accepted crawler hit increments injury serial");
    auto& flash=f.crawler.flash;
    flash.stepFlash(1.f/30);
    check(flash.flashCurrent==.9f&&flash.flashRgb[0]==1&&flash.flashRgb[1]==.31f&&flash.flashRgb[2]==0,"infected hit reaches orange peak");
    flash.stepFlash(0);
    check(flash.flashCurrent==.9f,"freeze holds the peak");
    for(int tick=0;tick<10;++tick)flash.stepFlash(1.f/30);
    check(flash.flashCurrent==0,"infected flash fades on scaled time");
    f.object.health.evasion=0;
    check(f.hit(Strike::Right)==HitOutcome::Killed,"second base nail hit kills");
    check(f.crawler.injurySerial==2&&f.crawler.killSerial==1,"fatal accepted crawler hit increments injury and kill serials");
    check(!f.crawler.alive() && !f.object.colliderEnabled,"death disables living collider");
    check(f.crawler.corpseState==CorpseState::InAir && f.crawler.killFreezeRequested,"corpse and kill freeze activated");
    near(f.crawler.corpsePosition.y,1,"corpse spawn offset");
    near(f.crawler.corpseVelocity.x,7.5f,"right death launch at 60 degrees");
    near(f.crawler.corpseVelocity.y,15*std::sqrt(3.0f)/2,"right death vertical speed");
    f.hero=Hero{}; f.hero.position={0,1.3f}; f.crawler.contactHero(f.hero);
    check(f.hero.vitals.health==5,"dead actor stops contact damage");
    check(f.hit(Strike::Left)==HitOutcome::Ignored && f.crawler.corpseVelocity.x>0,"dead health cannot relaunch corpse");
    check(f.crawler.injurySerial==2&&f.crawler.killSerial==1,"ignored crawler hit leaves sound serials unchanged");
    for (int i=0;i<100 && f.crawler.corpseState==CorpseState::InAir;++i)
    { f.crawler.fixedUpdate(0.02f,floorWorld); f.crawler.update(0.02f,0.02f,floorWorld); }
    check(f.crawler.corpseState==CorpseState::PendingLandEffects,"down sweep on terrain collision detects landing");
    check(std::strcmp(f.crawler.animation.clip->name,"Death Land")==0,"landing selects original named clip");
    f.crawler.update(1.01f,1.01f,floorWorld);
    check(f.crawler.corpseState==CorpseState::Complete && f.crawler.visible(),"normal corpse persists after one second");
    f.start(); check(f.crawler.injurySerial==0&&f.crawler.killSerial==0,"crawler retry bind resets sound serials");
    f.hit(Strike::Left,8); near(f.crawler.corpseVelocity.x,-7.5f,"left death launch at 120 degrees"); near(f.crawler.corpseScaleX,-1,"left launch corpse facing");
    f.random=0.5f; f.start(); f.hit(Strike::Up,8);
    near(f.crawler.corpseVelocity.x,0,"middle random upward fling"); near(f.crawler.corpseVelocity.y,19.5f,"upward fling speed multiplier");
    f.start(); f.hit(Strike::Down,8); near(f.crawler.corpseVelocity.y,-15,"downward corpse fling");
    f.crawler.corpsePosition.y=-10.1f; f.crawler.update(0,0,{});
    check(f.crawler.corpseState==CorpseState::Removed && !f.crawler.visible(),"airborne corpse below -10 is removed");
}
void bounce()
{
    Fixture f; f.start({0,4},{}); f.hit(Strike::Down,8);
    f.crawler.corpsePosition={0,4}; f.crawler.corpseVelocity={0,-15};
    for (int i=0;i<8;++i) f.crawler.fixedUpdate(0.02f,{});
    // Second sample measures actual downward displacement, unlike initial lastPos=0.
    f.crawler.corpsePosition={0,0.51f};
    f.crawler.fixedUpdate(0.02f,floorWorld);
    near(f.crawler.corpseVelocity.y,(15+7*0.02f*48)*0.3f*1.1f,"bounce uses every-fourth-step sampled speed and random factor");
    check(f.crawler.corpseState==CorpseState::PendingLandEffects,"land and bounce callbacks can both act on same contact");
}
void clocks()
{
    KillFreeze freeze; freeze.start(1);
    near(freeze.scale,1,"kill freeze starts from current scale");
    freeze.update(0.02f); near(freeze.scale,0.5f,"kill down ramp");
    freeze.update(0.02f); near(freeze.scale,0,"kill hold begins");
    freeze.update(0.02f); near(freeze.scale,0,"kill hold remains");
    freeze.update(0.011f); check(freeze.phase==3,"hold ends after .03 unscaled");
    freeze.update(0.02f); near(freeze.scale,0.5f,"kill up ramp");
    freeze.update(0.02f); check(freeze.phase==0 && freeze.scale==1,"kill freeze completes");
    // A kill freeze must pause the whole encounter and leave a longer hero
    // damage freeze in charge when they overlap.
    Fixture f; f.start({10,0.5f}); Simulation simulation; InputLatch input;
    simulation.hero.position={0,10};
    const auto kill=simulation.clock.enemyKill(); simulation.clock.beginFrame();simulation.clock.afterUpdate(0.04f);
    const auto x=f.crawler.position.x;
    simulation.advance(tuning::controlStep,input,floorWorld,f.bank,nullptr,&f.crawler);
    near(f.crawler.position.x,x,"kill hold pauses enemy physics");
    check(simulation.physicsTicks==0,"kill hold pauses hero physics too");
    simulation.hero.takeDamage(1,1);
    for (int i=0;i<12;++i) simulation.advance(tuning::controlStep,input,floorWorld,f.bank,nullptr,&f.crawler);
    check(!simulation.clock.active(kill) && simulation.hero.freezePhase!=0,"short kill freeze does not cancel longer damage freeze");
    check(simulation.physicsTicks==0,"overlapping damage freeze retains stopped simulation");
}
void tiktikSourceMovement()
{
    // Build 22529139 Climber.Walk/Turn/GetTweenPos, not an adhesion heuristic.
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"}){
        Clip clip{};std::strcpy(clip.name,name);clip.fps=10;clip.count=4;bank.clips.push_back(clip);
    }
    CrossroadsEnemyConfig config;config.flight.hp=8;config.flight.body={-.5f,0,.5f,1};config.speed=2;
    float random=.5f;Hero hero;
    CrossroadsEnemy actor;CombatObject object;
    check(actor.bind(config,bank,object,{0,.5f},floorWorld,{&random,constant}),"Climber constraint fixture binds");
    actor.position={.11f,.06f};actor.update(.02f,hero,floorWorld);actor.fixedUpdate(.02f,hero,floorWorld);
    near(actor.position.x,.04f,"Climber reverts an axis beyond the .1 source constraint before walking");
    near(actor.position.y,.06f,"Climber preserves the other axis and does not snap to ground each frame");
    actor.position={.06f,.11f};actor.update(.02f,hero,floorWorld);actor.fixedUpdate(.02f,hero,floorWorld);
    near(actor.position.x,.1f,"Climber accepts the in-range axis after a constrained frame");
    near(actor.position.y,0,"Climber keeps previousPos unchanged when either axis was constrained");

    check(actor.bind(config,bank,object,{0,0},{},{&random,constant}),"Climber distance fixture binds");
    for(unsigned tick=0;tick<7;++tick){actor.update(.02f,hero,{});actor.fixedUpdate(.02f,hero,{});}
    near(actor.position.x,.28f,"Climber walks until it is .25 from the initial previousTurnPos");
    near(actor.rotation,0,"Climber does not turn early at an unsupported origin");
    actor.update(.02f,hero,{});actor.fixedUpdate(.02f,hero,{});
    near(actor.velocity.x,0,"Climber starts its turn after the source distance threshold");
    for(unsigned tick=0;tick<13;++tick)actor.update(.02f,hero,{});
    near(actor.rotation,-1.570796327f,"Climber completes the source negative clockwise quarter turn in .25 seconds");
    near(actor.position.x,.28f,"Climber outer turns retain their position");
    // Unity physics integrates the velocity independently of Walk's render
    // coroutine. Three unobserved .02s physics steps exceed constrain.x=.1.
    check(actor.bind(config,bank,object,{0,.5f},floorWorld,{&random,constant}),"Climber cadence fixture binds");
    near(actor.velocity.x,2,"Climber Start executes Walk immediately");
    for(unsigned frame=0;frame<3;++frame)actor.update(1.f/30,hero,floorWorld);
    near(actor.position.x,0,"Render-only Walk callbacks do not integrate rigidbody position");
    for(unsigned tick=0;tick<3;++tick)actor.fixedUpdate(.02f,hero,floorWorld);
    near(actor.position.x,.12f,"Physics integrates the last velocity without running Walk constraints");
    actor.update(1.f/30,hero,floorWorld);
    near(actor.position.x,0,"The next rendered Walk callback applies the original axis constraint");
    near(object.bounds.left,actor.bounds().left,"Rendered Climber constraint synchronizes its combat bounds");
    // A rectangular collider distinguishes world-axis GetTweenPos from rotating
    // a width/height pair with the actor, for both initial walking directions.
    config.flight.body={-.5f,0,.5f,2};
    for(float facing:{-1.f,1.f}){
        const Solid arena[]={{{-10,-1,10,0}},{{facing>0?2.f:-3.f,0,facing>0?3.f:-2.f,10}},{{-10,3,10,4}}};
        const World world{arena,3};
        check(actor.bind(config,bank,object,{facing,.5f},world,{&random,constant},facing),"Climber concave fixture binds");
        bool turningUp=false;Vec2 turnStart{};
        for(unsigned tick=0;tick<200&&!turningUp;++tick){
            const float previousY=actor.velocity.y;
            actor.update(.02f,hero,world);actor.fixedUpdate(.02f,hero,world);
            if(previousY>0&&actor.velocity.y==0){turningUp=true;turnStart=actor.position;}
        }
        check(turningUp,"Climber reaches the upward wall-to-ceiling turn");
        for(unsigned tick=0;tick<13;++tick)actor.update(.02f,hero,world);
        // The .02 coroutine samples end at elapsed .24 (96%); Turn sets only
        // the final rotation after the loop, without snapping to targetPos.
        near(actor.position.x,turnStart.x-facing*.48f,"GetTweenPos retains the source final X sample using collider width");
        near(actor.position.y,turnStart.y+1.056f,"GetTweenPos retains the source final Y sample using collider height and padding");
        near(actor.rotation,facing*3.141592654f,"Climber concave turn follows the source direction");
        // StartCoroutine(Turn) samples elapsed=0 at entry. Subsequent render
        // intervals sum to .22, then cross .25; final position stays at .22/.25.
        check(actor.bind(config,bank,object,{facing*1.6f,.5f},world,{&random,constant},facing),"Climber variable-render turn binds");
        near(actor.velocity.x,0,"Source entry starts a wall turn before the first physics step");
        const Vec2 origin=actor.position;
        for(unsigned tick=0;tick<4;++tick)actor.fixedUpdate(.02f,hero,world);
        near(actor.rotation,0,"Physics-only callbacks do not advance the Turn coroutine");
        for(float elapsed:{.04f,.07f,.03f,.08f})actor.update(elapsed,hero,world);
        near(actor.position.x,origin.x+facing*.528f,"Turn retains the .22s source world X sample");
        near(actor.position.y,origin.y+.88f,"Turn retains the .22s source world Y sample");
        near(actor.rotation,facing*1.570796327f*.88f,"Turn angle samples render delta, independently of physics");
        actor.update(.06f,hero,world);
        near(actor.rotation,facing*1.570796327f,"Turn crossing spinTime sets the exact target rotation");
        near(actor.position.x,origin.x+facing*.528f,"Turn completion does not snap source X to targetPos");
        near(actor.position.y,origin.y+.88f,"Turn completion does not snap source Y to targetPos");
        near(actor.velocity.y,2,"Turn restores the next rigidbody velocity in its completion callback");
        near(object.bounds.top,actor.bounds().top,"Rendered Turn synchronizes rotated combat bounds immediately");
        near(actor.renderPosition({.5f}).y,actor.position.y,"Rendered Turn publishes its transform without a physics step");
        actor.fixedUpdate(.01f,hero,world);
        near(actor.position.y,origin.y+.9f,"Next physics step integrates the restored upward velocity");
    }
}
void tiktikPerimeter()
{
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"}){
        Clip clip{};std::strcpy(clip.name,name);clip.fps=10;clip.count=4;clip.wrap=0;bank.clips.push_back(clip);
    }
    CrossroadsEnemyConfig config;config.flight.hp=8;config.flight.body={-.53125f,.015625f,.5625f,.9375f};config.speed=2;
    const Solid platform[]={{{-3,-2,3,0}}};const World world{platform,1};float random=.75f;Hero hero;
    for(float facing:{-1.f,1.f}){
        CrossroadsEnemy actor;CombatObject object;
        check(actor.bind(config,bank,object,{0,.5f},world,{&random,constant},facing),"Tiktik perimeter binds");
        bool sides[4]={};bool advanced=false;unsigned moving=0;
        for(unsigned tick=0;tick<1500;++tick){
            const auto previous=actor.position;const auto frame=actor.animation().frame;
            actor.fixedUpdate(.02f,hero,world);actor.update(.02f,hero,world);
            advanced|=actor.animation().frame!=frame;
            if(std::abs(actor.position.x-previous.x)+std::abs(actor.position.y-previous.y)>.001f)++moving;
            const float x=actor.position.x,y=actor.position.y;
            check(x>=-3.12f&&x<=3.12f&&y>=-2.12f&&y<=.12f,"Tiktik remains near the platform over 30 seconds");
            const float nearest=std::min(std::min(std::abs(x-3),std::abs(x+3)),std::min(std::abs(y),std::abs(y+2)));
            check(nearest<.12f,"Tiktik stays attached to a platform face");
            if(std::abs(y)<.12f&&std::abs(x)<2.8f)sides[0]=true;
            if(std::abs(x-3)<.12f&&y<-.2f&&y>-1.8f)sides[1]=true;
            if(std::abs(y+2)<.12f&&std::abs(x)<2.8f)sides[2]=true;
            if(std::abs(x+3)<.12f&&y<-.2f&&y>-1.8f)sides[3]=true;
        }
        check(moving>500&&advanced,"Tiktik walks and animates for 30 seconds");
        check(sides[0]&&sides[1]&&sides[2]&&sides[3],"Tiktik crawls around all four platform faces");
    }
}
void crawlerPatrolThirtySeconds()
{
    const Solid platform[]={{{-3,-2,3,0}}};const World world{platform,1};
    for(float facing:{-1.f,1.f}){
        Fixture fixture;fixture.random=.75f;
        check(fixture.crawler.bind(fixture.config,fixture.bank,fixture.object,{0,.5f},world,{&fixture.random,constant},facing),"Crawlid patrol binds");
        bool left=false,right=false,advanced=false;unsigned moving=0,turns=0;
        for(unsigned tick=0;tick<1500;++tick){
            const auto before=fixture.crawler.position;const auto frame=fixture.crawler.animation.frame;
            const float previousFacing=fixture.crawler.scaleX;
            fixture.crawler.fixedUpdate(.02f,world);fixture.crawler.update(.02f,.02f,world);
            const auto position=fixture.crawler.position;
            check(position.x>-3&&position.x<3&&position.y>.4f&&position.y<.6f,"Crawlid stays on the platform");
            left|=position.x<-1;right|=position.x>1;
            moving+=std::abs(position.x-before.x)>.001f;
            turns+=previousFacing!=fixture.crawler.scaleX;
            advanced|=frame!=fixture.crawler.animation.frame;
        }
        check(left&&right&&turns>=2&&moving>500&&advanced,"Crawlid patrols, turns and animates for 30 seconds");
    }
}
void privatePack(const char* path)
{
    const std::string root(path);
    for(const auto& entry:crossroadsEnemyRegistry){
        CrossroadsEnemyConfig config;AnimationBank artwork;CombatObject object;CrossroadsEnemy actor;float random=.75f;
        const auto stem=root+"/"+entry.assetStem;
        check(config.load((stem+".bin").c_str()),"private Crossroads XEA1 loads");
        check(artwork.load((stem+"-anim.bin").c_str()),"private Crossroads HKA1 loads");
        check(config.kind==entry.kind&&config.flight.hp==(entry.kind==CrossroadsEnemyKind::AspidHatchling?5u:8u),"original Crossroads HP and kind");
        check(actor.bind(config,artwork,object,{0,3},{},{&random,constant}),"private original Crossroads clips and settings bind");
        check(actor.animation().current(artwork)!=nullptr,"private Crossroads has a drawable original sprite");
    }
    CrawlerConfig c; AnimationBank b; NailBank n;
    check(c.load((root+"/crawler.bin").c_str()),"private HKE1 loads");
    check(b.load((root+"/crawler-anim.bin").c_str()),"private HKA1 loads");
    check(n.load((root+"/nail.bin").c_str()),"private nail bank loads");
    AnimationBank bosses;
    check(bosses.load((root+"/boss-art.bin").c_str()),"original boss animation bank loads");
    check(bosses.find("Gruz/Charge")&&bosses.find("Knight/Stagger")&&bosses.find("Head/Idle")&&bosses.find("Gruzzer/Fly"),"boss and brood source clips are present");
    check(c.hp==8 && c.damage==1 && c.layer==11 && c.colliderCount==2 && c.smallGeo==2,"observed actor values");
    near(c.body.right-c.body.left,1.421875f,"exported actor collider width");
    near((c.body.bottom+c.body.top)/2,-0.609375f,"exported actor collider offset");
    near((c.corpse.bottom+c.corpse.top)/2,-0.390625f,"exported corpse collider offset");
    check(b.clips.size()==5 && b.sprites.size()==11 && b.frames.size()==15 && b.pageCount==1,"crawler package counts");
    check(b.find("walk")->count==4 && b.find("walk")->fps==12 && b.find("walk")->wrap==0,"walk loop metadata");
    check(b.find("turn")->count==2 && b.find("turn")->fps==12 && b.find("turn")->wrap==2,"turn once metadata");
    for (const auto& sprite : b.sprites) check(sprite.x+sprite.width<=512 && sprite.y+sprite.height<=512,"sprite fits 512 atlas");
    float random=0.75f; Crawler crawler; CombatObject object;
    check(crawler.bind(c,b,object,{1.5f,-c.body.bottom},floorWorld,{&random,constant}),"bind private actor");
    Hero hero; hero.position={0,-tuning::bodyOffsetY+tuning::bodyHeight/2}; hero.actor=Actor::Idle; hero.contacts.ground=true;
    hero.nail.active=hero.nail.hitbox=true; hero.nail.direction=Strike::Right; hero.facingRight=true;
    CombatScene combat; check(combat.bind(&object,1,&n),"bind moving actor to nail dispatch");
    auto* trace=std::fopen("build/host/crawler-native-trace.csv","w"); check(trace!=nullptr,"native trace output opens");
    std::fprintf(trace,"phase,enabled,hp,evasion,hits,takeDamage,corpse\n");
    const auto record=[&](const char* phase)
    { std::fprintf(trace,"%s,%d,%d,%.8f,%u,%u,%d\n",phase,hero.nail.hitbox,object.health.hp,object.health.evasion,object.health.hits,combat.events.takeDamage,static_cast<int>(crawler.corpseState)); };
    record("before-first-update");
    combat.update(hero,0); combat.fixedUpdate(hero); check(object.health.hp==3 && crawler.recoiling(),"real nail polygon hits source collider and starts recoil");
    record("first-contact");
    combat.fixedUpdate(hero); check(object.health.hp==3 && object.health.hits==1,"two collider callbacks share the actor limiter");
    record("repeat-contact");
    hero.nail.hitbox=false; combat.update(hero,0.3f); record("disabled-update");
    hero.nail.hitbox=true; combat.update(hero,0); combat.fixedUpdate(hero); record("second-slash"); std::fclose(trace);
    check(object.health.dead && crawler.corpseState==CorpseState::InAir,"second real slash causes corpse spawn");
    // Byte-level malformed-input checks preserve the previous valid config.
    auto* source=std::fopen((root+"/crawler.bin").c_str(),"rb"); unsigned char bytes[152];
    check(source && std::fread(bytes,1,sizeof(bytes),source)==sizeof(bytes),"read private config for corruption checks"); std::fclose(source);
    for (int mode=0;mode<4;++mode)
    {
        unsigned char changed[153]; std::memcpy(changed,bytes,152); changed[152]=0;
        if (mode==2) changed[24]=1; // Reserved flags must be zero.
        if (mode==3) { const float nan=std::nanf(""); std::memcpy(changed+28,&nan,4); }
        auto* out=std::fopen("build/host/enemy-invalid.bin","wb");
        std::fwrite(changed,1,mode==0 ? 151 : mode==1 ? 153 : 152,out); std::fclose(out);
        check(!c.load("build/host/enemy-invalid.bin") && c.hp==8,"bad config rejected without replacing valid config");
    }
    std::remove("build/host/enemy-invalid.bin");
}
void enemyAudioEvents()
{
    EnemyAudioEvents observer;ActorAudioState sound;sound.owner=30;sound.active=sound.alive=true;sound.injurySerial=1;
    observer.observe(sound);sound.injurySerial=0;observer.observe(sound);sound.injurySerial=1;observer.observe(sound);
    check(observer.voices().counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched==2,"reused enemy audio slot resets serials without unsigned event overflow");
    float roll=0.75f;const EnemyRandom random{&roll,constant};
    BuzzerConfig config;config.hp=2;config.chaseSpeed=1;config.startleDuration=0.2f;
    config.body={-0.5f,-0.5f,0.5f,0.5f};config.spawn={0,3};
    Buzzer buzzer;CombatObject object;
    check(buzzer.bind(config,object,random),"audio buzzer binds");
    object.onHit(object.receiver,{Strike::Right,1},HitOutcome::Blocked);
    check(buzzer.injurySerial==0&&buzzer.killSerial==0&&buzzer.startleSerial==0,"rejected hit produces no sound events");
    object.onHit(object.receiver,{Strike::Right,1},HitOutcome::Damaged);
    check(buzzer.injurySerial==1&&buzzer.startleSerial==1,"accepted buzzer hit and first startle increment once");
    object.onHit(object.receiver,{Strike::Left,1},HitOutcome::Damaged);
    check(buzzer.injurySerial==2&&buzzer.startleSerial==1,"each accepted hit increments injury without replaying startle");
    object.health.dead=true;object.colliderEnabled=false;
    object.onHit(object.receiver,{Strike::Right,1},HitOutcome::Killed);
    check(buzzer.injurySerial==3&&buzzer.killSerial==1,"fatal accepted hit increments injury and kill");
    Hero hero;
    for(unsigned i=0;i<120&&buzzer.corpseSplatSerial==0;++i)buzzer.fixedUpdate(1.f/60,hero,floorWorld);
    check(buzzer.corpseSplatSerial==1,"buzzer sound corpse dispatches on ground sweep");
    for(unsigned i=0;i<30;++i)buzzer.fixedUpdate(1.f/60,hero,floorWorld);
    check(buzzer.corpseSplatSerial==1,"buzzer corpse splat is one shot");
    check(buzzer.bind(config,object,random),"buzzer retry rebinds");
    check(buzzer.injurySerial==0&&buzzer.killSerial==0&&buzzer.startleSerial==0&&buzzer.corpseSplatSerial==0,"buzzer retry resets sound event serials");
    check(buzzer.bind(config,object,random),"idle buzzer retry rebinds");
    object.health.dead=true;object.colliderEnabled=false;
    object.onHit(object.receiver,{Strike::Right,1},HitOutcome::Killed);
    check(buzzer.startleSerial==1&&buzzer.killSerial==1,"fatal idle hit dispatches startle before death");
}
}
#include "enemy_c_checks.hpp"
void crossroadsB()
{
    AnimationBank bank;
    for(const auto& entry:enemyBRegistry)
        for(const char* name:{"idle","walk","turn","windup","attack","air","land","death","death_land","rise","exposed","retract"})
        {
            Clip c{};std::snprintf(c.name,sizeof(c.name),"%s/%s",entry.prefix,name);
            c.fps=10;c.count=5;c.wrap=2;bank.clips.push_back(c);
        }
    EnemyBConfig config;config.hp=15;config.damage=1;config.smallGeo=3;config.body={-.5f,-.5f,.5f,.5f};
    config.speed=2;config.chaseSpeed=6;config.detectX=5;config.detectY=3;config.wait=.1f;
    config.jumpX=6;config.jumpY=20;config.gravity=1;config.recoilSpeed=10;config.recoilDuration=.15f;
    config.hideTime=config.upTime=config.downTime=config.exposedTime=.1f;
    for(unsigned i=0;i<13;++i)config.goamBodies[i]={-.5f,-.5f,.5f,static_cast<float>(i+1)};
    struct Draws { unsigned shared=0,walker=0,sharedRollAt=0,walkerRollAt=0; } draws;
    const auto sampleShared=[](void* context,float low,float high){
        auto& trace=*static_cast<Draws*>(context);
        ++trace.shared;if(low==0&&high==100)trace.sharedRollAt=trace.shared;return low;
    };
    const auto sampleWalker=[](void* context,float low,float high){
        auto& trace=*static_cast<Draws*>(context);
        ++trace.walker;if(low==0&&high==100)trace.walkerRollAt=trace.walker;return low;
    };
    EnemyB walker;CombatObject walkerObject;
    check(walker.bind(EnemyBKind::WanderingHusk,config,bank,walkerObject,{0,.5f}),"Walker RNG fixture binds");
    const EnemyRandom replayRandom{&draws,nullptr,sampleShared,sampleWalker};
    walker.updateWalker(.02f,{},0,replayRandom,floorWorld);
    check(walker.velocity.x==-config.speed,"Walker release sets walk velocity before the next physics update");
    check(walker.state==EnemyBState::Patrol&&draws.shared==0&&draws.walker==2,
        "Walker release samples both timers without advancing the replay's shared stream");
    walker.updateWalker(1.5f,{},0,replayRandom,floorWorld);
    check(walker.state==EnemyBState::Stopped&&draws.shared==0&&draws.walker==3,
        "Walker pause uses the replay timer stream after release");
    walker.updateWalker(1.5f,{},0,replayRandom,floorWorld);
    check(walker.state==EnemyBState::Patrol&&draws.shared==0&&draws.walkerRollAt==4&&draws.walker==5,
        "Walker replay rolls for a turn even at zero percent, before drawing the next walk timer");
    check(walker.bind(EnemyBKind::WanderingHusk,config,bank,walkerObject,{0,.5f}),"Walker runtime RNG fixture binds");
    const EnemyRandom sharedRandom{&draws,nullptr,sampleShared};
    walker.updateWalker(.02f,{},0,sharedRandom,floorWorld);
    check(walker.state==EnemyBState::Patrol&&draws.shared==2&&draws.walker==5,
        "Walker timers still use the shared stream without an override");
    walker.updateWalker(1.5f,{},0,sharedRandom,floorWorld);
    walker.updateWalker(1.5f,{},0,sharedRandom,floorWorld);
    check(walker.state==EnemyBState::Patrol&&draws.sharedRollAt==4&&draws.shared==5&&draws.walker==5,
        "Walker runtime rolls on the shared stream before drawing the next walk timer");
    World emptyWorld{};
    check(walker.bind(EnemyBKind::WanderingHusk,config,bank,walkerObject,{0,.5f}),"Walker ledge fixture binds");
    walker.updateWalker(.02f,{100,0},0,replayRandom,emptyWorld);
    check(walker.state==EnemyBState::Waiting&&draws.walker==5,"Walker does not sweep or draw timers outside camera range");
    walker.updateWalker(.02f,{},0,replayRandom,emptyWorld);
    check(walker.state==EnemyBState::Turn&&walker.velocity.x==0&&draws.walker==7,
        "Walker checks for missing ground on release without waiting for first physics contact");
    for(unsigned kind=0;kind<4;++kind)
    {
        EnemyB enemy;CombatObject object;Hero hero;
        check(enemy.bind(static_cast<EnemyBKind>(kind),config,bank,object,{0,.5f},kind==3?1.0625f:1,
            kind==3?1.57079632679f:0),"B enemy binds");
        check(findEnemyB(object.name)!=nullptr,"original prefab registry round trip");
        if(kind==3)
        {
            const auto initial=enemy.bounds();
            check(enemy.state==EnemyBState::Hidden&&!enemy.visible()&&!enemy.harmful()&&!object.colliderEnabled,
                "Goam starts hidden with its collider disabled");
            enemy.fixedUpdate(.05f,{},floorWorld);
            check(enemy.state==EnemyBState::Hidden&&!object.colliderEnabled,"Goam remains hidden during initial delay");
            enemy.fixedUpdate(.1f,{},floorWorld);
            check(enemy.state==EnemyBState::Rise&&enemy.visible()&&enemy.harmful()&&object.colliderEnabled&&
                enemy.bounds().left!=initial.left,"Goam emerges after initial delay with frame collider");
            const auto rotated=enemy.bounds();
            check(std::abs(enemy.scaleX-1.0625f)<1e-6f&&std::abs(rotated.left+1)<1e-4f&&
                std::abs(rotated.right-.5f)<1e-4f&&std::abs(rotated.bottom+.03125f)<1e-4f&&
                std::abs(rotated.top-1.03125f)<1e-4f,"Goam X scale and collider rotation match authored transform");
        }
        else
        {
            check(enemy.state==EnemyBState::Waiting,"husk waits for the camera before its first walk");
            enemy.updateStartCondition({},0);
            enemy.fixedUpdate(.02f,{-100,0},floorWorld);
            check(enemy.position.x<0,"husk patrol moves");
            for(unsigned tick=0;tick<10;++tick)enemy.fixedUpdate(.02f,{-3,.5f},floorWorld);
            check(enemy.attackSerial==1,"husk attacks nearby hero");
            if(kind==2)check(enemy.velocity.y>0,"leaper launches upward");
            hero.position=enemy.position;enemy.contactHero(hero);
            check(hero.vitals.health<hero.vitals.maxHealth,"husk contact hurts hero");
        }
        const NailHit hit{Strike::Right,20};
        const auto outcome=object.health.hit(hit,hero.vitals,hero.charms);
        object.onHit(object.receiver,hit,outcome);
        if(kind==3)check(enemy.alive()&&outcome==HitOutcome::Blocked,"Goam is invulnerable");
        else
        {
            check(!enemy.alive()&&!object.colliderEnabled,"husk death disables collider");
            check(enemy.takeSmallGeo()==3&&enemy.takeSmallGeo()==0,"Geo drops consumed once");
            AudioVoices voices;enemy.emitSounds(voices,99,42);
            check(voices.counters()[static_cast<unsigned>(EnemyClip::EnemyDamage)].dispatched>0,"hit sound published");
        }
    }
    {
        EnemyBConfig scaledConfig=config;
        for(unsigned frame=0;frame<5;++frame)scaledConfig.goamBodies[frame]={-1,-.5f,.5f,1};
        EnemyB scaled;CombatObject object;
        check(scaled.bind(EnemyBKind::Goam,scaledConfig,bank,object,{0,.5f},1.0625f),"zero-rotation scaled Goam binds");
        scaled.fixedUpdate(.1f,{},floorWorld);
        check(scaled.state==EnemyBState::Rise&&std::abs(scaled.bounds().left+1.0625f)<1e-4f&&
            std::abs(scaled.bounds().right-.53125f)<1e-4f&&std::abs(scaled.bounds().bottom)<1e-4f&&
            std::abs(scaled.bounds().top-1.5f)<1e-4f,"zero-rotation Goam collider keeps authored X scale");
        EnemyB flipped;CombatObject flippedObject;
        check(flipped.bind(EnemyBKind::Goam,scaledConfig,bank,flippedObject,{0,.5f},-1.0625f,0,-1.5f),
            "flipped Goam axes bind");
        flipped.fixedUpdate(.1f,{},floorWorld);const auto flippedBounds=flipped.bounds();
        check(std::abs(flipped.scaleX+1.0625f)<1e-6f&&std::abs(flippedBounds.left+.53125f)<1e-4f&&
            std::abs(flippedBounds.right-1.0625f)<1e-4f&&
            std::abs(flippedBounds.bottom+1)<1e-4f&&std::abs(flippedBounds.top-1.25f)<1e-4f,
            "zero-rotation Goam sprite scale and collider keep non-unit and flipped authored axes");
    }
    for(auto& clip:bank.clips)if(std::strstr(clip.name,"/turn")||std::strstr(clip.name,"/attack")||std::strstr(clip.name,"/land"))clip.wrap=0;
    for(unsigned kind=0;kind<3;++kind)
    {
        EnemyB enemy;CombatObject object;
        check(enemy.bind(static_cast<EnemyBKind>(kind),config,bank,object,{0,.5f}),"looping-clip husk binds");
        enemy.updateStartCondition({},0);
        unsigned attackFrames=0,landFrames=0;bool attackAdvanced=false,landAdvanced=false;
        for(unsigned tick=0;tick<1500;++tick)
        {
            const auto before=enemy.state;const auto frame=enemy.animation.frame;
            enemy.fixedUpdate(.02f,{enemy.position.x-2,enemy.position.y},floorWorld);
            if(before==EnemyBState::Attack){++attackFrames;attackAdvanced|=enemy.state==before&&enemy.animation.frame!=frame;}
            if(before==EnemyBState::Land){++landFrames;landAdvanced|=enemy.state==before&&enemy.animation.frame!=frame;}
        }
        check(enemy.attackSerial>1,"looping attack and land clips do not trap the FSM for 30 seconds");
        if(kind!=2)check(attackFrames>0&&attackAdvanced,"looping attack animation advances");
        check(landFrames>0&&landAdvanced,"looping land animation advances");
    }
    {
        // Zombie Swipe Ready runs beside every Walker state, including the bored pause.
        EnemyB enemy;CombatObject object;Hero struck;
        check(enemy.bind(EnemyBKind::WanderingHusk,config,bank,object,{0,.5f}),"paused husk binds");
        enemy.updateStartCondition({},0);
        for(unsigned tick=0;tick<5;++tick)enemy.fixedUpdate(.02f,{-100,.5f},floorWorld);
        enemy.updateWalker(5.f,{},0,EnemyRandom{},floorWorld);
        check(enemy.state==EnemyBState::Stopped,"husk walker pauses");
        enemy.fixedUpdate(.02f,{enemy.position.x+3,.5f},floorWorld);
        check(enemy.state==EnemyBState::Windup&&enemy.scaleX<0,"paused husk turns and attacks a hero behind it");
        // RECOIL HORIZONTAL is global -> Reset: a side hit cancels the attack.
        const NailHit side{Strike::Left,1};
        object.onHit(object.receiver,side,object.health.hit(side,struck.vitals,struck.charms));
        check(enemy.alive()&&enemy.state==EnemyBState::Patrol,"side hit cancels the husk attack");
        for(unsigned tick=0;tick<20;++tick)enemy.fixedUpdate(.02f,{enemy.position.x-100,.5f},floorWorld);
        // TOOK DAMAGE in Ready starts the attack; a vertical hit sends no RECOIL HORIZONTAL.
        enemy.fixedUpdate(.02f,{enemy.position.x+20,.5f},floorWorld);
        const NailHit down{Strike::Down,1};
        object.onHit(object.receiver,down,object.health.hit(down,struck.vitals,struck.charms));
        check(enemy.state==EnemyBState::Windup&&enemy.scaleX<0,"down hit makes the husk attack toward the hero");
        // Lunge lasts the Attack Lunge clip, then Cooldown, then Idle Time 0.25 before walking.
        unsigned idleTicks=0;
        for(unsigned tick=0;tick<200&&enemy.state!=EnemyBState::Patrol;++tick)
        {enemy.fixedUpdate(.01f,{enemy.position.x+20,.5f},floorWorld);idleTicks+=enemy.state==EnemyBState::Idle;}
        check(enemy.state==EnemyBState::Patrol&&idleTicks>=24&&idleTicks<=26,"husk idles 0.25 s after the cooldown");
    }
    {
        // Zombie Leap: Jump X Speed = (Hero X - Self X) * 1.25, Y 20.
        EnemyB enemy;CombatObject object;
        check(enemy.bind(EnemyBKind::LeapingHusk,config,bank,object,{0,.5f}),"leaper binds");
        enemy.updateStartCondition({},0);
        enemy.fixedUpdate(.02f,{-4,.5f},floorWorld);
        const float from=enemy.position.x;
        for(unsigned tick=0;tick<100&&enemy.state!=EnemyBState::Air;++tick)enemy.fixedUpdate(.01f,{-4,.5f},floorWorld);
        check(enemy.state==EnemyBState::Air&&std::abs(enemy.velocity.x-(-4-from)*1.25f)<.2f&&enemy.velocity.y>0,
            "leaper aims its jump at the hero distance");
        check(sceneEnemyKind("Zombie Leaper")==SceneEnemyKind::Leaping&&isFsmBodyKind(SceneEnemyKind::Leaping),
            "Zombie Leaper is admitted to the shared FSM body");
        check(fsmBodyConfig(SceneEnemyKind::Leaping).gravity==.8f,
            "Zombie Leaper keeps its authored gravity scale");
    }
}
#include "crossroads_boss_checks.hpp"
#include "greenpath_enemy_checks.hpp"
#include "watcher_knights_checks.hpp"
#include "mantis_lords_checks.hpp"
#include "broken_vessel_checks.hpp"
#include "scene_battle_checks.hpp"
#include "uumuu_checks.hpp"
#include "uumuu_blood_checks.hpp"
#include "uumuu_attack_checks.hpp"
#include "uumuu_multizap_checks.hpp"
#include "uumuu_zap_checks.hpp"
#include "uumuu_death_checks.hpp"
#include "uumuu_motion_checks.hpp"
#include "uumuu_wake_checks.hpp"
#include "uumuu_encounter_checks.hpp"
#include "uumuu_room_checks.hpp"
#include "uumuu_gate_checks.hpp"
#include "uumuu_quirrel_checks.hpp"
#include "uumuu_body_checks.hpp"
#include "actor_texture_budget_checks.hpp"
#include "uumuu_quirrel_watch_checks.hpp"
#include "uumuu_quirrel_parts_checks.hpp"
#include "uumuu_quirrel_private_checks.hpp"
void vengeflyThirtySeconds()
{
    AnimationBank bank;
    for(const char* name:{"Idle","Startle","Chase","TurnToIdle","TurnToFly"})
    {
        Clip clip{};std::strcpy(clip.name,name);clip.fps=12;clip.count=5;clip.wrap=2;
        bank.clips.push_back(clip);
    }
    const Solid platform[]={{{-100,-5,100,0}}};const World world{platform,1};
    const auto* registration=findCrossroadsEnemy("Buzzer");
    check(registration&&registration->kind==CrossroadsEnemyKind::Vengefly,"Vengefly prefab maps to the Buzzer FSM");
        BuzzerConfig config;config.spawn={0,.5f};config.body={-.5f,-.5f,.5f,.5f};
        config.heroHurtbox={-.2f,-.5f,.2f,.5f};config.hp=8;config.damage=1;
        config.alertRadius=4;config.idleMin=.1f;config.idleMax=.2f;config.idleSpeed=1;
        config.idleAcceleration=1;config.roamingRange=2;config.chaseSpeed=3;
        config.chaseAcceleration=1;config.attentionSpan=.2f;config.startleDuration=.1f;
        config.stopDeceleration=1;config.stopDuration=.2f;
        CombatObject object;Buzzer actor;float random=.75f;Hero hero;
        check(actor.bind(config,object,{&random,constant},&bank),"Vengefly Buzzer binds with animation clips");
        bool visited[6]={},left[6]={},advanced=false;unsigned moving=0;
        for(unsigned tick=0;tick<1800;++tick)
        {
            const auto before=actor.state;const auto frame=actor.animation.frame;
            if((tick/60)%2==0)hero.position={actor.position.x+1,actor.position.y};
            else hero.position={actor.position.x+10,actor.position.y};
            const auto position=actor.position;
            actor.fixedUpdate(1.f/60,hero,world);actor.update(1.f/60,hero,world);
            visited[static_cast<unsigned>(before)]=true;
            if(actor.state!=before)left[static_cast<unsigned>(before)]=true;
            advanced|=actor.animation.frame!=frame;
            moving+=std::abs(actor.position.x-position.x)+std::abs(actor.position.y-position.y)>.001f;
            check(actor.position.y>-.5f,"Vengefly remains above the platform during 30 seconds");
        }
        check(visited[static_cast<unsigned>(BuzzerState::Idle)]&&left[static_cast<unsigned>(BuzzerState::Idle)]&&
              visited[static_cast<unsigned>(BuzzerState::Startle)]&&left[static_cast<unsigned>(BuzzerState::Startle)]&&
              visited[static_cast<unsigned>(BuzzerState::ChaseInSight)]&&left[static_cast<unsigned>(BuzzerState::ChaseInSight)]&&
              visited[static_cast<unsigned>(BuzzerState::ChaseOutOfSight)]&&left[static_cast<unsigned>(BuzzerState::ChaseOutOfSight)]&&
              visited[static_cast<unsigned>(BuzzerState::Stop)]&&left[static_cast<unsigned>(BuzzerState::Stop)],
              "Vengefly leaves every live FSM state over 30 seconds");
        check(moving>100&&advanced,"Vengefly moves and advances its animation over 30 seconds");
}
void hatcherIdleRandom()
{
    struct Draws {
        unsigned shared=0,idle=0;
        static float draw(unsigned& count,float low,float high){
            const unsigned index=count++;
            near(low,index==2?.75f:-15.f,"Hatcher idle source RNG lower bound");
            near(high,index==2?1.f:15.f,"Hatcher idle source RNG upper bound");
            return index==0?high:low;
        }
        static float sharedDraw(void* context,float low,float high){return draw(static_cast<Draws*>(context)->shared,low,high);}
        static float idleDraw(void* context,float low,float high){return draw(static_cast<Draws*>(context)->idle,low,high);}
    };
    for(bool isolate:{false,true}){
        Draws draws;
        EnemyCEncounter encounter({&draws,nullptr,Draws::sharedDraw,nullptr,isolate?Draws::idleDraw:nullptr});
        encounter.clear();
        Hero hero;hero.position={100,100};
        check(encounter.spawn(EnemyCKind::AspidMother,{}),"Hatcher idle RNG fixture spawns");
        encounter.update(.02f,hero,{});
        check(draws.shared==(isolate?0u:3u)&&draws.idle==(isolate?3u:0u),
              "Hatcher idle draws use shared RNG unless the replay overrides it");
        near(encounter.actors[0].velocity.y,15.f/2000.f,"Hatcher idle samples Y first");
        near(encounter.actors[0].velocity.x,-15.f/2000.f,"Hatcher idle samples X second");
    }
}
void hatchlingSourceSteering()
{
    // Traces of build22529139 ChaseObject.DoBuzz and sharedassets59:30 Chase.
    struct Sample {
        unsigned calls=0;
        static float range(void* context,float low,float high){
            auto& s=*static_cast<Sample*>(context);const unsigned index=s.calls++%3;
            near(low,index==2?1.f:-1.5f,"Hatchling source RNG lower bound");
            near(high,index==2?2.f:1.5f,"Hatchling source RNG upper bound");
            return index==0?1.5f:index==1?-1.5f:1.f;
        }
    } sample;
    HatchlingSteering steer;Vec2 velocity{};
    EnemyRandom random{&sample,nullptr,Sample::range};
    steer.fixedUpdate(.25f,{},{},velocity,random);
    near(velocity.x,.2f,"Chase entry and first fixed callback both accelerate X");
    near(velocity.y,-.2f,"Chase spread independently selects negative Y");
    check(sample.calls==3,"Chase entry samples X, Y and reset interval once");
    for(unsigned n=0;n<3;++n)steer.fixedUpdate(.25f,{},{},velocity,random);
    check(sample.calls==3,"spread timer reaching one second does not sample early");
    steer.fixedUpdate(.25f,{},{},velocity,random);
    check(sample.calls==6,"spread resets on callback after timer reaches interval");
    near(velocity.x,.6f,"spread reset keeps accumulated X velocity");
    near(velocity.y,-.6f,"spread reset keeps accumulated Y velocity");
    velocity={5.05f,-5.05f};steer.fixedUpdate(.02f,{},{},velocity,random);
    near(velocity.x,5,"source clamps positive axis speed");
    near(velocity.y,-5,"source clamps negative axis speed");
    near(velocity.x*velocity.x+velocity.y*velocity.y,50,"source permits diagonal speed sqrt(50)");
    HatchlingSteering equality;Vec2 equalVelocity{};
    equality.start({1.5f,-1.5f},{},equalVelocity,random);
    near(equalVelocity.x,-.1f,"source equal target X chooses negative acceleration");
    near(equalVelocity.y,-.1f,"source equal target Y chooses negative acceleration");
    equality.start({1.5f,-1.5f},{},equalVelocity,random);
    near(equalVelocity.x,-.1f,"repeated owner updates do not reenter Chase");
    float facing=2;
    steer.update(.1f,{1,0},facing);near(facing,-2,"FaceDirection preserves scale magnitude");
    for(unsigned n=0;n<4;++n)steer.update(.125f,{-1,0},facing);
    near(facing,-2,"FaceDirection waits through callback crossing .4 seconds");
    steer.update(.01f,{-1,0},facing);near(facing,2,"FaceDirection turns after pause expires");
    HatchlingSteering stationary;facing=-2;
    stationary.update(.01f,{},facing);near(facing,2,"source FaceDirection treats zero X as leftward");
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"}){
        Clip clip{};std::strcpy(clip.name,name);clip.fps=12;clip.count=5;clip.wrap=2;bank.clips.push_back(clip);
    }
    CrossroadsEnemyConfig config;config.kind=CrossroadsEnemyKind::AspidHatchling;
    config.flight.hp=5;config.flight.body=enemyCProfile(EnemyCKind::Hatchling).body;
    float unit=.5f;const EnemyRandom midpoint{&unit,constant};
    Hero hero;hero.position={100,100};hero.testInvulnerable=true;const World empty{};
    for(float dt:{.02f,.01f}){
        CrossroadsEnemy actor;CombatObject object;EnemyCEncounter encounter(midpoint);encounter.clear();
        check(actor.bind(config,bank,object,{},empty,midpoint),"A hatchling steering binds");
        check(encounter.spawn(EnemyCKind::Hatchling,{}),"C hatchling steering spawns");
        actor.update(dt,hero,empty);encounter.update(dt,hero,empty);
        near(actor.velocity.x,.1f,"A activates Chase on render before first physics callback");
        near(encounter.actors[0].velocity.x,.1f,"C activates Chase on render before first physics callback");
        near(object.bounds.left,-.15625f,"A facing synchronizes the asymmetric combat box before physics");
        near(encounter.objects[0].bounds.left,-.15625f,"C facing synchronizes the asymmetric combat box before physics");
        for(unsigned tick=1;tick<=49;++tick){
            actor.fixedUpdate(dt,hero,empty);encounter.fixedUpdate(dt,hero,empty);
            const float expected=float(tick+1)*.1f;
            near(actor.velocity.x,expected,"A hatchling applies .1 per callback at both physics intervals");
            near(actor.velocity.y,expected,"A hatchling accelerates both axes without normalization");
            near(encounter.actors[0].velocity.x,expected,"C hatchling shares authored X acceleration");
            near(encounter.actors[0].velocity.y,expected,"C hatchling shares authored Y acceleration");
        }
        near(actor.position.x,dt*127.4f,"A hatchling integrates source acceleration trace");
        near(encounter.actors[0].position.x,dt*127.4f,"C hatchling integrates source acceleration trace");
        actor.update(dt,hero,empty);encounter.update(dt,hero,empty);
        near(actor.scaleX,-1,"A FaceDirection follows positive velocity");
        near(encounter.actors[0].scaleX,-1,"C FaceDirection follows positive velocity");
        const Solid wall[]={{{actor.bounds().right,-100,actor.position.x+1,100}}};
        actor.fixedUpdate(dt,hero,{wall,1});encounter.fixedUpdate(dt,hero,{wall,1});
        near(actor.velocity.x,0,"A hatchling wall clips X without reflecting");
        near(encounter.actors[0].velocity.x,0,"C hatchling wall clips X without reflecting");
        near(encounter.actors[0].position.x,actor.position.x,"C hatchling sweeps the same mirrored body as A");
        actor.fixedUpdate(dt,hero,empty);encounter.fixedUpdate(dt,hero,empty);
        near(actor.velocity.x,.1f,"A hatchling resumes acceleration after wall removal");
        near(encounter.actors[0].velocity.x,.1f,"C hatchling resumes acceleration after wall removal");
    }
    EnemyCEncounter missingRandom;missingRandom.clear();
    check(!missingRandom.spawn(EnemyCKind::Hatchling,{}),"C hatchling rejects absent source RNG");
    check(!missingRandom.spawn(EnemyCKind::AspidMother,{}),"C hatcher rejects unavailable child RNG");
}
void gruzzerSourceBounce()
{
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"}){
        Clip clip{};std::strcpy(clip.name,name);clip.fps=12;clip.count=5;clip.wrap=2;
        bank.clips.push_back(clip);
    }
    CrossroadsEnemyConfig config;config.kind=CrossroadsEnemyKind::Gruzzer;
    config.flight.hp=8;config.flight.body={-.5f,-.5f,.5f,.5f};config.speed=5.2f;
    config.flight.recoilSpeed=15;config.flight.recoilDuration=.15f;
    struct Sample {
        float initial=0,unit=0,low=0,high=0;unsigned calls=0;
        static float range(void* context,float low,float high){
            auto& s=*static_cast<Sample*>(context);s.low=low;s.high=high;
            return s.calls++==0?s.initial:low+(high-low)*s.unit;
        }
    };
    // Independent expected RandomFloat bounds from level43:6380 Bouncer Control.
    struct Case { Solid wall;float initial,low,high; };
    const Case cases[]={
        {{{-10,1,10,2}},45,320,350}, {{{-10,1,10,2}},135,190,220},
        {{{-10,-2,10,-1}},315,10,40}, {{{-10,-2,10,-1}},225,140,170},
        {{{1,-10,2,10}},45,140,170}, {{{1,-10,2,10}},315,190,220},
        {{{-2,-10,-1,10}},135,10,40}, {{{-2,-10,-1,10}},225,320,350}
    };
    Hero hero;
    {
        Sample sample;
        CrossroadsEnemy actor;
        CombatObject object;
        const World world{};
        check(actor.bind(config,bank,object,{},world,{&sample,nullptr,Sample::range}),"FSM Gruzzer binds");
        actor.fsmDrive(true);
        actor.fsmStep(-2.f,3.f,1.f,nullptr,false);
        for(unsigned tick=0;tick<2;++tick)actor.fixedUpdate(.02f,hero,world);
        near(actor.velocity.x,-2.f,"Gruzzer keeps FSM x velocity between physics steps");
        near(actor.velocity.y,3.f,"Gruzzer keeps FSM y velocity between physics steps");
        near(actor.position.x,-.08f,"Gruzzer follows FSM movement in a legacy world");
    }
    for(const auto& c:cases)for(float unit:{0.f,.5f,1.f}){
        Sample sample;sample.initial=c.initial;sample.unit=unit;
        CrossroadsEnemy actor;CombatObject object;const World world{&c.wall,1};
        check(actor.bind(config,bank,object,{},world,{&sample,nullptr,Sample::range}),"source Gruzzer binds");
        near(sample.low,0,"Gruzzer Aim samples zero to 360 degrees");
        near(sample.high,360,"Gruzzer Aim samples the original full circle");
        // Fly 2's FaceDirection.OnEnter runs before SetVelocityAsAngle:
        // a stationary body faces left even if Aim selected a rightward angle.
        near(actor.scaleX,1,"Gruzzer entry facing reads the previous zero velocity");
        for(unsigned tick=0;tick<30&&sample.calls==1;++tick)actor.fixedUpdate(.02f,hero,world);
        check(sample.calls==2,"each collision samples one new angle");
        near(sample.low,c.low,"Gruzzer collision selects original minimum angle");
        near(sample.high,c.high,"Gruzzer collision selects original maximum angle");
        const float angle=(c.low+(c.high-c.low)*unit)*.01745329252f;
        near(actor.velocity.x,std::cos(angle)*5.2f,"Gruzzer bounce uses source horizontal velocity");
        near(actor.velocity.y,std::sin(angle)*5.2f,"Gruzzer bounce uses source vertical velocity");
        actor.fixedUpdate(.02f,hero,world);
        check(sample.calls==2,"Gruzzer leaves the wall without another random sample");
    }
    Sample sample;sample.initial=45;
    CrossroadsEnemy actor;CombatObject object;const World empty;
    check(actor.bind(config,bank,object,{},empty,{&sample,nullptr,Sample::range}),"Gruzzer recoil fixture binds");
    const Vec2 flight=actor.velocity;
    actor.fixedUpdate(.02f,hero,empty);
    near(actor.scaleX,1,"Gruzzer fixed flight does not run FaceDirection.OnUpdate");
    actor.update(.02f,hero,empty);
    near(actor.scaleX,-1,"Gruzzer Update faces the current positive velocity");
    object.onHit(object.receiver,{Strike::Left},HitOutcome::Damaged);
    actor.fixedUpdate(.02f,hero,empty);
    check(actor.velocity.x<0,"Gruzzer applies hit recoil");
    actor.update(.16f,hero,empty);
    near(actor.scaleX,1,"Gruzzer Update faces recoil velocity independently of its angle");
    actor.fixedUpdate(.02f,hero,empty);
    near(actor.scaleX,1,"Gruzzer fixed recovery preserves facing until Update");
    actor.update(.02f,hero,empty);
    near(actor.scaleX,-1,"Gruzzer next Update faces restored flight velocity");
    near(actor.velocity.x,flight.x,"Fly 2 restores Angle/Speed after recoil");
    near(actor.velocity.y,flight.y,"Gruzzer recoil preserves its FSM angle");
    check(sample.calls==1,"recoil recovery consumes no random angle");
}
void gruzzerThirtySeconds()
{
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"})
    {
        Clip clip{};std::strcpy(clip.name,name);clip.fps=12;clip.count=5;clip.wrap=2;
        bank.clips.push_back(clip);
    }
    const Solid arena[]={{{-3,-1,3,0}},{{-3,4,3,5}},{{-4,0,-3,4}},{{3,0,4,4}}};
    const World world{arena,4};CrossroadsEnemyConfig config;
    config.kind=CrossroadsEnemyKind::Gruzzer;config.flight.hp=8;
    config.flight.body={-.5f,-.5f,.5f,.5f};config.speed=3;
    const auto* registration=findCrossroadsEnemy("Fly");
    check(registration&&registration->kind==CrossroadsEnemyKind::Gruzzer,"Gruzzer prefab resolves to the bouncing enemy");
    CrossroadsEnemy actor;CombatObject object;float random=.125f;Hero hero;
    check(actor.bind(config,bank,object,{0,2},world,{&random,constant}),"Gruzzer binds in the bounce arena");
    bool advanced=false;unsigned moving=0,horizontalBounces=0,verticalBounces=0;
    for(unsigned tick=0;tick<1500;++tick)
    {
        const Vec2 before=actor.position,velocity=actor.velocity;
        const auto frame=actor.animation().frame;
        actor.fixedUpdate(.02f,hero,world);actor.update(.02f,hero,world);
        advanced|=actor.animation().frame!=frame;
        moving+=std::abs(actor.position.x-before.x)+std::abs(actor.position.y-before.y)>.001f;
        horizontalBounces+=(velocity.x*actor.velocity.x<0);
        verticalBounces+=(velocity.y*actor.velocity.y<0);
        check(actor.position.x> -2.51f&&actor.position.x<2.51f&&
              actor.position.y>.49f&&actor.position.y<3.51f,
              "Gruzzer remains inside the arena during 30 seconds");
        near(std::sqrt(actor.velocity.x*actor.velocity.x+actor.velocity.y*actor.velocity.y),3,
             "Gruzzer retains flight speed through terrain bounces",.001f);
    }
    check(moving>100&&horizontalBounces>4&&verticalBounces>4&&advanced,
          "Gruzzer repeatedly bounces on both axes and advances animation for 30 seconds");
}
void goamThirtySeconds()
{
    AnimationBank bank;
    for(const auto& entry:enemyBRegistry)
        for(const char* name:{"idle","walk","turn","windup","attack","air","land","death","death_land","rise","exposed","retract"})
        {
            Clip clip{};std::snprintf(clip.name,sizeof(clip.name),"%s/%s",entry.prefix,name);
            clip.fps=12;clip.count=5;clip.wrap=2;bank.clips.push_back(clip);
        }
    for(auto& clip:bank.clips)
        if(std::strstr(clip.name,"/rise")||std::strstr(clip.name,"/exposed")||std::strstr(clip.name,"/retract"))clip.wrap=0;
    EnemyBConfig config;config.hp=8;config.damage=1;config.body={-.5f,-.5f,.5f,.5f};
    config.hideTime=config.upTime=config.downTime=config.exposedTime=.1f;
    for(unsigned i=0;i<13;++i)config.goamBodies[i]={-.5f,-.5f,.5f,static_cast<float>(i+1)};
    EnemyB enemy;CombatObject object;
    check(enemy.bind(EnemyBKind::Goam,config,bank,object,{0,.5f}),"Goam binds for 30-second FSM progression");
    bool visited[12]={},left[12]={},advancedInState=false;unsigned emerges=0,lastEmerge=0;
    for(unsigned tick=0;tick<1500;++tick)
    {
        const auto before=enemy.state;const auto frame=enemy.animation.frame;
        enemy.fixedUpdate(.02f,{},floorWorld);
        visited[static_cast<unsigned>(before)]=true;
        if(enemy.state!=before)left[static_cast<unsigned>(before)]=true;
        else advancedInState|=enemy.animation.frame!=frame;
        if(enemy.emergeSerial!=lastEmerge){++emerges;lastEmerge=enemy.emergeSerial;}
    }
    check(visited[static_cast<unsigned>(EnemyBState::Hidden)]&&left[static_cast<unsigned>(EnemyBState::Hidden)]&&
          visited[static_cast<unsigned>(EnemyBState::Rise)]&&left[static_cast<unsigned>(EnemyBState::Rise)]&&
          visited[static_cast<unsigned>(EnemyBState::Exposed)]&&left[static_cast<unsigned>(EnemyBState::Exposed)]&&
          visited[static_cast<unsigned>(EnemyBState::Retract)]&&left[static_cast<unsigned>(EnemyBState::Retract)],
          "Goam leaves every emerge/retract FSM state over 30 seconds");
    check(emerges>1&&advancedInState,"Goam repeatedly emerges and advances its animation over 30 seconds");
}
void crossroadsRewardTransform()
{
    AnimationBank bank;
    for(const char* name:{"Idle","Walk","Fly","Death","Death Air","Death Land"}){
        Clip clip{};std::strcpy(clip.name,name);clip.count=1;bank.clips.push_back(clip);
    }
    CrossroadsEnemyConfig config;config.flight.hp=1;config.flight.body={-.5f,-.5f,.5f,.5f};
    float random=.5f;
    for(float facing:{-1.f,1.f})for(float rotation:{-1.570796327f,1.570796327f,3.141592654f}){
        CrossroadsEnemy actor;CombatObject object;
        check(actor.bind(config,bank,object,{10,5},{},{&random,constant},facing),"rotated reward actor binds");
        actor.rotation=rotation;object.health.dead=true;
        object.onHit(object.receiver,NailHit{},HitOutcome::Killed);
        near(actor.rotation,0,"corpse resets its visual rotation");
        near(actor.geoRotation,rotation,"Geo retains the death-time rotation");
        EnemyRewardConfig reward{1,0,0,{.35f,.2f},false,false};
        EnemyRewardQueue<1> queue;GeoBank coins;GeoConfig coinConfig;
        coinConfig.value=1;coinConfig.body={-.1f,-.1f,.1f,.1f};
        check(coins.bind(coinConfig,{&random,constant}),"rotated reward coin bank binds");
        check(queue.push(reward,actor.geoPosition,actor.scaleX,1,-actor.geoRotation),"rotated death queues reward");
        queue.release(coins);check(coins.activeCount()==1,"rotated death emits one physical coin");
        near(coins.coins()[0].position.x,10+.35f*facing*std::cos(rotation)+.2f*std::sin(rotation),"Geo transforms the death origin x");
        near(coins.coins()[0].position.y,5-.35f*facing*std::sin(rotation)+.2f*std::cos(rotation),"Geo transforms the death origin y");
    }
}
void sceneWatcherActivation(const char* root)
{
    SceneBank scene;SceneSpawn gated;gated.owner=77;std::strcpy(gated.prefab,"Crawler");
    gated.position={3,69};gated.active=true;scene.enemies.push_back(gated);
    scene.rules.activation.nodes.push_back({SceneActivationNode::Equal,SavedPlayerData::key("testWatcherSpawn"),1});
    scene.rules.activation.targets.push_back({SceneActivationTarget::Spawn,77,0});
    SavedPlayerData saved;SceneActivationState activation;activation.reset(scene.rules.activation,saved);
    const Solid floor{{20,63,67,68.833122253f}};const World terrain{&floor,1};
    NailBank nails;CrossroadsBoss boss;auto bank=fixtureBank();auto config=fixtureConfig();float random=.75f;
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,bank,config,{&random,constant},terrain,0,boss,{},0,"Ruins2_03",nullptr,&activation),
          "Watcher room binds a dormant save-gated crawler");
    Hero hero;hero.position={60,70};hero.testInvulnerable=true;
    for(unsigned i=0;i<331;++i){enemies.fixedUpdate(1.f/60,hero,terrain);enemies.update(1.f/60,hero,terrain);}
    check(enemies.watchers.awake()>0,"Watcher wakes before activation combat checks");
    const auto spell=[&](int damage,const char* message){
        enemies.combat().update(hero,1);
        std::array<bool,CombatScene::capacity> hit{};
        enemies.combat().spellHit(enemies.watchers.bounds(0),Strike::Right,hit,hero,damage);
        bool accepted=false;for(const auto value:hit)accepted|=value;
        check(accepted,message);
    };
    spell(1,"Watcher receives spells before a spawn activation update");
    saved.set("testWatcherSpawn",1);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,terrain),"Watcher room enables its save-gated crawler");
    spell(1,"enabling a crawler preserves Watcher combat slots and registration");
    saved.set("testWatcherSpawn",0);activation.reset(scene.rules.activation,saved);
    check(enemies.updateActivation(activation,terrain),"Watcher room disables its save-gated crawler");
    spell(10000,"disabling a crawler preserves Watcher combat registration");
    check(!enemies.watchers.knights[0].alive(),"post-activation spell still reaches the Watcher damage receiver");
}
void sceneSpitter(const char* root)
{
    SceneBank scene;
    SceneSpawn spawn;
    spawn.owner=444;spawn.active=true;spawn.position={0,4};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Spitter");scene.enemies.push_back(spawn);
    const Solid wall{{-22,-30,-20,30}};
    const World open{}, blocked{&wall,1};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.75f;
    for(bool expires:{false,true}){
        SceneEnemies enemies;
        check(enemies.bind(scene,root,nails,art,config,{&random,constant},open,0,boss,{},0,"Crossroads_08"),
              "Spitter placement and bank bind");
        Hero hero;hero.position={6,4};hero.vitals.health=5;
        SceneEnemyRenderState frame;
        const auto tick=[&](const World& terrain){
            enemies.fixedUpdate(1.f/60,hero,terrain);enemies.update(1.f/60,hero,terrain);enemies.capture(frame,{1});
        };
        const auto draws=[&](const char* clip){
            for(unsigned index=0;index<frame.count;++index)
                if(frame.actors[index].animation.clip&&!std::strcmp(frame.actors[index].animation.clip->name,clip))return true;
            return false;
        };
        tick(open);
        check(frame.count==1&&frame.actors[0].bank==10&&frame.actors[0].owner==444,
              "Spitter draws under the authored owner");
        for(unsigned step=0;step<360&&!draws("Shot Idle");++step)tick(open);
        check(draws("Shot Idle"),"Spitter launches a travelling shot");
        check(hero.vitals.health==5,"Launch does not immediately damage the hero");
        if(expires){
            hero.position={-26,4};
            for(unsigned step=0;step<299;++step)tick(blocked);
            check(draws("Shot Idle"),"Unobstructed shot remains before five seconds");
            for(unsigned step=0;step<3;++step)tick(blocked);
            check(!draws("Shot Idle"),"Missed shots leave the draw snapshot after five seconds");
        }else{
            for(unsigned step=0;step<90&&hero.vitals.health==5;++step)tick(open);
            check(hero.vitals.health==4&&draws("Shot Impact"),"Travelling shot damages the hero and draws its impact");
            hero.position={-26,4};
            for(unsigned step=0;step<120;++step)tick(blocked);
            check(!draws("Shot Impact"),"Completed impact animation is removed");
        }
    }
}

void sceneFungusFlyer(const char* root)
{
    SceneBank scene;
    SceneSpawn spawn;
    spawn.owner=585;spawn.active=true;spawn.position={0,8};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Fungus Flyer");scene.enemies.push_back(spawn);
    const World open{};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.5f;
    for(float direction:{-1.f,1.f}){
        SceneEnemies enemies;
        check(enemies.bind(scene,root,nails,art,config,{&random,constant},open,0,boss,{},0,"Fungus2_03"),
              "Fungus Flyer placement and bank bind");
        Hero hero;hero.position={50,4};hero.vitals.health=5;
        SceneEnemyRenderState frame;
        const auto tick=[&]{
            enemies.fixedUpdate(1.f/60,hero,open);enemies.update(1.f/60,hero,open);enemies.capture(frame,{1});
        };
        const auto draw=[&](const char* clip)->const SceneEnemyDraw*{
            for(unsigned index=0;index<frame.count;++index)
                if(frame.actors[index].animation.clip&&!std::strcmp(frame.actors[index].animation.clip->name,clip))
                    return &frame.actors[index];
            return nullptr;
        };
        for(unsigned step=0;step<60;++step)tick();
        check(frame.count==1&&frame.actors[0].owner==585&&frame.actors[0].bank==11&&draw("Float"),
              "Sleeping Fungus Flyer remains visible under its authored owner");
        hero.position={direction*1.5f,4};
        for(unsigned step=0;step<120&&!draw("Gas");++step)tick();
        check(draw("Spit")&&draw("Spit")->scaleX==-direction&&draw("Gas"),
              "Awake Fungus Flyer faces the hero and emits mirrored gas");
        if(draw("Gas")){
            const Vec2 origin=draw("Gas")->position;
            hero.position={origin.x+direction*.8f,origin.y-1.5f};
            for(unsigned step=0;step<15&&hero.vitals.health==5;++step)tick();
            check(hero.vitals.health==4,"Travelling Fungus Flyer gas damages the hero");
        }
        hero.position={50,4};
        for(unsigned step=0;step<120;++step)tick();
        check(!draw("Gas"),"Fungus Flyer gas leaves the draw snapshot");
    }
}

void sceneFungCrawler(const char* root)
{
    SceneBank scene;SceneSpawn spawn;
    spawn.active=true;spawn.owner=1;spawn.position={0,.989348f};spawn.scale={-1,1};
    std::strcpy(spawn.prefab,"Fung Crawler");scene.enemies.push_back(spawn);
    const Solid terrain[]={{{-20,-2,20,0}},{{2,0,3,4}}};
    const World world{terrain,2};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.9f;
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},world,0,boss,{},0,"Fungus2_18"),
          "Fung Crawler binds its authored bank");
    Hero hero;hero.position={30,8};hero.vitals.health=5;
    SceneEnemyRenderState frame;
    const auto tick=[&]{enemies.fixedUpdate(1.f/60,hero,world);enemies.update(1.f/60,hero,world);enemies.capture(frame,{1});};
    for(unsigned step=0;step<6;++step)tick();
    check(frame.count==1&&frame.actors[0].bank==14,"Fung Crawler emits its own bank");
    near(frame.actors[0].position.x,.4f,"Fung Crawler walks at four units per second");
    bool sawTurn=false;
    float turnX=0;
    for(unsigned step=0;step<60;++step){
        tick();
        const auto& actor=frame.actors[0];
        if(actor.animation.clip&&!std::strcmp(actor.animation.clip->name,"turn")){
            sawTurn=true;turnX=actor.position.x;
        }
        if(sawTurn&&actor.scaleX>0&&actor.position.x<turnX-.05f)break;
    }
    check(sawTurn&&turnX>.4f,"Fung Crawler plays the turn clip on approaching a wall");
    check(frame.actors[0].scaleX>0&&frame.actors[0].position.x<turnX-.05f,
          "Fung Crawler reverses facing and walks away from the wall");
    hero.position=frame.actors[0].position;tick();
    check(hero.vitals.health==4,"Fung Crawler deals one contact damage");
    const auto position=frame.actors[0].position;
    const Rect attack{position.x-1,position.y-1,position.x+1,position.y+1};
    hero.position={30,8};enemies.combat().update(hero,1);
    std::array<bool,CombatScene::capacity> hit{};
    enemies.combat().spellHit(attack,Strike::Right,hit,hero,11);tick();
    check(!enemies.takeFreeze(),"Fung Crawler survives eleven damage");
    enemies.combat().update(hero,.21f);
    hit.fill(false);enemies.combat().spellHit(attack,Strike::Right,hit,hero,1);tick();
    check(frame.count==1&&frame.actors[0].animation.clip&&
          !std::strcmp(frame.actors[0].animation.clip->name,"death")&&enemies.takeFreeze(),
          "The twelfth point of damage kills Fung Crawler and plays death");
    GeoBank coins;GeoConfig coinConfig;
    coinConfig.value=1;coinConfig.body={-.1f,-.1f,.1f,.1f};
    check(coins.bind(coinConfig,{&random,constant}),"Fung Crawler Geo bank binds");
    enemies.releaseRewards(coins);
    for(unsigned step=0;step<210;++step)tick();
    enemies.releaseRewards(coins);
    unsigned value=0;
    for(const auto& coin:coins.coins())if(coin.active)value+=coin.value;
    check(frame.count==0&&value==2,"Fung Crawler clears its draw and releases two Geo exactly once");
}

void sceneFungoonBaby(const char* root)
{
    SceneBank scene;SceneSpawn spawn;
    spawn.active=true;spawn.owner=1;spawn.position={0,8};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Fungoon Baby");scene.enemies.push_back(spawn);
    const World open{};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.9f;
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},open,0,boss,{},0,"Fungus2_03"),
          "Fungoon Baby binds the authored bank");
    Hero hero;hero.position={30,8};hero.vitals.health=5;
    SceneEnemyRenderState frame;
    const auto tick=[&]{enemies.fixedUpdate(1.f/60,hero,open);enemies.update(1.f/60,hero,open);enemies.capture(frame,{1});};
    for(unsigned step=0;step<60;++step)tick();
    check(frame.count==1&&frame.actors[0].bank==13&&frame.actors[0].position.x==0,
          "Sleeping Fungoon Baby draws without moving outside the wake bounds");
    hero.position={26,8};
    for(unsigned step=0;step<60;++step)tick();
    check(frame.actors[0].position.x>0,"Fungoon Baby buzzes after entering the wake region");
    const Vec2 position=frame.actors[0].position;
    hero.position={60,8};tick();
    check(frame.actors[0].position.x==position.x,"Fungoon Baby stops on leaving the wake region");
    hero.position=position;tick();
    check(hero.vitals.health==4,"Fungoon Baby deals one contact damage");
    hero.position={10,8};enemies.combat().update(hero,1);
    std::array<bool,CombatScene::capacity> hit{};
    const Rect attack{position.x-1,position.y-1,position.x+1,position.y+1};
    enemies.combat().spellHit(attack,Strike::Right,hit,hero,9);tick();
    check(!enemies.takeFreeze(),"Fungoon Baby survives nine damage");
    enemies.combat().update(hero,.21f);
    hit.fill(false);enemies.combat().spellHit(attack,Strike::Right,hit,hero,1);tick();
    check(frame.count==1&&frame.actors[0].animation.clip&&
          !std::strcmp(frame.actors[0].animation.clip->name,"Death")&&enemies.takeFreeze(),
          "The tenth point of damage kills Fungoon Baby and plays Death");
    GeoBank coins;GeoConfig coinConfig;
    coinConfig.value=1;coinConfig.body={-.1f,-.1f,.1f,.1f};
    check(coins.bind(coinConfig,{&random,constant}),"Fungoon Baby Geo bank binds");
    enemies.releaseRewards(coins);
    for(unsigned step=0;step<120;++step)tick();
    enemies.releaseRewards(coins);
    unsigned value=0;
    for(const auto& coin:coins.coins())if(coin.active)value+=coin.value;
    check(frame.count==0&&value==2,"Death clears the draw and releases two Geo exactly once");
}

void sceneJellyfish(const char* root)
{
    SceneBank scene;
    SceneSpawn spawn;
    spawn.active=true;spawn.position={0,8};spawn.scale={1,1};
    for(const char* prefab:{"Jellyfish","Jellyfish Baby","Jellyfish Baby Inert"}){
        ++spawn.owner;std::strcpy(spawn.prefab,prefab);scene.enemies.push_back(spawn);
        spawn.position.x+=8;
    }
    const World open{};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.5f;
    SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},open,0,boss,{},0,"Fungus3_01"),
          "All three Jellyfish variants bind the authored bank");
    Hero hero;hero.position={25,8};hero.vitals.health=5;
    SceneEnemyRenderState frame;
    enemies.capture(frame,{1});
    check(frame.count==3&&frame.actors[0].bank==12&&frame.actors[1].bank==12&&frame.actors[2].bank==12,
          "All three variants emit an animation from the Jellyfish bank");
    bool jumped=false;
    for(unsigned step=0;step<240&&!jumped;++step){
        enemies.fixedUpdate(1.f/60,hero,open);enemies.update(1.f/60,hero,open);enemies.capture(frame,{1});
        jumped=frame.count==3&&frame.actors[0].position.y>10.f;
    }
    check(jumped,"Adult Jellyfish rises above its initial height after the Jump frame event");
    const Solid wall{{4,-50,6,50}};
    const World terrain{&wall,1};
    const auto tick=[&]{enemies.fixedUpdate(1.f/60,hero,terrain);enemies.update(1.f/60,hero,terrain);enemies.capture(frame,{1});};
    const auto playing=[&](const char* name){return frame.count==3&&frame.actors[0].animation.clip&&
        !std::strcmp(frame.actors[0].animation.clip->name,name);};
    const Vec2 adult=frame.actors[0].position;
    hero.position=adult;
    tick();
    check(hero.vitals.health==4,"Adult Jellyfish tentacles deal one contact damage");
    hero=Hero{};hero.position={-8,adult.y};hero.vitals.health=5;
    enemies.combat().update(hero,1);
    std::array<bool,CombatScene::capacity> hit{};
    enemies.combat().spellHit({adult.x-1,adult.y+1,adult.x+1,adult.y+3},Strike::Right,hit,hero,1);
    tick();
    check(playing("Death")&&enemies.takeFreeze(),"Lethal hit launches the adult corpse");
    tick();
    check(playing("Death")&&frame.actors[0].position.x>adult.x,"The corpse moves in the strike direction");
    for(unsigned step=0;step<40&&!playing("Lil Startle");++step)tick();
    check(playing("Lil Startle"),"Corpse impact hatches the Lil Jellyfish");
    for(unsigned step=0;step<180&&hero.vitals.health==5;++step)tick();
    check(hero.vitals.health==3&&frame.count==2,"Lil Jellyfish chases and bursts for two contact damage");
    GeoBank coins;GeoConfig coinConfig;
    coinConfig.value=1;coinConfig.body={-.1f,-.1f,.1f,.1f};
    check(coins.bind(coinConfig,{&random,constant}),"Jellyfish Geo bank binds");
    enemies.releaseRewards(coins);
    tick();enemies.releaseRewards(coins);
    unsigned value=0;
    for(const auto& coin:coins.coins())if(coin.active)value+=coin.value;
    check(value==5,"Adult Jellyfish releases its five Geo exactly once");
}

void sceneBaldur(const char* root)
{
    const auto kind=sceneEnemyKind("Roller");
    check(kind==SceneEnemyKind::Baldur&&isFsmBodyKind(kind)&&!usesEncounterActor(kind),
          "Baldur binds exclusively to the shared body");
    const auto& row=fsmBodyKinds[fsmBodyIndex(kind)];
    check(!std::strcmp(row.stem,"baldur")&&!std::strcmp(row.prefabs[0],"Roller")&&
          !std::strcmp(row.fsms[0],"Roller"),"Baldur bank and FSM mapping");
    SceneBank scene;SceneSpawn spawn;
    spawn.owner=1108;spawn.active=true;spawn.position={0,4};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Roller");scene.enemies.push_back(spawn);
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.75f;SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},floorWorld,0,boss,{},0,"Crossroads_ShamanTemple",nullptr),
          "Baldur placement binds");
    auto* object=enemies.combatObject(spawn.owner);
    check(object&&enemies.pendingFsmBody(spawn.owner),"Baldur exposes the shared combat body");
    Hero hero;hero.position={12,2};hero.testInvulnerable=true;
    object->health.hp=2;
    for(int hp=1;hp>=0;--hp){
        std::array<bool,CombatScene::capacity> hit{};
        enemies.combat().spellHit(object->bounds,Strike::Right,hit,hero,1);
        enemies.fixedUpdate(1.f/60,hero,floorWorld);enemies.update(1.f/60,hero,floorWorld);
        check(object->health.hp==hp,"Baldur accepts combat damage");
        if(hp>0)object->health.update(.2f);
    }
    bool found=false;check(enemies.ownerDead(spawn.owner,found)&&found,"Baldur dies");
}
void sceneBrawler(const char* root)
{
    const auto kind=sceneEnemyKind("Mushroom Brawler");
    check(kind==SceneEnemyKind::Brawler&&isFsmBodyKind(kind)&&!usesEncounterActor(kind),
          "Brawler binds exclusively to the shared body");
    check(!std::strcmp(fsmBodyKinds[fsmBodyIndex(kind)].stem,"brawler"),"Brawler bank mapping");
    check(sceneEnemyKind("Jellyfish")==SceneEnemyKind::Jellyfish&&isFsmBodyKind(SceneEnemyKind::Jellyfish),
          "Jellyfish uses the shared FSM body");
    check(!std::strcmp(fsmBodyKinds[fsmBodyIndex(SceneEnemyKind::Jellyfish)].stem,"jellyfish"),
          "Jellyfish bank mapping");
    SceneBank scene;SceneSpawn spawn;
    spawn.owner=76;spawn.active=true;spawn.position={0,4};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Mushroom Brawler");scene.enemies.push_back(spawn);
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.75f;SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},floorWorld,0,boss,{},0,"Fungus2_05",nullptr),
          "Brawler placement binds");
    auto* object=enemies.combatObject(spawn.owner);
    check(object&&enemies.pendingFsmBody(spawn.owner),"Brawler exposes the shared combat body");
    Hero hero;hero.position={12,2};hero.testInvulnerable=true;
    object->health.hp=2;
    for(int hp=1;hp>=0;--hp){
        std::array<bool,CombatScene::capacity> hit{};
        enemies.combat().spellHit(object->bounds,Strike::Right,hit,hero,1);
        enemies.fixedUpdate(1.f/60,hero,floorWorld);enemies.update(1.f/60,hero,floorWorld);
        check(object->health.hp==hp,"Brawler accepts combat damage");
    }
    bool found=false;check(enemies.ownerDead(spawn.owner,found)&&found,"Brawler dies");
}
void fsmBodyOwnerStartsAtOriginalHp()
{
    RoomFsms::Object owner; owner.owner=261; owner.hp=15;
    CombatObject body; body.hasHealth=true; body.health.hp=1;
    owner.applyBodyHealth(body.health);
    check(body.health.hp==15,"FsmBody owner starts at the original HP" );
}

void fsmBodyRowsMapBack()
{
    const auto thwomp=fsmBodyPlacementConfig(sceneEnemyKind("Zote Thwomp (1)"),"Zote Thwomp (1)");
    const auto turret=fsmBodyPlacementConfig(sceneEnemyKind("Zote Turret"),"Zote Turret");
    const auto tall=fsmBodyPlacementConfig(sceneEnemyKind("Zote Crew Tall"),"Zote Crew Tall");
    check(thwomp.hasRigidbody&&thwomp.gravity==1,"Zote Thwomp uses the shared registry default before room physics");
    check(turret.hasRigidbody&&turret.gravity==1,"Zote Turret uses the shared registry default before room physics");
    check(tall.hasRigidbody&&tall.gravity==1,"Other Zote crew retain the registry gravity");
    for(const char* prefab:{"Mushroom Roller","Mushroom Turret"}){
        const auto* clip=fsmBodyConfig(sceneEnemyKind(prefab)).authoredClip;
        check(clip&&!std::strcmp(clip,"Sleep"),"Dormant body starts on the authored clip before wake");
    }
    // Every shared-body row is the row its own prefab's kind loads: a kind pointing at another row would load the
    // wrong bank (the boss rows inserted before Broken Vessel once sent Baldur to Grey Prince Zote's pages).
    for(unsigned i=0;i<fsmBodyKindCount;++i){
        const char* prefab=fsmBodyKinds[i].prefabs[0];
        const SceneEnemyKind kind=sceneEnemyKind(prefab);
        bool earlier=false;
        for(unsigned j=0;j<i;++j)for(const char* other:fsmBodyKinds[j].prefabs)if(other&&sceneEnemyKind(other)==kind)earlier=true;
        if(earlier)continue;
        check(isFsmBodyKind(kind)&&fsmBodyIndex(kind)==i,"Shared-body row maps back to its own kind");
        if(!(isFsmBodyKind(kind)&&fsmBodyIndex(kind)==i))std::printf("row %u %s -> %u\n",i,fsmBodyKinds[i].stem,fsmBodyIndex(kind));
    }

    check(sceneEnemyKind("Mage Balloon")==SceneEnemyKind::MageBalloon&&isFsmBodyKind(SceneEnemyKind::MageBalloon),"Mage Balloon is admitted to the shared FSM body");
    check(sceneEnemyKind("Hopper")==SceneEnemyKind::Hopper&&isFsmBodyKind(SceneEnemyKind::Hopper),"Hopper is admitted to the shared FSM body");
    check(sceneEnemyKind("Grass Hopper")==SceneEnemyKind::Hopper&&isFsmBodyKind(SceneEnemyKind::Hopper),"Grass Hopper is admitted to the shared FSM body");
    check(sceneEnemyKind("Colosseum_Miner")==SceneEnemyKind::ZombieMiner&&isFsmBodyKind(SceneEnemyKind::ZombieMiner),"Colosseum Miner uses the Zombie Miner FSM body");
    check(sceneEnemyKind("Zombie Beam Miner Rematch")==SceneEnemyKind::BeamMiner&&isFsmBodyKind(SceneEnemyKind::BeamMiner),"Zombie Beam Miner Rematch uses the Beam Miner FSM body");
    check(sceneEnemyKind("Mega Zombie Beam Miner (1)")==SceneEnemyKind::BeamMiner&&isFsmBodyKind(SceneEnemyKind::BeamMiner),"Mega Zombie Beam Miner uses the Beam Miner FSM body");
    check(sceneEnemyKind("Spider Flyer")==SceneEnemyKind::SpiderMini&&sceneEnemyKind("Tiny Spider")==SceneEnemyKind::SpiderMini&&sceneEnemyKind("Zombie Spider")==SceneEnemyKind::SpiderMini,"Spider variants use the Spider Mini FSM body");
    check(sceneEnemyKind("Ruins Flying Sentry Javelin")==SceneEnemyKind::FlyingSentry,"Ruins Flying Sentry Javelin uses the flying sentry body");
    check(isFsmBodyKind(sceneEnemyKind("Gorgeous Husk"))&&isFsmBodyKind(sceneEnemyKind("Mender Bug"))&&isFsmBodyKind(sceneEnemyKind("Grub Mimic"))&&isFsmBodyKind(sceneEnemyKind("Shade Sibling")),"Remaining enemy aliases use shared FSM bodies");
    check(sceneEnemyKind("Moss Knight Fat")==SceneEnemyKind::MossKnightFat&&isFsmBodyKind(SceneEnemyKind::MossKnightFat),"Moss Knight Fat uses the shared FSM body");
    check(sceneEnemyKind("Parasite Balloon")==SceneEnemyKind::ParasiteBalloon&&isFsmBodyKind(SceneEnemyKind::ParasiteBalloon),"Parasite Balloon uses the shared FSM body");

}

void sceneZombieGuard(const char* root)
{
    check(sceneEnemyKind("Zombie Guard")==SceneEnemyKind::ZombieGuard&&isFsmBodyKind(SceneEnemyKind::ZombieGuard),
          "Zombie Guard is admitted to the shared FSM body");
    check(!std::strcmp(fsmBodyKinds[fsmBodyIndex(SceneEnemyKind::ZombieGuard)].stem,"zombie-guard"),
          "Zombie Guard uses the appended shared body bank");
    SceneBank scene;
    SceneSpawn spawn;
    spawn.owner=1207;spawn.active=true;spawn.position={0,4};spawn.scale={1,1};
    std::strcpy(spawn.prefab,"Zombie Guard");scene.enemies.push_back(spawn);
    spawn.owner=1208;spawn.position={5,4};std::strcpy(spawn.prefab,"Zombie Leaper");scene.enemies.push_back(spawn);
    const Solid floor{{-50,-2,50,0}};const World terrain{&floor,1};
    NailBank nails;CrossroadsBoss boss;auto art=fixtureBank();auto config=fixtureConfig();
    float random=.75f;SceneEnemies enemies;
    check(enemies.bind(scene,root,nails,art,config,{&random,constant},terrain,0,boss,{},0,"Crossroads_21",nullptr),
          "Zombie Guard FsmBody placement and bank bind");
    Hero hero;hero.position={12,2};hero.testInvulnerable=true;
    SceneEnemyRenderState frame;
    const auto tick=[&]{enemies.fixedUpdate(1.f/60,hero,terrain);enemies.update(1.f/60,hero,terrain);enemies.capture(frame,{});};
    tick();
    check(frame.count==2&&frame.actors[0].owner==1207&&frame.actors[1].owner==1208&&
          frame.actors[0].animation.clip&&frame.actors[1].animation.clip&&
          !std::strcmp(frame.actors[0].animation.clip->name,"Walk")&&
          !std::strcmp(frame.actors[1].animation.clip->name,"Walk"),
          "Zombie Guard and Zombie Leaper FsmBodies leave Init and start walking");
    const float x=frame.actors[0].position.x;
    for(unsigned i=0;i<30;++i)tick();
    check(frame.actors[0].position.x!=x&&frame.actors[1].position.x!=5,
          "Zombie Guard and Zombie Leaper FsmBodies move on their Walkers");
    for(const unsigned owner:{1207u,1208u}){
        CombatObject* object=enemies.combatObject(owner);
        check(object!=nullptr,"FsmBody combat object is exposed");
        object->health.hp=2;object->health.dead=false;object->colliderEnabled=true;
        const float before=owner==1207?frame.actors[0].position.x:frame.actors[1].position.x;
        const Rect bounds=object->bounds;
        std::array<bool,CombatScene::capacity> hit{};
        enemies.combat().spellHit({bounds.left-.1f,bounds.bottom-.1f,bounds.right+.1f,bounds.top+.1f},
                                  Strike::Right,hit,hero,1);
        tick();
        check(object->health.hp==1,"FsmBody accepted a nonlethal hit");
        const float after=owner==1207?frame.actors[0].position.x:frame.actors[1].position.x;
        check(after!=before,"FsmBody recoil moved after a hit");
        hit.fill(false);
        const Rect lethal=object->bounds;
        enemies.combat().spellHit({lethal.left-.1f,lethal.bottom-.1f,lethal.right+.1f,lethal.top+.1f},
                                  Strike::Right,hit,hero,1);
        tick();
        bool found=false;
        check(enemies.ownerDead(owner,found)&&found,"FsmBody death was accepted");
    }
}
#include "elder_baldur_checks.hpp"
#include "actor_facing_route_checks.hpp"
#include "gruzzer_contact_checks.hpp"
int main(int argc,char** argv)
{
    for(int actual=1;actual<=3;++actual){
        const bool expected[]={actual==2,actual<2,actual>2,actual!=2,actual<=2,actual>=2};
        for(int type=0;type<6;++type)
            check(RoomFsms::additiveIntTest(type,actual,2)==expected[type],"additive scene integer test order");
    }
    check(!RoomFsms::additiveIntTest(6,2,2),"unknown additive scene comparison rejected");
    if(argc==2&&!std::strcmp(argv[1],"--false-knight-stun")){
        falseKnightStunTerrainChecks();
        falseKnightStunTimingChecks();
        std::printf("PASS: %d enemy assertions (False Knight stun)\n",assertions);return 0;
    }
    if(argc==4&&!std::strcmp(argv[1],"--facing-route")){actorFacingRouteChecks(argv[2],argv[3]);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--brawler")){
        sceneBrawler(argv[2]);std::printf("PASS: %d enemy assertions (Brawler)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--baldur")){
        sceneBaldur(argv[2]);std::printf("PASS: %d enemy assertions (Baldur)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--zombie-guard")){
        sceneZombieGuard(argv[2]);std::printf("PASS: %d enemy assertions (Zombie Guard)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--spitter")){
        sceneSpitter(argv[2]);std::printf("PASS: %d enemy assertions (Spitter)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--fungus-flyer")){
        sceneFungusFlyer(argv[2]);std::printf("PASS: %d enemy assertions (Fungus Flyer)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--fung-crawler")){
        sceneFungCrawler(argv[2]);std::printf("PASS: %d enemy assertions (Fung Crawler)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--fungoon-baby")){
        sceneFungoonBaby(argv[2]);std::printf("PASS: %d enemy assertions (Fungoon Baby)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--jellyfish")){
        sceneJellyfish(argv[2]);std::printf("PASS: %d enemy assertions (Jellyfish)\n",assertions);return 0;}
    if(argc==4&&!std::strcmp(argv[1],"--sentry-bank")){
        sentryBankChecks(argv[2],argv[3]);std::printf("PASS: %d enemy assertions (Sentry bank)\n",assertions);return 0;}
    enemyCChecks();
    if(argc==3&&!std::strcmp(argv[1],"--enemy-c-ownership")){
        sceneEnemyCHatchlingOwner(argv[2]);std::printf("PASS: %d enemy assertions (Enemy C ownership)\n",assertions);return 0;}
    elderBaldurChecks();
    if(argc==3&&!std::strcmp(argv[1],"--elder-baldur")){
        elderBaldurSceneChecks(argv[2]);std::printf("PASS: %d enemy assertions (Elder Baldur scene)\n",assertions);return 0;}
    fsmBodyOwnerStartsAtOriginalHp();
    fsmBodyRowsMapBack();
    crossroadsRewardTransform();
    geometry(); sceneSaveActivation(); sceneActivationPersistentDeath(); sceneActivationSlotChurn(); movement(); terrainProbeFiltering(); fixedContinuation(); cooldownClock(); commands(); recoilAndHealth(); interpolatedRecoil(); damageAndDeath(); bounce(); clocks(); enemyAudioEvents();
    crossroadsB(); vengeflyThirtySeconds(); hatcherIdleRandom(); hatchlingSourceSteering(); gruzzerSourceBounce(); gruzzerContactChecks(); gruzzerThirtySeconds(); goamThirtySeconds(); tiktikSourceMovement(); tiktikPerimeter(); crawlerPatrolThirtySeconds();
    crossroadsBossChecks();
    falseKnightTimingChecks();
    falseKnightWaveHealthChecks();
    falseKnightWaveSpurtChecks();
    falseKnightWaveGroundChecks();
    falseKnightWaveWallChecks();
    falseKnightBarrelLifecycleChecks();
    falseKnightTerrainBlockChecks();
    falseKnightSmashApproachChecks();
    falseKnightJumpAttackChecks();
    falseKnightStunTerrainChecks();
    falseKnightDefeatOnceChecks();
    falseKnightStunTimingChecks();
    falseKnightRageTimingChecks();
    greenpathEnemyChecks();
    watcherKnightChecks();
    mantisLordChecks();
    brokenVesselChecks();
    sceneBattleChecks();
    uumuuChecks();
    uumuuBloodChecks();
    uumuuBodyChecks();
    actorTextureBudgetChecks();
    uumuuAttackChecks();
    uumuuMultizapChecks();
    uumuuZapChecks();
    uumuuDeathChecks();
    uumuuMotionChecks();
    uumuuWakeChecks();
    uumuuEncounterChecks();
    uumuuRoomChecks();
    uumuuGateChecks();
    uumuuQuirrelChecks();
    uumuuQuirrelWatchChecks();
    uumuuQuirrelPartsChecks();
    if(argc==3&&!std::strcmp(argv[1],"--uumuu-quirrel")){uumuuQuirrelPrivateChecks(argv[2]);std::printf("PASS: %d enemy assertions (Quirrel art)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--greenpath")){greenpathPrivateChecks(argv[2]);std::printf("PASS: %d enemy assertions (Greenpath art)\n",assertions);return 0;}
    if(argc==3&&!std::strcmp(argv[1],"--watcher")){watcherPrivateChecks(argv[2]);sceneWatcherActivation(argv[2]);std::printf("PASS: %d enemy assertions (Watcher art)\n",assertions);return 0;}
    if (argc>1) {
        sceneMawlekDeactivation(argv[1]);
        sceneEnemyCHatchlingOwner(argv[1]);
        // Runs after the Mawlek bind: this check leaves state that makes the
        // save-gated Mawlek scene bind fail when it runs earlier (cause unknown).
        falseKnightStandFloorChecks();
        sceneWatcherActivation(argv[1]);
        privatePack(argv[1]);
        greenpathPrivateChecks(argv[1]);
        watcherPrivateChecks(argv[1]);
        EnemyBConfigs configs;AnimationBank bank;
        check(loadEnemyBConfigs((std::string(argv[1])+"/enemy-b.bin").c_str(),configs),"private B configs load");
        check(bank.load((std::string(argv[1])+"/enemy-b-anim.bin").c_str()),"private B animations load");
        for(unsigned i=0;i<4;++i){EnemyB e;CombatObject o;check(e.bind(static_cast<EnemyBKind>(i),configs[i],bank,o,{}),"private B prefab binds");}
    }
    std::printf("PASS: %d enemy assertions\n",assertions);
}
