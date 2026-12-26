/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/aow_render.h"

#include <SDL.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

bool aow_gles2_draw_overlay(aow_gles2_t *g, const aow_surface_t *surface, aow_rect_t viewport);

typedef unsigned int GLuint, GLenum, GLbitfield;
typedef int GLint, GLsizei;
typedef unsigned char GLboolean;
typedef char GLchar;
typedef float GLfloat;
typedef ptrdiff_t GLsizeiptr;

#ifdef _WIN32
#define GL_CALL __stdcall
#else
#define GL_CALL
#endif

enum {
    GL_VERSION = 0x1F02, GL_EXTENSIONS = 0x1F03, GL_SCISSOR_TEST = 0x0C11,
    GL_TRIANGLES = 4, GL_FLOAT = 0x1406, GL_UNSIGNED_BYTE = 0x1401, GL_RGBA = 0x1908,
    GL_BLEND = 0x0BE2, GL_SRC_ALPHA = 0x0302, GL_ONE_MINUS_SRC_ALPHA = 0x0303,
    GL_COLOR_BUFFER_BIT = 0x4000, GL_ARRAY_BUFFER = 0x8892, GL_STREAM_DRAW = 0x88E0,
    GL_TEXTURE_2D = 0x0DE1, GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_MAG_FILTER = 0x2800,
    GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_CLAMP_TO_EDGE = 0x812F,
    GL_NEAREST = 0x2600, GL_LINEAR = 0x2601, GL_VERTEX_SHADER = 0x8B31,
    GL_FRAGMENT_SHADER = 0x8B30, GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82,
    GL_FRAMEBUFFER = 0x8D40, GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
    BATCH_VERTICES = 1024 * 6
};

#define GL_API(X) \
    X(GLenum, GetError, (void)) \
    X(const unsigned char *, GetString, (GLenum)) \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, Clear, (GLbitfield)) \
    X(void, Enable, (GLenum)) \
    X(void, Disable, (GLenum)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
    X(GLuint, CreateShader, (GLenum)) \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, CompileShader, (GLuint)) \
    X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
    X(void, DeleteShader, (GLuint)) \
    X(GLuint, CreateProgram, (void)) \
    X(void, AttachShader, (GLuint, GLuint)) \
    X(void, BindAttribLocation, (GLuint, GLuint, const GLchar *)) \
    X(void, LinkProgram, (GLuint)) \
    X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, DeleteProgram, (GLuint)) \
    X(void, UseProgram, (GLuint)) \
    X(GLint, GetUniformLocation, (GLuint, const GLchar *)) \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, GenBuffers, (GLsizei, GLuint *)) \
    X(void, DeleteBuffers, (GLsizei, const GLuint *)) \
    X(void, BindBuffer, (GLenum, GLuint)) \
    X(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum)) \
    X(void, EnableVertexAttribArray, (GLuint)) \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, GenTextures, (GLsizei, GLuint *)) \
    X(void, DeleteTextures, (GLsizei, const GLuint *)) \
    X(void, BindTexture, (GLenum, GLuint)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))

#define FBO_API(X) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
    X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(GLenum, CheckFramebufferStatus, (GLenum))

typedef struct { GLfloat x, y, u, v; uint8_t rgba[4]; } vertex_t;

struct aow_gles2 {
    SDL_Window *window;
    SDL_GLContext context;
#define DECLARE(ret, name, args) ret (GL_CALL *name) args;
    GL_API(DECLARE)
    FBO_API(DECLARE)
#undef DECLARE
    GLuint programs[AOW_SHADER_POST_LCD_SUBPIXEL + 1], vbo, texture, fbo, target, overlay;
    GLint filter, resolution, texel_size;
    bool fbo_supported, presented;
    aow_rect_t view;
    GLsizei count;
    vertex_t vertices[BATCH_VERTICES];
};

static bool has_extension(const char *list, const char *name)
{
    if (!list) return false;
    size_t n = strlen(name);
    const char *p = list;
    while ((p = strstr(p, name)) != NULL) {
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0')) return true;
        p += n;
    }
    return false;
}

