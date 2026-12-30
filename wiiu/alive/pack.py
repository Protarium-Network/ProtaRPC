# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts what build.sh made into one header for the plugin."""
import struct
import sys

out, header = sys.argv[1:3]
read = lambda name: open(f'{out}/{name}', 'rb').read()


def symbols(name):
    lines = (line.split() for line in read(name + '.sym').decode().splitlines())
    return {line[2]: int(line[0], 16) for line in lines if len(line) == 3}


blob = read('insert.bin')
insert = symbols('insert')
before = insert['before'] - 0x01200000
assert len(blob) % 4 == 0 and len(blob) == insert['INSERT_SIZE'] and blob[before:before + 4] == bytes(4)
configs = []
for base in (0x139A8000, 0x13968000):
    name = f'alive-0x{base:08X}'
    s, text, data = symbols(name), read(name + '.text'), read(name + '.data')
    assert s['_start'] == base and len(text) % 32 == 0 and len(data) % 32 == 0
    assert data.startswith(b'PRPCALIV') and s['config'] == base + 0x2000
    blob += struct.pack('>5I', base, len(text), len(data), s['bss_end'] - base - 0x2000, s['stack_top'])
    configs.append(len(blob) + len(text))
    blob += text + data
boot, at = read('boot.bin'), symbols('boot')
assert boot[-12:] == struct.pack('>3I', 0, 0, 0x01200000) and len(boot) <= 0x440


def array(name, data):
    words = [f'0x{w:08x}' for w in struct.unpack(f'>{len(data) // 4}I', data)]
    rows = ''.join('    ' + ', '.join(words[i:i + 8]) + ',\n' for i in range(0, len(words), 8))
    return f'static const uint32_t {name}[{len(words)}] = {{\n{rows}}};\n'


with open(header, 'w', newline='\n') as f:
    f.write('// SPDX-License-Identifier: GPL-2.0-or-later\n// Made by alive/build.sh from the sources there. Do not edit.\n#pragma once\n#include <cstdint>\n\n')
    f.write(f'constexpr uint32_t ALIVE_BEFORE    = {before};\nconstexpr uint32_t ALIVE_CONFIGS[] = {{{configs[0]}, {configs[1]}}};\n')
    for name in ('boot_a', 'boot_b', 'boot_c'):
        f.write(f'constexpr uint32_t {name.upper()} = {at[name] - 0xFFFF64E4:#x};\n')
    f.write('\n// clang-format off\n' + array('ALIVE_BOOT', boot) + array('ALIVE_BLOB', blob) + '// clang-format on\n')
print('blob', len(blob), 'boot', len(boot), 'text/data', len(text), len(data))
