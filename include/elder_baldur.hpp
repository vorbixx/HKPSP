#pragma once
#include "enemy.hpp"
#include <array>

namespace hk3ds {
// Crossroads_11_alt level50: Blocker Control 4354, HealthManager 4585,
// body 2939, alert 2935/2119, attack range 2938/2117. Stationary by design.
class ElderBaldur {
    friend struct SimulationStateHash;
public:
    float artScale()const{return animationFacingScale("elder-baldur/",-scaleX,std::abs(scaleX));}
    enum class Phase { Dormant, Open, Idle, Close1, Close2, Closed, Hit, ShootAntic, ShootCooldown, Dead };
    bool bind(CombatObject&,const AnimationBank&,Vec2,float scaleX,EnemyRandom,CombatObject* rollerObject=nullptr);
    void fixedUpdate(float,Hero&,const World& world={});
    void update(float);
    bool alive()const{return object_&&!object_->health.dead;}
    bool bound()const{return object_!=nullptr;}
    bool takeDeath(){const bool result=death_;death_=false;return result;}
    // Run on its Blocker Control FSM (src/tutorial.cpp syncFsmEnemiesOut): the FSM picks the clip, invincibility and
    // when to shoot; this keeps health, the goop shots and the roller. injurySerial counts hits for TOOK DAMAGE.
    bool fsmDriven=false;
    std::uint32_t injurySerial=0;
    Rect bounds()const{return object_?object_->bounds:Rect{};}
    Rect rollerBounds()const{return rollerObject_?rollerObject_->bounds:Rect{};}
    void fsmStep(Vec2 at,bool invincible,const char* clip,bool replay,bool fire,bool rollering,float facing,float vx,float vy);
    // The spawned roller run on its own Roller FSM (a pooled Spawn Roller v2 in the room table): the FSM sets its
    // velocity, facing and clip; this keeps gravity, collision, health and hero contact. rollerBonks: sides touched
    // (1 top, 2 right, 4 bottom, 8 left) for CheckCollisionSide; rollerHits: side nail hits for RECOIL HORIZONTAL.
    bool rollerFsm=false;
    std::uint8_t rollerBonks=0;
    std::uint32_t rollerHits=0;
    void fsmRoller(float vx,float vy,bool setVy,float scale,const char* clip,bool replay);
    float rollerClipSeconds(const char* clip)const;
    Vec2 position{};
    float scaleX=1;
    AnimationPlayer animation;
    Phase phase=Phase::Dormant;
    static constexpr Rect body{-.828125f,-2.21875f,1.953125f,.9375f};
    struct Bullet {
        bool active=false,impact=false;
        Vec2 position{},velocity{};
        // EnemyBullet: scale (Random 1.15-1.45), its stretched draw / collider scale sx, sy, the impact time left.
        float scale=1,rotation=0,sx=1,sy=1,timer=0;
        AnimationPlayer animation;
        PresentationPosition presentation;
    };
    std::array<Bullet,4> bullets{};
    enum class RollerPhase { Gone, Air, Start, Roll, Stop, Rest, Dead };
    struct Roller {
        float artScale()const{return animationFacingScale("elder-baldur/Roller",-scaleX,std::abs(scaleX));}
        RollerPhase phase=RollerPhase::Gone;
        Vec2 position{},velocity{};
        float scaleX=1,timer=0;
        AnimationPlayer animation;
        PresentationPosition presentation;
    } roller;
private:
    CombatObject* object_=nullptr;
    const AnimationBank* bank_=nullptr;
    EnemyRandom random_{};
    CombatObject* rollerObject_=nullptr;
    float timer_=0;
    bool death_=false,sleeping_=false,spawnRoller_=false;
    bool inRange(const Hero&,bool attack)const;
    void enter(Phase,const char*);
    static void receive(void*,const NailHit&,HitOutcome);
    static void receiveRoller(void*,const NailHit&,HitOutcome);
    void fire();
    void shoot(bool asRoller,float facing,Vec2 origin,Vec2 velocity);
    void attacks(float,Hero&,const World&);
    void rollerEnter(RollerPhase,const char*);
};
static_assert(sizeof(ElderBaldur)<=2048,"Elder Baldur fixed state budget");
}
