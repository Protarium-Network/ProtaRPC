# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts what build.sh made into one header for the plugin."""
import struct
import sys

out = sys.argv[1]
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


def once():
    """alive.c once, and a list of the words in it that are addresses: where both builds differ"""
    base, other = 0x139A8000, 0x13968000
    s, t = symbols(f'alive-0x{base:08X}'), symbols(f'alive-0x{other:08X}')
    text, data = (read(f'alive-0x{base:08X}.{part}') for part in ('text', 'data'))
    body, moved = (read(f'alive-0x{b:08X}.text') + read(f'alive-0x{b:08X}.data') for b in (base, other))
    assert s['_start'] == base and len(text) % 32 == 0 and len(data) % 32 == 0 and len(body) == len(moved)
    assert data.startswith(b'PRPCALIV') and s['config'] == base + 0x2000
    assert all(t[name] - other == s[name] - base for name in ('_start', 'config', 'bss_end', 'stack_top'))
    moves = []
    for i, (a, b) in enumerate(zip(*(struct.unpack(f'>{len(x) // 4}I', x) for x in (body, moved)))):
        if a != b:
            assert a - b == base - other and base <= a < base + 0xA000
            moves.append(i)
    head = struct.pack('>6I', base, len(text), len(data), s['bss_end'] - base - 0x2000, s['stack_top'], len(moves))
    return head + body + struct.pack(f'>{len(moves)}H', *moves), len(head) + len(text)


if len(sys.argv) == 2:  # only its size, which reload.ld needs
    print(len(once()[0]))
    sys.exit()
header = sys.argv[2]
game, game_before, game_configs, at = with_alive('insert')
assert at['INSERT_SIZE'] == len(read('insert.bin'))
wii, wii_at = read('reload.bin'), symbols('reload')
wii_before, wii_configs = wii_at['before'] - 0x01200000, [len(wii) + once()[1]]
assert wii[wii_before:wii_before + 4] == bytes(4)
wii += once()[0]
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
        places = ', '.join(map(str, configs))
        f.write(f'constexpr uint32_t {name}_BEFORE    = {before};\nconstexpr uint32_t {name}_CONFIGS[] = {{{places}}};\n')
    f.write(f'constexpr uint32_t RELOAD_ENTRY = {wii_at["boot_entry"] - 0x01200000:#x};\n')
    for name in ('boot_a', 'boot_b', 'boot_c'):
        f.write(f'constexpr uint32_t {name.upper()} = {at[name] - 0xFFFF64E4:#x};\n')
    f.write('\n// clang-format off\n' + array('ALIVE_BOOT', boot) + array('ALIVE_BOOT_WII', boot_wii) + array('ALIVE_BLOB', game) + array('RELOAD_BLOB', wii) + '// clang-format on\n')
print('game', len(game), 'wii', len(wii), 'boot', len(boot))