static bool load_api(aow_gles2_t *g)
{
#define LOAD(ret, name, args) do { \
    void *sym = SDL_GL_GetProcAddress("gl" #name); \
    _Static_assert(sizeof(g->name) == sizeof(sym), "GL pointer size mismatch"); \
    if (!sym) return false; \
    memcpy(&g->name, &sym, sizeof(g->name)); \
} while (0);
    GL_API(LOAD)
#undef LOAD
    const char *version = (const char *)g->GetString(GL_VERSION);

    int major = 0, minor = 0;
    bool es = version && !strncmp(version, "OpenGL ES", 9);
    if (version) {
        const char *v = version;
        while (*v && (*v < '0' || *v > '9')) ++v;
        (void)sscanf(v, "%d.%d", &major, &minor);
    }
    const char *extensions = major >= 3 ? NULL : (const char *)g->GetString(GL_EXTENSIONS);
    bool core = (es && major >= 2) || (!es && major >= 3) ||
                has_extension(extensions, "GL_ARB_framebuffer_object");
    bool ext = !core && has_extension(extensions, "GL_EXT_framebuffer_object");
    g->fbo_supported = core || ext;
#define OPTIONAL(ret, name, args) do { \
    void *sym = g->fbo_supported ? SDL_GL_GetProcAddress(ext ? "gl" #name "EXT" : "gl" #name) : NULL; \
    if (!sym) g->fbo_supported = false; \
    else memcpy(&g->name, &sym, sizeof(g->name)); \
} while (0);
    FBO_API(OPTIONAL)
#undef OPTIONAL
    return true;
}

static GLuint compile_stage(aow_gles2_t *g, GLenum type, const char *src)
{
    GLuint id = g->CreateShader(type);
    if (!id) return 0;
    GLint ok = 0;
    g->ShaderSource(id, 1, &src, NULL);
    g->CompileShader(id);
    g->GetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (ok) return id;
    g->DeleteShader(id);
    return 0;
}

static GLuint make_program(aow_gles2_t *g, aow_shader_kind_t kind)
{
    GLuint vs = compile_stage(g, GL_VERTEX_SHADER, aow_shader_vertex_src(kind));
    GLuint fs = compile_stage(g, GL_FRAGMENT_SHADER, aow_shader_fragment_src(kind));
    GLuint p = vs && fs ? g->CreateProgram() : 0;
    if (p) {
        GLint ok = 0;
        g->AttachShader(p, vs);
        g->AttachShader(p, fs);
        g->BindAttribLocation(p, 0, "a_position");
        g->BindAttribLocation(p, 1, "a_uv");
        g->BindAttribLocation(p, 2, "a_color");
        g->LinkProgram(p);
        g->GetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { g->DeleteProgram(p); p = 0; }
    }
    if (vs) g->DeleteShader(vs);
    if (fs) g->DeleteShader(fs);
    return p;
}

static SDL_GLContext new_context(SDL_Window *window, int profile, int minor)
{
    if (SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, profile) ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2) ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor)) return NULL;
    return SDL_GL_CreateContext(window);
}

aow_gles2_t *aow_gles2_create(struct SDL_Window *window, const aow_render_config_t *config)
{
    if (!window || !config || config->headless) return NULL;
    aow_gles2_t *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    g->window = window;
    g->context = new_context(window, SDL_GL_CONTEXT_PROFILE_ES, 0);
    if (!g->context) g->context = new_context(window, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, 1);
    if (!g->context || SDL_GL_MakeCurrent(window, g->context) || !load_api(g)) goto fail;
    SDL_GL_SetSwapInterval(config->vsync ? 1 : 0);
    g->filter = config->scale_filter == AOW_FILTER_BILINEAR ? GL_LINEAR : GL_NEAREST;
    for (int i = 0; i <= AOW_SHADER_POST_LCD_SUBPIXEL; ++i) {
        g->programs[i] = make_program(g, (aow_shader_kind_t)i);
        if (!g->programs[i]) goto fail;
    }
    g->resolution = g->GetUniformLocation(g->programs[AOW_SHADER_SPRITE_BATCH], "u_resolution");
    g->texel_size = g->GetUniformLocation(g->programs[AOW_SHADER_POST_CRT_COMPOSITE], "u_texel_size");
    g->GenBuffers(1, &g->vbo);
    g->BindBuffer(GL_ARRAY_BUFFER, g->vbo);
    for (GLuint i = 0; i < 3; ++i) g->EnableVertexAttribArray(i);
    g->VertexAttribPointer(0, 2, GL_FLOAT, 0, sizeof(vertex_t), NULL);
    g->VertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(vertex_t), (const void *)offsetof(vertex_t, u));
    g->VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(vertex_t), (const void *)offsetof(vertex_t, rgba));
    g->BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, 1, GL_ONE_MINUS_SRC_ALPHA);
    if (!g->vbo || g->GetError()) goto fail;
    return g;
fail:
    aow_gles2_destroy(g);
    return NULL;
}

static void drop_target(aow_gles2_t *g)
{
    if (g->fbo) g->DeleteFramebuffers(1, &g->fbo);
    if (g->target) g->DeleteTextures(1, &g->target);
    g->fbo = g->target = 0;
}

