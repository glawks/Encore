# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 glawks
"""Generate the Oxanium ASCII glyph atlas (Encore's rematch prompt; from Expanded Quick Select); no TTF is shipped.
Run at build time. Cache verified upstream sources and their license notices.
"""
import argparse, hashlib, importlib, os, pathlib, subprocess, sys, urllib.request

FONTS = [
 ('oxanium','ofl/oxanium/Oxanium%5Bwght%5D.ttf','ead485c7bf517197db91ef657614ac37d8007775','38913c09407f12006ade3c8391bc3ad48fadc4ee'),
]
BASE='https://raw.githubusercontent.com/google/fonts/main/'

def blob_sha(data):
    return hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()

def fetch(cache, name, url, sha):
    path=cache/(sha+'-'+name)
    if path.exists() and blob_sha(path.read_bytes())==sha: return path
    with urllib.request.urlopen(BASE+url, timeout=15) as f: data=f.read(2_000_000)
    if blob_sha(data)!=sha: raise ValueError('Upstream source changed: '+url)
    path.write_bytes(data)
    return path

def pillow(cache):
    try: from PIL import Image, ImageFont, ImageDraw
    except ImportError:
        target=cache/'python-deps'
        target.mkdir(parents=True, exist_ok=True)
        sys.path.insert(0,str(target))
        importlib.invalidate_caches()
        try: from PIL import Image, ImageFont, ImageDraw
        except ImportError:
            print('Encore: installing Pillow into font build cache',flush=True)
            subprocess.run([sys.executable,'-m','pip','install','--disable-pip-version-check','--target',str(target),'Pillow==12.3.0'],check=True,timeout=90)
            sys.path_importer_cache.pop(str(target), None)
            importlib.invalidate_caches()
            from PIL import Image, ImageFont, ImageDraw
    return Image,ImageFont,ImageDraw

def generate(path, name, modules, variable):
    Image,ImageFont,ImageDraw=modules
    font=ImageFont.truetype(str(path),56)
    if variable: font.set_variation_by_axes([600])
    chars=[chr(i) for i in range(32,127)]
    boxes=[font.getbbox(c,anchor='ls') for c in chars]
    top=min(b[1] for b in boxes); bottom=max(b[3] for b in boxes)
    lineheight=bottom-top+2
    cellw=max(b[2]-b[0] for b in boxes)+4; cellh=max(b[3]-b[1] for b in boxes)+4
    W,H=cellw*16,cellh*6
    atlas=Image.new('L',(W,H)); draw=ImageDraw.Draw(atlas); metrics=[]
    for i,(c,b) in enumerate(zip(chars,boxes)):
        l,t,r,bt=b; w,h=r-l,bt-t; x=i%16*cellw+2; y=i//16*cellh+2
        if w and h: draw.text((x-l,y-t),c,font=font,fill=255,anchor='ls')
        metrics.append((x-1,y-1,w+2 if w and h else 0,h+2 if w and h else 0,l-1,t-top,float(font.getlength(c))))
    data=atlas.tobytes(); runs=[]; i=0
    while i<len(data):
        j=i+1
        while j<len(data) and data[j]==data[i] and j-i<255: j+=1
        runs.extend((j-i,data[i])); i=j
    out=[f'inline constexpr unsigned char {name}_pixels[] = {{']
    out.extend(','.join(map(str,runs[i:i+48]))+',' for i in range(0,len(runs),48))
    out.append('};');out.append(f'inline constexpr Glyph {name}_glyphs[] = {{')
    for x,y,w,h,l,t,a in metrics: out.append(f'{{{x},{y},{w},{h},{l},{t},{a:.5f}f}},')
    out.extend(['};',f'inline constexpr Atlas {name} = {{{W},{H},{lineheight},{name}_glyphs,{name}_pixels,sizeof({name}_pixels)}};'])
    return '\n'.join(out)

def main():
    p=argparse.ArgumentParser();p.add_argument('--output',required=True);p.add_argument('--local-test-font');p.add_argument('--cache');a=p.parse_args()
    out=pathlib.Path(a.output);out.parent.mkdir(parents=True,exist_ok=True)
    cache=pathlib.Path(a.cache or os.path.join(os.environ.get('LOCALAPPDATA',str(pathlib.Path.home()/'.cache')),'ForgeDock','nativeplus-font-cache'));cache.mkdir(parents=True,exist_ok=True)
    lines=['// Generated font raster data; do not edit.', 'namespace npfonts {'];licenses=[]
    modules=pillow(cache)
    for name,path,sha,license_sha in FONTS:
        try:
            if a.local_test_font: fontpath=pathlib.Path(a.local_test_font)
            else:
                fontpath=fetch(cache,name+'.ttf',path,sha)
                lic=fetch(cache,name+'-OFL.txt',path.rsplit('/',1)[0]+'/OFL.txt',license_sha)
                licenses.append((name,lic.read_bytes()))
            lines.append(generate(fontpath,name,modules,name=='oxanium' and not a.local_test_font));print('Encore font atlas ready: '+name)
        except Exception as e:
            raise RuntimeError('Oxanium atlas generation failed: '+str(e)) from e
    lines.append('}');out.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    for name,notice in licenses: (out.parent/(name+'-OFL.txt')).write_bytes(notice)
if __name__=='__main__': main()
