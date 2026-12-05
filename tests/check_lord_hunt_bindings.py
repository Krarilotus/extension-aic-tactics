"""Licensed-binary check for the lord hunt bindings.

Resolves the real layout, group-action and siege owners against every local
reference executable, then runs the production lord hunt resolver on that
image. It also checks the mode-0 twin of the keep breach test, and that a
changed mode byte, area operand, wall layer operand, end of the breached
castle orders, shifted climbing table or second climbing site is refused,
and that UCP2-Legacy ai_attackwave's target cycle is read from the jump it
writes over the wall assault's wall search.
Usage: check_lord_hunt_bindings.py [projects-root]
"""
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

import pefile
from lupa import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]
PROJECTS = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent
FIXTURES = PROJECTS / 'Roadmap/Investigations/Tunnelers-Engineers/binary-identities.json'
# Same identifying context as native-combat-bindings.lua's market owner, whose
# operand is the GameState object the keep breach test runs on.
MARKET_CALLER = '8B 44 24 10 8B 15 ? ? ? ? 8D 9C 39 E5 01 00 00 50 B9 ? ? ? ? 8D 6C 32 46 E8 ? ? ? ? 6A 00'
MODE_ZERO_TWIN = '66 3B C8 74 B1 0F BF C9 6A 00 51 0F BF D0 52 56 B9 ? ? ? ? E8'
CLIMB = rb'\x0F\xBF\x96\xA2\x06\x00\x00\x8B\x14\x95....\x33\xDB\x81\xFD\x8F\x01\x00\x00'


def runtime(image, base):
    def aob(pattern):
        expression = b''.join(b'.' if token == '?' else re.escape(bytes([int(token, 16)]))
                              for token in pattern.split())
        matches = list(re.finditer(expression, bytes(image), re.S))
        if len(matches) != 1:
            raise RuntimeError('pattern matched %d times' % len(matches))
        return base + matches[0].start()

    lua = LuaRuntime()
    lua.globals().root = ROOT.as_posix()
    lua.globals().aob = aob
    lua.globals().read_byte = lambda address: image[address - base]
    lua.globals().read_integer = lambda address: struct.unpack_from('<i', image, address - base)[0]
    lua.globals().market_caller = MARKET_CALLER
    lua.execute('''
      package.path=root..'/?.lua;'..package.path
      core={AOBScan=function(pattern) return aob(pattern) or error('AOB not found') end,readByte=read_byte,readInteger=read_integer}
      context=require('native-context')
      local layout=require('native-layout')
      game=layout.resolve()
      for key,value in pairs(layout.resolveArmy(game)) do game[key]=value end
      for key,value in pairs(require('native-group-actions').resolve(game)) do game[key]=value end
      game.gameState=core.readInteger(context.find('market caller',market_caller)+19)
      for key,value in pairs(require('native-siege-bindings').resolve(game)) do game[key]=value end
      hunt=require('native-lord-hunt-bindings')
    ''')
    return lua


def refused(lua, image, offset, value):
    saved = bytes(image)
    image[offset:offset + len(value)] = value
    result = lua.execute('return (pcall(hunt.resolve, game))')
    image[:] = saved
    return result is False


def attack_cycle(lua, image, base, game):
    """The cycle as port/ai_attackwave.lua writes it, with slider value 7."""
    native = lua.execute('return hunt.attackCycle(game)')
    site, assign = game['wallSearchCall'], game['assignTargets']

    def target(call):
        return call + 5 + struct.unpack_from('<i', image, call - base + 1)[0]

    def rel(at, to):
        return struct.pack('<i', to - at - 5)

    hook = base + len(image)
    counter = hook + 64
    code = (b'\x8B\x1D' + struct.pack('<I', counter) + b'\x83\xFB\x04\x7D\x07\xE8' + rel(hook + 11, target(site))
            + b'\xEB\x11\x83\xFB\x06\x7D\x07\xE8' + rel(hook + 23, target(assign + 0x371))
            + b'\xEB\x05\xE8' + rel(hook + 30, target(assign + 0x329))
            + b'\x43\x83\xFB\x07\x7C\x02\x31\xDB\x89\x1D' + struct.pack('<I', counter)
            + b'\xE9' + rel(hook + 49, site + 5))
    saved = bytes(image)
    image.extend(code.ljust(68, b'\0'))
    image[site - base:site - base + 5] = b'\xE9' + rel(site, hook)
    cycle = lua.execute('return hunt.attackCycle(game)')
    image[:] = saved
    return native is None and tuple(cycle) == (counter, 7)


