#pragma once
// Reference 12.1
#include "shaders_manifest.hpp"
#include "fg_passes.hpp"
namespace fg {
    inline constexpr fsr::ShaderFile kFgShaderFiles[] = {
        {0x40c7226cu, 5632u, 0x7b9e2eb3u, 0x392ade3cu, 2120u, 0xd292b04fu},
        {0x5f8d9f2fu, 12800u, 0x0e48b054u, 0x5efd4d55u, 2120u, 0xa25862ccu},
        {0xa61415c4u, 5376u, 0x5b240f88u, 0xf50d3d34u, 2120u, 0x836f547au},
        {0x1e66a707u, 12288u, 0x3b2bd463u, 0xc486a82du, 2120u, 0x6b709653u},
        {0x58270f0au, 15616u, 0xf452e38fu, 0x2d27bb3au, 2120u, 0x55a25c13u},
        {0x7128550fu, 15616u, 0x44c69eefu, 0x8ac6dc35u, 2120u, 0xc91d0e76u},
        {0x98a84f3eu, 12288u, 0xb9b69bdau, 0x8ccf7056u, 2120u, 0x5a10090du},
        {0x8db73dfbu, 12032u, 0x081a3f4fu, 0xf2a2e4f9u, 2120u, 0xea76db6du},
        {0xfbc53a87u, 14080u, 0x970edff6u, 0x455e5eadu, 2120u, 0xcf83644bu},
        {0x9ea1926au, 11776u, 0x7ba5dd94u, 0x3556c79au, 2120u, 0x0451a4a8u},
        {0xd0fbaf2fu, 11776u, 0xd4f7f070u, 0xef6bfd55u, 2120u, 0x50e3091du},
        {0x4ba6ff3bu, 18176u, 0x41507410u, 0x917f5739u, 2120u, 0x70b03798u},
        {0x2781ca28u, 17664u, 0xe29b54aeu, 0x829817e0u, 2120u, 0x9d0b3effu},
        {0xb6ff52dau, 2304u, 0xf23d81b5u, 0xac69092au, 2120u, 0xc3d253d0u},
        {0xd58ad03cu, 1024u, 0x0f7a1f8cu, 0x72d0d32cu, 2120u, 0x777d804au},
        {0x566d8a75u, 1024u, 0x31dfb796u, 0x6941c4fbu, 2120u, 0x1f898344u},
        {0xb924d0cdu, 768u, 0xe647f5b9u, 0x1e848893u, 2120u, 0x1c2b9252u},
        {0x7a137a82u, 5888u, 0x41eff548u, 0xc982bdd2u, 2120u, 0x7fa6a8e8u},
        {0x5abe59d1u, 38656u, 0x0bd27cd5u, 0xacd1d06fu, 2120u, 0xea659c46u},
        {0x8dba35a4u, 4096u, 0x246e85b6u, 0xa7fcd194u, 2120u, 0x4515b868u},
        {0xf1665b8du, 7168u, 0x058e96ddu, 0xe80bed53u, 2120u, 0x6d2ff7efu},
        {0xfd804dccu, 4864u, 0x62734dadu, 0x8eb96a1cu, 2120u, 0x3b58cf8eu},
        {0xd4d42662u, 1792u, 0x1b10c320u, 0x6c253232u, 2120u, 0x2caf8227u},
        {0x0ef2f524u, 11520u, 0xdfd20e3fu, 0x3e836c14u, 2120u, 0x652dcdbfu},
#ifdef XC3FSR_DEBUG
        {0x89436381u, 25856u, 0x3a7790eeu, 0xf8ea693fu, 2120u, 0x08ab55bbu},
#endif
    };
    static_assert(sizeof(kFgShaderFiles) / sizeof(kFgShaderFiles[0]) == FGP_COUNT, "fg_shaders_manifest.hpp is out of date");
}
