#pragma once
#include "physics.hpp"
namespace hk3ds
{
// The sides a body touches after its physics step, as CheckCollisionSide sees them: 1 roof, 2 right, 4 ground, 8 left.
// The original casts rays 0.08 units long from the moved collider. The solver also reports the contact a step starts
// with, so a body that has just jumped off the floor would land again at once and jump a second time in the air
// (Giant Hopper, Deepnest_East_06). A side the body left by more than the ray in this step is no contact.
inline unsigned contactSides(const Contacts& c,Vec2 v,float dt){
    constexpr float ray=.08f;
    return (c.roof&&-v.y*dt<=ray?1u:0u)|(c.right&&-v.x*dt<=ray?2u:0u)|(c.ground&&v.y*dt<=ray?4u:0u)|(c.left&&v.x*dt<=ray?8u:0u);
}
}