void aow_gles2_destroy(aow_gles2_t *g)
{
    if (!g) return;
    if (g->context) {
        if (!SDL_GL_MakeCurrent(g->window, g->context) &&
            g->DeleteTextures && g->DeleteBuffers && g->DeleteProgram &&
            g->DeleteFramebuffers) {
            drop_target(g);
            if (g->overlay) g->DeleteTextures(1, &g->overlay);
            if (g->vbo) g->DeleteBuffers(1, &g->vbo);
            for (int i = 0; i <= AOW_SHADER_POST_LCD_SUBPIXEL; ++i)
                if (g->programs[i]) g->DeleteProgram(g->programs[i]);
        }
        SDL_GL_DeleteContext(g->context);
    }
    free(g);
}

static GLuint make_texture(aow_gles2_t *g, int w, int h, const void *data)
{
    GLuint id = 0;
    g->GenTextures(1, &id);
    if (!id) return 0;
    g->BindTexture(GL_TEXTURE_2D, id);
    g->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, g->filter);
    g->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, g->filter);
    g->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    if (!g->GetError()) return id;
    g->DeleteTextures(1, &id);
    return 0;
}

uint32_t aow_gles2_upload_texture(aow_gles2_t *g, const aow_surface_t *s)
{
    size_t row;
    if (!g || !s || !s->rgba || !s->width || !s->height || s->width > INT32_MAX ||
        s->height > INT32_MAX || aow_mul_size_overflow(s->width, 4, &row) ||
        s->stride < row || s->height - 1 > (SIZE_MAX - row) / s->stride) return 0;
    if (row == s->stride) return make_texture(g, s->width, s->height, s->rgba);
    uint8_t *packed = malloc(row * s->height);
    if (!packed) return 0;
    for (uint32_t y = 0; y < s->height; ++y)
        memcpy(packed + y * row, s->rgba + y * s->stride, row);
    GLuint id = make_texture(g, s->width, s->height, packed);
    free(packed);
    return id;
}

void aow_gles2_delete_texture(void *userdata, uint32_t texture)
{
    aow_gles2_t *g = userdata;
    if (!g || !texture) return;
    if (texture == g->texture) aow_gles2_flush(g);
    GLuint id = texture;
    g->DeleteTextures(1, &id);
}

static void resize_target(aow_gles2_t *g, int w, int h)
{
    drop_target(g);
    if (!g->fbo_supported) return;
    g->target = make_texture(g, w, h, NULL);
    if (!g->target) return;
    g->GenFramebuffers(1, &g->fbo);
    if (g->fbo) {
        g->BindFramebuffer(GL_FRAMEBUFFER, g->fbo);
        g->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g->target, 0);
        GLenum status = g->CheckFramebufferStatus(GL_FRAMEBUFFER);
        g->BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!g->GetError() && status == GL_FRAMEBUFFER_COMPLETE) return;
    }
    drop_target(g);
    g->GetError();
}

void aow_gles2_begin(aow_gles2_t *g, aow_rect_t viewport, aow_color_t clear)
{
    if (!g) return;
    g->count = 0;
    g->presented = false;
    if (viewport.w <= 0 || viewport.h <= 0) {
        g->view = (aow_rect_t){0};
        return;
    }
    if (g->view.w != viewport.w || g->view.h != viewport.h)
        resize_target(g, viewport.w, viewport.h);
    int width, height;
    SDL_GL_GetDrawableSize(g->window, &width, &height);
    g->view = viewport;
    g->view.y = height - viewport.y - viewport.h;
    if (g->fbo) g->BindFramebuffer(GL_FRAMEBUFFER, 0);
    g->Disable(GL_SCISSOR_TEST);
    g->ClearColor(0, 0, 0, 1);
    g->Clear(GL_COLOR_BUFFER_BIT);
    if (g->fbo) {
        g->BindFramebuffer(GL_FRAMEBUFFER, g->fbo);
        g->Viewport(0, 0, viewport.w, viewport.h);
    } else {
        g->Viewport(g->view.x, g->view.y, viewport.w, viewport.h);
        g->Enable(GL_SCISSOR_TEST);
        g->Scissor(g->view.x, g->view.y, viewport.w, viewport.h);
    }
    g->ClearColor(clear.r / 255.f, clear.g / 255.f, clear.b / 255.f, clear.a / 255.f);
    g->Clear(GL_COLOR_BUFFER_BIT);
    g->Disable(GL_SCISSOR_TEST);
    g->Enable(GL_BLEND);
    g->UseProgram(g->programs[AOW_SHADER_SPRITE_BATCH]);
    /* The vertex shader maps viewport-local pixels to orthographic clip space. */
    g->Uniform2f(g->resolution, (float)viewport.w, (float)viewport.h);
}

