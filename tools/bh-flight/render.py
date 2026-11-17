#!/usr/bin/env python3
"""Capture production flight clips, six-frame sheets, and CPU motion evidence."""
import argparse,csv,json,os,shutil,subprocess,time
from pathlib import Path
from PIL import Image,ImageDraw
import numpy as np
ROOT=Path(__file__).resolve().parents[2]
SHOTS=['dread','edge','wall','look-up','plunge','reveal','flyby']
def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--binary',type=Path,default=ROOT/'build/blackhole_gles3')
    ap.add_argument('--out',type=Path,default=ROOT/'evidence/pass4-flight')
    ap.add_argument('--fps',type=float,default=24);ap.add_argument('--seconds',type=float,default=8)
    ap.add_argument('--size',default='640x360');ap.add_argument('--samples',type=int,default=1)
    ap.add_argument('--at',type=float,default=25)
    args=ap.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    metrics=out/'metrics';subprocess.run(['cc','-O2','-I'+str(ROOT/'src'),str(ROOT/'tests/test_blackhole_flight.c'),'-lm','-o',str(metrics)],check=True)
    env=dict(os.environ,NCZ_HARNESS_HEADLESS=args.size,NCZ_ALLOW_SOFTWARE='1',EGL_PLATFORM='surfaceless',NCZ_BLACKHOLE_CONFIG='/dev/null')
    clips=[('legacy-orbit',42,-1,['--flightcam=off','--flyby=orbit'])]
    clips += [(f'flight-seed-{seed}',seed,-1,['--flightcam=on']) for seed in [7,42,137]]
    clips += [(shot,42,i,[f'--flight-shot={shot}']) for i,shot in enumerate(SHOTS)]
    results={}
    for name,seed,shot,opts in clips:
        directory=out/name;directory.mkdir(exist_ok=True)
        n=max(6,round(args.seconds*args.fps))
        cmd=[str(args.binary.resolve()),f'--capture={directory}/frame-%04d.png',f'--capture-size={args.size}',f'--capture-at={args.at}',f'--capture-frames={n}',f'--capture-fps={args.fps}',f'--capture-supersample={args.samples}',f'--seed={seed}','--taa=off','--telemetry=false','--palette=kipthorne',*opts]
        t=time.monotonic();p=subprocess.run(cmd,cwd=ROOT,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=1800)
        (directory/'capture.log').write_bytes(p.stdout)
        if p.returncode:raise RuntimeError(f'{name}: capture failed: see capture.log')
        elapsed=time.monotonic()-t
        paths=sorted(directory.glob('frame-*.png'));assert len(paths)==n
        lumas=[]
        for path in paths:
            a=np.asarray(Image.open(path).convert('RGB'),float)/255
            assert np.isfinite(a).all() and a.max()>.05 and a.mean()>.0001,f'black/empty frame {path}'
            lumas.append(float(a.mean()))
        w,h=Image.open(paths[0]).size;sheet=Image.new('RGB',(3*w,2*(h+24)));draw=ImageDraw.Draw(sheet)
        for j,k in enumerate(np.linspace(0,n-1,6).astype(int)):
            x=j%3*w;y=j//3*(h+24);sheet.paste(Image.open(paths[k]).convert('RGB'),(x,y+24));draw.text((x+5,y+5),f'{name} t={args.at+k/args.fps:.2f}',fill='white')
        sheet.save(directory/'contact-sheet.png')
        if shutil.which('ffmpeg'):
            subprocess.run(['ffmpeg','-y','-loglevel','error','-framerate',str(args.fps),'-i',str(directory/'frame-%04d.png'),'-c:v','libx264','-pix_fmt','yuv420p',str(directory/'clip.mp4')],check=True)
        if name!='legacy-orbit':
            p=subprocess.run([str(metrics),str(args.at+args.seconds),str(shot),'-1',str(seed)],capture_output=True,check=True)
            (directory/'motion.csv').write_bytes(p.stdout);(directory/'bounds.txt').write_bytes(p.stderr)
            print(name,p.stderr.decode().strip(),flush=True)
        results[name]={'frames':n,'fps':args.fps,'samples':args.samples,'wall_seconds_including_startup_and_PNG':elapsed,'min_mean_luma':min(lumas),'legacy_metrics':'not instrumented' if name=='legacy-orbit' else None}
        (out/'results.json').write_text(json.dumps(results,indent=2)+'\n')
        print(name,'capture PASS',flush=True)
if __name__=='__main__':main()
