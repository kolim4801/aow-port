/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/aow_render.h"

#define PRECISION "#ifdef GL_ES\nprecision mediump float;\n#endif\n"
#define VERTEX_INPUTS \
    PRECISION \
    "attribute vec2 a_position;\n" \
    "attribute vec2 a_uv;\n" \
    "varying vec2 v_uv;\n"
#define FRAGMENT_INPUTS \
    PRECISION \
    "uniform sampler2D u_texture;\n" \
    "varying vec2 v_uv;\n"
#define RGB_MASK \
    "vec3 rgbMask() {\n" \
    "    float i = mod(floor(gl_FragCoord.x), 3.0);\n" \
    "    return max(vec3(0.0), 1.0 - abs(vec3(0.0, 1.0, 2.0) - i));\n" \
    "}\n"

/* Sprites use top-left pixel coordinates. Post passes use clip space. */
static const char sprite_vertex[] =
    VERTEX_INPUTS
    "attribute vec4 a_color;\n"
    "uniform vec2 u_resolution;\n"
    "varying vec4 v_color;\n"
    "void main() {\n"
    "    vec2 p = a_position / u_resolution * 2.0 - 1.0;\n"
    "    gl_Position = vec4(p.x, -p.y, 0.0, 1.0);\n"
    "    v_uv = a_uv;\n"
    "    v_color = a_color;\n"
    "}\n";

static const char post_vertex[] =
    VERTEX_INPUTS
    "void main() {\n"
    "    gl_Position = vec4(a_position, 0.0, 1.0);\n"
    "    v_uv = a_uv;\n"
    "}\n";

static const char sprite_fragment[] =
    FRAGMENT_INPUTS
    "varying vec4 v_color;\n"
    "void main() {\n"
    "    gl_FragColor = texture2D(u_texture, v_uv) * v_color;\n"
    "}\n";

static const char passthrough_fragment[] =
    FRAGMENT_INPUTS
    "void main() {\n"
    "    gl_FragColor = texture2D(u_texture, v_uv);\n"
    "}\n";

static const char aperture_fragment[] =
    FRAGMENT_INPUTS RGB_MASK
    "void main() {\n"
    "    vec4 c = texture2D(u_texture, v_uv);\n"
    "    float scan = 1.0 - 0.18 * mod(floor(gl_FragCoord.y), 2.0);\n"
    "    gl_FragColor = vec4(c.rgb * (0.82 + 0.32 * rgbMask()) * scan, c.a);\n"
    "}\n";

/* u_texel_size is the reciprocal source texture size. */
static const char composite_fragment[] =
    FRAGMENT_INPUTS
    "uniform vec2 u_texel_size;\n"
    "void main() {\n"
    "    vec2 dx = vec2(u_texel_size.x, 0.0);\n"
    "    vec4 c = texture2D(u_texture, v_uv);\n"
    "    vec3 left = texture2D(u_texture, v_uv - dx).rgb;\n"
    "    vec3 right = texture2D(u_texture, v_uv + dx).rgb;\n"
    "    vec3 blur = 0.5 * c.rgb + 0.25 * (left + right);\n"
    "    vec3 luma = vec3(0.299, 0.587, 0.114);\n"
    "    vec3 rgb = blur + 0.7 * dot(c.rgb - blur, luma);\n"
    "    rgb += 0.12 * blur * blur;\n"
    "    float scan = 1.0 - 0.10 * mod(floor(gl_FragCoord.y), 2.0);\n"
    "    gl_FragColor = vec4(rgb * vec3(1.05, 1.0, 0.92) * scan, c.a);\n"
    "}\n";

static const char lcd_fragment[] =
    FRAGMENT_INPUTS RGB_MASK
    "void main() {\n"
    "    vec4 c = texture2D(u_texture, v_uv);\n"
    "    float grid = 1.0 - 0.22 * step(2.0, mod(floor(gl_FragCoord.y), 3.0));\n"
    "    gl_FragColor = vec4(c.rgb * (0.70 + 0.55 * rgbMask()) * grid, c.a);\n"
    "}\n";

const char *aow_shader_vertex_src(aow_shader_kind_t kind)
{
    if (kind == AOW_SHADER_SPRITE_BATCH) return sprite_vertex;
    if (kind >= AOW_SHADER_POST_PASSTHROUGH && kind <= AOW_SHADER_POST_LCD_SUBPIXEL)
        return post_vertex;
    return NULL;
}

const char *aow_shader_fragment_src(aow_shader_kind_t kind)
{
    switch (kind) {
    case AOW_SHADER_SPRITE_BATCH: return sprite_fragment;
    case AOW_SHADER_POST_PASSTHROUGH: return passthrough_fragment;
    case AOW_SHADER_POST_CRT_APERTURE: return aperture_fragment;
    case AOW_SHADER_POST_CRT_COMPOSITE: return composite_fragment;
    case AOW_SHADER_POST_LCD_SUBPIXEL: return lcd_fragment;
    default: return NULL;
    }
}

aow_shader_kind_t aow_shader_crt_mode_to_kind(aow_crt_mode_t mode)
{
    switch (mode) {
    case AOW_CRT_APERTURE: return AOW_SHADER_POST_CRT_APERTURE;
    case AOW_CRT_COMPOSITE: return AOW_SHADER_POST_CRT_COMPOSITE;
    case AOW_CRT_LCD_SUBPIXEL: return AOW_SHADER_POST_LCD_SUBPIXEL;
    case AOW_CRT_NONE:
    default: return AOW_SHADER_POST_PASSTHROUGH;
    }
}
