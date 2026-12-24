#!/usr/bin/env python3
"""Compile production ES shaders translated to GLSL 330 on desktop EGL."""
import importlib.util,ast,re,sys
from pathlib import Path
from galaxy_shader import galaxy_shader
r=Path(__file__).resolve().parents[2];s=importlib.util.spec_from_file_location('egl',r/'tools/jet-validation/jet_outward_proof.py');e=importlib.util.module_from_spec(s);s.loader.exec_module(e)
sys.path.insert(0,str(r/'tools'))
from bh_zoom_variants import ZOOM_VARIANTS
e.EGL_OPENGL_ES_API=0x30A2;e.EGL_OPENGL_ES3_BIT=8
try:
 g=e.Gl(gl_lib='libGL.so.1')
except e.GlError as error:
 print(error)
 raise SystemExit(77)
g.bind_all();print(g.info())
def desktop(s):
 s=s.replace('#version 300 es','#version 330 core')
 return re.sub(r'precision\s+(?:lowp|mediump|highp)\s+\w+\s*;','',s)
for name in ['bh_sky_bake.h','blackhole_galaxy.h']:
 text=(galaxy_shader(r) if name=='blackhole_galaxy.h' else
       ''.join(ast.literal_eval(v) for v in re.findall(r'"(?:[^"\\]|\\.)*"',(r/'src'/name).read_text())))
 g.compile(desktop(text),e.GL_FRAGMENT_SHADER,name);print(name,'PASS')
text=desktop((r/'vendor/blackhole/blackhole.frag').read_text());first,rest=text.split('\n',1)
for scene in range(7):
 for light in [0,1]:
  g.compile(first+f'\n#define BH_SCENE {scene}\n#define BH_LIGHT {light}\n'+rest,e.GL_FRAGMENT_SHADER,f'scene{scene}-{light}')
  print(scene,light,'PASS')
for name,flags in ZOOM_VARIANTS.items():
 if not flags:continue  # scene 4, light 0 above
 extra=''.join(f'#define {flag} 1\n' for flag in flags)
 g.compile(first+'\n#define BH_SCENE 4\n#define BH_LIGHT 0\n'+extra+rest,e.GL_FRAGMENT_SHADER,name)
 print(name,'PASS')
g.close()
