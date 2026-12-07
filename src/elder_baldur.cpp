#include "elder_baldur.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hk3ds {
bool ElderBaldur::bind(CombatObject& object,const AnimationBank& bank,Vec2 p,float scale,EnemyRandom random,CombatObject* rollerObject){
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(scale)||scale==0||(!random.unit&&!random.sample))return false;
    for(const char* clip:{"Closed","Open","Idle","Close1","Close2","Hit","Shoot Antic","Shoot CD"})
        if(!bank.find(clip))return false;
    for(const char* clip:{"Goop/Idle","Goop/Impact","Roller/Start","Roller/Stop","Roller/Idle","Roller/Roll","Roller/Death Air"})
        if(!bank.find(clip))return false;
    *this={};object_=&object;bank_=&bank;position=p;scaleX=scale;random_=random;
    rollerObject_=rollerObject;
    if(rollerObject_){*rollerObject_={};rollerObject_->colliderEnabled=false;}
    object={};object.hasHealth=true;object.health.hp=60;object.health.invincible=true;
    object.bounds=boxBounds(position,body,scaleX);object.name="Blocker";
    object.receiver=this;object.onHit=receive;enter(Phase::Dormant,"Closed");return true;
}
bool ElderBaldur::inRange(const Hero& hero,bool attack)const{
    // Apply child scale and translation before the mirrored parent transform.
    const float x=attack?-.40833753f:-.33226106f,y=attack?2.218812f:.9850731f;
    const float w=attack?1.8166769f:.7181119f,h=attack?7.5337644f:5.936685f;
    const float sx=attack?4.95f:21.14f,sy=attack?1.95f:1.9f,ty=attack?-.48f:.31f;
    const Rect local{(x-w/2)*sx,ty+(y-h/2)*sy,(x+w/2)*sx,ty+(y+h/2)*sy};
    const auto a=boxBounds(position,local,scaleX),b=bodyBounds(hero.position);
    return a.left<b.right&&a.right>b.left&&a.bottom<b.top&&a.top>b.bottom;
}
void ElderBaldur::enter(Phase next,const char* clip){
    phase=next;animation.play(bank_->require(clip),0,true);
    object_->health.invincible=next==Phase::Dormant||next==Phase::Close1||next==Phase::Close2||next==Phase::Closed;
    if(next==Phase::Idle)timer_=random_.range(.8f,1.2f);
}
void ElderBaldur::receive(void* context,const NailHit&,HitOutcome outcome){
    auto& self=*static_cast<ElderBaldur*>(context);
    if(outcome==HitOutcome::Killed){
        self.phase=Phase::Dead;self.object_->colliderEnabled=false;self.death_=true;
        // Parent Destroy FSM deactivates Blocker immediately on KILLED.
        self.animation={};
    }else if(outcome==HitOutcome::Damaged){
        ++self.injurySerial;
        if(!self.fsmDriven)self.enter(Phase::Hit,"Hit");  // on the FSM: TOOK DAMAGE -> Hit Pause -> Hit
    }
}
void ElderBaldur::fixedUpdate(float dt,Hero& hero,const World& world){
    if(dt<=0||!std::isfinite(dt))return;
    attacks(dt,hero,world);
    if(!alive())return;
    if(fsmDriven){object_->bounds=boxBounds(position,body,scaleX);return;}
    const bool close=inRange(hero,true);
    switch(phase){
    case Phase::Dormant:if(inRange(hero,false))enter(Phase::Open,"Open");break;
    case Phase::Open:if(animation.complete)enter(Phase::Idle,"Idle");break;
    case Phase::Idle:
        if(close){sleeping_=false;enter(Phase::Close1,"Close1");}
        else if(!inRange(hero,false)){sleeping_=true;enter(Phase::Close1,"Close1");}
        else if((timer_-=dt)<=0){
            // Can Roller? falls back to goop without Fireball or while one is alive.
            spawnRoller_=random_.range(0,1)>=.5f&&hero.abilities.spiritLevel()>0&&rollerObject_&&roller.phase==RollerPhase::Gone;
            enter(Phase::ShootAntic,"Shoot Antic");
        }
        break;
    case Phase::Close1:if(animation.complete)enter(Phase::Close2,"Close2");break;
    case Phase::Close2:if(animation.complete)enter(sleeping_?Phase::Dormant:Phase::Closed,"Closed");break;
    case Phase::Closed:if(!close)enter(Phase::Open,"Open");break;
    case Phase::Hit:
    case Phase::ShootCooldown:
        if(close){sleeping_=false;enter(Phase::Close1,"Close1");}
        else if(animation.complete)enter(Phase::Idle,"Idle");
        break;
    case Phase::ShootAntic:
        if(animation.complete){fire();enter(Phase::ShootCooldown,"Shoot CD");}
        break;
    case Phase::Dead:break;
    }
}
void ElderBaldur::rollerEnter(RollerPhase phase,const char* name){
    roller.phase=phase;roller.animation.play(bank_->require(name),0,true);
}
void ElderBaldur::fire(){
    // This instance has Facing Right=true and source scaleX=-1.
    const float facing=scaleX<0?1.f:-1.f;
    const Vec2 origin{position.x+2.76f*facing,position.y+.78f};
    // Direction states author asymmetric left [-1,-15] and right [3,15] ranges.
    const Vec2 velocity{facing<0?random_.range(-15,-1):random_.range(3,15),spawnRoller_?0.f:20.f};
    shoot(spawnRoller_,facing,origin,velocity);
}
// Blocker Control Fire: SpawnObjectFromGlobalPool(Projectile, Self + Shot Origin), SetVelocity2d(Chooser, Shot Y Speed);
// Roller Assign sets the roller's Moving Right from Facing Right.
void ElderBaldur::fsmStep(Vec2 at,bool invincible,const char* clip,bool replay,bool fire,bool rollering,float facing,float vx,float vy){
    if(!alive())return;
    position=at;object_->health.invincible=invincible;object_->bounds=boxBounds(position,body,scaleX);
    if(replay&&clip)if(const Clip* c=bank_->find(clip))animation.play(c,0,true);
    if(!fire)return;
    // Can Roller? looks for "Spawn Roller v2(Clone)"; the roller is native, not a table object, so a live one sends the
    // shot down the GOOP branch here. The roller keeps its native y 0 (its own Roller FSM is not run).
    const bool asRoller=rollering&&rollerObject_&&roller.phase==RollerPhase::Gone;
    shoot(asRoller,facing,{position.x+2.76f*facing,position.y+.78f},{vx,asRoller?0.f:vy});
}
void ElderBaldur::fsmRoller(float vx,float vy,bool setVy,float scale,const char* clip,bool replay){
    if(roller.phase==RollerPhase::Gone||roller.phase==RollerPhase::Dead)return;
    roller.velocity.x=vx;if(setVy)roller.velocity.y=vy;
    if(scale!=0)roller.scaleX=scale;
    if(replay&&clip){char name[48];std::snprintf(name,sizeof(name),"Roller/%s",clip);
        if(const Clip* c=bank_->find(name)){roller.animation.play(c,0,true);roller.phase=RollerPhase::Roll;}}
}
float ElderBaldur::rollerClipSeconds(const char* clip)const{
    char name[48];std::snprintf(name,sizeof(name),"Roller/%s",clip?clip:"");
    const Clip* c=bank_?bank_->find(name):nullptr;return c&&c->fps>0?float(c->count)/float(c->fps):-1.f;
}
void ElderBaldur::shoot(bool asRoller,float facing,Vec2 origin,Vec2 velocity){
    if(asRoller){
        roller={};roller.position=origin;roller.velocity=velocity;roller.scaleX=-facing;roller.presentation.reset(origin);
        *rollerObject_={};rollerObject_->name="Spawn Roller v2";rollerObject_->hasHealth=true;rollerObject_->health.hp=15;
        rollerObject_->receiver=this;rollerObject_->onHit=receiveRoller;
        rollerObject_->bounds=boxBounds(origin,{-.5625f,-.65625f,.53125f,.4375f},roller.scaleX);
        rollerEnter(RollerPhase::Air,"Roller/Roll");return;
    }
    for(auto& bullet:bullets)if(!bullet.active){
        bullet={};bullet.active=true;bullet.position=origin;bullet.velocity=velocity;
        bullet.scale=random_.range(1.15f,1.45f);bullet.sx=bullet.sy=bullet.scale;bullet.presentation.reset(origin);
        bullet.animation.play(bank_->require("Goop/Idle"),0,true);return;
    }
}
void ElderBaldur::receiveRoller(void* context,const NailHit& hit,HitOutcome outcome){
    auto& self=*static_cast<ElderBaldur*>(context);
    if(outcome==HitOutcome::Killed){self.rollerObject_->colliderEnabled=false;self.rollerEnter(RollerPhase::Dead,"Roller/Death Air");self.roller.timer=.25f;}
    if(outcome==HitOutcome::Damaged&&(hit.direction==Strike::Left||hit.direction==Strike::Right))++self.rollerHits;
    if(outcome==HitOutcome::Damaged||outcome==HitOutcome::Killed)
        self.roller.velocity.x=(hit.direction==Strike::Right?25.f:hit.direction==Strike::Left?-25.f:0.f)*hit.recoilMultiplier;
}
void ElderBaldur::attacks(float dt,Hero& hero,const World& world){
    const auto touching=[&](Rect a){const auto b=bodyBounds(hero.position);return a.left<b.right&&a.right>b.left&&a.bottom<b.top&&a.top>b.bottom;};
    for(auto& b:bullets)if(b.active){
        PresentationPosition::Step history(b.presentation,b.position);
        // EnemyBullet.Collision: the Impact clip, then Recycle after (frames - 1) / fps.
        if(b.impact){if((b.timer-=dt)<=0)b.active=false;continue;}
        b.velocity.y-=36.f*dt; // Physics2D gravity -60 * prefab gravityScale .6.
        // EnemyBullet.Update: rotation along the velocity; stretched along it by |v| * stretchFactor 1.2 * 0.01
        // (x at least stretchMinX .75, y at most stretchMaxY 1.75), times scale. The collider scales with it.
        b.rotation=std::atan2(b.velocity.y,b.velocity.x)*57.2957795f;
        {const float k=std::hypot(b.velocity.x,b.velocity.y)*1.2f*.01f;
         b.sx=std::max(1.f+k,.75f)*b.scale;b.sy=std::min(1.f-k,1.75f)*b.scale;}
        // BoxCollider2D 0.640625 x 0.5625, offset x 0.0078125, under the transform's scale (rotation not applied).
        const Rect body{-.3125f*b.sx,-.28125f*b.sy,.328125f*b.sx,.28125f*b.sy};
        auto v=b.velocity;const auto contact=moveBox(b.position,v,body,dt,world);
        const bool heroHit=touching(boxBounds(b.position,body));
        if(heroHit)hero.takeDamage(1,hero.position.x<b.position.x?1:-1);
        if(heroHit||contact.ground||contact.roof||contact.left||contact.right){
            // OnTriggerEnter2D(HeroBox): rotation 0. OnCollisionEnter2D: from the contact normal, floor (normal up) 0,
            // ceiling 180, a wall on the shot's left (normal +x) 270, on its right 90. Uniform scale again.
            b.rotation=heroHit||contact.ground?0.f:contact.roof?180.f:contact.left?270.f:90.f;
            b.sx=b.sy=b.scale;
            const Clip* impact=bank_->require("Goop/Impact");
            b.impact=true;b.animation.play(impact,0,true);
            b.timer=impact->fps>0?float(impact->count?impact->count-1:0)/impact->fps:0.f;
        }
        // Native pool guard for shots which leave all resident collision geometry.
        if(b.position.y<position.y-100)b.active=false;
    }
    if(roller.phase==RollerPhase::Gone)return;
    PresentationPosition::Step history(roller.presentation,roller.position);
    const bool dead=roller.phase==RollerPhase::Dead;
    if(rollerFsm){}  // the Roller FSM sets velocity and facing (fsmRoller)
    else if(roller.phase==RollerPhase::Roll){
        const float facing=-roller.scaleX;
        roller.velocity.x=std::clamp(roller.velocity.x+facing*.45f,-14.f,14.f);
        if((roller.timer-=dt)<=0){roller.velocity.x=0;rollerEnter(RollerPhase::Stop,"Roller/Stop");}
    }else if(roller.phase==RollerPhase::Stop&&roller.animation.complete){roller.timer=.5f;rollerEnter(RollerPhase::Rest,"Roller/Idle");}
    else if(roller.phase==RollerPhase::Rest&&(roller.timer-=dt)<=0){
        roller.scaleX=hero.position.x<roller.position.x?1.f:-1.f;rollerEnter(RollerPhase::Start,"Roller/Start");
    }else if(roller.phase==RollerPhase::Start&&roller.animation.complete){roller.timer=random_.range(2,3);rollerEnter(RollerPhase::Roll,"Roller/Roll");}
    roller.velocity.y-=48.f*dt; // Source gravityScale .8.
    const Rect body{-.5625f,-.65625f,.53125f,.4375f};
    const auto contact=moveBox(roller.position,roller.velocity,boxBounds({},body,roller.scaleX),dt,world);
    if(dead){if((roller.timer-=dt)<=0)roller.phase=RollerPhase::Gone;return;}
    if(rollerFsm)rollerBonks|=std::uint8_t((contact.roof?1u:0u)|(contact.right?2u:0u)|(contact.ground?4u:0u)|(contact.left?8u:0u));
    else{
        if(contact.ground&&roller.phase==RollerPhase::Air){roller.timer=random_.range(2,3);rollerEnter(RollerPhase::Roll,"Roller/Roll");}
        if(contact.left||contact.right){roller.scaleX=-roller.scaleX;roller.velocity={};rollerEnter(RollerPhase::Air,"Roller/Roll");}
    }
    rollerObject_->bounds=boxBounds(roller.position,body,roller.scaleX);
    if(touching(rollerObject_->bounds))hero.takeDamage(1,hero.position.x<roller.position.x?1:-1);
    if(roller.position.y<position.y-100){rollerObject_->colliderEnabled=false;roller.phase=RollerPhase::Gone;}
}
void ElderBaldur::update(float dt){
    if(dt<0||!std::isfinite(dt))return;
    if(alive())animation.advance(dt);
    for(auto& b:bullets)if(b.active)b.animation.advance(dt);
    if(roller.phase!=RollerPhase::Gone)roller.animation.advance(dt);
}
}
