/* Off-display EGL correctness fixture for the actual 640x480 owner shader.
 * Uses synthetic VRAM/palette only. Requires Mesa surfaceless EGL or similar. */
#include <assert.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include "live-gpu.c"

u8 RAM[0x200000],SPAD[0x400];
unsigned long long g_cycles,g_deadline;
void mods_draw(u32 *p,int pitch,int w,int h) {(void)p;(void)pitch;(void)w;(void)h;}
void rr_native_init(void) {}
void rr_native_close(void) {}

int main(void)
{
    EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major,minor,n;
    assert(d!=EGL_NO_DISPLAY&&eglInitialize(d,&major,&minor));
    assert(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint wanted[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    EGLConfig cfg;
    assert(eglChooseConfig(d,wanted,&cfg,1,&n)&&n==1);
    const EGLint size[]={EGL_WIDTH,640,EGL_HEIGHT,480,EGL_NONE};
    const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    EGLSurface surface=eglCreatePbufferSurface(d,cfg,size);
    EGLContext ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,version);
    assert(surface!=EGL_NO_SURFACE&&ctx!=EGL_NO_CONTEXT);
    assert(eglMakeCurrent(d,surface,surface,ctx));
    GLuint p=program(owner_vs,owner_fs);
    assert(p);
    static u16 pixels[1024*512],owners[320*240];
    for(int y=0;y<240;y++)for(int x=0;x<320;x++)pixels[y*1024+x]=0x03e0;
    for(int y=256;y<264;y++)pixels[y*1024+960]=0x0210;
    pixels[480*1024+1]=0x001f;
    pixels[480*1024+2]=0x7c00;
    owners[2*320+2]=1;
    struct triangle t={
      {{0,0,0,0,128,128,128},{8,0,8,0,128,128,128},{0,8,0,8,128,128,128}},
      0,0,0,0,0,0,0
    };
    build_material(&t,1,960,256,0,480,0);
    texture(0,GL_R16UI,1024,512);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,pixels);
    texture(1,GL_R16UI,320,240);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,320,240,GL_RED_INTEGER,GL_UNSIGNED_SHORT,owners);
    GLuint owned;
    glGenBuffers(1,&owned);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,owned);
    glBufferData(GL_SHADER_STORAGE_BUFFER,2*sizeof *owner_batch,owner_batch,GL_STATIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,owned);
    common(p,0,0,320,240,640,480);
    glUniform1i(glGetUniformLocation(p,"owner_map"),1);
    glUniform1ui(glGetUniformLocation(p,"num_owners"),2);
    glDisable(GL_DITHER);
    glViewport(0,0,640,480);
    glDrawArrays(GL_TRIANGLES,0,3);
    GLubyte out[12];
    glReadPixels(3,475,3,1,GL_RGBA,GL_UNSIGNED_BYTE,out);
    assert(glGetError()==GL_NO_ERROR);
    assert(out[0]==0&&out[1]==255&&out[2]==0);
    assert(out[4]==255&&out[5]==0&&out[6]==0);
    assert(out[8]==0&&out[9]==0&&out[10]==255);
    printf("640x480 EGL owner shader: fallback green; same native cell resolved to independent red/blue samples (%s)\n",
           glGetString(GL_RENDERER));
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(d,ctx);eglDestroySurface(d,surface);eglTerminate(d);
    return 0;
}
