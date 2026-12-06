#pragma once
#include "build_config.hpp"
#include "enemy.hpp"
#include <string_view>
namespace hk3ds {
enum class JournalEnemy : unsigned { Crawler, Buzzer };
struct GeoEnemyConfig { Vec2 effectOrigin{}; char journalKey[48]{}; };
struct GeoConfig {
    Rect body{};
    PhysicsMaterial material{};
    float gravity=0, pickupDelay=0, speedMin=0, speedMax=0, angleMin=0, angleMax=0;
    float bounceFactor=0,bounceThreshold=0,bounceRandomMin=0,bounceRandomMax=0;
    float depthMin=0,depthMax=0;
    unsigned value=0;
    std::array<GeoEnemyConfig,2> enemies{};
    bool load(const char*);
};
struct JournalProgress { bool killed=false,newData=false; unsigned remaining=0; };
struct JournalEvent {
    JournalEnemy enemy{}; const char* key=nullptr;
    bool firstKill=false,notesCompleted=false,showMessage=false;
};
// initial remaining count and hasJournal are supplied by save data, never guessed.
JournalEvent recordJournalKill(JournalEnemy,const GeoConfig&,JournalProgress&,bool hasJournal);
struct GeoCoin {
    bool active=false,idle=false,touchingHero=false;
    Vec2 position{},velocity{};
    Vec2 renderPosition(PresentationTime time) const { return presentation.sample(position,time); }
    PresentationPosition presentation;
    float age=0;
    // HealthManager emits three distinct denominations (1, 5, 25).
    unsigned value=0,size=0;
    // Presentation observations only; never consumed by physics or gameplay RNG.
    float depth=0;
    unsigned spawnGeneration=0,collisionGeneration=0;
    unsigned sampleStep=0;
    Vec2 lastSamplePosition{},sampleDisplacement{};
    float sampleSpeed=0;
    std::array<unsigned,16> contactIds{};
    unsigned contactCount=0;
    // Gathering Swarm (GeoControl.Getter): seconds until the getter bug holds the coin (<0: not drawn yet);
    // once attracted the coin is a gravity-free trigger pulled to the hero.
    float getterTime=-1;
    bool attracted=false;
    // Rigidbody2D sleep (user 2026-12-04, PSP King's Pass perf): a coin resting in contact below the
    // linear sleep tolerance for the time to sleep stops integrating; contacts stay as they were.
    // Physics2DSettings (globalgamemanagers 15, gravity (0,-60)): m_TimeToSleep .5, m_LinearSleepTolerance .01.
    float stillTime=0;
    bool asleep=false;
};
class GeoBank {
    friend struct SimulationStateHash;
public:
    // Native bounded room capacity. Overflow rejects the whole drop, never truncates.
    static constexpr unsigned capacity=pools::geoCoins;
    bool bind(const GeoConfig&,EnemyRandom);
    bool bindRoom(const GeoConfig& c,EnemyRandom r,const char* scene){
        if(!bind(c,r))return false;
        getterAllowed=!scene||std::string_view(scene)!="Crossroads_38";
        return true;
    }
    bool spawn(unsigned count,JournalEnemy,Vec2 enemyPosition,float scaleX=1);
    // Position already includes HealthManager.effectOrigin; no journal offset.
    bool spawnReward(unsigned small,unsigned medium,unsigned large,Vec2 position,bool megaFling=false);
    // FlingObjectsFromGlobalPool of Geo Small from a room FSM (Geo Rock): its own speed, angle and origin spread.
    bool fling(unsigned count,Vec2 position,float speedMin,float speedMax,float angleMin,float angleMax,
               float variationX,float variationY);
    void update(float scaledDt);
    void fixedUpdate(float dt,const World&);
    // GeoControl.OnEnable starts Getter only outside COLOSSEUM and Crossroads_38; set per room after bind().
    bool getterAllowed=true;
    // Returns newly collected value. HeroBox trigger Enter is required after delay;
    // overlapping before the delay does not turn into a synthetic Stay pickup.
    unsigned contactHero(Rect heroBox);
    // Gathering Swarm, per physics step: GeoControl.Getter delay, then FixedUpdate AddForce toward the hero.
    void gather(Vec2 hero,float dt);
    Rect bounds(unsigned index) const;
    const std::array<GeoCoin,capacity>& coins() const { return coins_; }
    unsigned activeCount() const;
    unsigned pickups=0,bounces=0,collectedValue=0;
private:
    GeoConfig config_{}; EnemyRandom random_{};
    std::array<GeoCoin,capacity> coins_{};
    bool ready_=false;
    bool spawnCoins(unsigned count,Vec2 position,unsigned size,unsigned value,bool megaFling=false);
};
}
