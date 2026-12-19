from pathlib import Path
root=Path(__file__).resolve().parents[1]
import argparse
import hashlib
import json
from collections import defaultdict
parser=argparse.ArgumentParser()
parser.add_argument('--output', type=Path, required=True, help='Generate only the native C++ partitions for a CMake build')
args=parser.parse_args()
build=root/'out/build/release'
dest=args.output or build/'native'
dest.mkdir(exist_ok=True,parents=True)
def write(p,s):
    if not p.exists() or p.read_text()!=s:p.write_text(s)
# Two inlined engine calls do not use the ordinary mesh callbacks. Only
# transform the verified European call sites in the isolated native build.
# F9420 flushes materials before branching. The first path uses the
# caller's 28-byte vertices, the other binds the adjusted stream via F1460.
edits=defaultdict(list)
def replace_f9420_draws(text):
    start = text.index('X86_FUNC(__imp__sub_000F9420)')
    end = text.index('X86_WEAK_FUNC(sub_000F9420,', start)
    fn = text[start:end]
    up = '''	// 000F9451 push 0x1C
	{ uint32_t v = (uint32_t)(0x1Cu); X86_PUSH32(v); }
	// 000F9453 push ecx
	{ uint32_t v = (uint32_t)(ctx.ecx); X86_PUSH32(v); }
	// 000F9454 mov ecx, [eax*4+0x2CA378]
	{ uint32_t ea = (uint32_t)(ctx.eax * 4u + 0x2CA378u); ctx.ecx = (uint32_t)(X86_MEM32(ea)); }
	// 000F945B push edx
	{ uint32_t v = (uint32_t)(ctx.edx); X86_PUSH32(v); }
	// 000F945C push ecx
	{ uint32_t v = (uint32_t)(ctx.ecx); X86_PUSH32(v); }
	// 000F945D call 0x00219400
	X86_PUSH32(0xF9462u); sub_00219400(ctx, base);
'''
    stream = '''	// 000F9503 push edi
	{ uint32_t v = (uint32_t)(ctx.edi); X86_PUSH32(v); }
	// 000F9504 push 0x00
	{ uint32_t v = (uint32_t)(0x0u); X86_PUSH32(v); }
	// 000F9506 push eax
	{ uint32_t v = (uint32_t)(ctx.eax); X86_PUSH32(v); }
	// 000F9507 call 0x002196B0
	X86_PUSH32(0xF950Cu); sub_002196B0(ctx, base);
'''
    if fn.count(up) != 1 or fn.count(stream) != 1:
        raise ValueError('Unexpected European F9420 draw instructions')
    edits[22].append((start+fn.index(up),len(up),'''    {
        const uint32_t vertices = ctx.ecx;
        ctx.ecx = X86_MEM32(ctx.eax * 4u + 0x2CA378u);
        d3d::SubmitBurnoutMesh(ctx.ecx, 0, ctx.edx, 0, vertices, 28);
        ctx.eax = 0;
    }
'''))
    edits[22].append((start+fn.index(stream),len(stream),'''    d3d::SubmitBurnoutMesh(ctx.eax, 0, ctx.edi, 0, 0, 0);
    ctx.eax = 0;
'''))

include='#include "x86_recomp_shared.h"'
headers=defaultdict(str)
for part,start,stop,body in [
 (22,'000F9657 push edx','000F9666 pop edi','''    {
        const uint32_t indices = ctx.edx;
        ctx.edx = X86_MEM32(ctx.ecx * 4u + 0x2CA378u);
        d3d::SubmitBurnoutMesh(ctx.edx, 0, ctx.eax, indices, 0, 0);
        ctx.eax = 0;
    }
'''),
 (23,'001065F0 push ecx','001065F8 mov eax','''    d3d::SubmitBurnoutMesh(ctx.eax, 0, ctx.edx, ctx.ecx, 0, 0);
    ctx.eax = 0;
''')]:
    name=f'x86_recomp.{part}.cpp'
    s=(root/'generated/game'/name).read_text()
    a=s.index('\t// '+start)
    b=s.index('\t// '+stop,a)
    if s[a:b].count('X86_PUSH32(')!=4 or s[a:b].count('sub_00219750(ctx, base);')!=1:
        raise ValueError(f'Unexpected indexed draw in {name}')
    header='''namespace d3d {
X86_HOST_API void SubmitBurnoutMesh(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
}
'''
    edits[part].append((a,b-a,body))
    if part == 22:
        replace_f9420_draws(s)
    headers[part]='\n'+header
# Mirror the European game's inlined state stores at their point of origin.
# Leave the original store intact because the title also reads the tables.
import re
sites={16:1,22:26,23:28,54:8,55:10}
pattern=re.compile(r'(\{ uint32_t ea = \(uint32_t\)\([^;\n]*?0x(225[0-9A-F]{3})u\); X86_MEM32\(ea\) = \(uint32_t\)\(([^;]+)\);) \}')
# CMake and the first-run compiler share these edits. Ship only offsets,
# fingerprints and replacement code, never the translated game partitions.
plan=[]
def digest(text):
    return hashlib.sha1(text.encode('ascii')).hexdigest()
for part,expected in sites.items():
    name=f'x86_recomp.{part}.cpp'
    original=(root/'generated/game'/name).read_text(encoding="ascii")
    count=0
    for m in pattern.finditer(original):
        va=int(m[2],16)
        if not (0x225220<=va<0x225420 and (va-0x225220)%128<88 or 0x225590<=va<0x225640
                or (part==54 and va==0x225420 and 'ctx.esi * 4u' in m[1])):
            continue
        edits[part].append((m.end(1),0,' d3d::MirrorBurnoutState(ea, X86_MEM32(ea));'))
        count+=1
    if count!=expected: raise ValueError(f'Unexpected state stores in {name}')
    if not original.startswith(include): raise ValueError(f'Missing header in {name}')
    declarations='\nnamespace d3d { X86_HOST_API void MirrorBurnoutState(uint32_t, uint32_t); }'+headers[part]
    edits[part].append((len(include),0,declarations))
    entries=sorted(edits[part],reverse=True)
    text=original
    limit=len(original)
    for offset,removed,insert in entries:
        if offset+removed>limit: raise ValueError(f'Overlapping transformations in {name}')
        text=text[:offset]+insert+text[offset+removed:]
        limit=offset
    if args.output:
        marker=f'BO2Native_{part}_{digest(text)}'
        symbol=f'\nextern "C" __declspec(dllexport) void {marker}() {{}}\n'
        entries.insert(0,(len(original),0,symbol))
        text+=symbol
        rows=',\n'.join(f'    {{{at},{n},{json.dumps(code)}}}' for at,n,code in entries)
        plan.append(f'{{{part},"{digest(original)}","{digest(text)}","{marker}",{{\n{rows}\n}}}},\n')
    write(dest/name,text)
if args.output:
    write(dest/'bo2_geometry.inc',''.join(plan))
