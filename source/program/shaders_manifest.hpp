#pragma once
// Reference 38.1
#include <cstdint>
namespace fsr {
    struct ShaderFile { uint32_t codeKey, codeBytes, codeCrc, controlKey, controlBytes, controlCrc; };
    inline constexpr ShaderFile kShaderFiles[] = {
        {0xfb4bb814u, 3584u, 0xacc7f1d0u, 0x06548ce4u, 2120u, 0xb61e7af2u},
        {0xb5b53fc3u, 7680u, 0x77513a85u, 0x3faaa441u, 2120u, 0x9096fb23u},
        {0xbdf28356u, 768u, 0xb6e20a5fu, 0x832371eeu, 2120u, 0xd2cf2aeau},
        {0x5f3000b3u, 6400u, 0xd13c4e74u, 0xf5c03391u, 2120u, 0x10849b13u},
        {0x43127b3bu, 2304u, 0x217f3146u, 0x9db0ab39u, 2120u, 0xc2634ee6u},
        {0x7d273691u, 11776u, 0xe4eaa116u, 0x6390472fu, 2120u, 0xe92953fau},
        {0x08c0118au, 5120u, 0xccd5270du, 0x25baf6bau, 2120u, 0xcce74bddu},
        {0xad2d7488u, 11776u, 0xab91b7fau, 0xc0686440u, 2120u, 0x89b4206fu},
        {0x3ae45381u, 10496u, 0x4d1eef4cu, 0x2ae0b93fu, 2120u, 0x75b00322u},
        {0xccc26c78u, 10496u, 0x439ace09u, 0x1ed57410u, 2120u, 0xe53d371bu},
        {0x3c882668u, 7680u, 0xce346128u, 0xa5446e20u, 2120u, 0x51e21d17u},
        {0xe2067e75u, 4096u, 0xaa22eb5fu, 0x79ad40fbu, 2120u, 0x4c264646u},
        {0x71d4d5adu, 9472u, 0x6200d8ccu, 0xba5a31f3u, 2120u, 0xf08cfac6u},
        {0xbf44370cu, 9472u, 0xfc9a0295u, 0x228de15cu, 2120u, 0xc47d34f6u},
        {0x171f38a2u, 9216u, 0xe6162b02u, 0x7c318972u, 2120u, 0x74f17711u},
        {0x38a1398bu, 9216u, 0xe6465aa7u, 0x78a0b329u, 2120u, 0x60acea92u},
        {0x4e6cf12au, 8192u, 0xc15954beu, 0xe64ff25au, 2120u, 0xa60076a8u},
        {0xc209a2f3u, 8192u, 0xf2cb6e21u, 0xf2efc2d1u, 2120u, 0x61779a37u},
        {0xc56d1dbcu, 4864u, 0x203424e2u, 0x974e07acu, 2120u, 0x70a43ebeu},
        {0x33be7394u, 2816u, 0x1ce85f55u, 0x3e0bfb64u, 2120u, 0xb93b3849u},
        {0x5550cb77u, 4864u, 0x98f215ebu, 0x7c791ffdu, 2120u, 0xb65f483au},
        {0xbddeaf5au, 3840u, 0xe163f934u, 0xf886a2aau, 2120u, 0xaf7bff3cu},
        {0x41a68548u, 2816u, 0x99fc0467u, 0x6cb03800u, 2120u, 0x65723b4eu},
        {0x1f18b803u, 7680u, 0x654a000cu, 0x4d6e3181u, 2120u, 0xe838f411u},
        {0x1ddd3010u, 4608u, 0x97436a85u, 0x4f916c68u, 2120u, 0x56684fa7u},
        {0x2b972215u, 2560u, 0x289d8219u, 0xf4ebf79bu, 2120u, 0x5bb1a45du},
#ifdef XC3FSR_DEBUG
        {0xa6016f37u, 2560u, 0x969f08ecu, 0x0bd442bdu, 2120u, 0xb68a27d0u},
        {0x37ceadb2u, 8704u, 0x883cc267u, 0xdee6a3a2u, 2120u, 0xe3edf0aeu},
#endif
    };
}
