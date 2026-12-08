/* Opt-in proof: actual opaque race triangles layered over the authoritative
 * software VRAM at 640x480. Not a complete GPU replacement. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <GLES3/gl3.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "live-gpu.h"

enum { MAX_TRI = 2048, TILES = 512 };
struct triangle {
    struct rr_vertex v[3];
    u32 before, tp, clut;
    int mask_x, mask_y, bits_x, bits_y;
};
struct batch_vertex { float xyuv[4], rgb[3]; int page[4], mat[4], mask[4]; };
int rr_gpu_active;
u16 rr_gpu_owners[1024 * 512], rr_gpu_owner;
u32 rr_gpu_tiles[TILES], rr_gpu_epoch = 1;
static struct triangle triangles[MAX_TRI];
static struct batch_vertex batch[3 * MAX_TRI];
static unsigned count;
static SDL_GLContext context;
static GLuint game, overlay, memory, ownership, vertices, menu_texture;
static int trace, capture_at, finished_n, captured;
static u8 native_capture[640*480*4], composed_capture[640*480*4];
static u32 menu[640 * 480];
static unsigned valid[MAX_TRI + 1];

static const char *base_vs =
    "#version 300 es\nprecision highp float;"
    "void main(){float x=float((gl_VertexID&1)<<2), y=float((gl_VertexID&2)<<1);"
    "gl_Position=vec4(x-1.,y-1.,0.,1.);}";
static const char *base_fs =
    "#version 300 es\nprecision highp float;precision highp int;"
    "uniform highp usampler2D memory_map;uniform ivec2 origin,shape,display;"
    "uniform sampler2D menu_image;uniform int draw_menu;out vec4 out_color;"
    "void main(){vec2 point=vec2(gl_FragCoord.x,float(display.y)-gl_FragCoord.y);"
    "ivec2 cell=ivec2(point*vec2(shape)/vec2(display));"
    "if(draw_menu!=0){out_color=texelFetch(menu_image,cell,0).bgra;return;}"
    "uint v=texelFetch(memory_map,(origin+cell)&ivec2(1023,511),0).r;"
    "uvec3 z=uvec3(v,v>>5,v>>10)&31u;out_color=vec4(vec3((z<<3)|(z>>2))/255.,1.);}";
static const char *tri_vs =
    "#version 300 es\nprecision highp float;precision highp int;"
    "layout(location=0) in vec4 xyuv;layout(location=1) in vec3 rgb;"
    "layout(location=2) in ivec4 page;layout(location=3) in ivec4 mat;"
    "layout(location=4) in ivec4 mask;uniform ivec2 origin,shape;"
    "out vec2 uv;out vec3 tint;flat out ivec4 p,m,k;"
    "void main(){uv=xyuv.zw;tint=rgb;p=page;m=mat;k=mask;"
    "vec2 xy=(xyuv.xy-vec2(origin)+vec2(.5))*2./vec2(shape);"
    "gl_Position=vec4(xy.x-1.,1.-xy.y,0.,1.);}";
static const char *tri_fs =
    "#version 300 es\nprecision highp float;precision highp int;"
    "uniform highp usampler2D memory_map,owner_map;uniform ivec2 origin,shape,display;"
    "in vec2 uv;in vec3 tint;flat in ivec4 p,m,k;out vec4 out_color;"
    "uint word(ivec2 pos){return texelFetch(memory_map,pos&ivec2(1023,511),0).r;}"
    "void main(){vec2 point=vec2(gl_FragCoord.x,float(display.y)-gl_FragCoord.y);"
    "ivec2 cell=(origin+ivec2(point*vec2(shape)/vec2(display)))&ivec2(1023,511);"
    "if(texelFetch(owner_map,cell,0).r!=uint(m.x))discard;"
    "ivec2 t=((ivec2(floor(uv))&~k.xy)|k.zw)&255;"
    "uint v;if(m.y==0){uint w=word(p.xy+ivec2(t.x>>2,t.y));"
    "v=word(p.zw+ivec2(int((w>>((t.x&3)*4))&15u),0));}"
    "else if(m.y==1){uint w=word(p.xy+ivec2(t.x>>1,t.y));"
    "v=word(p.zw+ivec2(int((w>>((t.x&1)*8))&255u),0));}"
    "else{v=word(p.xy+t);}if(v==0u)discard;"
    "uvec3 z=uvec3(v,v>>5,v>>10)&31u;"
    "z=min((z*uvec3(floor(tint)))>>7,uvec3(31u));"
    "out_color=vec4(vec3((z<<3)|(z>>2))/255.,1.);}";

static GLuint shader(GLenum kind, const char *src)
{
    GLuint s = glCreateShader(kind);
    GLint ok;
    glShaderSource(s,1,&src,NULL);
    glCompileShader(s);
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char msg[512];
        glGetShaderInfoLog(s,sizeof msg,NULL,msg);
        fprintf(stderr,"live GPU shader: %s\n",msg);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint program(const char *v, const char *f)
{
    GLuint a=shader(GL_VERTEX_SHADER,v), b=shader(GL_FRAGMENT_SHADER,f);
    if (!a || !b) return 0;
    GLuint p=glCreateProgram();
    GLint ok;
    glAttachShader(p,a); glAttachShader(p,b); glLinkProgram(p);
    glDeleteShader(a); glDeleteShader(b);
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char msg[512];
        glGetProgramInfoLog(p,sizeof msg,NULL,msg);
        fprintf(stderr,"live GPU link: %s\n",msg);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}
static GLuint texture(int unit, GLenum type, int w, int h)
{
    GLuint t;
    glGenTextures(1,&t); glActiveTexture(GL_TEXTURE0+unit);
    glBindTexture(GL_TEXTURE_2D,t);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexStorage2D(GL_TEXTURE_2D,1,type,w,h);
    return t;
}

int rr_gpu_init(SDL_Window *window)
{
    context=SDL_GL_CreateContext(window);
    if (!context) { fprintf(stderr,"live GPU context: %s\n",SDL_GetError()); return 0; }
    SDL_GL_SetSwapInterval(0);
    game=program(base_vs,base_fs); overlay=program(tri_vs,tri_fs);
    if (!game || !overlay) { rr_gpu_close(); return 0; }
    memory=texture(0,GL_R16UI,1024,512);
    ownership=texture(1,GL_R16UI,1024,512);
    menu_texture=texture(2,GL_RGBA8,640,480);
    glDisable(GL_DITHER);
    glGenBuffers(1,&vertices);
    if (glGetError()!=GL_NO_ERROR) { rr_gpu_close(); return 0; }
    trace=getenv("RR_GPU_TRACE")!=NULL;
    const char *pic=getenv("RR_GPU_CAPTURE");
    capture_at=pic ? atoi(pic) : 0;
    printf("live GPU compositor active: %s (%s)\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));
    rr_gpu_active=1;
    rr_native_init();
    return 1;
}

void rr_gpu_tri(struct rr_vertex a, struct rr_vertex b, struct rr_vertex c,
                u32 tp,u32 clut,int mx,int my,int ox,int oy)
{
    if (!rr_gpu_active || count==MAX_TRI || (LH(0x801D34F8u)&0xffffu)!=1 ||
        (LH(0x801D9060u)&0xffffu)!=3) return;
    struct triangle *t=&triangles[count];
    *t=(struct triangle){{a,b,c},rr_gpu_epoch-1,tp,clut,mx*8,my*8,(ox&mx)*8,(oy&my)*8};
    rr_gpu_owner=++count;
}
static int changed(int x,int y,int w,int h,u32 cutoff)
{
    for (int j=(y>>5);j<=((y+h-1)>>5);j++)
        for (int i=(x>>5);i<=((x+w-1)>>5);i++)
            if (rr_gpu_tiles[(j&15)*32+(i&31)]>cutoff) return 1;
    return 0;
}
static int build_batch(int x,int y,int w,int h)
{
    int n=0;
    valid[0]=0;
    for (unsigned i=0;i<count;i++) {
        const struct triangle *t=&triangles[i];
        int depth=(t->tp>>7)&3;
        int px=(t->tp&15)*64, py=(t->tp&16)*16;
        int cx=(t->clut&63)*16, cy=(t->clut>>6)&511;
        int left=t->v[0].x,right=left,top=t->v[0].y,bottom=top;
        for (int j=1;j<3;j++) {
            if(t->v[j].x<left)left=t->v[j].x;
            if(t->v[j].x>right)right=t->v[j].x;
            if(t->v[j].y<top)top=t->v[j].y;
            if(t->v[j].y>bottom)bottom=t->v[j].y;
        }
        valid[i+1]=0;
        if (right<x || left>=x+w || bottom<y || top>=y+h) continue;
        if (changed(px,py,depth==0?64:depth==1?128:256,256,t->before)) continue;
        if (depth<2 && changed(cx,cy,depth==0?16:256,1,t->before)) continue;
        valid[i+1]=1;
        for (int j=0;j<3;j++) {
            const struct rr_vertex *v=&t->v[j];
            batch[n++]=(struct batch_vertex){
                {v->x,v->y,v->u,v->v},{v->r,v->g,v->b},
                {px,py,cx,cy},{(int)i+1,depth,0,0},
                {t->mask_x,t->mask_y,t->bits_x,t->bits_y}
            };
        }
    }
    return n;
}
static void common(GLuint p,int x,int y,int w,int h,int dw,int dh)
{
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p,"memory_map"),0);
    glUniform2i(glGetUniformLocation(p,"origin"),x,y);
    glUniform2i(glGetUniformLocation(p,"shape"),w,h);
    glUniform2i(glGetUniformLocation(p,"display"),dw,dh);
}
static unsigned count_coverage(int x,int y,int w,int h)
{
    unsigned n=0;
    for(int j=0;j<h;j++) for(int i=0;i<w;i++)
        n+=valid[rr_gpu_owners[(((y+j)&511)<<10)|((x+i)&1023)]];
    return n;
}
static void write_capture(const u8 *pixels,int w,int h,const char *label)
{
    char filename[64];
    snprintf(filename,sizeof filename,"rr-gpu-%s-%d.ppm",label,finished_n);
    FILE *f=fopen(filename,"wb");
    if(!f)return;
    fprintf(f,"P6\n%d %d\n255\n",w,h);
    for(int y=h-1;y>=0;y--)for(int x=0;x<w;x++)fwrite(pixels+(y*w+x)*4,1,3,f);
    fclose(f);
}
static void check_capture(int x,int y,int w,int h,int dw,int dh)
{
    unsigned total=0,outside=0;
    for(int j=0;j<dh;j++)for(int i=0;i<dw;i++) {
        unsigned p=4*((dh-1-j)*dw+i);
        if(!memcmp(native_capture+p,composed_capture+p,3))continue;
        total++;
        unsigned idx=(((y+j*h/dh)&511)<<10)|((x+i*w/dw)&1023);
        if(!valid[rr_gpu_owners[idx]])outside++;
    }
    printf("live GPU capture %d: changed=%u changed_without_eligible_owner=%u\n",
           finished_n,total,outside);
}
void rr_gpu_present(SDL_Window *window,const u16 *vram,int x,int y,int w,int h,int mods)
{
    int dw,dh, n=0;
    Uint64 begin=SDL_GetPerformanceCounter(), staged, submitted, done;
    double freq=(double)SDL_GetPerformanceFrequency();
    unsigned phase=LH(0x801D9060u)&0xffffu, state=LH(0x801D34F8u)&0xffffu;
    SDL_GL_GetDrawableSize(window,&dw,&dh);
    if (state==1 && phase==3 && !mods && w==320 && h==240) n=build_batch(x,y,w,h);
    glViewport(0,0,dw,dh);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,memory);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,vram);
    common(game,x,y,w,h,dw,dh);
    glUniform1i(glGetUniformLocation(game,"draw_menu"),mods);
    glUniform1i(glGetUniformLocation(game,"menu_image"),2);
    if(mods){
        for(int j=0;j<h;j++)for(int i=0;i<w;i++) {
            unsigned c=vram[(((y+j)&511)<<10)|((x+i)&1023)];
            unsigned r=c&31,g=(c>>5)&31,b=(c>>10)&31;
            menu[j*w+i]=0xff000000u|((r<<3|r>>2)<<16)|((g<<3|g>>2)<<8)|(b<<3|b>>2);
        }
        void mods_draw(u32 *,int,int,int);
        mods_draw(menu,w*4,w,h);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,menu_texture);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,menu);
    }
    glDrawArrays(GL_TRIANGLES,0,3);
    int snapshot = 0;
    if (capture_at>0 && state==1 && phase==3 && dw==640 && dh==480) {
        finished_n++;
        snapshot = n && captured<2 && finished_n==capture_at+210*captured;
        if(snapshot)glReadPixels(0,0,dw,dh,GL_RGBA,GL_UNSIGNED_BYTE,native_capture);
    }
    staged=SDL_GetPerformanceCounter();
    if(n){
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,ownership);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,rr_gpu_owners);
        common(overlay,x,y,w,h,dw,dh);
        glUniform1i(glGetUniformLocation(overlay,"owner_map"),1);
        glBindBuffer(GL_ARRAY_BUFFER,vertices);
        glBufferData(GL_ARRAY_BUFFER,n*sizeof *batch,batch,GL_STREAM_DRAW);
        for(int i=0;i<5;i++)glEnableVertexAttribArray(i);
        glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof *batch,(void*)offsetof(struct batch_vertex,xyuv));
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof *batch,(void*)offsetof(struct batch_vertex,rgb));
        glVertexAttribIPointer(2,4,GL_INT,sizeof *batch,(void*)offsetof(struct batch_vertex,page));
        glVertexAttribIPointer(3,4,GL_INT,sizeof *batch,(void*)offsetof(struct batch_vertex,mat));
        glVertexAttribIPointer(4,4,GL_INT,sizeof *batch,(void*)offsetof(struct batch_vertex,mask));
        glDrawArrays(GL_TRIANGLES,0,n);
        for(int i=0;i<5;i++)glDisableVertexAttribArray(i);
    }
    if(snapshot){
        glReadPixels(0,0,dw,dh,GL_RGBA,GL_UNSIGNED_BYTE,composed_capture);
        check_capture(x,y,w,h,dw,dh);
        write_capture(native_capture,dw,dh,"native");
        write_capture(composed_capture,dw,dh,"composed");
        captured++;
    }
    submitted=SDL_GetPerformanceCounter();
    SDL_GL_SwapWindow(window);
    done=SDL_GetPerformanceCounter();
    if(trace && state==1 && phase==3){
        static unsigned frames, offered, eligible;
        static uint64_t covered;
        static double cpu, gpu, swap;
        frames++; offered+=count; eligible+=n/3;
        if(n)covered+=count_coverage(x,y,w,h);
        cpu+=(staged-begin)*1000.0/freq;
        gpu+=(submitted-staged)*1000.0/freq;
        swap+=(done-submitted)*1000.0/freq;
        if(frames==120){
            printf("live GPU: %u frames offered=%u eligible=%u owner_pixels=%llu (%.2f%%) base_ms=%.2f overlay_ms=%.2f swap_ms=%.2f error=0x%x\n",
                   frames,offered,eligible,(unsigned long long)covered,
                   100.0*covered/(frames*320.0*240.0),cpu/frames,gpu/frames,swap/frames,glGetError());
            frames=offered=eligible=0;covered=0;cpu=gpu=swap=0;
        }
    }
    memset(rr_gpu_owners,0,sizeof rr_gpu_owners);
    memset(rr_gpu_tiles,0,sizeof rr_gpu_tiles);
    rr_gpu_epoch=1;
    rr_gpu_owner=0;
    count=0;
}
void rr_gpu_close(void)
{
    if(context){rr_native_close();SDL_GL_DeleteContext(context);}
    context=NULL;
    rr_gpu_active=0;
}
