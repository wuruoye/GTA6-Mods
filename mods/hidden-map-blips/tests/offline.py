"""只在临时目录中编译测试；不运行游戏，不读写存档。"""
from pathlib import Path
import hashlib, subprocess, shutil
from tempfile import TemporaryDirectory

import sys
case=sys.argv[1] if len(sys.argv)>1 else 'baseline'
assert case in {'baseline','0','1','2','3','negative'}
extra=[] if case=='baseline' else ["/DHMB_VEHICLE_MODE="+("3" if case=='negative' else case)]
if case=='3':extra.append("/DHMB_EMPTY_VEHICLE_OFFLINE_TEST=1")
here = Path(__file__).resolve().parent
root = here.parent
src = root / 'src'
blip = (src / 'hidden_map_blips.cpp').read_text(encoding='utf8')

assert __debug__
assert hashlib.sha256((src / 'vehicle_policy.hpp').read_bytes()).hexdigest() == 'a6e8100c3ba4811c30f78896d6799eb64cb3aed2279025ac978265a339842b87'
assert hashlib.sha256((src / 'native_points.inc').read_bytes()).hexdigest() == '6a5a080485d9d05d567ca0b4548a7bde80f8efdfcdf9fadb3d4f8a8344670542'
assert hashlib.sha256((src / 'native_guides.inc').read_bytes()).hexdigest() == 'a9946aa643c8b1f6e0aaac16deff306fcde36323ba5bc8ecf7bd0b3956dbed74'
assert hashlib.sha256((src / 'catalog_index.inc').read_bytes()).hexdigest() == 'f84a1d24e61f6d0e3b6e045f3e29c85312ee5aa7dde6b375160dff53410d2e74'

# Pure-native zero-menu invariants: zero F1/F4 menu, zero hotkeys/gamepad, zero UNLOCK_IS_UNLOCKED, zero temp guns, zero community data.
for removed in (
    'wuruoye_hub.h', 'wuruoye_hub_register_tab', 'keyboardHandlerRegister', 'onHubKey',
    'menu_create', 'add_toggle', 'add_action', 'sampleGamepad', 'joyGetPosEx', 'XInputGetState',
    'UNLOCK_IS_UNLOCKED', 'UNLOCK_IS_VISIBLE', 'WorldGun', 'WorldMelee', 'shop_reference.inc',
    'teleportPoiJob', 'drawGta6FocusCard', 'ownedManual', 'kMaxBlipsHardCap',
    'SET_MINIMAP_FOW', 'RESET_MINIMAP_FOW', 'DISABLE_CONTROL_ACTION(', 'SetWindowsHook',
    'collectible_card', '收藏卡', 'Card #', 'BLOODSMITH', '0x133604F0u', '0x9ADA7CC9',
    'GuideKind::Estimate', '社区', '约点', '[约]', 'hidden_pois.tsv', 'locations.json', 'MANHUNT', 'HYDEISLAND',
):
    for f_text in (blip, *((src / f).read_text(encoding='utf8') for f in ('catalog_index.inc', 'native_points.inc', 'native_guides.inc', 'vehicle_policy.hpp'))):
        assert removed not in f_text, f'Forbidden token found: {removed}'

assert 'HUD::SET_BLIP_SPRITE(h, joaat(cm.blipIcon), FALSE)' in blip
assert 'COLLECTABLE::_COLLECTABLE_GET_NUM_FOUND(key)' in blip
assert '0x84F88E65F88D0782ull' in blip
assert 'includeDisabled' in blip and '_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(invIds[i], p.sourceKey, FALSE)' in blip
assert '_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(invIds[i], p.sourceKey, TRUE)' not in blip

def part(first, until):
    i = blip.index(first)
    return blip[i:blip.index(until, i + len(first))]

assert 'g_pois' not in part('DWORD WINAPI pauseHoverThreadProc', 'void startPause')

with TemporaryDirectory(prefix='hmb-v4-synthetic-') as tmp:
    out = Path(tmp)
    for fn in ('native_points.inc', 'native_guides.inc', 'catalog_index.inc', 'vehicle_policy.hpp'):
        shutil.copyfile(src / fn, out / fn)
    lines = []
    for line in (here / ('map_cases.cpp.in' if case=='baseline' else 'vehicle_cases.cpp.in')).read_text(encoding='utf8').splitlines(keepends=True):
        if line.startswith('// @extract '):
            a, b = line.strip()[12:].split(' || ')
            if blip.count(a) != 1:
                raise RuntimeError('Ambiguous extraction marker: ' + a)
            lines.append(part(a, b) + '\n')
        else:
            lines.append(line)
    cpp = out / 'map_cases.cpp'
    cpp.write_text(''.join(lines), encoding='utf8')
    exe = out / 'map_cases.exe'
    result=subprocess.run(
        ['cl', '/nologo', '/std:c++17', '/EHsc', '/W4', '/WX', '/MT', '/utf-8', '/UNDEBUG', *extra, str(cpp), '/Fe:' + str(exe)],
        cwd=out,
        check=False,capture_output=True,
    )
    if case=='negative':
        assert result.returncode and b'Empty strict list' in result.stdout+result.stderr
        print('PASS: empty strict production blocked by compile-time guard')
        sys.exit(0)
    if result.returncode:
        print((result.stdout+result.stderr).decode('utf8',errors='replace'))
        sys.exit(result.returncode)
    subprocess.run([str(exe)], cwd=out, check=True)
    import time
    for retry in range(20):
        try: exe.unlink();break
        except PermissionError: time.sleep(0.2)
    else: raise RuntimeError('Temp file still in use')

print('PASS: v4.3.2-no-cards offline tests')
