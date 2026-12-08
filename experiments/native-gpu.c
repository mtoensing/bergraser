/* Experimental authoritative native raster: defer ordered, isolated opaque
 * polygons; compute exact PS1 integer raster in native pixels before any
 * guest observation. If a batch is too small or GPU fails, replay on CPU. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <GLES3/gl31.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "live-gpu.h"

enum {MAX_BATCH=1800, TILE_W=64,TILE_H=32,TILES=TILE_W*TILE_H,MAX_INDEX=131072};
int rr_native_active, rr_native_replaying, rr_native_count;
u16 rr_native_replay_owner;
extern u16 VRAM[1024*512];
extern unsigned long long g_pixels;
extern unsigned long tex_empty,tex_full;
static struct rr_native_triangle commands[MAX_BATCH];
static unsigned pending[32*16], reads[32*16];
static unsigned heads[TILES+1], next[TILES], indices[MAX_INDEX];
static int material[MAX_BATCH*32];
static GLuint compute, table[4], vram_tex;
static GLuint fragment_program, fragment_fbo, fragment_color;
static int use_fragment,use_parallel;
static u8 fragment_copy[1024*512*4];
static u32 fragment_stats[64*32*8*2];
static int left=1024, top=512, right, bottom;
static int report, min_batch=96;
static u32 mapped_copy[1024*512*4];
static unsigned stat_gpu, stat_cpu, stat_batches, stat_fallback;
static uint64_t stat_tiles;
static double stat_gpu_ms;

static const char *shader_src =
    "#version 310 es\n"
    "precision highp int;"
    "layout(local_size_x=8,local_size_y=8) in;"
    "layout(std430,binding=0) readonly buffer materials { int material[]; };"
    "layout(std430,binding=1) readonly buffer OffsetTable { uint offsets[]; };"
    "layout(std430,binding=2) readonly buffer IndexTable { uint indices[]; };"
    "layout(std430,binding=3) writeonly buffer PixelResults { uvec4 pixels[]; };"
    "uniform ivec2 origin,shape; uniform highp usampler2D memory_map;"
    "uint word(ivec2 xy){return texelFetch(memory_map,xy&ivec2(1023,511),0).r;}"
    "int cross2(ivec2 a,ivec2 b,ivec2 q){return (b.x-a.x)*(q.y-a.y)-(b.y-a.y)*(q.x-a.x);}"
    "void main(){ivec2 cell=ivec2(gl_GlobalInvocationID.xy);"
    "if(any(greaterThanEqual(cell,shape)))return;"
    "ivec2 xy=origin+cell; int tile=((xy.y>>4)*64)+(xy.x>>4);"
    "uint color=0u, owner=0u, full=0u, empty=0u;"
    "for(uint j=offsets[tile];j<offsets[tile+1];j++){"
    "int k=int(indices[j])*32;"
    "if(xy.x<material[k+21]||xy.x>material[k+22]||xy.y<material[k+23]||xy.y>material[k+24])continue;"
    "ivec2 a=ivec2(material[k],material[k+1]);"
    "ivec2 b=ivec2(material[k+7],material[k+8]);"
    "ivec2 c=ivec2(material[k+14],material[k+15]);"
    "int w0=cross2(a,b,xy),w1=cross2(b,c,xy),w2=cross2(c,a,xy);"
    "if((w0|w1|w2)<0)continue;int area=material[k+25];"
    "int tu=(w1*material[k+2]+w2*material[k+9]+w0*material[k+16])/area;"
    "int tv=(w1*material[k+3]+w2*material[k+10]+w0*material[k+17])/area;"
    "ivec2 uv=((ivec2(tu,tv)&~ivec2(material[k+28],material[k+29]))|"
    "ivec2(material[k+30],material[k+31]))&255;"
    "int tp=material[k+26],clut=material[k+27]&65535,depth=(tp>>7)&3;"
    "ivec2 page=ivec2((tp&15)<<6,(tp&16)<<4),pal=ivec2((clut&63)<<4,(clut>>6)&511);"
    "uint t;if(depth==0){uint w=word(page+ivec2(uv.x>>2,uv.y));"
    "t=word(pal+ivec2(int((w>>((uv.x&3)*4))&15u),0));}"
    "else if(depth==1){uint w=word(page+ivec2(uv.x>>1,uv.y));"
    "t=word(pal+ivec2(int((w>>((uv.x&1)*8))&255u),0));}else t=word(page+uv);"
    "if(t==0u){empty++;continue;}"
    "uvec3 z=uvec3(t,t>>5,t>>10)&31u;"
    "ivec3 ca=ivec3(material[k+4],material[k+5],material[k+6]);"
    "ivec3 cb=ivec3(material[k+11],material[k+12],material[k+13]);"
    "ivec3 cc=ivec3(material[k+18],material[k+19],material[k+20]);"
    "uvec3 tint=uvec3((w1*ca+w2*cb+w0*cc)/area);"
    "z=min((z*tint)>>7,uvec3(31u));"
    "color=z.x|(z.y<<5)|(z.z<<10)|(t&32768u);owner=uint(material[k+27])>>16;full++;"
    "} pixels[cell.y*shape.x+cell.x]=uvec4(color,owner,full,empty);}";

static const char *native_vs =
    "#version 310 es\nprecision highp float;precision highp int;"
    "layout(std430,binding=0) readonly buffer Materials {int material[];};"
    "uniform ivec2 origin,shape;flat out int k;"
    "void main(){int index=gl_VertexID/6;int v=gl_VertexID%6;k=index*32;"
    "int x=(v==1||v==2||v==4)?material[k+22]+1:material[k+21];"
    "int y=(v==2||v==4||v==5)?material[k+24]+1:material[k+23];"
    "vec2 xy=2.*vec2(ivec2(x,y)-origin)/vec2(shape)-1.;"
    "gl_Position=vec4(xy,0.,1.);}";
static const char *native_fs =
    "#version 310 es\nprecision highp float;precision highp int;"
    "layout(std430,binding=0) readonly buffer Materials {int material[];};"
    "layout(std430,binding=1) buffer Statistics {uvec2 stats[];};"
    "uniform ivec2 origin;uniform highp usampler2D memory_map;"
    "flat in int k;out vec4 out_color;"
    "uint word(ivec2 xy){return texelFetch(memory_map,xy&ivec2(1023,511),0).r;}"
    "int cross2(ivec2 a,ivec2 b,ivec2 q){return (b.x-a.x)*(q.y-a.y)-(b.y-a.y)*(q.x-a.x);}"
    "void main(){ivec2 xy=ivec2(gl_FragCoord.xy)+origin;"
    "int bucket=(((xy.y>>4)*64)+(xy.x>>4))*8+(xy.x&3)+4*(xy.y&1);"
    "ivec2 a=ivec2(material[k],material[k+1]);"
    "ivec2 b=ivec2(material[k+7],material[k+8]);"
    "ivec2 c=ivec2(material[k+14],material[k+15]);"
    "int w0=cross2(a,b,xy),w1=cross2(b,c,xy),w2=cross2(c,a,xy);"
    "if((w0|w1|w2)<0)discard;int area=material[k+25];"
    "int tu=(w1*material[k+2]+w2*material[k+9]+w0*material[k+16])/area;"
    "int tv=(w1*material[k+3]+w2*material[k+10]+w0*material[k+17])/area;"
    "ivec2 uv=((ivec2(tu,tv)&~ivec2(material[k+28],material[k+29]))|"
    "ivec2(material[k+30],material[k+31]))&255;"
    "int tp=material[k+26],clut=material[k+27]&65535,depth=(tp>>7)&3;"
    "ivec2 page=ivec2((tp&15)<<6,(tp&16)<<4),pal=ivec2((clut&63)<<4,(clut>>6)&511);"
    "uint t;if(depth==0){uint w=word(page+ivec2(uv.x>>2,uv.y));"
    "t=word(pal+ivec2(int((w>>((uv.x&3)*4))&15u),0));}"
    "else if(depth==1){uint w=word(page+ivec2(uv.x>>1,uv.y));"
    "t=word(pal+ivec2(int((w>>((uv.x&1)*8))&255u),0));}else t=word(page+uv);"
    "if(t==0u){atomicAdd(stats[bucket].y,1u);discard;}"
    "uvec3 z=uvec3(t,t>>5,t>>10)&31u;"
    "ivec3 ca=ivec3(material[k+4],material[k+5],material[k+6]);"
    "ivec3 cb=ivec3(material[k+11],material[k+12],material[k+13]);"
    "ivec3 cc=ivec3(material[k+18],material[k+19],material[k+20]);"
    "uvec3 tint=uvec3((w1*ca+w2*cb+w0*cc)/area);"
    "z=min((z*tint)>>7,uvec3(31u));"
    "uint color=z.x|(z.y<<5)|(z.z<<10)|(t&32768u),owner=uint(material[k+27])>>16;"

    "atomicAdd(stats[bucket].x,1u);"
    "out_color=vec4(uvec4(color,color>>8,owner,owner>>8)&255u)/255.;}";

static int in_source(unsigned *bits,int x,int y,int w,int h)
{
    for(int j=y>>5;j<=(y+h-1)>>5;j++)for(int i=x>>5;i<=(x+w-1)>>5;i++)
        if(bits[(j&15)*32+(i&31)])return 1;
    return 0;
}
static int source_hits_self(const struct rr_native_triangle *t,int x,int y,int w,int h)
{
    for(int row=y>>5;row<=(y+h-1)>>5;row++){
        if((row&15)<(t->miny>>5)||(row&15)>(t->maxy>>5))continue;
        for(int col=x>>5;col<=(x+w-1)>>5;col++)
            if((col&31)>=(t->minx>>5)&&(col&31)<=(t->maxx>>5))return 1;
    }
    return 0;
}
static int source_intersects(const struct rr_native_triangle *t,unsigned *bits)
{
    int depth=(t->tp>>7)&3;
    int x=(t->tp&15)*64,y=(t->tp&16)*16;
    int cx=(t->clut&63)*16,cy=(t->clut>>6)&511;
    return in_source(bits,x,y,depth==0?64:depth==1?128:256,256) ||
           (depth<2 && in_source(bits,cx,cy,depth==0?16:256,1));
}

static GLuint compiled(GLenum type,const char *src)
{
    GLuint shader=glCreateShader(type);
    GLint ok;
    glShaderSource(shader,1,&src,NULL);glCompileShader(shader);
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(ok)return shader;
    char msg[512];glGetShaderInfoLog(shader,sizeof msg,NULL,msg);
    fprintf(stderr,"native GPU shader not available: %s\n",msg);
    glDeleteShader(shader);
    return 0;
}
static int init_fragment(void)
{
    GLuint vs=compiled(GL_VERTEX_SHADER,native_vs),fs=compiled(GL_FRAGMENT_SHADER,native_fs);
    if(!vs||!fs)return 0;
    fragment_program=glCreateProgram();
    glAttachShader(fragment_program,vs);glAttachShader(fragment_program,fs);
    glDeleteShader(vs);glDeleteShader(fs);glLinkProgram(fragment_program);
    GLint ok; glGetProgramiv(fragment_program,GL_LINK_STATUS,&ok);
    if(!ok){
        char msg[512];glGetProgramInfoLog(fragment_program,sizeof msg,NULL,msg);
        fprintf(stderr,"native raster link: %s\n",msg);
        return 0;
    }
    glGenTextures(1,&fragment_color);
    glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D,fragment_color);
    glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,1024,512);
    glGenFramebuffers(1,&fragment_fbo);glBindFramebuffer(GL_FRAMEBUFFER,fragment_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,fragment_color,0);
    int complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    return complete;
}

static void mark_source(unsigned *map,int x,int y,int w,int h)
{
    for(int j=y>>5;j<=(y+h-1)>>5;j++)for(int i=x>>5;i<=(x+w-1)>>5;i++)
        map[(j&15)*32+(i&31)]=1;
}
static int target_intersects(const struct rr_native_triangle *t,unsigned *map)
{
    for(int j=t->miny>>5;j<=t->maxy>>5;j++)for(int i=t->minx>>5;i<=t->maxx>>5;i++)
        if(map[j*32+i])return 1;
    return 0;
}

int rr_native_init_threads(void)
{
    const char *threads=getenv("RR_NATIVE_THREADS");
    if(!threads || !rr_parallel_init(atoi(threads)))return 0;
    use_parallel=1;
    rr_native_active=1;
    report=getenv("RR_GPU_TRACE")!=NULL;
    min_batch=24;
    const char *limit=getenv("RR_GPU_NATIVE_MIN");
    if(limit&&atoi(limit)>=4&&atoi(limit)<=MAX_BATCH)min_batch=atoi(limit);
    return 1;
}

void rr_native_init(void)
{
    const char *opt=getenv("RR_GPU_NATIVE");
    if(!opt||strcmp(opt,"1"))return;
    report=getenv("RR_GPU_TRACE")!=NULL;
    const char *limit=getenv("RR_GPU_NATIVE_MIN");
    if(limit&&atoi(limit)>=4&&atoi(limit)<=MAX_BATCH)min_batch=atoi(limit);
    if(rr_native_init_threads())return;
    GLuint shader=glCreateShader(GL_COMPUTE_SHADER);
    GLint ok;
    glShaderSource(shader,1,&shader_src,NULL); glCompileShader(shader);
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char msg[512];glGetShaderInfoLog(shader,sizeof msg,NULL,msg);
        fprintf(stderr,"native GPU compute not available: %s\n",msg);glDeleteShader(shader);return;
    }
    compute=glCreateProgram();glAttachShader(compute,shader);
    glLinkProgram(compute);glDeleteShader(shader);glGetProgramiv(compute,GL_LINK_STATUS,&ok);
    if(!ok){rr_native_close();return;}
    glGenBuffers(4,table);glGenTextures(1,&vram_tex);
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,vram_tex);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexStorage2D(GL_TEXTURE_2D,1,GL_R16UI,1024,512);
    if(glGetError()!=GL_NO_ERROR){rr_native_close();return;}
    const char *raster=getenv("RR_GPU_NATIVE_RASTER");
    use_fragment=raster&&strcmp(raster,"1")==0&&init_fragment();
    if(raster&&strcmp(raster,"1")==0&&!use_fragment)fprintf(stderr,"native fragment failed; using compute fallback\n");
    rr_native_active=1;
    printf("native GPU deferred %s active\n",use_fragment?"fragment raster":"compute");
}
void rr_native_close(void)
{
    rr_parallel_close();
    if(compute)glDeleteProgram(compute);
    if(vram_tex)glDeleteTextures(1,&vram_tex);
    glDeleteBuffers(4,table);
    if(fragment_program)glDeleteProgram(fragment_program);
    if(fragment_fbo)glDeleteFramebuffers(1,&fragment_fbo);
    if(fragment_color)glDeleteTextures(1,&fragment_color);
    fragment_program=fragment_fbo=fragment_color=0;
    compute=vram_tex=0;rr_native_active=0;rr_native_count=0;
}

int rr_native_try(struct rr_native_triangle t)
{
    if(!rr_native_active||rr_native_replaying||(LH(0x801D34F8u)&65535u)!=1||
       (LH(0x801D9060u)&65535u)!=3||t.area<1||t.area>(1<<20))return 0;
    for(int i=0;i<3;i++)if(t.points[i].x < -2048||t.points[i].x > 2048||
                            t.points[i].y < -2048||t.points[i].y > 2048)return 0;
    if(rr_native_count==MAX_BATCH||source_intersects(&t,pending)||
       (use_parallel&&target_intersects(&t,reads)))rr_native_flush();
    if(!rr_native_active)return 0;
    /* A primitive that samples its own target needs CPU's sequential reads. */
    int depth=(t.tp>>7)&3;
    if(source_hits_self(&t,(t.tp&15)*64,(t.tp&16)*16,depth==0?64:depth==1?128:256,256)||
       (depth<2&&source_hits_self(&t,(t.clut&63)*16,(t.clut>>6)&511,depth==0?16:256,1)))
        return 0;
    if(use_parallel){
        mark_source(reads,(t.tp&15)*64,(t.tp&16)*16,depth==0?64:depth==1?128:256,256);
        if(depth<2)mark_source(reads,(t.clut&63)*16,(t.clut>>6)&511,depth==0?16:256,1);
    }
    for(int y=t.miny>>5;y<=t.maxy>>5;y++)for(int x=t.minx>>5;x<=t.maxx>>5;x++)
        pending[y*32+x]=1;
    rr_gpu_next();
    rr_gpu_tri(t.points[0],t.points[1],t.points[2],t.tp,t.clut,t.mx,t.my,t.ox,t.oy);
    t.owner=rr_gpu_owner;
    commands[rr_native_count++]=t;
    if(t.minx<left)left=t.minx;
    if(t.miny<top)top=t.miny;
    if(t.maxx>right)right=t.maxx;
    if(t.maxy>bottom)bottom=t.maxy;
    return 1;
}

