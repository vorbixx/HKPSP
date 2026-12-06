#pragma once
#include "draw_list.hpp"
#include "room.hpp"
#include <algorithm>

namespace hkpsp {
// main.cpp:1010-1013: separate black overlays, in death then transition order.
// fsmBlanker: the HUD Blanker a room FSM drives (temple spell cutscene), on the same black sheet as the transition.
// fsmWhite: GameCameras' white sheet (HUD Blanker White) a room FSM fades, drawn over the black sheets.
inline void appendRoomFades(DrawList& list,const hk3ds::RoomFlow& flow,float fsmBlanker=0,float fsmWhite=0){
    // metrics.csv transition_fade is the sheet actually drawn here, so checks see what the player sees.
    list.info.transitionFade=0;
    const float transition=std::max(flow.transitionFade(),fsmBlanker);
    const float fades[2]={flow.deathFade(),transition};
    for(int i=0;i<2;++i){
        const float fade=fades[i];
        if(!(fade>0))continue;
        Quad q;q.blend=Blend::FadeBlack;
        // Match the shared host's u8 conversion rather than rounding opacity.
        const float alpha=float(unsigned(255*std::clamp(fade,0.f,1.f)))/255;
        q.rgba={0,0,0,alpha};
        if(i==1)list.info.transitionFade=alpha;
        q.positions={{{0,0},{screenWidth,0},{screenWidth,screenHeight},{0,screenHeight}}};
        q.order=unsigned(list.quads.size());list.quads.push_back(q);
    }
    // GameCameras' white sheet (HUD Blanker White, Blanker Control) over the black fades: the same full-screen alpha
    // blend, in white (white flashes 128 rooms' FSMs drive).
    if(const float white=fsmWhite;white>0){
        Quad q;q.blend=Blend::FadeBlack;
        q.rgba={1,1,1,float(unsigned(255*std::clamp(white,0.f,1.f)))/255};
        q.positions={{{0,0},{screenWidth,0},{screenWidth,screenHeight},{0,screenHeight}}};
        q.order=unsigned(list.quads.size());list.quads.push_back(q);
    }
}
// main.cpp:1017-1020: the opening blanker is a full-screen black quad drawn after the
// world and before the HUD. Its alpha is TutorialSession::credits.blankerAlpha(); the
// 3DS skips it while the Crossroads boss is active.
inline void appendOpeningBlanker(DrawList& list,float alpha,bool crossroadsBossActive){
    if(crossroadsBossActive||!(alpha>0))return;
    Quad q;q.blend=Blend::FadeBlack;
    // Same shared u8 conversion as the room fades.
    q.rgba={0,0,0,float(unsigned(255*std::clamp(alpha,0.f,1.f)))/255};
    q.positions={{{0,0},{screenWidth,0},{screenWidth,screenHeight},{0,screenHeight}}};
    q.order=list.nextOrder();list.quads.push_back(q);
}
}
