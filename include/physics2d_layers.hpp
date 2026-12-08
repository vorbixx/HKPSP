#pragma once
// Physics2DSettings.m_LayerCollisionMatrix of the original (globalgamemanagers object 15, sha256 1e4174dc9f7ea997...): bit k of
// row i set when colliders on layers i and k touch (triggers included). Symmetric. Layers: 8 Terrain, 9 Player,
// 11 Enemies, 17 hazard/damage triggers among others.
#include <cstdint>
namespace hk3ds {
inline constexpr std::uint32_t physics2dLayerMatrix[32] = {
    0x08000fefu,
    0x08000fefu,
    0x080000cbu,
    0xffffffffu,
    0x000001c8u,
    0x080000cbu,
    0xffffffffu,
    0xffffffffu,
    0x0c4e5fdbu,
    0x022025cbu,
    0x00000fcbu,
    0xb23285cbu,
    0x909201c8u,
    0x000002c8u,
    0x020001c8u,
    0x080008c8u,
    0x004000c8u,
    0x823a19c8u,
    0x181001c8u,
    0x381201c8u,
    0x084e18c8u,
    0x08220ac8u,
    0x881101c8u,
    0x088010c8u,
    0x190000c8u,
    0x0c024ac8u,
    0x1a0001c8u,
    0x0ffc81efu,
    0x050c18c8u,
    0x200808c8u,
    0x000000c8u,
    0x004218c8u
};
inline constexpr bool layersCollide(int a, int b) {
    return a >= 0 && a < 32 && b >= 0 && b < 32 && ((physics2dLayerMatrix[a] >> b) & 1u) != 0;
}
}
