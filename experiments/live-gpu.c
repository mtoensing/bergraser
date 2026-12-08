/* Opt-in proof: actual opaque race triangles layered over the authoritative
 * software VRAM at 640x480. Not a complete GPU replacement. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <GLES3/gl31.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "live-gpu.h"

enum { MAX_TRI = 2048, TILES = 512, SLOTS = 3 };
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
static GLuint game, overlay, owner_program, memory[SLOTS], ownership[SLOTS], vertices[SLOTS], menu_texture;
static GLuint owner_materials[SLOTS];
static int owner_pass;
struct owner_material {
    float edge[3][4], channels[5][4];
    int texture_state[8];
};
_Static_assert(sizeof(struct owner_material)==160,
               "layout must match std430 arrays of vec4 and ivec4");
static struct owner_material owner_batch[MAX_TRI+1];
static unsigned slot;
static u32 pending_vram[SLOTS][16], needed_vram[16];
static unsigned synced[SLOTS];
static int trace, capture_at, finished_n, captured, swap_diag;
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
    "ivec2 cell=ivec2(point*vec2(shape)/vec2(display));"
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

static const char *owner_vs =
    "#version 310 es\nprecision highp float;"
    "void main(){float x=float((gl_VertexID&1)<<2), y=float((gl_VertexID&2)<<1);"
    "gl_Position=vec4(x-1.,y-1.,0.,1.);}";
static const char *owner_fs =
    "#version 310 es\nprecision highp float;precision highp int;"
    "struct Material {vec4 edge[3];vec4 channels[5];ivec4 page;ivec4 state;};"
    "layout(std430,binding=0) readonly buffer OwnerMaterials {Material data[];};"
    "uniform highp usampler2D memory_map,owner_map;uniform ivec2 origin,shape,display;"
    "uniform uint num_owners;out vec4 out_color;"
    "uint word(ivec2 pos){return texelFetch(memory_map,pos&ivec2(1023,511),0).r;}"
    "vec4 decode(uint v){uvec3 z=uvec3(v,v>>5,v>>10)&31u;"
    "return vec4(vec3((z<<3)|(z>>2))/255.,1.);}"
    "void main(){vec2 point=vec2(gl_FragCoord.x,float(display.y)-gl_FragCoord.y);"
    "vec2 native=point*vec2(shape)/vec2(display);ivec2 cell=ivec2(native);"
    "uint id=texelFetch(owner_map,cell,0).r;"
    "if(id==0u||id>=num_owners){out_color=decode(word(origin+cell));return;}"
    "ivec4 page=data[id].page;"
    "ivec4 state=data[id].state;"
    "if(page.w<0){out_color=decode(word(origin+cell));return;}"
    "int depth=page.w&3,pal_y=(page.w>>2)&511,shade=page.w>>16;"
    "vec3 q=vec3(native+vec2(origin)-vec2(.5),1.);"
    "if(min(min(dot(data[id].edge[0].xyz,q),dot(data[id].edge[1].xyz,q)),dot(data[id].edge[2].xyz,q))<0.)"
    "{out_color=decode(word(origin+cell));return;}"
    "ivec2 t=((ivec2(floor(vec2(dot(data[id].channels[0].xyz,q),dot(data[id].channels[1].xyz,q))))&~state.xy)|state.zw)&255;"
    "uint v;if(depth==0){uint w=word(page.xy+ivec2(t.x>>2,t.y));"
    "v=word(ivec2(page.z+int((w>>((t.x&3)*4))&15u),pal_y));}"
    "else if(depth==1){uint w=word(page.xy+ivec2(t.x>>1,t.y));"
    "v=word(ivec2(page.z+int((w>>((t.x&1)*8))&255u),pal_y));}"
    "else{v=word(page.xy+t);}"
    "if(v==0u){out_color=decode(word(origin+cell));return;}"
    "uvec3 z=uvec3(v,v>>5,v>>10)&31u;"
    "if(shade!=2){vec3 shade_value=shade==1?"
    "vec3(data[id].channels[2].z,data[id].channels[3].z,data[id].channels[4].z):"
    "vec3(dot(data[id].channels[2].xyz,q),dot(data[id].channels[3].xyz,q),dot(data[id].channels[4].xyz,q));"
    "uvec3 tint=uvec3(clamp(floor(shade_value),vec3(0.),vec3(255.)));"
    "z=min((z*tint)>>7,uvec3(31u));}"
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
    int tried=SDL_GL_SetSwapInterval(0);
    printf("live GPU swap interval: requested=0 result=%d reported=%d%s%s\n",
           tried,SDL_GL_GetSwapInterval(),tried<0?" error=":"",tried<0?SDL_GetError():"");
    SDL_ClearError();
    game=program(base_vs,base_fs); overlay=program(tri_vs,tri_fs);
    const char *owner=getenv("RR_GPU_OWNER");
    if(owner&&strcmp(owner,"1")==0){
        owner_program=program(owner_vs,owner_fs);
        if(owner_program){owner_pass=1;glGenBuffers(SLOTS,owner_materials);}
        else fprintf(stderr,"live GPU owner pass unavailable; using triangle overlay\n");
    }
    if (!game || !overlay) { rr_gpu_close(); return 0; }
    for(unsigned i=0;i<SLOTS;i++){
        memory[i]=texture(0,GL_R16UI,1024,512);
        ownership[i]=texture(1,GL_R16UI,320,240);
    }
    menu_texture=texture(2,GL_RGBA8,640,480);
    glDisable(GL_DITHER);
    glGenBuffers(SLOTS,vertices);
    if (glGetError()!=GL_NO_ERROR) { rr_gpu_close(); return 0; }
    trace=getenv("RR_GPU_TRACE")!=NULL;
    swap_diag=getenv("RR_GPU_SWAP_DIAG")!=NULL;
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
static u32 last_write(int x,int y,int w,int h)
{
    u32 latest=0;
    for (int j=(y>>5);j<=((y+h-1)>>5);j++)
        for (int i=(x>>5);i<=((x+w-1)>>5);i++){
            u32 epoch=rr_gpu_tiles[(j&15)*32+(i&31)];
            if(epoch>latest)latest=epoch;
        }
    return latest;
}
static int changed(int x,int y,int w,int h,u32 cutoff)
{
    return last_write(x,y,w,h)>cutoff;
}
static void build_material(const struct triangle *t,unsigned id,int px,int py,int cx,int cy,int depth)
{
    struct owner_material *m=&owner_batch[id];
    double edge[3][3];
    for(int j=0;j<3;j++){
        const struct rr_vertex *a=&t->v[j],*b=&t->v[(j+1)%3];
        edge[j][0]=a->y-b->y;
        edge[j][1]=b->x-a->x;
        edge[j][2]=(double)b->y*a->x-(double)b->x*a->y;
        for(int k=0;k<3;k++)m->edge[j][k]=(float)edge[j][k];
        m->edge[j][3]=0.f;
    }
    const struct rr_vertex *a=&t->v[0],*b=&t->v[1],*c=&t->v[2];
    double area=edge[0][0]*c->x+edge[0][1]*c->y+edge[0][2];
    const int v[5][3]={{a->u,b->u,c->u},{a->v,b->v,c->v},
                      {a->r,b->r,c->r},{a->g,b->g,c->g},{a->b,b->b,c->b}};
    for(int j=0;j<5;j++){
        for(int k=0;k<3;k++)
            m->channels[j][k]=(float)((v[j][0]*edge[1][k]+v[j][1]*edge[2][k]+v[j][2]*edge[0][k])/area);
        m->channels[j][3]=0.f;
    }
    int flat=a->r==b->r && a->r==c->r && a->g==b->g && a->g==c->g && a->b==b->b && a->b==c->b;
    int shade=flat?(a->r==128&&a->g==128&&a->b==128?2:1):0;
    int state[8]={px,py,cx,(cy<<2)|depth|(shade<<16),t->mask_x,t->mask_y,t->bits_x,t->bits_y};
    memcpy(m->texture_state,state,sizeof state);
}

static void require_vram(int x,int y,int w,int h)
{
    int cols=((x+w-1)>>5)-(x>>5)+1;
    u64 bits=(((u64)1<<cols)-1)<<((x>>5)&31);
    u32 mask=(u32)bits|(u32)(bits>>32);
    for(int row=y>>5;row<=(y+h-1)>>5;row++)needed_vram[row&15]|=mask;
}

static int build_batch(int x,int y,int w,int h)
{
    int n=0;
    valid[0]=0;
    unsigned char seen_page[512]={0};
    u32 page_last[512];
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
        if(owner_pass)owner_batch[i+1].texture_state[3]=-1;
        if (right<x || left>=x+w || bottom<y || top>=y+h) continue;
        unsigned page=t->tp&511u;
        int page_w=depth==0?64:depth==1?128:256;
        if(!seen_page[page]){
            page_last[page]=last_write(px,py,page_w,256);
            seen_page[page]=1;
        }
        if(page_last[page]>t->before)continue;
        if (depth<2 && changed(cx,cy,depth==0?16:256,1,t->before)) continue;
        valid[i+1]=1;
        if(seen_page[page]==1){
            require_vram(px,py,page_w,256);
            seen_page[page]=2;
        }
        if(depth<2)require_vram(cx,cy,depth==0?16:256,1);
        if(owner_pass){build_material(t,i+1,px,py,cx,cy,depth);n+=3;continue;}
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
static void mark_slot_dirty(void)
{
    for(int y=0;y<16;y++){
        u32 dirty=0;
        for(int x=0;x<32;x++)if(rr_gpu_tiles[y*32+x])dirty|=1u<<x;
        for(unsigned i=0;i<SLOTS;i++)pending_vram[i][y]|=dirty;
    }
}
static size_t sync_dirty_vram(const u16 *vram)
{
    size_t bytes=0;
    mark_slot_dirty();
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,memory[slot]);
    u32 row[16];
    for(int y=0;y<16;y++){
        row[y]=pending_vram[slot][y]&needed_vram[y];
        pending_vram[slot][y]&=~row[y];
    }
    if(!synced[slot]){
        memset(pending_vram[slot],0,sizeof row);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,vram);
        synced[slot]=1;
        return 1024*512*sizeof *vram;
    }
    int calls=0;
    for(int y=0;y<16;y++)
        if(!y||row[y]!=row[y-1])calls+=__builtin_popcount(row[y]&~(row[y]<<1));
    if(calls>20){
        memset(pending_vram[slot],0,sizeof row);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,vram);
        return 1024*512*sizeof *vram;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH,1024);
    for(int y=0;y<16;){
        int next=y+1;
        while(next<16&&row[next]==row[y])next++;
        for(int x=0;x<32;){
            if(!(row[y]&(1u<<x))){x++;continue;}
            int stop=x+1;
            while(stop<32&&(row[y]&(1u<<stop)))stop++;
            int px=x<<5,py=y<<5,w=(stop-x)<<5,h=(next-y)<<5;
            glTexSubImage2D(GL_TEXTURE_2D,0,px,py,w,h,GL_RED_INTEGER,GL_UNSIGNED_SHORT,
                            vram+(py<<10)+px);
            bytes+=(size_t)w*h*sizeof *vram;
            x=stop;
        }
        y=next;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    return bytes;
}
static void clear_changed_owners(void)
{
    unsigned tiles=0;
    for(unsigned i=0;i<TILES;i++)tiles+=rr_gpu_tiles[i]!=0;
    if(tiles>256){memset(rr_gpu_owners,0,sizeof rr_gpu_owners);return;}
    for(int ty=0;ty<16;ty++)for(int left=0;left<32;){
        if(!rr_gpu_tiles[ty*32+left]){left++;continue;}
        int right=left+1;
        while(right<32&&rr_gpu_tiles[ty*32+right])right++;
        for(int y=ty*32;y<(ty+1)*32;y++)
            memset(rr_gpu_owners+(y<<10)+(left<<5),0,(size_t)(right-left)*32*sizeof *rr_gpu_owners);
        left=right;
    }
}
void rr_gpu_present(SDL_Window *window,const u16 *vram,int x,int y,int w,int h,int mods)
{
    int dw,dh, n=0;
    Uint64 begin=SDL_GetPerformanceCounter(), staged, submitted, done;
    double freq=(double)SDL_GetPerformanceFrequency();
    unsigned phase=LH(0x801D9060u)&0xffffu, state=LH(0x801D34F8u)&0xffffu;
    SDL_GL_GetDrawableSize(window,&dw,&dh);
    memset(needed_vram,0,sizeof needed_vram);
    require_vram(x,y,w,h);
    if (state==1 && phase==3 && !mods && w==320 && h==240 && x+w<=1024 && y+h<=512)
        n=build_batch(x,y,w,h);
    glViewport(0,0,dw,dh);
    size_t upload=sync_dirty_vram(vram);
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
    int ordinary=!owner_pass||!n;
    if(ordinary)glDrawArrays(GL_TRIANGLES,0,3);
    int snapshot = 0;
    if (capture_at>0 && state==1 && phase==3 && dw==640 && dh==480) {
        finished_n++;
        snapshot = n && captured<2 && finished_n==capture_at+210*captured;
        if(snapshot){
            if(!ordinary)glDrawArrays(GL_TRIANGLES,0,3);
            glReadPixels(0,0,dw,dh,GL_RGBA,GL_UNSIGNED_BYTE,native_capture);
        }
    }
    staged=SDL_GetPerformanceCounter();
    if(n){
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,ownership[slot]);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,1024);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,320,240,GL_RED_INTEGER,GL_UNSIGNED_SHORT,
                        rr_gpu_owners+(y<<10)+x);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        upload+=320*240*sizeof *rr_gpu_owners;
        if(owner_pass){
            common(owner_program,x,y,w,h,dw,dh);
            glUniform1i(glGetUniformLocation(owner_program,"owner_map"),1);
            glUniform1ui(glGetUniformLocation(owner_program,"num_owners"),count+1);
            glBindBuffer(GL_SHADER_STORAGE_BUFFER,owner_materials[slot]);
            glBufferData(GL_SHADER_STORAGE_BUFFER,(count+1)*sizeof *owner_batch,owner_batch,GL_STREAM_DRAW);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,owner_materials[slot]);
            glDrawArrays(GL_TRIANGLES,0,3);
        }else{
        common(overlay,x,y,w,h,dw,dh);
        glUniform1i(glGetUniformLocation(overlay,"owner_map"),1);
        glBindBuffer(GL_ARRAY_BUFFER,vertices[slot]);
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
    }
    if(snapshot){
        glReadPixels(0,0,dw,dh,GL_RGBA,GL_UNSIGNED_BYTE,composed_capture);
        check_capture(x,y,w,h,dw,dh);
        write_capture(native_capture,dw,dh,"native");
        write_capture(composed_capture,dw,dh,"composed");
        captured++;
    }
    submitted=SDL_GetPerformanceCounter();
    static unsigned diagnostic_frame;
    int sample_swap=swap_diag&&state==1&&phase==3&&++diagnostic_frame%120==0;
    Uint64 fenced=submitted;
    if(sample_swap){glFinish();fenced=SDL_GetPerformanceCounter();}
    SDL_GL_SwapWindow(window);
    done=SDL_GetPerformanceCounter();
    if(sample_swap)
        printf("live GPU swap sample: frame=%u fence_ms=%.3f post_fence_swap_ms=%.3f\n",
               diagnostic_frame,(fenced-submitted)*1000.0/freq,(done-fenced)*1000.0/freq);
    if(trace && state==1 && phase==3){
        static unsigned frames, offered, eligible;
        static uint64_t covered,bytes;
        static double cpu, gpu, swap;
        frames++; offered+=count; eligible+=n/3;bytes+=upload;
        if(n)covered+=count_coverage(x,y,w,h);
        cpu+=(staged-begin)*1000.0/freq;
        gpu+=(submitted-staged)*1000.0/freq;
        swap+=(done-submitted)*1000.0/freq;
        if(frames==120){
            printf("live GPU: %u frames offered=%u eligible=%u owner_pixels=%llu (%.2f%%) base_ms=%.2f overlay_ms=%.2f swap_ms=%.2f upload_KiB=%.2f error=0x%x\n",
                   frames,offered,eligible,(unsigned long long)covered,
                   100.0*covered/(frames*320.0*240.0),cpu/frames,gpu/frames,swap/frames,bytes/(1024.0*frames),glGetError());
            frames=offered=eligible=0;covered=bytes=0;cpu=gpu=swap=0;
        }
    }
    clear_changed_owners();
    memset(rr_gpu_tiles,0,sizeof rr_gpu_tiles);
    rr_gpu_epoch=1;
    rr_gpu_owner=0;
    count=0;
    slot=(slot+1)%SLOTS;
}
void rr_gpu_close(void)
{
    if(context){rr_native_close();SDL_GL_DeleteContext(context);}
    context=NULL;
    rr_gpu_active=0;
    slot=0;
    memset(synced,0,sizeof synced);
    memset(pending_vram,0,sizeof pending_vram);
}