static void quad(aow_gles2_t *g, float x, float y, float w, float h, aow_color_t c)
{
    static const unsigned corners[] = {0, 1, 2, 2, 1, 3};
    for (int i = 0; i < 6; ++i) {
        float u = (float)(corners[i] & 1), v = (float)(corners[i] >> 1);
        g->vertices[g->count++] = (vertex_t){x + w*u, y + h*v, u, v, {c.r, c.g, c.b, c.a}};
    }
}

void aow_gles2_flush(aow_gles2_t *g)
{
    if (!g || !g->count) return;
    g->BindTexture(GL_TEXTURE_2D, g->texture);
    g->BufferData(GL_ARRAY_BUFFER, g->count * sizeof(vertex_t), g->vertices, GL_STREAM_DRAW);
    g->DrawArrays(GL_TRIANGLES, 0, g->count);
    g->count = 0;
}

void aow_gles2_draw_sprite(aow_gles2_t *g, const aow_sprite_t *sprite, aow_rect_t dst, aow_color_t tint)
{
    if (!g || !g->view.w || g->presented || !sprite || !sprite->gl_tex ||
        dst.w <= 0 || dst.h <= 0 || !tint.a) return;
    if (g->texture != sprite->gl_tex || g->count == BATCH_VERTICES) aow_gles2_flush(g);
    g->texture = sprite->gl_tex;
    quad(g, dst.x, dst.y, dst.w, dst.h, tint);
}

/* The framebuffer is tightly packed and contains straight-alpha software pixels. */
bool aow_gles2_draw_overlay(aow_gles2_t *g, const aow_surface_t *surface, aow_rect_t viewport)
{
    if (!g || !surface || !surface->rgba || surface->stride != (size_t)surface->width * 4) return false;
    aow_gles2_flush(g);
    if (!g->overlay) g->overlay = make_texture(g, surface->width, surface->height, surface->rgba);
    else {
        g->BindTexture(GL_TEXTURE_2D, g->overlay);
        g->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surface->width, surface->height, 0,
                      GL_RGBA, GL_UNSIGNED_BYTE, surface->rgba);
    }
    if (!g->overlay || g->GetError()) return false;
    aow_sprite_t sprite = {.gl_tex = g->overlay};
    aow_gles2_draw_sprite(g, &sprite, (aow_rect_t){-viewport.x, -viewport.y,
                          (int32_t)surface->width, (int32_t)surface->height},
                          (aow_color_t){255, 255, 255, 255});
    return true;
}

static void post_pass(aow_gles2_t *g)
{
    aow_rect_t r = g->view;
    g->BindFramebuffer(GL_FRAMEBUFFER, 0);
    g->Viewport(r.x, r.y, r.w, r.h);
    g->Disable(GL_BLEND);
    /* The FBO and the fullscreen quad both use bottom-left UV origins. */
    g->texture = g->target;
    quad(g, -1, -1, 2, 2, (aow_color_t){255, 255, 255, 255});
    aow_gles2_flush(g);
}

bool aow_gles2_present(aow_gles2_t *g, aow_crt_mode_t mode)
{
    if (!g || !g->view.w || g->presented) return false;
    aow_gles2_flush(g);
    if (g->fbo) {
        g->UseProgram(g->programs[aow_shader_crt_mode_to_kind(mode)]);
        if (mode == AOW_CRT_COMPOSITE)
            g->Uniform2f(g->texel_size, 1.f / g->view.w, 1.f / g->view.h);
        post_pass(g);
    }
    if (g->GetError()) return false;
    SDL_GL_SwapWindow(g->window);
    g->presented = true;
    return true;
}

bool aow_gles2_readback(aow_gles2_t *g, aow_surface_t *out)
{
    if (!g || !out || !g->view.w) return false;
    aow_rect_t r = g->view;
    aow_surface_t image = {0};
    if (!aow_soft_create(&image, r.w, r.h)) return false;
    aow_gles2_flush(g);
    if (g->fbo) {
        /* Recreate the post pass after swap, when backbuffer contents are undefined. */
        if (g->presented) post_pass(g);
        else r.x = r.y = 0;
    }
    g->ReadPixels(r.x, r.y, r.w, r.h, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba);
    if (g->GetError()) {
        aow_soft_destroy(&image);
        return false;
    }
    for (int y = 0; y < r.h / 2; ++y) {
        uint8_t *top = image.rgba + y * image.stride;
        uint8_t *bottom = image.rgba + (r.h - 1 - y) * image.stride;
        for (size_t i = 0; i < image.stride; ++i) {
            uint8_t tmp = top[i];
            top[i] = bottom[i];
            bottom[i] = tmp;
        }
    }
    *out = image;
    return true;
}