static int fill_tables(void)
{
    memset(heads,0,sizeof heads);
    for(int k=0;k<rr_native_count;k++){
        const struct rr_native_triangle *t=&commands[k];
        for(int y=t->miny>>4;y<=t->maxy>>4;y++)for(int x=t->minx>>4;x<=t->maxx>>4;x++)
            heads[y*TILE_W+x+1]++;
        int *a=&material[k*32];
        for(int j=0;j<3;j++){
            const struct rr_vertex *v=&t->points[j];
            a[j*7]=v->x;a[j*7+1]=v->y;a[j*7+2]=v->u;a[j*7+3]=v->v;
            a[j*7+4]=v->r;a[j*7+5]=v->g;a[j*7+6]=v->b;
        }
        a[21]=t->minx;a[22]=t->maxx;a[23]=t->miny;a[24]=t->maxy;
        a[25]=t->area;a[26]=(int)t->tp;
        a[27]=(int)((t->clut&65535u)|((u32)(use_fragment&&!t->owner?65535u:t->owner)<<16));
        a[28]=t->mx*8;a[29]=t->my*8;a[30]=(t->mx&t->ox)*8;a[31]=(t->my&t->oy)*8;
    }
    for(int i=1;i<=TILES;i++)heads[i]+=heads[i-1];
    if(heads[TILES]>MAX_INDEX)return 0;
    memcpy(next,heads,sizeof next);
    for(int k=0;k<rr_native_count;k++){
        const struct rr_native_triangle *t=&commands[k];
        for(int y=t->miny>>4;y<=t->maxy>>4;y++)for(int x=t->minx>>4;x<=t->maxx>>4;x++)
            indices[next[y*TILE_W+x]++]=(unsigned)k;
    }
    return 1;
}

