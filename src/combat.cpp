#include "combat.hpp"
#include "room_entities.hpp"
#include "hero_tuning.hpp"
#include "performance_sections.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hk3ds
{
namespace
{
bool finite(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
float cross(Vec2 a, Vec2 b, Vec2 c)
{ return (b.x-a.x)*(c.y-b.y) - (b.y-a.y)*(c.x-b.x); }
bool convex(const NailShape& shape)
{
    float sign = 0;
    for (std::size_t i=0; i<shape.count; ++i)
    {
        const float turn = cross(shape.vertices[i],shape.vertices[(i+1)%shape.count],shape.vertices[(i+2)%shape.count]);
        if (!std::isfinite(turn) || turn == 0 || (sign != 0 && (turn>0)!=(sign>0))) return false;
        sign = turn;
    }
    return true;
}
bool ignoredName(const char* name)
{
    return name && (std::strcmp(name,"_Props")==0 || std::strcmp(name,"_Scenery")==0 ||
                    std::strcmp(name,"_Enemies")==0 || std::strcmp(name,"Chunk")==0);
}
int roundEven(float value)
{
    const float low = std::floor(value), fraction = value-low;
    const int n = static_cast<int>(low);
    return n + (fraction>0.5f || (fraction==0.5f && n%2!=0));
}
}

bool NailBank::load(const char* path)
{
    auto* file = std::fopen(path,"rb");
    if (!file) return false;
    NailBank next;
    char magic[4]; std::uint32_t count = 0;
    bool ok = std::fread(magic,1,4,file)==4 && std::memcmp(magic,"HKN1",4)==0 &&
              std::fread(&count,4,1,file)==1 && count==nailVariantCount;
    for (auto& shape : next.shapes)
    {
        float transform[4]; std::uint32_t header[2];
        if (!ok) break;
        ok = std::fread(transform,4,4,file)==4 && std::fread(header,4,2,file)==2 &&
             std::fread(shape.clip,1,sizeof(shape.clip),file)==sizeof(shape.clip);
        if (!ok) break;
        shape.offset={transform[0],transform[1]}; shape.scale={transform[2],transform[3]};
        shape.layerMask=header[0]; shape.count=header[1];
        ok = finite(shape.offset) && finite(shape.scale) && shape.scale.x!=0 && shape.scale.y!=0 &&
             shape.count>=3 && shape.count<=maxNailVertices && std::memchr(shape.clip,0,sizeof(shape.clip));
        if (!ok) break;
        static_assert(sizeof(Vec2)==8,"Unexpected point layout");
        ok = std::fread(shape.vertices.data(),sizeof(Vec2),shape.count,file)==shape.count;
        for (std::size_t i=0; ok && i<shape.count; ++i) ok=finite(shape.vertices[i]);
        ok = ok && convex(shape);
    }
    ok = ok && std::fgetc(file)==EOF;
    std::fclose(file);
    if (!ok) return false;
    next.loaded_=true; *this=next; return true;
}
std::size_t nailVariant(const NailState& nail)
{
    if (nail.wall) return 4;
    if (nail.direction==Strike::Up) return 2;
    if (nail.direction==Strike::Down) return 3;
    return nail.alternate ? 1 : 0;
}
Vec2 nailPoint(const Hero& hero, const NailShape& shape, Vec2 local)
{
    const float mirror = hero.facingRight ? -1.0f : 1.0f;
    return {hero.position.x + mirror*(shape.offset.x + local.x*shape.scale.x*hero.nail.rangeScale),
            hero.position.y + shape.offset.y + local.y*shape.scale.y*hero.nail.rangeScale};
}
bool polygonOverlapsBox(const Vec2* points, std::size_t count, Rect box)
{
    if (count<2 || box.left>box.right || box.bottom>box.top) return false;
    const Vec2 center{(box.left+box.right)*0.5f,(box.bottom+box.top)*0.5f};
    const Vec2 extent{(box.right-box.left)*0.5f,(box.top-box.bottom)*0.5f};
    const auto separated = [&](Vec2 axis)
    {
        float low=points[0].x*axis.x+points[0].y*axis.y, high=low;
        for (std::size_t i=1; i<count; ++i)
        {
            const float value=points[i].x*axis.x+points[i].y*axis.y;
            low=std::min(low,value); high=std::max(high,value);
        }
        const float mid=center.x*axis.x+center.y*axis.y;
        const float radius=extent.x*std::abs(axis.x)+extent.y*std::abs(axis.y);
        return high<mid-radius || low>mid+radius;
    };
    if (separated({1,0}) || separated({0,1})) return false;
    for (std::size_t i=0; i<count; ++i)
    {
        const Vec2 a=points[i], b=points[(i+1)%count];
        if (separated({a.y-b.y,b.x-a.x})) return false;
    }
    return true;
}
bool validHitSegment(const std::array<Vec2,2>& segment){
    return finite(segment[0])&&finite(segment[1])&&
        std::abs(segment[0].x)<=100000&&std::abs(segment[0].y)<=100000&&
        std::abs(segment[1].x)<=100000&&std::abs(segment[1].y)<=100000&&
        (segment[0].x!=segment[1].x||segment[0].y!=segment[1].y);
}
bool validHitCircle(const CombatCircle& circle){
    return finite(circle.center)&&std::isfinite(circle.radius)&&circle.radius>0&&
        std::abs(circle.center.x)+circle.radius<=100000&&std::abs(circle.center.y)+circle.radius<=100000;
}
bool circleOverlapsBox(const CombatCircle& circle,Rect box)
{
    if(!validHitCircle(circle)||box.left>box.right||box.bottom>box.top)return false;
    const float dx=circle.center.x-std::clamp(circle.center.x,box.left,box.right);
    const float dy=circle.center.y-std::clamp(circle.center.y,box.bottom,box.top);
    return dx*dx+dy*dy<=circle.radius*circle.radius;
}
bool validHitTriangle(const std::array<Vec2,3>& triangle)
{
    for(const auto p:triangle)if(!finite(p)||std::abs(p.x)>100000||std::abs(p.y)>100000)return false;
    const auto a=triangle[0],b=triangle[1],c=triangle[2];
    const double area=(double(b.x)-a.x)*(double(c.y)-a.y)-(double(b.y)-a.y)*(double(c.x)-a.x);
    return std::isfinite(area)&&area!=0;
}
bool polygonOverlapsCircle(const Vec2* points,std::size_t count,const CombatCircle& circle)
{
    if(!points||count<3||!validHitCircle(circle))return false;
    bool positive=false,negative=false;
    for(std::size_t i=0;i<count;++i){
        const auto a=points[i],b=points[(i+1)%count];
        const Vec2 edge{b.x-a.x,b.y-a.y},offset{circle.center.x-a.x,circle.center.y-a.y};
        const float cross=edge.x*offset.y-edge.y*offset.x;
        positive|=cross>0;negative|=cross<0;
        const float length=edge.x*edge.x+edge.y*edge.y;
        const float t=length>0?std::clamp((offset.x*edge.x+offset.y*edge.y)/length,0.f,1.f):0;
        const float dx=offset.x-t*edge.x,dy=offset.y-t*edge.y;
        if(dx*dx+dy*dy<=circle.radius*circle.radius)return true;
    }
    // Nail polygons are validated convex on load, with either winding.
    return !(positive&&negative);
}
bool nailOverlapsCircle(const Hero& hero,const NailShape& shape,const CombatCircle& circle)
{
    if(shape.count<3||shape.count>maxNailVertices)return false;
    std::array<Vec2,maxNailVertices> world{};
    for(std::size_t i=0;i<shape.count;++i)world[i]=nailPoint(hero,shape,shape.vertices[i]);
    return polygonOverlapsCircle(world.data(),shape.count,circle);
}
bool nailOverlaps(const Hero& hero, const NailShape& shape, Rect box)
{
    std::array<Vec2,maxNailVertices> world{};
    for (std::size_t i=0; i<shape.count; ++i) world[i]=nailPoint(hero,shape,shape.vertices[i]);
    return polygonOverlapsBox(world.data(),shape.count,box);
}
bool nailOverlapsPolygon(const Hero& hero,const NailShape& shape,const Vec2* points,unsigned count)
{
    if(shape.count<3 || shape.count>maxNailVertices||!points||count<2||count>16)return false;
    std::array<Vec2,maxNailVertices> world{};
    for(unsigned i=0;i<shape.count;++i)world[i]=nailPoint(hero,shape,shape.vertices[i]);
    const auto separated=[&](Vec2 axis)
    {
        float a=world[0].x*axis.x+world[0].y*axis.y,b=a;
        float c=points[0].x*axis.x+points[0].y*axis.y,d=c;
        for(unsigned i=1;i<shape.count;++i)
        {const float p=world[i].x*axis.x+world[i].y*axis.y;a=std::min(a,p);b=std::max(b,p);}
        for(unsigned i=1;i<count;++i)
        {const float p=points[i].x*axis.x+points[i].y*axis.y;c=std::min(c,p);d=std::max(d,p);}
        return b<c || d<a;
    };
    for(unsigned i=0;i<shape.count;++i)
    {const auto a=world[i],b=world[(i+1)%shape.count];if(separated({a.y-b.y,b.x-a.x}))return false;}
    for(unsigned i=0;i<count;++i)
    {const auto a=points[i],b=points[(i+1)%count];if(separated({a.y-b.y,b.x-a.x}))return false;}
    return true;
}
bool nailOverlapsQuad(const Hero& hero,const NailShape& shape,const std::array<Vec2,4>& quad)
{
    return nailOverlapsPolygon(hero,shape,quad.data(),unsigned(quad.size()));
}
static bool nailOverlapsPieces(const Hero& hero,const NailShape& shape,const CombatObject& object)
{
    if(object.hitPolygon&&!nailOverlapsQuad(hero,shape,*object.hitPolygon))return false;
    if(!object.hitTriangleCount&&!object.hitCircleCount&&!object.hitSegmentCount)return true;
    for(unsigned i=0;i<object.hitSegmentCount;++i)
        if(nailOverlapsPolygon(hero,shape,object.hitSegments[i].data(),2))return true;
    for(unsigned i=0;i<object.hitTriangleCount;++i)
        if(nailOverlapsPolygon(hero,shape,object.hitTriangles[i].data(),3))return true;
    for(unsigned i=0;i<object.hitCircleCount;++i)
        if(nailOverlapsCircle(hero,shape,object.hitCircles[i]))return true;
    return false;
}
static bool boxOverlapsPieces(Rect box,const CombatObject& object)
{
    if(object.hitPolygon&&!polygonOverlapsBox(object.hitPolygon->data(),4,box))return false;
    if(!object.hitTriangleCount&&!object.hitCircleCount&&!object.hitSegmentCount)return true;
    for(unsigned i=0;i<object.hitSegmentCount;++i)
        if(polygonOverlapsBox(object.hitSegments[i].data(),2,box))return true;
    for(unsigned i=0;i<object.hitTriangleCount;++i)
        if(polygonOverlapsBox(object.hitTriangles[i].data(),3,box))return true;
    for(unsigned i=0;i<object.hitCircleCount;++i)
        if(circleOverlapsBox(object.hitCircles[i],box))return true;
    return false;
}

bool EnemyHealth::blocksDirection(Strike direction) const
{
    if (!invincible) return false;
    const int d=invincibleFromDirection;
    if (d==0) return true;
    switch(direction)
    {
    case Strike::Right: return d==1 || d==5 || d==8 || d==10;
    case Strike::Up: return d==2 || (d>=5 && d<=9);
    case Strike::Left: return d==3 || d==6 || d==9 || d==11;
    case Strike::Down: return d==4 || (d>=7 && d<=11);
    }
    return false;
}
HitOutcome EnemyHealth::hit(const NailHit& hit, Vitals& heroVitals, const Charms& charms,
                           const AcceptedHit& accepted)
{
    if (dead || evasion>0 || hit.damage<=0) return HitOutcome::Ignored;
    lastDirection=hit.direction;
    // HealthManager.IsBlockingByDirection (decompiled): Spell and SharpShadow pass a "Spell Vulnerable" object.
    const bool spell=hit.type==AttackType::Spell||hit.type==AttackType::SharpShadow;
    if (!(spellVulnerable && spell) && blocksDirection(hit.direction))
    {
        ++blocks; evasion=0.15f; return HitOutcome::Blocked;
    }
    // HealthManager.TakeDamage returns at once for Acid when ignoreAcid (no damage, no evasion).
    if (hit.type==AttackType::Acid && ignoreAcid) return HitOutcome::Ignored;
    if (accepted.callback) accepted.callback(accepted.receiver,hit,accepted.contact);
    ++hits;
    if (hit.type==AttackType::Nail && enemyType!=3 && enemyType!=6) heroVitals.gainSoul(charms);
    const int amount=damageOverride ? 1 : roundEven(hit.damage*hit.multiplier);
    hp=std::max(-50,hp-amount);
    if (hp<=0 && !specialDeath) { dead=true; return HitOutcome::Killed; }
    // IgnoreInvulnerable suppresses NEW evasion; it does not bypass the entry
    // guard or directional blocking. Alternate hit animations also skip evasion.
    // HealthManager.NonFatalHit uses a constant, not serialized invulnerableTime.
    if (!hit.ignoreInvulnerable && !alternateHitAnimation) evasion=0.2f;
    return hp<=0 ? HitOutcome::SpecialDeath : HitOutcome::Damaged;
}

HitOutcome EnemyHealth::extraDamage(int amount)
{
    if(dead||amount<=0||(!spellVulnerable&&invincible))return HitOutcome::Ignored;
    hp=std::max(-50,hp-amount);
    if(hp<=0&&!specialDeath){dead=true;return HitOutcome::Killed;}
    return hp<=0?HitOutcome::SpecialDeath:HitOutcome::Damaged;
}

std::size_t copyDiagnosticBounds(const CombatObject* objects,std::size_t count,Rect* out,std::size_t capacity)
{
    std::size_t used=0;
    const auto append=[&](Rect b){
        if(used<capacity&&b.left<b.right&&b.bottom<b.top)out[used++]=b;
    };
    for(std::size_t i=0;i<count&&used<capacity;++i){
        const auto& o=objects[i];
        if(!o.colliderEnabled)continue;
        if(!o.hitCircle||o.colliderCount==2){
            auto b=o.bounds;
            if(o.hitPolygon){
                const auto& p=*o.hitPolygon;
                b={p[0].x,p[0].y,p[0].x,p[0].y};
                for(const auto& v:p){b.left=std::min(b.left,v.x);b.right=std::max(b.right,v.x);
                    b.bottom=std::min(b.bottom,v.y);b.top=std::max(b.top,v.y);}
            }
            append(b);
        }
        if(o.hitCircle){const auto& c=*o.hitCircle;
            append({c.center.x-c.radius,c.center.y-c.radius,c.center.x+c.radius,c.center.y+c.radius});}
    }
    return used;
}

bool CombatScene::bind(CombatObject* objects, std::size_t count, const NailBank* bank)
{
    observedThorns_=0;hatchlingTime_=0;
    if (count>capacity || (count && !objects)) return false;
    for (std::size_t i=0; i<count; ++i)
        if (objects[i].layer>=32 || objects[i].colliderCount<1 || objects[i].colliderCount>2 || objects[i].parent < -1 || objects[i].parent>=static_cast<int>(count) ||
            (objects[i].hitCircle&&(!validHitCircle(*objects[i].hitCircle)||objects[i].hitPolygon||objects[i].hitTriangles||objects[i].hitCircles||objects[i].hitSegments)) ||
            ((objects[i].hitSegments!=nullptr)!=(objects[i].hitSegmentCount!=0)) ||
            (objects[i].hitSegmentCount&&(objects[i].hitSegmentCount>2048||objects[i].hitPolygon||objects[i].colliderCount!=1)) ||
            ((objects[i].hitTriangles!=nullptr)!=(objects[i].hitTriangleCount!=0)) ||
            ((objects[i].hitCircles!=nullptr)!=(objects[i].hitCircleCount!=0)) ||
            (objects[i].hitTriangleCount&&(objects[i].hitTriangleCount>2048||objects[i].hitPolygon||objects[i].colliderCount!=1)) ||
            (objects[i].hitCircleCount&&(objects[i].hitCircleCount>256||objects[i].hitPolygon||objects[i].colliderCount!=1))) return false;
    for(std::size_t i=0;i<count;++i)for(unsigned t=0;t<objects[i].hitTriangleCount;++t)
        if(!validHitTriangle(objects[i].hitTriangles[t]))return false;
    for(std::size_t i=0;i<count;++i)for(unsigned c=0;c<objects[i].hitCircleCount;++c)
        if(!validHitCircle(objects[i].hitCircles[c]))return false;
    for(std::size_t i=0;i<count;++i)for(unsigned s=0;s<objects[i].hitSegmentCount;++s)
        if(!validHitSegment(objects[i].hitSegments[s]))return false;
    for (std::size_t i=0; i<count; ++i)
    {
        int parent=objects[i].parent;
        for (std::size_t depth=0; parent>=0; ++depth)
        {
            if (depth>=count || parent==static_cast<int>(i)) return false;
            parent=objects[parent].parent;
        }
    }
    *this={}; objects_=objects; count_=count; bank_=bank; return true;
}
namespace {
// Thorn Hit / Hit U PolygonCollider2D (Knight prefab); R, D and L are the same fan rotated by -90, 180 and 90 degrees.
constexpr float thornFan[8][2]={{.042f,5.279f},{1.512f,5.045f},{2.79f,4.467f},{3.805f,3.632f},
                                {-.068f,-.186f},{-3.653f,3.878f},{-2.895f,4.377f},{-1.803f,4.941f}};
bool insideThornFan(float x,float y){
    bool in=false;
    for(int i=0,j=7;i<8;j=i++){
        const float xi=thornFan[i][0],yi=thornFan[i][1],xj=thornFan[j][0],yj=thornFan[j][1];
        if((yi>y)!=(yj>y)&&x<(xj-xi)*(y-yi)/(yj-yi)+xi)in=!in;
    }
    return in;
}
}
bool insideThornFans(float x,float y){
    // Local point in each fan's frame: U as is, R rotated back by +90, D by 180, L by -90.
    return insideThornFan(x,y)||insideThornFan(-y,x)||insideThornFan(-x,-y)||insideThornFan(y,-x);
}
void CombatScene::charmEffects(Hero& hero,float dt)
{
    // Thorn Counter / Counter: the four Thorn Hit triggers (Hit U/R/D/L) stay active while thornsHitActive; their
    // damages_enemy FSMs hit on Enter and Stay, so HealthManager evasion (.2 s) spaces the hits.
    const bool thorns=hero.thornsHitActive;
    observedThorns_=hero.thornsSerial;
    dungTrails(hero,dt);
    if(hero.actor==Actor::Dead)return;
    (void)dt;
    if(!thorns)return;
    for(std::size_t i=0;i<count_;++i){
        auto& target=objects_[i];if(!target.hasHealth||!target.colliderEnabled||target.health.dead)continue;
        float x=std::clamp(hero.position.x,target.bounds.left,target.bounds.right)-hero.position.x;
        float y=std::clamp(hero.position.y,target.bounds.bottom,target.bounds.top)-hero.position.y;
        if(target.hitCircle){
            const auto& circle=*target.hitCircle;
            const float dx=circle.center.x-hero.position.x,dy=circle.center.y-hero.position.y;
            const float distance=std::sqrt(dx*dx+dy*dy);
            const float scale=distance>circle.radius?1-circle.radius/distance:0;
            const float cx=dx*scale,cy=dy*scale;
            if(target.colliderCount==1||cx*cx+cy*cy<x*x+y*y){x=cx;y=cy;}
        }
        if(thorns){
            // The target's point nearest the Thorn Hit origin (Knight + (0, -.52)) must lie in one of the four
            // fans; the fans' union is nearly a disc, so the nearest point decides overlap.
            const Vec2 origin{hero.position.x,hero.position.y-.52f};
            float tx=std::clamp(origin.x,target.bounds.left,target.bounds.right)-origin.x;
            float ty=std::clamp(origin.y,target.bounds.bottom,target.bounds.top)-origin.y;
            if(target.hitCircle){
                const auto& circle=*target.hitCircle;
                const float dx=circle.center.x-origin.x,dy=circle.center.y-origin.y;
                const float distance=std::sqrt(dx*dx+dy*dy);
                const float scale=distance>circle.radius?1-circle.radius/distance:0;
                const float cx=dx*scale,cy=dy*scale;
                if(target.colliderCount==1||cx*cx+cy*cy<tx*tx+ty*ty){tx=cx;ty=cy;}
            }
            if(!insideThornFans(tx,ty))continue;
            x=tx;
        }
        // set_thorn_damage: damages_enemy damageDealt = PlayerData nailDamage (no Fury multiplier).
        const NailHit hit{x<0?Strike::Left:Strike::Right,hero.nailDamage};
        Vitals ignored;const auto result=target.hit(hit,ignored,hero.charms);
        if(result==HitOutcome::Damaged||result==HitOutcome::Killed||result==HitOutcome::SpecialDeath){
            if(target.onHit)target.onHit(target.receiver,hit,result);
            ++events.tookDamage;if(result!=HitOutcome::Damaged)++events.zeroHP;
            mark(CombatPhase::HealthHit,{i,0,0,TriggerPhase::Enter},i,true,result);
        }
    }
}
void CombatScene::dungTrails(const Hero& hero,float dt)
{
    // Dung / Control Equipped: SpawnObjectFromGlobalPoolOverTime at spawnPoint "Particle 1", the Dung child at local
    // (0, -.55) under Charm Effects (0, 0) under the Knight (Knight FSM export resources.assets-6751).
    constexpr float dungSpawnOffsetY=-.55f;
    if(!std::isfinite(dt)||dt<=0)return;
    // Dung / Control: Check -> Emit Pause (.5 s) -> Equipped (spawn every .75 s); Unequipped stops spawning.
    // With the Knight FSMs loaded (hero.charmFsms) Dung / Control spawns the trails through spawnDungTrail.
    if(hero.charms.defendersCrest&&hero.actor!=Actor::Dead&&!hero.charmFsms){
        if(!dungEquipped_){dungEquipped_=true;dungEmit_=-.5f;}
        dungEmit_+=dt;
        if(dungEmit_>=.75f){
            dungEmit_=0;
            for(auto& d:dungTrails_)if(!d.active){d=DungTrail{};d.active=true;d.position={hero.position.x,hero.position.y+dungSpawnOffsetY};break;}
        }
    } else dungEquipped_=false;
    std::array<bool,capacity> damaged{};  // ExtraDamageable.damagedThisFrame
    for(auto& d:dungTrails_){
        if(!d.active)continue;
        d.age+=dt;
        // DamageEffectTicker.Update: every damageInterval (.3) the enemies inside the trigger take Dung damage.
        d.tick+=dt;
        if(d.tick>=.3f){
            d.tick-=.3f;
            for(std::size_t i=0;i<count_&&i<capacity;++i){
                auto& t=objects_[i];
                if(damaged[i]||!t.hasHealth||!t.colliderEnabled||t.health.dead)continue;
                float x=std::clamp(d.position.x,t.bounds.left,t.bounds.right)-d.position.x;
                float y=std::clamp(d.position.y,t.bounds.bottom,t.bounds.top)-d.position.y;
                if(t.hitCircle){
                    const auto& c=*t.hitCircle;const float dx=c.center.x-d.position.x,dy=c.center.y-d.position.y;
                    const float l=std::sqrt(dx*dx+dy*dy);const float s=l>c.radius?1-c.radius/l:0;
                    if(t.colliderCount==1||dx*s*dx*s+dy*s*dy*s<x*x+y*y){x=dx*s;y=dy*s;}
                }
                if(x*x+y*y>2.25f*2.25f)continue;
                damaged[i]=true;
                const auto result=t.health.extraDamage(1);
                if(result!=HitOutcome::Ignored){
                    const NailHit hit{Strike::Right,1,1,true,AttackType::Generic};
                    if(t.onHit)t.onHit(t.receiver,hit,result);
                    ++events.tookDamage;if(result!=HitOutcome::Damaged)++events.zeroHP;
                }
            }
        }
        // Knight Dung Trail / Control: Wait 1.1, RecycleSelf.
        if(d.age>=1.1f)d.active=false;
    }
}
// ---- Glowing Womb: Charm Effects / Hatchling Spawn and KnightHatchling (decompiled C#, Knight prefab data).
float CombatScene::hatchRandom(float lo,float hi)
{
    hatchlingRandom_=hatchlingRandom_*1664525u+1013904223u;
    return lo+(hi-lo)*float(hatchlingRandom_>>8)/16777216.f;
}
unsigned CombatScene::hatchlingCount()const{unsigned n=0;for(const auto& k:hatchlings_)n+=k.active;return n;}
namespace {
float hatchDistance(Vec2 a,Vec2 b){const float x=a.x-b.x,y=a.y-b.y;return std::sqrt(x*x+y*y);}
Vec2 clampMagnitude(Vec2 v,float m){const float l=std::sqrt(v.x*v.x+v.y*v.y);return l>m&&l>0?Vec2{v.x*m/l,v.y*m/l}:v;}
enum : int { HNone=0, HFollow=1, HTele=2, HAttack=3, HHatching=10, HTeleEnd=11, HExploding=12, HCharmsEnd=13 };
// Knight Hatchling / Terrain Detector: CircleCollider2D r .39 at (-.12, -.11) (as a box for the terrain solver).
constexpr Rect hatchlingBody{-.51f,-.50f,.27f,.28f};
constexpr float enemyRange=10.99f, damagerRadius=.39f;
// Squared distance from `origin` to the nearest point of a target's collider (box, or its hit circle).
float nearestSq(const CombatObject& t,Vec2 origin)
{
    float x=std::clamp(origin.x,t.bounds.left,t.bounds.right)-origin.x;
    float y=std::clamp(origin.y,t.bounds.bottom,t.bounds.top)-origin.y;
    if(t.hitCircle){
        const auto& c=*t.hitCircle;const float dx=c.center.x-origin.x,dy=c.center.y-origin.y;
        const float d=std::sqrt(dx*dx+dy*dy);const float s=d>c.radius?1-c.radius/d:0;
        if(t.colliderCount==1||dx*s*dx*s+dy*s*dy*s<x*x+y*y){x=dx*s;y=dy*s;}
    }
    return x*x+y*y;
}
bool validTarget(const CombatObject& t){return t.hasHealth&&t.colliderEnabled&&!t.health.dead;}
Vec2 centre(const CombatObject& t){return t.hitCircle?t.hitCircle->center:Vec2{(t.bounds.left+t.bounds.right)/2,(t.bounds.bottom+t.bounds.top)/2};}
}
void CombatScene::spawnHatchling(Vec2 at)
{
    for(auto& k:hatchlings_)if(!k.active){
        k=Hatchling{};k.active=true;k.position=at;
        // Spawn: one frame, then the Hatch clip (.5 s) with a 45 u/s fling at 40-140 degrees, velocity x .8 per
        // fixed step.
        const float a=hatchRandom(40,140)*0.017453292519943295f;
        k.velocity={45*std::cos(a),45*std::sin(a)};k.state=HHatching;k.timer=.5f+1.f/50;
        return;
    }
}
void CombatScene::hatchlingsFixedUpdate(Hero& hero,float dt,const World& world)
{
    if(!std::isfinite(dt)||dt<=0)return;
    // Hatchling Spawn: Equipped (Wait Hatch Time 4) -> Can Hatch? (MPCharge >= Soul Cost 8) -> Check Count
    // (< Hatchling Max 4) -> Hatch (TakeMP 8, spawn at the hero) -> Equipped. Unequipped: K HATCHLING END.
    if(hero.charms.glowingWomb&&hero.actor!=Actor::Dead){
        // With the Knight FSMs loaded (hero.charmFsms) Hatchling Spawn itself spawns through spawnHatchling.
        if(!hero.charmFsms)hatchlingTime_+=dt;
        if(hatchlingTime_>=4){
            hatchlingTime_=0;
            if(hero.vitals.soul>=8&&hatchlingCount()<hatchlingMax){hero.vitals.soul-=8;spawnHatchling(hero.position);}
        }
    }
    else {
        hatchlingTime_=0;
        // FsmCharmsEnd: Tele Start clip (.25 s), velocity x .8 per step, then recycle.
        for(auto& k:hatchlings_)if(k.active&&k.state!=HCharmsEnd&&k.state!=HExploding){k.state=HCharmsEnd;k.timer=.25f;k.damage=0;}
    }
    // Fury of the Fallen: details.damage + 5 (OnEnable; not with Joni's blue health).
    const int baseDamage=(hero.charms.defendersCrest?4:9)+(hero.charms.fury&&hero.vitals.health==1&&hero.vitals.blueHealth<=0?5:0);
    for(auto& k:hatchlings_){
        if(!k.active)continue;
        const int state=k.state;int next=state;
        Vec2 force{};
        const auto chase=[&](Vec2 to,float distance,float speedMax,float accel,float radius,float decel,Vec2 off){
            // DoChase on a mass-1 Rigidbody2D: the force reaches the velocity in the next physics step.
            const Vec2 goal{to.x+off.x,to.y+off.y};const float d=hatchDistance(k.position,goal);
            if(!(d>distance-radius)||!(d<distance+radius)){
                Vec2 f=clampMagnitude({goal.x-k.position.x,goal.y-k.position.y},1);f={f.x*accel,f.y*accel};
                if(d<distance)f={-f.x,-f.y};
                force.x+=f.x;force.y+=f.y;k.velocity=clampMagnitude(k.velocity,speedMax);
            } else {k.velocity.x*=decel;k.velocity.y*=decel;}
        };
        const auto buzz=[&](float waitMin,float waitMax,float speedMax,float accelMin,float accelMax,Vec2 range){
            constexpr float slow=1.125f;
            if(state!=k.lastState){k.startX=k.position.x;k.startY=k.position.y;}
            auto& v=k.velocity;
            if(k.position.y<k.startY-range.y){if(v.y<0){k.accelY=accelMax/2000;v.y/=slow;k.waitTime=hatchRandom(waitMin,waitMax);}}
            else if(k.position.y>k.startY+range.y&&v.y>0){k.accelY=-accelMax/2000;v.y/=slow;k.waitTime=hatchRandom(waitMin,waitMax);}
            if(k.position.x<k.startX-range.x){if(v.x<0){k.accelX=accelMax/2000;v.x/=slow;k.waitTime=hatchRandom(waitMin,waitMax);}}
            else if(k.position.x>k.startX+range.x&&v.x>0){k.accelX=-accelMax/2000;v.x/=slow;k.waitTime=hatchRandom(waitMin,waitMax);}
            if(k.waitTime<=1e-6f){
                k.accelY=k.position.y<k.startY-range.y?hatchRandom(accelMin,accelMax):k.position.y>k.startY+range.y?hatchRandom(-accelMax,accelMin):hatchRandom(-accelMax,accelMax);
                k.accelX=k.position.x<k.startX-range.x?hatchRandom(accelMin,accelMax):k.position.x>k.startX+range.x?hatchRandom(-accelMax,accelMin):hatchRandom(-accelMax,accelMax);
                k.accelY/=2000;k.accelX/=2000;k.waitTime=hatchRandom(waitMin,waitMax);
            }
            if(k.waitTime>1e-6f)k.waitTime-=dt;
            v.x=std::clamp(v.x+k.accelX,-speedMax,speedMax);v.y=std::clamp(v.y+k.accelY,-speedMax,speedMax);
        };
        const float heroDistance=hatchDistance(k.position,hero.position);
        switch(state){
        case HHatching:
            k.velocity.x*=.8f;k.velocity.y*=.8f;k.timer-=dt;
            if(k.timer<=0)next=HFollow;
            break;
        case HFollow: {
            if(k.lastState!=HFollow){
                k.damage=0;k.solid=true;k.targetRadius=hatchRandom(.1f,.75f);
                k.offset={hatchRandom(-3.5f,3.5f),hatchRandom(.25f,2)};k.awayTimer=0;
            }
            chase(hero.position,2,std::clamp(heroDistance+4,4.f,18.f),40,k.targetRadius,.9f,k.offset);
            buzz(.75f,1,18,80,110,{50,50});
            if(heroDistance*1.15f>10){k.awayTimer+=dt;if(k.awayTimer>=4)next=HTele;}
            else k.awayTimer=0;
            // Enemy Range (r 10.99, active in Follow): the first enemy in range with a clear Linecast becomes the
            // target; a target that leaves the range is dropped.
            if(k.target>=0&&(std::size_t(k.target)>=count_||!validTarget(objects_[k.target])||
                             nearestSq(objects_[k.target],k.position)>enemyRange*enemyRange))k.target=-1;
            if(k.target<0)for(std::size_t i=0;i<count_;++i){
                const auto& t=objects_[i];
                if(!validTarget(t)||nearestSq(t,k.position)>enemyRange*enemyRange)continue;
                const Vec2 c=centre(t);const float d=hatchDistance(k.position,c);float hit=0;
                if(d>0&&world.shapeCount&&rayTerrain(k.position,{(c.x-k.position.x)/d,(c.y-k.position.y)/d},d,world,hit))continue;
                k.target=int(i);break;
            }
            if(k.target>=0&&next==HFollow)next=HAttack;
            break;
        }
        case HTele:
            if(k.lastState!=HTele)k.solid=false;
            chase(hero.position,2,25,150,0,0,{0,-.5f});
            if(heroDistance<1){next=HTeleEnd;k.timer=.2667f;k.solid=true;}
            break;
        case HTeleEnd:
            k.velocity.x*=.7f;k.velocity.y*=.7f;k.timer-=dt;
            if(k.timer<=0)next=HFollow;
            break;
        case HAttack: {
            if(k.lastState!=HAttack){k.damage=baseDamage;k.timer=2;}
            k.timer-=dt;
            const bool lost=k.target<0||std::size_t(k.target)>=count_||!validTarget(objects_[k.target]);
            if(k.timer<0||lost){k.target=-1;next=HFollow;}
            else {
                // DoChaseSimple(target, 25, 100, 0, 0).
                const Vec2 c=centre(objects_[k.target]);
                Vec2 f=clampMagnitude({c.x-k.position.x,c.y-k.position.y},1);force.x+=f.x*100;force.y+=f.y*100;
                k.velocity=clampMagnitude(k.velocity,25);
            }
            break;
        }
        case HExploding:
            k.velocity={};k.timer-=dt;
            if(k.timer<=0)k.active=false;
            break;
        case HCharmsEnd:
            k.velocity.x*=.8f;k.velocity.y*=.8f;k.timer-=dt;
            if(k.timer<=0)k.active=false;
            break;
        }
        if(!k.active)continue;
        k.lastState=state;k.state=next;
        k.velocity.x+=force.x*dt;k.velocity.y+=force.y*dt;  // gravity scale 0, mass 1
        if(k.solid&&world.shapeCount)moveBox(k.position,k.velocity,hatchlingBody,dt,world);
        else {k.position.x+=k.velocity.x*dt;k.position.y+=k.velocity.y*dt;}
        // Damager: DamageEnemies (Generic, ignoreInvuln) hits every enemy inside its .39 circle while damageDealt > 0;
        // HealthManager sends HIT LANDED to the source -> PassToParent -> FsmHitLanded: damage 0, Burst (.3 s), recycle.
        if(k.damage>0)for(std::size_t i=0;i<count_;++i){
            auto& t=objects_[i];
            const Vec2 d{k.position.x+(k.velocity.x>0?.12f:-.12f),k.position.y-.11f};
            if(!validTarget(t)||nearestSq(t,d)>damagerRadius*damagerRadius)continue;
            NailHit hit{Strike::Right,k.damage};hit.ignoreInvulnerable=true;hit.type=AttackType::Generic;
            Vitals ignored;const auto result=t.hit(hit,ignored,hero.charms);
            if(result==HitOutcome::Damaged||result==HitOutcome::Killed||result==HitOutcome::SpecialDeath){
                if(t.onHit)t.onHit(t.receiver,hit,result);
                ++events.tookDamage;if(result!=HitOutcome::Damaged)++events.zeroHP;
                mark(CombatPhase::HealthHit,{i,0,0,TriggerPhase::Enter},i,true,result);
            }
            if(result!=HitOutcome::Ignored){
                k.damage=0;k.state=HExploding;k.timer=.3f+dt;k.solid=false;k.target=-1;
                break;
            }
        }
    }
}
void CombatScene::update(const Hero& hero, float dt)
{
    for (std::size_t v=0; v<nailVariantCount; ++v)
    {
        const int enabled=hero.nail.active && hero.nail.hitbox && nailVariant(hero.nail)==v;
        // LimitSendEvents observes collider state in Update, not FixedUpdate.
        updateLimiter(v,enabled);
    }
    for (std::size_t i=0; i<count_; ++i) updateHealth(i,dt);
}
std::size_t CombatScene::sentCount(std::size_t variant) const
{ return static_cast<std::size_t>(std::count(sent_[variant].begin(),sent_[variant].begin()+count_,true)); }
void CombatScene::mark(CombatPhase phase,const NailContact& contact,std::size_t target,bool accepted,HitOutcome outcome)
{ if (trace) trace(traceContext,{phase,contact,target,sentCount(contact.variant),accepted,outcome}); }
void CombatScene::updateLimiter(std::size_t variant,bool enabled)
{
    const bool changed=observed_[variant]!=static_cast<int>(enabled);
    if (changed) { sent_[variant].fill(false); observed_[variant]=enabled; }
    mark(CombatPhase::LimiterUpdate,{0,variant,0,TriggerPhase::Enter},0,changed);
}
void CombatScene::updateHealth(std::size_t object,float dt)
{ if (objects_[object].hasHealth) objects_[object].health.update(dt); }
void CombatScene::spellHit(Rect bounds,Strike direction,std::array<bool,capacity>& hit,Hero& hero,int damage)
{
    areaHit(bounds,{direction,damage,1,false,AttackType::Spell},hit,hero);
}
void CombatScene::superDashHit(Hero& hero)
{
    if(!hero.superDash.flying())return;
    constexpr Rect local{super_dash::damageOffsetX-super_dash::damageWidth*.5f,
        super_dash::damageOffsetY-super_dash::damageHeight*.5f,
        super_dash::damageOffsetX+super_dash::damageWidth*.5f,
        super_dash::damageOffsetY+super_dash::damageHeight*.5f};
    std::array<bool,capacity> hit{};
    areaHit(boxBounds(hero.position,local,hero.facingRight?-1.f:1.f),
        {hero.superDash.direction>0?Strike::Right:Strike::Left,super_dash::damage,1,false,AttackType::Generic,
         super_dash::recoilMultiplier},hit,hero,true);
}
void CombatScene::areaHit(Rect bounds,const NailHit& attack,std::array<bool,capacity>& hit,Hero& hero,bool superDashContacts)
{
    for(std::size_t i=0;i<count_;++i)
    {
        const auto& object=objects_[i];
        // Circles and segments include tangency and zero-width area queries.
        // Compound bounds must preserve that boundary contact.
        const bool boundsTouch=(object.hitCircleCount||object.hitSegmentCount)?
            bounds.left<=object.bounds.right&&bounds.right>=object.bounds.left&&
            bounds.bottom<=object.bounds.top&&bounds.top>=object.bounds.bottom:
            overlaps(bounds,object.bounds);
        const bool touching=object.colliderEnabled&&
            ((!object.hitCircle&&boundsTouch&&boxOverlapsPieces(bounds,object))||
             (object.hitCircle&&((object.colliderCount==2&&overlaps(bounds,object.bounds))||
                                circleOverlapsBox(*object.hitCircle,bounds))));
        if(!touching)continue;
        // FSM20881 excludes layers20/9. Trigger2dEvent.DoTriggerStay2D ignores
        // its serialized collideLayer field; its empty tag accepts every Stay.
        // GO5366 has no LimitSendEvents, so HealthManager evasion governs repeats.
        if(superDashContacts&&(objects_[i].layer==20||objects_[i].layer==9))continue;
        int index=static_cast<int>(i);
        for(int depth=0;index>=0&&depth<3;++depth)
        {
            auto& target=objects_[index];
            if(target.hasHealth&&!hit[index])
            {
                hit[index]=true;
                const auto outcome=target.hit(attack,hero.vitals,hero.charms);
                ++events.healthCalls;
                if(outcome!=HitOutcome::Ignored){
                    ++events.dealtDamage;++events.hitLanded;
                    if(outcome==HitOutcome::Blocked)++events.blockedHit;
                    else{++events.tookDamage;if(outcome==HitOutcome::Killed||outcome==HitOutcome::SpecialDeath)++events.zeroHP;}
                }
                if(target.onHit)target.onHit(target.receiver,attack,outcome);
            }
            else if(!target.hasHealth&&target.receivesAreaHits&&!hit[index]){
                hit[index]=true;
                if(target.onHit)target.onHit(target.receiver,attack,HitOutcome::Damaged);
            }
            index=target.parent;
        }
    }
}
void CombatScene::hitResponders(std::size_t object, Hero& hero, const NailContact& contact)
{
    int index=static_cast<int>(object);
    // TakeDamage calls HitTaker, which itself visits three hierarchy levels.
    for (int depth=0; index>=0 && depth<3; ++depth)
    {
        auto& target=objects_[index];
        if (target.hasHealth)
        {
            const NailHit hit{hero.nail.direction,hero.effectiveNailDamage()};
            const auto result=target.hit(hit,hero.vitals,hero.charms,&contact);
            ++events.healthCalls;
            mark(CombatPhase::HealthHit,contact,static_cast<std::size_t>(index),result!=HitOutcome::Ignored,result);
            if (target.onHit) target.onHit(target.receiver,hit,result);
            if (result!=HitOutcome::Ignored)
            {
                ++events.dealtDamage; ++events.hitLanded;
                if (result==HitOutcome::Blocked)
                {
                    ++events.blockedHit;
                    if (!target.health.preventInvincibleEffect && !target.health.dontClinkGates)
                    {
                        ++events.clink;
                        if (hero.nail.direction==Strike::Left || hero.nail.direction==Strike::Right) hero.nailContact();
                    }
                }
                else
                {
                    ++events.tookDamage;
                    if (result==HitOutcome::Killed || result==HitOutcome::SpecialDeath) ++events.zeroHP;
                }
            }
        }
        else if(target.onHit)
            target.onHit(target.receiver,{hero.nail.direction,hero.effectiveNailDamage()},HitOutcome::Damaged);
        index=target.parent;
    }
}
void CombatScene::sendDamage(const NailContact& contact, Hero& hero)
{
    const auto object=contact.object, variant=contact.variant;
    if (hero.nailDamage<=0 || objects_[object].layer==9 || objects_[object].layer==20) return;
    int index=static_cast<int>(object);
    for (int depth=0; index>=0 && depth<3; ++depth)
    {
        const bool accepted=!sent_[variant][index];
        sent_[variant][index]=true;
        mark(CombatPhase::LimiterAdd,contact,static_cast<std::size_t>(index),accepted);
        if (accepted)
        {
            if (ignoredName(objects_[index].name))
            {
                if (depth==0) return; // Collider branch CANCEL; parent branch FINISHED.
            }
            else
            {
                ++events.takeDamage;
                mark(CombatPhase::TakeDamage,contact,static_cast<std::size_t>(index),true);
                hitResponders(static_cast<std::size_t>(index),hero,contact);
            }
        }
        index=objects_[index].parent;
    }
}
void CombatScene::nailReaction(const NailContact& contact,Hero& hero)
{
    const auto& object=objects_[contact.object];
    ++events.nailCallbacks;
    mark(CombatPhase::NailReaction,contact,contact.object);
    const bool down=hero.nail.direction==Strike::Down;
    const bool bounceable=down ? ((object.layer==11 || object.layer==19 || object.layer==17) && !object.nonBouncer) :
        ((object.layer==11 && !object.nonBouncer) || (object.layer==19 && object.bounceShroom));
    if (bounceable)
    {
        hero.nailContact(true,down ? object.bigBouncer : object.bounceShroom,object.bounceShroom && !object.bigBouncer);
        if (object.bounceShroom && !(down && object.bigBouncer)) ++events.mushroomBounce;
    }
}
void CombatScene::damageCallback(const NailContact& contact,Hero& hero)
{
    ++events.damageCallbacks;
    mark(CombatPhase::DamageCallback,contact,contact.object);
    sendDamage(contact,hero);
}
void CombatScene::contactFallingHazard(Stalactite& hazard)
{
    hazard.contactEnemies(objects_,count_);
}
void CombatScene::fixedUpdate(Hero& hero)
{
    if (!bank_ || !bank_->ready()) return;
    const bool enabled=hero.nail.active && hero.nail.hitbox;
    const std::size_t variant=nailVariant(hero.nail);
    // Each physical collider delivers its own reaction and damage FSM. Contacts
    // share a health owner and limiter. Snapshot before lethal callbacks.
    std::array<NailContact,capacity*2> pending{};
    std::size_t size=0;
    observeSimulationWork(SimulationWork::CombatTests,nailVariantCount*count_);
    for (std::size_t v=0;v<nailVariantCount;++v)
        for (std::size_t i=0;i<count_;++i)
        {
            const auto& object=objects_[i];
            const bool eligible=enabled && v==variant && object.colliderEnabled &&
                !(object.hasHealth && object.health.dead) &&
                (bank_->shapes[v].layerMask & (std::uint32_t{1}<<object.layer));
            for(unsigned c=0;c<2;++c){
                const bool circular=object.hitCircle&&(object.colliderCount==1||c==1);
                const bool touch=eligible&&c<object.colliderCount&&
                    (circular?nailOverlapsCircle(hero,bank_->shapes[v],*object.hitCircle):
                     (nailOverlaps(hero,bank_->shapes[v],object.bounds)&&
                      nailOverlapsPieces(hero,bank_->shapes[v],object)));
                if(touch)pending[size++]={i,v,c,touching_[v][i][c]?TriggerPhase::Stay:TriggerPhase::Enter};
                touching_[v][i][c]=touch;
            }
        }
    for (std::size_t i=0;i<size;++i)
    {
        nailReaction(pending[i],hero);
        damageCallback(pending[i],hero);
    }
}
}
