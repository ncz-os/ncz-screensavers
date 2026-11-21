#!/usr/bin/env python3
"""Isolated production GLSL tests and Planckian proxy LUT experiment on local EGL."""
import ast, ctypes as C, importlib.util, json, re, time
from pathlib import Path
import numpy as np
ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('egl',ROOT/'tools/jet-validation/jet_outward_proof.py');egl=importlib.util.module_from_spec(spec);spec.loader.exec_module(egl)
VS='#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(2.*p-1.,0,1);}'
class GPU:
 def __init__(self):
  self.ctx=egl.Gl();self.g=self.ctx.gl;self.ctx.bind_all();g=self.g
  for name,args in {'glGenTextures':[C.c_int,C.POINTER(C.c_uint)],'glBindTexture':[C.c_uint,C.c_uint],'glActiveTexture':[C.c_uint],'glTexImage2D':[C.c_uint,C.c_int,C.c_int,C.c_int,C.c_int,C.c_int,C.c_uint,C.c_uint,C.c_void_p],'glTexParameteri':[C.c_uint,C.c_uint,C.c_int],'glUniform1i':[C.c_int,C.c_int],'glFinish':[]}.items():
   f=getattr(g,name);f.argtypes=args;f.restype=None
  g.glRenderbufferStorage(egl.GL_RENDERBUFFER,0x8814,256,256) # RGBA32F output
  self.v=self.ctx.compile(VS,egl.GL_VERTEX_SHADER,'fullscreen')
 def program(self,src):return self.ctx.link(self.v,self.ctx.compile(src,egl.GL_FRAGMENT_SHADER,'evaluation'))
 def texture(self,data,unit):
  data=np.ascontiguousarray(data,dtype=np.float32);h,w,_=data.shape;t=C.c_uint();g=self.g;g.glGenTextures(1,C.byref(t));g.glActiveTexture(0x84C0+unit);g.glBindTexture(0x0DE1,t.value);g.glTexImage2D(0x0DE1,0,0x881A,w,h,0,0x1908,0x1406,data.ctypes.data)
  for key,value in [(0x2801,0x2601),(0x2800,0x2601),(0x2802,0x812F),(0x2803,0x812F)]:g.glTexParameteri(0x0DE1,key,value)
  return t
 def draw(self):
  self.g.glDrawArrays(4,0,3);a=np.empty((256,256,4),np.float32);self.g.glReadPixels(0,0,256,256,0x1908,0x1406,a.ctypes.data);self.ctx.check('draw/read');assert np.isfinite(a).all();return a
 def loc(self,p,n):return self.g.glGetUniformLocation(p,n.encode())

def taa_test(gpu):
 text=(ROOT/'src/bh_taa.h').read_text();src=''.join(ast.literal_eval(x) for x in re.findall(r'"(?:[^"\\]|\\.)*"',text))
 p=gpu.program(src);g=gpu.g;g.glUniform1i(gpu.loc(p,'currentFrame'),0);g.glUniform1i(gpu.loc(p,'historyFrame'),1);g.glUniform2f(gpu.loc(p,'size'),256,256);g.glUniform2f(gpu.loc(p,'jitterDelta'),0,0)
 current=np.zeros((256,256,4),np.float32);current[:,:,3]=1;current[100:140,110:150,:3]=.8
 history=np.ones_like(current);gpu.texture(current,0);gpu.texture(history,1)
 g.glUniform1f(gpu.loc(p,'valid'),0);reset=gpu.draw();assert np.max(abs(reset-current))<.001
 g.glUniform1f(gpu.loc(p,'valid'),1);clipped=gpu.draw();assert clipped[20:80,20:80,:3].max()<1e-5,'ghost on empty background';assert clipped[110:130,120:140,:3].min()>.79
 # Translated bright object: disoccluded pixels must not leave a trailing copy.
 history[:,:,:3]=0;history[100:140,106:146,:3]=.8;gpu.texture(history,1);moved=gpu.draw();assert moved[105:135,106:109,:3].max()<.001
 return {'reset_max_error':float(np.max(abs(reset-current))),'disocclusion_max':float(moved[105:135,106:109,:3].max())}

