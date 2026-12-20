#pragma once
#include "enemy.hpp"
#include <array>
#include <cstdint>

namespace hk3ds {

template<unsigned Capacity> class EncounterOwnershipPool {
public:
    static constexpr unsigned capacity=Capacity;
    struct Body {std::uint32_t owner=0;CombatObject* object=nullptr;};

    void clear(){count_=0;}
    bool bind(std::uint32_t owner,CombatObject* object){
        if(!owner||!object)return false;
        for(unsigned i=0;i<count_;++i)if(bodies_[i].owner==owner){bodies_[i].object=object;return true;}
        for(unsigned i=0;i<count_;++i)if(bodies_[i].object==object){bodies_[i].owner=owner;return true;}
        if(count_==capacity)return false;
        bodies_[count_++]={owner,object};return true;
    }
    bool unbind(std::uint32_t owner){
        for(unsigned i=0;i<count_;++i)if(bodies_[i].owner==owner){
            for(unsigned j=i+1;j<count_;++j)bodies_[j-1]=bodies_[j];
            bodies_[--count_]={};
            return true;
        }
        return false;
    }
    unsigned count()const{return count_;}
    CombatObject* object(std::uint32_t owner)const{
        for(unsigned i=0;i<count_;++i)if(bodies_[i].owner==owner)return bodies_[i].object;
        return nullptr;
    }
    template<class F> void eachLive(F visit)const{
        for(unsigned i=0;i<count_;++i){auto* object=bodies_[i].object;if(object&&!object->health.dead&&object->colliderEnabled)visit(bodies_[i].owner,*object);}
    }
    bool hit(std::uint32_t owner,const NailHit& hit,Hero& hero){
        auto* object=objectForHit(owner);if(!object||!object->hasHealth||object->health.dead)return false;
        const auto result=object->hit(hit,hero.vitals,hero.charms);
        if(object->onHit)object->onHit(object->receiver,hit,result);
        return true;
    }
private:
    CombatObject* objectForHit(std::uint32_t owner)const{return object(owner);}
    std::array<Body,capacity> bodies_{};
    unsigned count_=0;
};
using EncounterOwnershipBridge=EncounterOwnershipPool<16>;
}
