#!/usr/bin/env python3
# Reference 68.1
import os, re, sys, zlib

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))


def fnv1a(s):
    h = 0x811C9DC5
    for b in s.encode():
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def names(var):
    # Reference 68.2
    src = open(os.path.join(ROOT, 'dev', 'shader_names.hpp')).read()
    table = src[src.index(var + '[] = {'):]
    table = table[:table.index('    };')]
    out, debug = [], False
    for line in table.split('\n'):
        if line.startswith('#ifdef XC3FSR_DEBUG'): debug = True
        elif line.startswith('#endif'): debug = False
        m = re.match(r'^\s*"([a-z0-9_/]+)",', line)
        if m: out.append((m.group(1), debug))
    return out


def rows(entries, shaders):
    out, debug = [], False
    for name, d in entries:
        if d and not debug: out.append('#ifdef XC3FSR_DEBUG'); debug = True
        code = open(os.path.join(shaders, name + '.code.bin'), 'rb').read()
        ctrl = open(os.path.join(shaders, name + '.control.bin'), 'rb').read()
        out.append('        {0x%08xu, %du, 0x%08xu, 0x%08xu, %du, 0x%08xu},' % (fnv1a(name + '.code.bin'), len(code), zlib.crc32(code),
                                                                           fnv1a(name + '.control.bin'), len(ctrl), zlib.crc32(ctrl)))
    if debug: out.append('#endif')
    return '\n'.join(out)


def main():
    shaders = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'shaders')
    prog = os.path.join(ROOT, 'source', 'program')
    fsr = names('kPassNames')
    open(os.path.join(prog, 'shaders_manifest.hpp'), 'w').write('''#pragma once
// Reference 38.1
#include <cstdint>
namespace fsr {
    struct ShaderFile { uint32_t codeKey, codeBytes, codeCrc, controlKey, controlBytes, controlCrc; };
    inline constexpr ShaderFile kShaderFiles[] = {
''' + rows(fsr, shaders) + '''
    };
}
''')
    fg = names('kFgPassNames')
    open(os.path.join(prog, 'fg_shaders_manifest.hpp'), 'w').write('''#pragma once
// Reference 12.1
#include "shaders_manifest.hpp"
#include "fg_passes.hpp"
namespace fg {
    inline constexpr fsr::ShaderFile kFgShaderFiles[] = {
''' + rows(fg, shaders) + '''
    };
    static_assert(sizeof(kFgShaderFiles) / sizeof(kFgShaderFiles[0]) == FGP_COUNT, "fg_shaders_manifest.hpp is out of date");
}
''')
    print('%d + %d shaders -> shaders_manifest.hpp, fg_shaders_manifest.hpp' % (len(fsr), len(fg)))


main()
