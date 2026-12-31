"""Exercise the production capture tone map and 16-bit PNG writer on a ramp."""
from pathlib import Path
import subprocess
ROOT=Path(__file__).resolve().parents[2]
def block(src, start):
    opening=src.index('{',start);depth=1;end=opening+1
    while depth:
        depth+=(src[end]=='{')-(src[end]=='}');end+=1
    return src[start:end]
def test_capture_ramp(tmp_path):
    src=(ROOT/'src/gles3_blackhole.c').read_text()
    writer=block(src,src.index('static int png16('))
    transform=block(src,src.index(' if(lin){'))
    code='''#include <png.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
static struct {float *acc;} g_cap;
static struct {int tonemap;} g_b;
static float sstep(float a,float b,float x){x=fmaxf(0,fminf(1,(x-a)/(b-a)));return x*x*(3-2*x);}
'''+writer+'''
int main(int argc,char **argv){
 const size_t np=4096;int lin=1;
 struct {float v[22],last_fade;} state={.last_fade=1},*s=&state;s->v[21]=1;
 g_cap.acc=malloc(np*3*sizeof(float));
 for(size_t i=0;i<np;i++)for(int c=0;c<3;c++)g_cap.acc[3*i+c]=.01f+.14f*i/(np-1);
'''+transform+'''
 assert(png16(argv[1],g_cap.acc,np,1)==0);
 FILE *f=fopen(argv[1],"rb");assert(f);
 png_structp p=png_create_read_struct(PNG_LIBPNG_VER_STRING,0,0,0);
 png_infop info=png_create_info_struct(p);png_init_io(p,f);png_read_info(p,info);
 assert(png_get_bit_depth(p,info)==16);
 unsigned char *row=malloc(np*6);png_read_row(p,row,0);
 int distinct=1,prev=(row[0]<<8)|row[1];
 for(size_t i=1;i<np;i++){int v=(row[6*i]<<8)|row[6*i+1];assert(v>=prev);distinct+=v!=prev;prev=v;}
 printf("production tone map/PNG ramp: %d distinct levels of 4096\\n",distinct);
 assert(distinct>3500);
 png_destroy_read_struct(&p,&info,0);fclose(f);free(row);free(g_cap.acc);return 0;
}
'''
    c=tmp_path/'ramp.c';c.write_text(code);exe=tmp_path/'ramp'
    subprocess.run(['cc',str(c),'-lpng','-lm','-o',str(exe)],check=True)
    subprocess.run([str(exe),str(tmp_path/'ramp.png')],check=True)