static int gpu_draw(void)
{
    int w=right-left+1,h=bottom-top+1;
    size_t bytes=(size_t)w*h*4*sizeof(u32);
    if(!fill_tables())return 0;
    Uint64 begin=SDL_GetPerformanceCounter();
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,vram_tex);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,VRAM);
    const void *data[4]={material,heads,indices,NULL};
    const size_t size[4]={(size_t)rr_native_count*32*sizeof(*material),
                          sizeof heads,(size_t)heads[TILES]*sizeof(*indices),bytes};
    for(int i=0;i<4;i++){
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,table[i]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,size[i],data[i],i==3?GL_STREAM_READ:GL_STREAM_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,table[i]);
    }
    glUseProgram(compute);
    glUniform1i(glGetUniformLocation(compute,"memory_map"),3);
    glUniform2i(glGetUniformLocation(compute,"origin"),left,top);
    glUniform2i(glGetUniformLocation(compute,"shape"),w,h);
    glDispatchCompute((w+7)/8,(h+7)/8,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT|GL_BUFFER_UPDATE_BARRIER_BIT);
    if(glGetError()!=GL_NO_ERROR)return 0;
    const u32 *out=glMapBufferRange(GL_SHADER_STORAGE_BUFFER,0,bytes,GL_MAP_READ_BIT);
    if(!out)return 0;
    memcpy(mapped_copy,out,bytes);
    if(!glUnmapBuffer(GL_SHADER_STORAGE_BUFFER))return 0;
    out=mapped_copy;
    unsigned long full=0,empty=0;
    for(int j=0;j<h;j++)for(int i=0;i<w;i++,out+=4){
        full+=out[2];empty+=out[3];
        if(!out[2])continue;
        int x=left+i,y=top+j;
        VRAM[(y<<10)|x]=(u16)out[0];
        rr_gpu_owners[(y<<10)|x]=(u16)out[1];
        rr_gpu_tiles[(y>>5)*32+(x>>5)]=rr_gpu_epoch;
    }
    g_pixels+=full;tex_full+=full;tex_empty+=empty;
    stat_gpu_ms+=(SDL_GetPerformanceCounter()-begin)*1000.0/SDL_GetPerformanceFrequency();
    stat_tiles+=heads[TILES];
    return 1;
}

