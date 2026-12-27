#pragma once
#include "input.hpp"
#include "psp_audio.hpp"
#include "ui_input.hpp"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace hkpsp {
// Simulation stamps for frame timing (2026-12-03). Only the PSP backend sets frameClock; host runs leave it null.
inline unsigned (*frameClock)()=nullptr;
inline unsigned simulationStartUs=0,simulationEndUs=0;
// Route report (2026-12-05): clock before and after each pass submit, for a per-pass split of late frames.
inline unsigned passPreUs[16]{},passPostUs[16]{},passCount=0;
struct DrawList;
struct Texture;
// Capture-only fixed pose: no route input; settle scene timers before capture.
// watch: capture-only drawn camera from frame watchFrom on (start poses); the game camera and logic are unchanged.
struct RenderPose { float heroX=0,heroY=0,cameraX=0,cameraY=0; bool mortal=false;
    bool watch=false; float watchX=0,watchY=0; unsigned watchFrom=0;
    // place: capture only, the hero is held at (placeX, placeY) from watchFrom on (to compare a still with the original).
    bool place=false; float placeX=0,placeY=0; };
// Position map from docs/psp/controls.md; Select/Start are UI actions outside Input.
enum class Button { Cross, Square, Circle, Triangle, R, L, SelectTap, SelectHold, Start };
struct ButtonBinding { Button button; const char* switchButton; const char* action; std::uint16_t simulation; };
inline constexpr std::array<ButtonBinding,9> buttonBindings{{
    {Button::Cross,"B (bottom)","Jump",hk3ds::Jump}, {Button::Square,"Y (left)","Attack",hk3ds::Attack},
    {Button::Circle,"A (right)","Focus / Cast",hk3ds::Focus}, {Button::Triangle,"X (top)","Dream Nail",hk3ds::Dream},
    {Button::R,"ZR","Dash",hk3ds::Dash}, {Button::L,"ZL","Super Dash",hk3ds::SuperDash},
    {Button::SelectTap,"Minus","Inventory",0}, {Button::SelectHold,"L","Quick Map",0}, {Button::Start,"Plus","Pause",0}
}};
// Quick Cast (Switch R) has no dedicated binding; Circle tap casts through Focus.
// Movement uses nub/d-pad x/y; d-pad down also sets hk3ds::Down.
class Platform {
public:
    virtual ~Platform()=default;
    virtual hk3ds::Input poll()=0;
    // Presentation input remains available while simulation is frozen.
    // Deterministic gameplay captures retain their existing input path.
    virtual bool menusEnabled()const{return false;}
    virtual UiInput pollUi(){return {};}
    // HKIR HID records sampled at 30 Hz presentation time, including paused frames.
    virtual std::string uiReplay()const{return {};}
    virtual std::string path(const std::string& name) const=0;
    // Shared scene loaders use original relative metadata names under this root.
    virtual std::string sceneRoot()const{return {};}
    virtual std::string sceneEnemyRoot()const{return sceneRoot();}
    virtual std::string inputReplay()const{return {};}
#ifndef __PSP__
    virtual unsigned stateTraceInterval()const{return 0;}
    virtual bool waitForReplayControl()const{return false;}
    virtual bool replaySpiritFixture()const{return false;}
    virtual std::string replayStartPath()const{return {};}
    virtual std::string replayClockPhase()const{return {};}
    virtual std::string replayUnscaledDeltas()const{return {};}
#endif
    // Empty for deterministic capture/performance runs; ordinary play persists.
    virtual std::string savePath()const{return {};}
    // Diagnostic boundary includes transition allocations in the destination visit.
    virtual void beginSceneLoad(const char* /*scene*/){}
    // Called after the preceding frame has completed and before replacing banks.
    virtual void releaseRoomAssets(unsigned /*retainedPages*/){}
    virtual void releaseSessionAssets(){releaseRoomAssets(0);}
    // Called once the previous room's banks and art are freed, before the next room loads.
    virtual void roomBanksReleased(){}
    virtual void preloadRoomPages(const std::vector<Texture>&,const char*,bool){}
    virtual void releaseTexture(unsigned /*page*/){}
    virtual double seconds() const=0;
    virtual std::string audioOutput()const{return {};}
    // Memory-only replays keep the shipped audio queues and omit log buffers.
    virtual bool audioDiagnostics()const{return true;}
    virtual const RenderPose* renderPose()const{return nullptr;}
    // look-pose.cfg with "start": the hero starts a normal test run at the pose (invulnerable), e.g. beside a Geo Rock.
    virtual const RenderPose* startPose()const{return nullptr;}
    virtual void beginFrame()=0;
    virtual void submit(const DrawList& list)=0;
    virtual bool presentMonomonMovie(){return true;}
    virtual void endFrame()=0;
    virtual void drainDisplay(){}
    virtual bool roomGeEnabled()const{return false;}
    // Test-only: input steers the hero at the nearest live enemy and attacks (host --autofight).
    virtual bool autofight()const{return false;}
};
struct HostOptions {
    std::string assets,source,output,replay,data,save,uiReplay;
    unsigned frames=300,every=1;
    unsigned stateInterval=0;
    bool waitForReplayControl=false;
    bool replaySpiritFixture=false;
    std::string replayStart;
    std::string replayPhase,replayDeltas;
    bool realtime=true,raster=true,capturesOnly=false;
    bool fixedPose=false,startPose=false;
    bool roomGe=false;
    bool autofight=false;
    bool menus=false;
    RenderPose pose;
};
std::unique_ptr<Platform> makeHost(const HostOptions& options);
struct GameRunResult { unsigned frames=0,controlSteps=0; };
GameRunResult runGame(Platform& platform,unsigned frames);
void checkDrawList();
}
