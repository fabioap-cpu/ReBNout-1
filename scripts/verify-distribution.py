import argparse, hashlib, json, re, struct, subprocess, zipfile
from pathlib import Path, PurePosixPath
p=argparse.ArgumentParser(description='Audit the exact tracked source files or a runtime release.')
p.add_argument('path',type=Path)
p.add_argument('--kind',choices=['source','release'],required=True)
a=p.parse_args()
forbidden_parts={'generated','hdd','logs','crashdumps','analysis','checkpoints','_deps','work'}
forbidden_ext={'.xbe','.iso','.bik','.rws','.bsp','.dff','.txd','.rw','.pak','.viv','.big','.bh','.mad','.ast','.xbx','.xpr','.xwb','.xsb','.dmp','.obj','.o','.pdb','.map'}
errors=[]
def host_has_icon(data):
    if data[:2]!=b'MZ':raise ValueError('Host is not a PE executable')
    pe=struct.unpack_from('<I',data,0x3c)[0]
    if data[pe:pe+4]!=b'PE'+bytes(2):raise ValueError('Invalid PE signature')
    count=struct.unpack_from('<H',data,pe+6)[0]
    optional_size=struct.unpack_from('<H',data,pe+20)[0]
    optional=pe+24
    magic=struct.unpack_from('<H',data,optional)[0]
    directories=optional+(112 if magic==0x20b else 96)
    resource=struct.unpack_from('<I',data,directories+16)[0]
    if not resource:return False
    sections=optional+optional_size
    for i in range(count):
        at=sections+i*40
        virtual_size,va,raw_size,raw=struct.unpack_from('<4I',data,at+8)
        if va<=resource<va+max(virtual_size,raw_size):
            base=raw+resource-va
            named,ids=struct.unpack_from('<HH',data,base+12)
            for j in range(named+ids):
                identifier=struct.unpack_from('<I',data,base+16+j*8)[0]
                if identifier in (3,14):return True
            return False
    raise ValueError('Resource directory could not be inspected')
if a.path.is_file():
    with zipfile.ZipFile(a.path) as z:
        entries=[(n,z.read(n)) for n in z.namelist() if not n.endswith('/')]
elif a.kind=='source':
    listed=subprocess.run(['git','-C',str(a.path),'ls-files','-z'],capture_output=True,check=True)
    names=[n for n in listed.stdout.decode('utf-8').split(chr(0)) if n]
    entries=[(n,(a.path/n).read_bytes()) for n in names]
else:
    entries=[(f.relative_to(a.path).as_posix(),f.read_bytes()) for f in a.path.rglob('*') if f.is_file()]
if not entries:raise SystemExit('No files were audited; refusing an empty audit.')
for name,data in entries:
    path=PurePosixPath(name.replace(chr(92),'/'))
    parts=[x.lower() for x in path.parts]
    suffix=path.suffix.lower()
    if path.is_absolute() or '..' in path.parts:errors.append(name+': unsafe path')
    if any(x in forbidden_parts for x in parts):errors.append(name+': forbidden directory')
    if suffix in forbidden_ext:errors.append(name+': game or development artifact')
    if path.name.lower()=='burnout2.dll':errors.append(name+': compiled game code')
    if a.kind=='release' and name=='Burnout2.exe' and host_has_icon(data):errors.append(name+': host contains an embedded icon; rebuild before packaging to exclude game-derived title images')
    if 'assets' in parts and not(a.kind=='release' and name=='assets/LEIA-ME.txt'):errors.append(name+': assets are not allowed')
    if a.kind=='source' and suffix in {'.exe','.dll','.lib','.zip'}:errors.append(name+': binary not allowed in source')
    if a.kind=='source' and any(x in parts for x in ('third_party','.cache','dist','out','build')):errors.append(name+': downloaded or generated content')
    if a.kind=='release' and suffix=='.cpp':errors.append(name+': unexpected generated/source C++')
    if suffix in {'.py','.ps1','.bat','.md','.txt','.toml','.cmake','.cpp','.h'}:
        normalized=data.decode('utf-8',errors='ignore').replace(chr(92),'/')
        if re.search(r'(?i)[a-z]:/Users/[^/\r\n]+',normalized):errors.append(name+': private user directory')
if a.kind=='release':
    names={n for n,_ in entries}
    for needed in ['Burnout2.exe','dxcompiler.dll','dxil.dll','compiler/clang.exe','compiler/lld-link.exe','compiler/xbe_recomp.exe','compiler/Burnout2.lib','compiler/config/game.toml','settings.toml','LICENSE.txt','NOTICE.md']:
        if needed not in names:errors.append(needed+': required file missing')
print(json.dumps(dict(kind=a.kind,files=len(entries),bytes=sum(len(b) for _,b in entries),errors=errors),indent=2))
if errors:raise SystemExit(1)