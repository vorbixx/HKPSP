#pragma once
// The solid of every shadow_gate in the original levels (ShadowGateColliderControl.disableCollider, world box). It is
// always there; with the Shade Cloak it goes away while the Knight dashes (its FixedUpdate reads hasShadowDash and
// cState.dashing). Its layer touches the Knight and no enemy.
namespace hk3ds {
struct ShadeGateSolid{const char* scene;float left,bottom,right,top;};
inline constexpr ShadeGateSolid shadeGateSolids[]={
    {"Fungus3_44",33.87f,16.28f,34.07f,28.55f},
    {"Deepnest_44",60.70f,21.08f,60.90f,33.35f},
    {"Fungus3_23",87.36f,2.33f,87.56f,14.61f},
    {"Fungus3_25",52.92f,9.20f,53.12f,21.48f},
    {"Deepnest_East_18",91.27f,11.24f,91.47f,23.52f},
    {"Abyss_10",20.45f,37.78f,20.65f,50.51f},
    {"Abyss_15",91.22f,2.60f,91.42f,14.37f},
    {"Abyss_15",37.24f,78.97f,37.44f,88.10f},
};
}