static int fragment_draw(void)
{
    int w=right-left+1,h=bottom-top+1;
    if(!fill_tables())return 0;
    Uint64 begin=SDL_GetPerformanceCounter();
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,vram_tex);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,VRAM);
    memset(fragment_stats,0,sizeof fragment_stats);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,table[0]);
    glBufferData(GL_SHADER_STORAGE_BUFFER,(size_t)rr_native_count*32*sizeof(*material),material,GL_STREAM_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,table[0]);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,table[1]);
    glBufferData(GL_SHADER_STORAGE_BUFFER,sizeof fragment_stats,fragment_stats,GL_STREAM_READ);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,table[1]);
    glBindFramebuffer(GL_FRAMEBUFFER,fragment_fbo);
    glViewport(0,0,w,h);glEnable(GL_SCISSOR_TEST);glScissor(0,0,w,h);
    glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(fragment_program);
    glUniform1i(glGetUniformLocation(fragment_program,"memory_map"),3);
    glUniform2i(glGetUniformLocation(fragment_program,"origin"),left,top);
    glUniform2i(glGetUniformLocation(fragment_program,"shape"),w,h);
    glDrawArrays(GL_TRIANGLES,0,rr_native_count*6);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT|GL_BUFFER_UPDATE_BARRIER_BIT);
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,fragment_copy);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    if(glGetError()!=GL_NO_ERROR)return 0;
    const u32 *stats=glMapBufferRange(GL_SHADER_STORAGE_BUFFER,0,sizeof fragment_stats,GL_MAP_READ_BIT);
    if(!stats)return 0;
    unsigned long full=0,empty=0;
    for(size_t i=0;i<sizeof fragment_stats/sizeof *fragment_stats;i+=2){
        full+=stats[i];empty+=stats[i+1];
    }
    if(!glUnmapBuffer(GL_SHADER_STORAGE_BUFFER))return 0;
    const u8 *out=fragment_copy;
    for(int j=0;j<h;j++)for(int i=0;i<w;i++,out+=4){
        unsigned owner=out[2]|(out[3]<<8);
        /* IDs of zero are reserved for fallback. Do not lose native writes
         * from an otherwise valid overflowed overlay list. */
        if(!owner)continue;
        int x=left+i,y=top+j;
        VRAM[(y<<10)|x]=(u16)(out[0]|(out[1]<<8));
        rr_gpu_owners[(y<<10)|x]=(u16)(owner==65535u?0:owner);
        rr_gpu_tiles[(y>>5)*32+(x>>5)]=rr_gpu_epoch;
    }
    g_pixels+=full;tex_full+=full;tex_empty+=empty;
    stat_gpu_ms+=(SDL_GetPerformanceCounter()-begin)*1000.0/SDL_GetPerformanceFrequency();
    stat_tiles+=heads[TILES];
    return 1;
}

