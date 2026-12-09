#pragma once
#include "ability_pickup.hpp"
#include "hud_draw.hpp"
#include "room_fsms.hpp"
#include <cstdint>
#include <vector>

namespace hkpsp {
// The original item-message overlay; interaction clocks live in AbilityPickup.
void appendAbility(DrawList& list,const hk3ds::AbilityPickup& pickup,
                   const hk3ds::AnimationBank& art,unsigned page,const HudArt& text,
                   const hk3ds::AnimationBank* inventory=nullptr,unsigned inventoryPage=0);
// The item message room FSMs show (RoomFsms::itemMsg: Shiny Control's Charm Get Msg): the item's original icon from
// the global bank item-icons.bin (tools/psp/export_item_icons.py; item-icons.idx maps resources.assets Sprite path
// ids to its clips 'tex<i>') and its name, in the Relic Get Msg frame. Loaded on the first message of a room.
struct ItemIconArt {
    AnimationAtlas atlas;
    std::vector<std::uint32_t> ids,charms;  // icon i path id; charm id-1 -> path id (item-icons-charms.idx)
    std::vector<float> sizes;  // icon i world width, height (item-icons-sizes.bin); the bank quads are unit squares
    float width(unsigned i) const {return 2*i+1<sizes.size()?sizes[2*i]:1.f;}
    float height(unsigned i) const {return 2*i+1<sizes.size()?sizes[2*i+1]:1.f;}
    bool tried=false,ready=false;
    void clear(){atlas=AnimationAtlas{};ids.clear();charms.clear();sizes.clear();tried=ready=false;}
    void load(Platform&,std::vector<Texture>&,AnimationPages&);
};
void appendItemMsg(DrawList&,const hk3ds::RoomFsms&,const ItemIconArt&,const hk3ds::AnimationBank& art,unsigned page,
                   const HudArt& text,const hk3ds::AnimationBank* inventory=nullptr,unsigned inventoryPage=0);
void appendAbilityFlash(DrawList&,const hk3ds::AbilityPickup&,const hk3ds::AnimationBank&,unsigned page,hk3ds::Vec2 camera);
}
