#!/usr/bin/env python3
"""Package Smart FAS Preview 11 only after matching module metadata is supplied."""
import argparse, hashlib, json, struct, zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
ap = argparse.ArgumentParser()
ap.add_argument('--binary', required=True, type=Path)
ap.add_argument('--dex', required=True, type=Path)
ap.add_argument('--out', required=True, type=Path)
args = ap.parse_args()
out = args.out.resolve()
out.mkdir(parents=True, exist_ok=True)
b, dex = args.binary.read_bytes(), args.dex.read_bytes()
assert b[:6] == b'\x7fELF\x02\x01' and struct.unpack_from('<H', b, 18)[0] == 183
phoff, = struct.unpack_from('<Q', b, 32)
ents, n = struct.unpack_from('<HH', b, 54)
ph = [struct.unpack_from('<IIQQQQQQ', b, phoff+i*ents) for i in range(n)]
assert all(p[0] != 3 for p in ph) and all(p[7] >= 16384 for p in ph if p[0] == 1)
assert len(dex) < 65536 and dex[:8] == b'dex\n039\0' and b'Lsmartfas/notify/RootToast;' in dex
assert struct.unpack_from('<I', dex, 32)[0] == len(dex)
assert dex[12:32] == hashlib.sha1(dex[32:]).digest()
version = '0.11.0-preview11'
if not __debug__:
    raise SystemExit('Do not disable packaging checks')
if '\nversion=0.11.0-preview11\nversionCode=1011\n' not in (root/'module/module.prop').read_text(encoding='utf8'):
    raise SystemExit('P11 metadata not approved: no installable package generated')
name, source = f'SmartFAS-{version}-arm64.zip', f'SmartFAS-{version}-source.zip'
module = {p.relative_to(root/'module').as_posix(): p.read_bytes() for p in (root/'module').rglob('*') if p.is_file()}
module['bin/smartfas'], module['bin/fas-toast.dex'] = b, dex
assert not {'sepolicy.rule', 'system.prop', 'post-fs-data.sh', 'action.sh'} & module.keys()
assert f'\nversion={version}\nversionCode=1011\n'.encode() in module['module.prop']
assert all(x in b for x in (version.encode(),b'gear_changes',b'prime_policy',b'submit_fps',b'pid_output',b'hold_fps_lost',b'working_avg',b'adaptive_api',b'rescue_evaluated',b'guard_reason',b'worker_image',b'tracking_state',b'fast_releases',b'control_ready'))
assert all(x in module['webroot/index.html'] for x in (b'featureAssist',b'featureGear',b'featureQueue'))
assert b'\nid=ktwo_smartfas\n' in b'\n'+module['module.prop']
assert {'module.prop', 'service.sh', 'uninstall.sh', 'customize.sh', 'webroot/index.html', 'webroot/style.css', 'webroot/app.js', 'webroot/bridge.js', 'NOTICE.txt', 'LICENSE'} <= module.keys()
sha = lambda data: hashlib.sha256(data).hexdigest()
def put(target, files):
    with zipfile.ZipFile(target, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for filename, content in sorted(files.items()):
            i = zipfile.ZipInfo(filename, (2026,12,18,0,0,0))
            i.create_system = 3
            mode = 0o444 if filename == 'bin/fas-toast.dex' else 0o755 if filename.endswith('.sh') or filename in ('bin/smartfas','tools/package.py') else 0o644
            i.external_attr = (0o100000|mode)<<16
            z.writestr(i, content, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(target) as z:
        assert not z.testzip() and {k:z.read(k) for k in z.namelist()} == files
put(out/name, module)
dirs = ['module','native','tools','evidence','tests','refs','history','notify']
files = {}
for d in dirs:
    for p in (root/d).rglob('*'):
        r = p.relative_to(root)
        if p.is_file() and not any(x.startswith('.') or x=='__pycache__' for x in r.parts) and p.suffix not in {'.pyc','.o','.class','.jar','.dex'}:
            files[r.as_posix()] = p.read_bytes()
files.update({p:(root/p).read_bytes() for p in ('.gitignore','CMakeLists.txt','LICENSE','README.md','RESULTS.md','P11-VERIFY.sh')})
put(out/source, files)
meta = {'version':version,'artifacts':{n:{'bytes':(out/n).stat().st_size,'sha256':sha((out/n).read_bytes())} for n in (name,source)},
        'arm64_elf':{'bytes':len(b),'sha256':sha(b),'load_align':[hex(p[7]) for p in ph if p[0]==1]},
        'toast_dex':{'bytes':len(dex),'sha256':sha(dex),'mode':'0444'},'module_files':sorted(module)}
(out/'BUILD.json').write_text(json.dumps(meta,indent=2)+'\n')
print(json.dumps(meta,indent=2))