def check(identity):
    path = Path(identity['path']) if 'path' in identity else PROJECTS / identity['file']
    raw = path.read_bytes()
    assert hashlib.sha256(raw).hexdigest() == identity['sha256']
    pe = pefile.PE(data=raw)
    base = pe.OPTIONAL_HEADER.ImageBase
    image = bytearray(pe.get_memory_mapped_image())
    lua = runtime(image, base)
    lua.globals().mode_zero_twin = MODE_ZERO_TWIN
    lua.execute('''
      sites=hunt.resolve(game)
      for key,value in pairs(sites) do game[key]=value end
      local keep=game.keepBreachTest
      local twin=context.find('mode-0 keep test',mode_zero_twin)
      assert(core.readInteger(twin+17)==game.areaPathFinder and context.call(twin+21,'twin')==game.areaRoute)
      assert(twin-keep==-0x2E and core.readByte(keep+106)==0x6A and core.readByte(keep+107)==2)
      assert(game.keepWalkTest==twin-0x62)
    ''')
    game = lua.globals().game
    keep = game['keepBreachTest']
    path_site = game['tribePath']
    wall_owner = game['wallOwnerCheck']
    breach = game['breachLordMove']
    climb = re.search(CLIMB, bytes(image), re.S).start()
    checks = {
        'climbOperandChanged': refused(lua, image, climb + 10, struct.pack('<i', game['climbsTowers'] + 4)),
        'climbTableShifted': all(refused(lua, image, climb + 10, struct.pack('<i', game['climbsTowers'] + entries * 4))
                                 for entries in (12, 54, 55, 72)),
        'climbAmbiguous': refused(lua, image, climb + 0x400, bytes(image[climb:climb + 22])),
        'keepModeChanged': refused(lua, image, keep + 107 - base, b'\x00'),
        'areaOperandChanged': refused(lua, image, path_site + 51 - base, struct.pack('<i', game['areaMap'] + 2)),
        'wallLayerChanged': refused(lua, image, wall_owner + 21 - base, struct.pack('<i', game['tileWallOwner'] + 1)),
        'breachEndChanged': refused(lua, image, game['breachEnd'] - base, b'\x90'),
        'attackCycleRead': attack_cycle(lua, image, base, game),
    }
    assert all(checks.values()), checks
    return {'variant': path.parent.parent.name + '/' + path.name if 'file' in identity else path.name,
            'sha256': identity['sha256'][:8], 'tribePath': hex(path_site),
            'areaMap': hex(game['areaMap']), 'areaRoute': hex(game['areaRoute']),
            'areaPathFinder': hex(game['areaPathFinder']), 'keepBreachTest': hex(keep),
            'tileMap': hex(game['siegeTileMap']), 'tileLogic': hex(game['tileLogic']),
            'tileWallOwner': hex(game['tileWallOwner']), 'gameState': hex(game['gameState']),
            'players': hex(game['players']), 'breachLordMove': hex(breach),
            'keepWalkTest': hex(game['keepWalkTest']), 'climbsTowers': hex(game['climbsTowers']),
            'keepTestCalls': [hex(game['walkTestCalls'][i]) for i in (1, 2, 3)]
            + [hex(game['climbTestCalls'][i]) for i in (1, 2)],
            'assignTargets': hex(game['assignTargets']), 'refusals': checks}


if __name__ == '__main__':
    identities = json.loads(FIXTURES.read_text())
    identities += json.loads((FIXTURES.parent / 'official-patches/executable-matrix.json').read_text())
    print(json.dumps([check(identity) for identity in identities], indent=2))