def profile_test(gpu):
 text=(ROOT/'vendor/blackhole/blackhole.frag').read_text();fn=text[text.index('float pageThorneFlux'):text.index('vec3 disk_color')]
 p=gpu.program('#version 300 es\nprecision highp float;out vec4 color;const float u_isco=3.;'+fn+'void main(){float r=3.+(gl_FragCoord.x-.5)*.1;color=vec4(pageThorneFlux(r));}')
 a=gpu.draw()[0,:,0];assert a[0]==0
 # Independent quadrature of (E-Omega L) dL/dx = (x*x-6)/(x*x-3).
 ref=[]
 for r in 3+np.arange(256)*.1:
  x=np.sqrt(2*r);z=np.linspace(np.sqrt(6),x,4097);integral=np.trapezoid((z*z-6)/(z*z-3),z) if hasattr(np,'trapezoid') else np.trapz((z*z-6)/(z*z-3),z)
  ref.append(integral/(x**5*(x*x-3))/.0001146)
 err=float(np.max(abs(a-ref)));assert err<2e-5,(err,a[0]);return {'quadrature_max_abs_error':err,'isco_flux':float(a[0])}

def lut_eval(gpu):
 text=(ROOT/'vendor/blackhole/blackhole.frag').read_text();fn=text[text.index('vec3 blackbodyRGB'):text.index('float g_hit')]
 prefix='#version 300 es\nprecision highp float;out vec4 color;uniform float offset;'+fn
 temp='float T=1000.+39000.*fract((gl_FragCoord.x+256.*gl_FragCoord.y)/65536.+offset);'
 analytic=gpu.program(prefix+'void main(){'+temp+'color=vec4(blackbodyRGB(T),1);}')
 reference=gpu.draw()
 # Evaluate the exact existing GLSL at the 1024 LUT knots (not a CPU rewrite).
 generator=gpu.program(prefix+'void main(){float k=mod(gl_FragCoord.x-.5+256.*floor(gl_FragCoord.y),1024.);color=vec4(blackbodyRGB(1000.+39000.*k/1023.),1);}')
 knots=gpu.draw().reshape(-1,4)[:1024].reshape(1,1024,4);gpu.texture(knots,0)
 lut=gpu.program('#version 300 es\nprecision highp float;out vec4 color;uniform sampler2D lut;uniform float offset;void main(){'+temp+'float x=(T-1000.)/39000.;color=texture(lut,vec2((x*1023.+.5)/1024.,.5));}')
 gpu.g.glUniform1i(gpu.loc(lut,'lut'),0);result=gpu.draw();error=float(np.max(abs(result[:,:,:3]-reference[:,:,:3])))
 timings={}
 for label,p in [('analytic',analytic),('lut',lut)]:
  gpu.g.glUseProgram(p)
  for i in range(5):gpu.g.glDrawArrays(4,0,3)
  gpu.g.glFinish();samples=[]
  for i in range(30):
   gpu.g.glUniform1f(gpu.loc(p,'offset'),i*.001);start=time.perf_counter();gpu.g.glDrawArrays(4,0,3);gpu.g.glFinish();samples.append((time.perf_counter()-start)*1000)
  timings[label]=float(np.median(samples))
 return {'renderer':gpu.ctx.info(),'max_rgb_error':error,'bound':.005,'median_ms_256x256':timings,'adopted':False,'reason':('RGB error exceeds 0.005; ' if error>.005 else 'RGB error within 0.005; ')+'Mali timing also unmeasured. Retain analytic.'}
if __name__=='__main__':
 gpu=GPU()
 try:print(json.dumps({'taa':taa_test(gpu),'profile':profile_test(gpu),'lut':lut_eval(gpu)},indent=2))
 finally:gpu.ctx.close()
