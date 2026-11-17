#!/usr/bin/env python3
"""Production offscreen captures and human comparison, never cross-engine pixel error."""
import argparse, hashlib, json, os, subprocess
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
ROOT=Path(__file__).resolve().parents[2]
FLYBYS='auto orbit slow-orbit equatorial polar plunge slingshot drift sweep random director legacy probe'.split()
def capture(binary, out, options, size='960x540', samples=3, at=20, cwd=ROOT):
    env=dict(os.environ, NCZ_HARNESS_HEADLESS=size, NCZ_ALLOW_SOFTWARE='1', EGL_PLATFORM='surfaceless', NCZ_BLACKHOLE_CONFIG='/dev/null')
    cmd=[str(binary),f'--capture={out}',f'--capture-size={size}',f'--capture-supersample={samples}',f'--capture-at={at}','--seed=42','--telemetry=false','--plan-jitter=0',*options]
    p=subprocess.run(cmd,cwd=cwd,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=180)
    out.with_suffix('.log').write_bytes(p.stdout)
    if p.returncode: raise RuntimeError(f'capture failed ({p.returncode}): {out.with_suffix(".log")}')
    a=np.asarray(Image.open(out).convert('RGB'),dtype=float)/255
    if not np.isfinite(a).all() or a.max()<.05 or np.mean(a) < .0001:
        raise AssertionError(f'black/nonfinite capture: {out}')
    if b'nonfinite radiance' in p.stdout: raise AssertionError('nonfinite raw float framebuffer')
    return a

def main():
    p=argparse.ArgumentParser();p.add_argument('--binary',type=Path,default=ROOT/'build/blackhole_gles3');p.add_argument('--out',type=Path,default=ROOT/'evidence/parity');p.add_argument('--reference',type=Path,default=ROOT.parent/'bh-upstream-shots/upstream_gl-egl_t20.png');p.add_argument('--flybys-only',action='store_true');p.add_argument('--skip-flybys',action='store_true');p.add_argument('--samples',type=int,default=3);args=p.parse_args()
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=True);binary=args.binary.resolve();results={}
    for flyby in ([] if args.skip_flybys else FLYBYS):
        a=capture(binary,out/f'flyby-{flyby}.png',[f'--flyby={flyby}'],size='320x180',samples=1,at=0)
        results['flyby-'+flyby]={'mean':float(a.mean()),'max':float(a.max())}
    if not args.flybys_only:
        shots=[]
        for label,palette in [('classic','stylized'),('kipthorne','kipthorne'),('cygnus','cygnus')]:
            for setup,inc,distance in [('close-edge',10,21.25),('medium-20',20,30),('face-on',90,21.25)]:
                name=f'{label}-{setup}';opts=[f'--palette={palette}','--flyby=auto','--framing=close','--lens=2.5',f'--inclination={inc}',f'--distance-min={distance}']
                a=capture(binary,out/f'{name}.png',opts,samples=args.samples);shots.append((name,out/f'{name}.png'))
                results[name]={'mean':float(a.mean())}
        # Isolated geometry/sky fixture: foreground disk can legitimately cross the shadow.
        opts=['--disk-emission=0','--nebula=0','--lens=2.5','--inclination=10']
        sky=capture(binary,out/'sky.png',opts,samples=args.samples)
        capture(binary,out/'repeat.png',opts,samples=args.samples)
        assert (out/'sky.png').read_bytes()==(out/'repeat.png').read_bytes(),'fixed-seed nondeterminism'
        h,w=sky.shape[:2];lum=sky @ np.array([.2126,.7152,.0722]);yy,xx=np.mgrid[:h,:w]
        # Aim is bounded to 4% of height; this small central circle lies inside shadow.
        core=(xx-w/2)**2+(yy-h/2)**2<(h*.06)**2
        assert lum[core].max()<.01,'illuminated shadow interior'
        patch=lum[:h//5];stars=int(np.sum(patch>.03));assert stars>=20,f'too few sky star pixels: {stars}'
        # Ring on face-on disk image: compare an annulus just outside critical radius with empty core.
        disk=np.asarray(Image.open(out/'kipthorne-face-on.png').convert('RGB'),float)/255
        dl=disk @ np.array([.2126,.7152,.0722]);r=np.hypot(xx-w/2,yy-h/2)/h
        ring=float(np.quantile(dl[(r>.13)&(r<.22)],.95));assert ring>.1,'missing bright near-shadow image'
        results['numeric']={'shadow_max':float(lum[core].max()),'sky_lit_pixels':stars,'ring_p95':ring,'deterministic':True,'raw_float_finite':'checked by capture before PNG conversion'}
        tiles=[('upstream reference',args.reference),*shots];sheet=Image.new('RGB',(3*480,4*294))
        draw=ImageDraw.Draw(sheet)
        for i,(name,path) in enumerate(tiles):
            x=(i%3)*480;y=(i//3)*294;sheet.paste(Image.open(path).convert('RGB').resize((480,270)),(x,y+24));draw.text((x+8,y+5),name,fill='white')
        sheet.save(out/'contact-sheet.png')
    (out/'results.json').write_text(json.dumps(results,indent=2)+'\n');print(json.dumps(results,indent=2))
if __name__=='__main__':main()
