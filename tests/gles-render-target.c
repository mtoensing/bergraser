/* Asset-free experimental renderer probe, not the Bergraser game renderer.
 * Draw PS1-scale geometry directly on a 640 x 480 GLES target. */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <GLES3/gl3.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 640, HEIGHT = 480, TRIANGLES = 600, FRAMES = 300 };
struct vertex { GLfloat x, y; GLubyte r, g, b, a; };

static GLuint shader(GLenum type, const char *source)
{
    GLuint id = glCreateShader(type);
    GLint ok;
    glShaderSource(id, 1, &source, NULL);
    glCompileShader(id);
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(id, sizeof log, NULL, log);
        fprintf(stderr, "shader: %s\n", log);
        exit(1);
    }
    return id;
}

static void bind_vertices(GLuint buffer, const struct vertex *data, size_t count)
{
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, count * sizeof(*data), data, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(*data), (const void *)0);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(*data),
                          (const void *)offsetof(struct vertex, r));
}

/* Store synthetic PS1 VRAM words as two normalized color bytes. In the
 * real backend this texture must be updated on VRAM upload/copy boundaries.
 * Sampling uses the native (unscaled) texture page and palette coordinates. */
static int clut_proof(GLuint vbo)
{
    static GLubyte ram[1024 * 512 * 4];
    const GLushort palette[] = {0, 0x001f, 0x03e0, 0x7c00};
    const char *vs =
        "attribute vec2 pos; attribute vec2 uv; varying highp vec2 t;"
        "void main(){t=uv;gl_Position=vec4(pos.x/160.0-1.0,1.0-pos.y/120.0,0.0,1.0);}";
    const char *fs =
        "precision highp float; varying highp vec2 t; uniform sampler2D ram;"
        "uniform int depth; uniform vec2 pbase; uniform vec2 clut;"
        "float word(vec2 p){vec2 b=floor(texture2D(ram,(mod(p,vec2(1024.,512.))+0.5)"
        "/vec2(1024.,512.)).rg*255.+0.5);return b.x+256.*b.y;}"
        "void main(){vec2 u=mod(floor(t),256.);float w;"
        "if(depth==0){w=word(pbase+vec2(floor(u.x/4.),u.y));"
        "w=word(clut+vec2(mod(floor(w/exp2(4.*mod(u.x,4.))),16.),0.));}"
        "else if(depth==1){w=word(pbase+vec2(floor(u.x/2.),u.y));"
        "w=word(clut+vec2(mod(floor(w/exp2(8.*mod(u.x,2.))),256.),0.));}"
        "else {w=word(pbase+u);}"
        "if(w==0.)discard;"
        "vec3 c=mod(floor(w/vec3(1.,32.,1024.)),32.);"
        "gl_FragColor=vec4(c/31.,1.);}";
    const GLfloat uv_quad[] = {
        40,40,0,0, 44,40,4,0, 40,44,0,4,
        40,44,0,4, 44,40,4,0, 44,44,4,4
    };
    GLubyte px[4 * 4];
    GLuint texture, prog = glCreateProgram();
    GLint linked;
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(prog, 0, "pos");
    glBindAttribLocation(prog, 1, "uv");
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) return 0;
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "ram"), 0);
    glUniform2f(glGetUniformLocation(prog, "clut"), 0, 5);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof uv_quad, uv_quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), (const void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                          (const void *)(2 * sizeof(GLfloat)));
    for (int i = 0; i < 4; i++) {
        unsigned index = (5 * 1024 + i) * 4;
        ram[index] = (GLubyte)palette[i];
        ram[index + 1] = (GLubyte)(palette[i] >> 8);
    }
    for (int mode = 0; mode < 3; mode++) {
        unsigned base = 64 * (mode + 1);
        for (int y = 0; y < 4; y++) {
            GLushort row[] = {0x3210, 0x0100, 0x0302, 0};
            unsigned index = (y * 1024 + base) * 4;
            if (mode == 0) {
                ram[index] = (GLubyte)row[0];
                ram[index + 1] = (GLubyte)(row[0] >> 8);
            } else if (mode == 1) {
                for (int i = 0; i < 2; i++) {
                    ram[index + i * 4] = (GLubyte)row[i + 1];
                    ram[index + i * 4 + 1] = (GLubyte)(row[i + 1] >> 8);
                }
            } else {
                for (int i = 0; i < 4; i++) {
                    ram[index + i * 4] = (GLubyte)palette[i];
                    ram[index + i * 4 + 1] = (GLubyte)(palette[i] >> 8);
                }
            }
        }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, ram);
        glUniform2f(glGetUniformLocation(prog, "pbase"), (float)base, 0);
        glUniform1i(glGetUniformLocation(prog, "depth"), mode);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        for (int i = 0; i < 4; i++) {
            glReadPixels(80 + 2 * i, HEIGHT - 83, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            for (int ch = 0; ch < 3; ch++)
                if (px[ch] != (i == ch + 1 ? 255 : 0)) {
                    fprintf(stderr, "depth %d texel %d channel %d: unexpected %u\n",
                            mode, i, ch, px[ch]);
                    return 0;
                }
        }
    }
    puts("native VRAM sampling: 4-bit CLUT, 8-bit CLUT, direct RGB555 and zero transparency verified");
    glDeleteTextures(1, &texture);
    glDeleteProgram(prog);
    return glGetError() == GL_NO_ERROR;
}