void rr_native_flush(void)
{
    if(!rr_native_count||rr_native_replaying)return;
    int done=0;
    if(rr_native_active&&rr_native_count>=min_batch){
        Uint64 start=SDL_GetPerformanceCounter();
        if(use_parallel?rr_parallel_draw(commands,rr_native_count,top,bottom):
                        use_fragment?fragment_draw():gpu_draw()){
            if(use_parallel)
                stat_gpu_ms+=(SDL_GetPerformanceCounter()-start)*1000.0/SDL_GetPerformanceFrequency();
            stat_batches++;
            stat_gpu+=rr_native_count;
            done=1;
        }else{
            unsigned err=glGetError();
            printf("native GPU batch fallback: error=0x%x count=%d\n",err,rr_native_count);
            rr_native_active=0;
        }
    }
    if(!done){
        stat_fallback++;
        stat_cpu+=rr_native_count;
        rr_native_replaying=1;
        for(int i=0;i<rr_native_count;i++){
            rr_native_replay_owner=commands[i].owner;
            rr_native_replay(&commands[i]);
        }
        rr_native_replaying=0;
    }
    rr_native_count=0;
    rr_gpu_owner=0;
    memset(pending,0,sizeof pending);
    if(use_parallel)memset(reads,0,sizeof reads);
    left=1024;top=512;right=bottom=0;
    if(report&&stat_batches+stat_fallback>=120){
        static unsigned long reported_occluded;
        extern unsigned long rr_parallel_occluded;
        printf("native %s deferred: accelerated_tri=%u cpu_tri=%u batches=%u fallback=%u backend_ms=%.2f tiled_refs=%llu occluded=%lu\n",
               use_parallel?"parallel CPU":"GPU",stat_gpu,stat_cpu,stat_batches,stat_fallback,stat_gpu_ms,
               (unsigned long long)stat_tiles,rr_parallel_occluded-reported_occluded);
        reported_occluded=rr_parallel_occluded;
        stat_batches=stat_fallback=stat_gpu=stat_cpu=0;stat_tiles=0;stat_gpu_ms=0;
    }
}
