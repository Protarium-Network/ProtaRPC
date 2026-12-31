# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts what build.sh made into one header for the plugin."""
import struct
import sys

out, header = sys.argv[1:3]
read = lambda name: open(f'{out}/{name}', 'rb').read()


def symbols(name):
    lines = (line.split() for line in read(name + '.sym').decode().splitlines())
    return {line[2]: int(line[0], 16) for line in lines if len(line) == 3}


def with_alive(name):
    """The code that puts alive.c in place, with both builds of alive.c behind it"""
    code, at = read(name + '.bin'), symbols(name)
    before = at['before'] - 0x01200000
    assert len(code) % 4 == 0 and code[before:before + 4] == bytes(4)
    configs = []
    for base in (0x139A8000, 0x13968000):
        alive = f'alive-0x{base:08X}'
        s, text, data = symbols(alive), read(alive + '.text'), read(alive + '.data')
        assert s['_start'] == base and len(text) % 32 == 0 and len(data) % 32 == 0
        assert data.startswith(b'PRPCALIV') and s['config'] == base + 0x2000
        code += struct.pack('>5I', base, len(text), len(data), s['bss_end'] - base - 0x2000, s['stack_top'])
        configs.append(len(code) + len(text))
        code += text + data
    return code, before, configs, at


game, game_before, game_configs, at = with_alive('insert')
assert at['INSERT_SIZE'] == len(read('insert.bin'))
wii, wii_before, wii_configs, wii_at = with_alive('reload')
assert wii_at['PAYLOAD_AT'] == len(read('reload.bin')) and 0 <= wii_at['INSERT_SIZE'] - len(wii) < 32
wii += bytes(wii_at['INSERT_SIZE'] - len(wii))
boot, boot_wii, at = read('boot.bin'), read('boot-wii.bin'), symbols('boot')
for piece in (boot, boot_wii):
    assert piece[-12:] == struct.pack('>3I', 0, 0, 0x01200000) and len(piece) == len(boot) <= 0x440


def array(name, data):
    words = [f'0x{w:08x}' for w in struct.unpack(f'>{len(data) // 4}I', data)]
    rows = ''.join('    ' + ', '.join(words[i:i + 8]) + ',\n' for i in range(0, len(words), 8))
    return f'static const uint32_t {name}[{len(words)}] = {{\n{rows}}};\n'


with open(header, 'w', newline='\n') as f:
    f.write('// SPDX-License-Identifier: GPL-2.0-or-later\n// Made by alive/build.sh from the sources there. Do not edit.\n#pragma once\n#include <cstdint>\n\n')
    for name, before, configs in (('ALIVE', game_before, game_configs), ('RELOAD', wii_before, wii_configs)):
        f.write(f'constexpr uint32_t {name}_BEFORE    = {before};\nconstexpr uint32_t {name}_CONFIGS[] = {{{configs[0]}, {configs[1]}}};\n')
    f.write(f'constexpr uint32_t RELOAD_ENTRY = {wii_at["boot_entry"] - 0x01200000:#x};\n')
    for name in ('boot_a', 'boot_b', 'boot_c'):
        f.write(f'constexpr uint32_t {name.upper()} = {at[name] - 0xFFFF64E4:#x};\n')
    f.write('\n// clang-format off\n' + array('ALIVE_BOOT', boot) + array('ALIVE_BOOT_WII', boot_wii) + array('ALIVE_BLOB', game) + array('RELOAD_BLOB', wii) + '// clang-format on\n')
print('game', len(game), 'wii', len(wii), 'boot', len(boot))