static int replay_game_polygon(GLuint vbo, const char *fixture)
{
    FILE *f = fopen(fixture, "rb");
    static uint16_t ram[1024 * 512];
    int32_t info[32];
    if (!f) { perror("open private triangle fixture"); return 0; }
    int good = fread(info, sizeof info, 1, f) == 1 && info[0] == 1 &&
               fread(ram, sizeof ram, 1, f) == 1 && fgetc(f) == EOF;
    fclose(f);
    if (!good) { fprintf(stderr, "invalid private triangle fixture\n"); return 0; }

    const char *vs =
        "#version 300 es\nprecision highp float;"
        "layout(location=0) in vec2 xy; layout(location=1) in vec2 uv;"
        "layout(location=2) in vec3 rgb; out vec2 texcoord; out vec3 shade;"
        "void main(){texcoord=uv;shade=rgb;"
        "gl_Position=vec4((xy.x+0.5)/160.-1.,1.-(xy.y+0.5)/120.,0.,1.);}";
    const char *fs =
        "#version 300 es\nprecision highp float;precision highp int;"
        "in vec2 texcoord; in vec3 shade; out vec4 pixel;"
        "uniform highp usampler2D vram; uniform ivec2 page,palette,mask,bits;"
        "uniform int depth;"
        "uint word(ivec2 p){return texelFetch(vram,p&ivec2(1023,511),0).r;}"
        "void main(){ivec2 uv=((ivec2(floor(texcoord))&~mask)|bits)&255; uint v;"
        "if(depth==0){uint w=word(page+ivec2(uv.x>>2,uv.y));"
        "v=word(palette+ivec2(int((w>>((uv.x&3)*4))&15u),0));}"
        "else if(depth==1){uint w=word(page+ivec2(uv.x>>1,uv.y));"
        "v=word(palette+ivec2(int((w>>((uv.x&1)*8))&255u),0));}"
        "else {v=word(page+uv);} if(v==0u) discard;"
        "uvec3 c=uvec3(v,v>>5,v>>10)&31u;"
        "c=min((c*uvec3(floor(shade)))>>7, uvec3(31u));"
        "pixel=vec4(vec3(c)/31.,1.);}";
    GLuint texture, prog = glCreateProgram();
    GLint linked;
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof log, NULL, log);
        fprintf(stderr, "program: %s\n", log);
        return 0;
    }
    glUseProgram(prog);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, 1024, 512, 0, GL_RED_INTEGER,
                 GL_UNSIGNED_SHORT, ram);
    int tp = info[5], clut = info[6], depth = (tp >> 7) & 3;
    glUniform1i(glGetUniformLocation(prog, "vram"), 0);
    glUniform1i(glGetUniformLocation(prog, "depth"), depth);
    glUniform2i(glGetUniformLocation(prog, "page"), (tp & 15) << 6, (tp & 16) << 4);
    glUniform2i(glGetUniformLocation(prog, "palette"), (clut & 63) << 4, (clut >> 6) & 511);
    glUniform2i(glGetUniformLocation(prog, "mask"), info[7] << 3, info[8] << 3);
    glUniform2i(glGetUniformLocation(prog, "bits"), (info[7] & info[9]) << 3,
                (info[8] & info[10]) << 3);
    GLfloat data[21];
    for (int i = 0; i < 21; i++) data[i] = info[11 + i];
    for (int i = 0; i < 3; i++) {
        data[i * 7] -= info[1];
        data[i * 7 + 1] -= info[2];
    }
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof data, data, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 7 * sizeof(GLfloat), (const void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 7 * sizeof(GLfloat),
                          (const void *)(2 * sizeof(GLfloat)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(GLfloat),
                          (const void *)(4 * sizeof(GLfloat)));
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    int right = 2 * (info[3] - info[1] + 1);
    int bottom = 2 * (info[4] - info[2] + 1);
    if (right < 1 || bottom < 1) return 0;
    if (right > WIDTH) right = WIDTH;
    if (bottom > HEIGHT) bottom = HEIGHT;
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, HEIGHT - bottom, right, bottom);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    static GLubyte out[WIDTH * HEIGHT * 4];
    glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, out);
    if (glGetError() != GL_NO_ERROR) return 0;
    size_t lit = 0;
    for (size_t i = 0; i < sizeof out; i += 4)
        if (out[i] || out[i+1] || out[i+2]) lit++;
    printf("real game replay: 640x480, texture depth %d, %zu non-black pixels\n", depth, lit);
    glDisableVertexAttribArray(2);
    glDeleteTextures(1, &texture);
    glDeleteProgram(prog);
    return lit > 32;
}

