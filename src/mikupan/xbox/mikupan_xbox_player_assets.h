#ifndef MIKUPAN_XBOX_PLAYER_ASSETS_H
#define MIKUPAN_XBOX_PLAYER_ASSETS_H
#include <array>
#include <cstdint>
namespace MikuPan::Xbox { namespace PlayerAssets {
struct Asset { const char* key; uint32_t bytes; const char* sha256; };
struct Loadout { Asset asset; unsigned accessory; };
inline constexpr std::array<Loadout, 9> Bodies{{
    {{"characters/model/body/0.bin", 456160u, "e60b2fc188f22f4204332462ab4585f5192f836f3c1799b8d5c63cf526461364"}, 0u},
    {{"characters/model/body/1.bin", 452928u, "51dc7e5f8991f9033acb9807e272d24005f2a66525b2ed37dc9db094cc485fd6"}, 0u},
    {{"characters/model/body/2.bin", 475488u, "8642f136d69b00c2e0e5ebfd1863aad280e7e30206defaf1e7474e63f00ba279"}, 0u},
    {{"characters/model/body/3.bin", 475488u, "287d99cde3fd424eab98725484756cdef566a940619b6404e9f41e555a574a87"}, 0u},
    {{"characters/model/body/4.bin", 475488u, "14bebe6c615c0506be661fb166404e65dffb76149cc0d3cfcf6d377136e1ae64"}, 0u},
    {{"characters/model/body/5.bin", 477248u, "6d66e03d4dfe900960cdf5ae0fc0c532a570c31f402e23d87c146ff331ff1feb"}, 1u},
    {{"characters/model/body/6.bin", 477248u, "778fb24bbb8df32c2e863379b007bdb4df1b86b462383fabdef32f86f5bf4f14"}, 1u},
    {{"characters/model/body/7.bin", 477248u, "f0da0aaacdfb7e0c5e624c0da0eb7bc20baadf19ae7b6c4392f13f4c59427f10"}, 1u},
    {{"characters/model/body/8.bin", 488288u, "8ac96fa8a700c68da414667d02eb3c249c2d1cbda5d1b8a80f1eb9addb262510"}, 0u},
}};
inline constexpr std::array<Asset, 2> Accessories{{
    {"characters/model/acs/m000_miku.acs.bin", 62464u, "59cdaf35e5b8df5d961c77d921a0b6b6f55e1b725f659a648d0f3bbdb044386c"},
    {"characters/model/acs/m000_miku2.acs.bin", 66400u, "fd633e2c8359c7681203db5ccc65fe4b646230fe052b25585378d33f8d2b6b49"},
}};
inline constexpr Asset Animation{"characters/animation/miku.anm", 1133216u, "acb551073818c6951c6bc367ee120a0053b8e69d308b64e60a9488240037c96e"};
} } // namespace MikuPan::Xbox::PlayerAssets
#endif