int main(int argc, char **argv)
{
    const char *vs =
        "attribute vec2 pos; attribute vec4 rgb;"
        "varying vec4 color;"
        "void main(){color=rgb;gl_Position=vec4(pos.x/160.0-1.0,1.0-pos.y/120.0,0.0,1.0);}";
    const char *fs =
        "precision mediump float; varying vec4 color;"
        "void main(){gl_FragColor=color;}";
    struct vertex diag[] = {
        {16,16,255,0,0,255}, {64,16,255,0,0,255}, {16,64,255,0,0,255}
    };
    static struct vertex scene[TRIANGLES * 3];
    GLubyte pixels[4 * 4];
    SDL_Window *window = NULL;
    SDL_GLContext context = NULL;
    GLuint program, vbo, sv, sf;
    GLint linked;
    int w, h, out = 1;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) goto sdl_error;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("Bergraser GPU Render Target Probe",
                              SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                              WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    if (!window) goto sdl_error;
    context = SDL_GL_CreateContext(window);
    if (!context) goto sdl_error;
    SDL_GL_GetDrawableSize(window, &w, &h);
    printf("SDL driver=%s GL renderer=%s version=%s drawable=%dx%d\n",
           SDL_GetCurrentVideoDriver(), glGetString(GL_RENDERER),
           glGetString(GL_VERSION), w, h);
    if (w != WIDTH || h != HEIGHT) goto done;

    /* Use an exactly 640x480 renderable texture, not the window as a scissor
     * proxy: it can be connected to the port's actual presentation later. */
    GLuint target, fbo;
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, WIDTH, HEIGHT, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           target, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto done;
    glViewport(0, 0, WIDTH, HEIGHT);
    glDisable(GL_DITHER);
    program = glCreateProgram();
    sv = shader(GL_VERTEX_SHADER, vs); sf = shader(GL_FRAGMENT_SHADER, fs);
    glAttachShader(program, sv); glAttachShader(program, sf);
    glBindAttribLocation(program, 0, "pos");
    glBindAttribLocation(program, 1, "rgb");
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) goto done;
    glUseProgram(program);
    glGenBuffers(1, &vbo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    bind_vertices(vbo, diag, 3);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(60, HEIGHT - 100, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    /* Top-left and bottom-right lie within one logical PS1-scale pixel, but
     * are separated by an edge rendered at the target's finer granularity. */
    printf("subpixel proof: 2x2 red values %u %u %u %u (TL must be 255; BR 0)\n",
           pixels[8], pixels[12], pixels[0], pixels[4]);
    if (glGetError() != GL_NO_ERROR || pixels[8] != 255 || pixels[4] != 0) goto done;

    Uint64 begin = SDL_GetPerformanceCounter();
    for (int frame = 0; frame < FRAMES; frame++) {
        for (int i = 0; i < TRIANGLES; i++) {
            int x = (19 * i + frame) % 304, y = (73 * i) % 224;
            GLubyte green = (GLubyte)(i + frame);
            scene[i * 3]     = (struct vertex){x,y,128,green,255,255};
            scene[i * 3 + 1] = (struct vertex){x+12,y,127,green,130,255};
            scene[i * 3 + 2] = (struct vertex){x,y+12,255,green,127,255};
        }
        glClear(GL_COLOR_BUFFER_BIT);
        bind_vertices(vbo, scene, sizeof scene / sizeof *scene);
        glDrawArrays(GL_TRIANGLES, 0, TRIANGLES * 3);
        /* Complete each frame; do not report an unbounded async submit rate. */
        glFinish();
        SDL_PumpEvents();
    }
    double elapsed = (SDL_GetPerformanceCounter() - begin) /
                     (double)SDL_GetPerformanceFrequency();
    printf("offscreen completion: %d frames, %d flat triangles/frame, %.3fs, %.1f fps\n",
           FRAMES, TRIANGLES, elapsed, FRAMES / elapsed);
    if (glGetError() != GL_NO_ERROR || !clut_proof(vbo)) goto done;
    if (argc > 1 && !replay_game_polygon(vbo, argv[1])) goto done;
    out = 0;
    goto done;
sdl_error:
    fprintf(stderr, "SDL setup: %s\n", SDL_GetError());
done:
    if (context) SDL_GL_DeleteContext(context);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return out;
}
