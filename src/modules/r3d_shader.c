/* r3d_shader.c -- Internal R3D shader module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_shader.h"
#include <r3d_config.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

#include "../common/r3d_helper.h"
#include "../r3d_core_state.h"

// ========================================
// SHADER CODE INCLUDES
// ========================================

#include <shaders/color.frag.h>
#include <shaders/screen.vert.h>
#include <shaders/cubemap.vert.h>
#include <shaders/blur_down.frag.h>
#include <shaders/blur_up.frag.h>
#include <shaders/pyramid.frag.h>
#include <shaders/ssao.frag.h>
#include <shaders/ssgi.frag.h>
#include <shaders/ssr.frag.h>
#include <shaders/dof_coc.frag.h>
#include <shaders/dof_down.frag.h>
#include <shaders/dof_blur.frag.h>
#include <shaders/bloom_down.frag.h>
#include <shaders/bloom_up.frag.h>
#include <shaders/luminance.frag.h>
#include <shaders/exposure_adapt.frag.h>
#include <shaders/smaa_blending_weigths.vert.h>
#include <shaders/smaa_blending_weigths.frag.h>
#include <shaders/smaa_edge_detection.vert.h>
#include <shaders/smaa_edge_detection.frag.h>
#include <shaders/cubemap_from_equirectangular.frag.h>
#include <shaders/cubemap_irradiance.frag.h>
#include <shaders/cubemap_prefilter.frag.h>
#include <shaders/cubemap_procedural_sky.frag.h>
#include <shaders/cubemap_custom_sky.frag.h>
#include <shaders/scene.vert.h>
#include <shaders/geometry.frag.h>
#include <shaders/forward.frag.h>
#include <shaders/unlit.frag.h>
#include <shaders/depth.frag.h>
#include <shaders/depth_cube.frag.h>
#include <shaders/decal.frag.h>
#include <shaders/skybox.vert.h>
#include <shaders/skybox.frag.h>
#include <shaders/ambient.frag.h>
#include <shaders/lighting.frag.h>
#include <shaders/compose.frag.h>
#include <shaders/fog.frag.h>
#include <shaders/vfog_transmittance.frag.h>
#include <shaders/vfog_radiance.frag.h>
#include <shaders/vfog_compose.frag.h>
#include <shaders/dof.frag.h>
#include <shaders/bloom.frag.h>
#include <shaders/auto_exposure.frag.h>
#include <shaders/screen.frag.h>
#include <shaders/output.frag.h>
#include <shaders/fxaa.frag.h>
#include <shaders/taa.frag.h>
#include <shaders/smaa.vert.h>
#include <shaders/smaa.frag.h>
#include <shaders/visualizer.frag.h>
#include <shaders/common_copy.frag.h>
#include <shaders/common_nearest.frag.h>
#include <shaders/common_linear.frag.h>
#include <shaders/up_bicubic.frag.h>
#include <shaders/up_fsr_easu.frag.h>
#include <shaders/up_fsr_rcas.frag.h>
#include <shaders/down_rgss.frag.h>
#include <shaders/down_pdss.frag.h>

// ========================================
// MODULE STATE
// ========================================

struct r3d_mod_shader R3D_MOD_SHADER;

// ========================================
// INTERNAL MACROS
// ========================================

#define DECL_SHADER(type, category, shader_name) \
    type* shader_name = &R3D_MOD_SHADER.category.shader_name

#define DECL_SHADER_INDEXED(type, category, shader_name, index) \
    type* shader_name = &R3D_MOD_SHADER.category.shader_name[index]

#define DECL_SHADER_SELECT(type, category, shader_name, custom)                 \
    type* shader_name = ((custom) == NULL)                                      \
        ? &R3D_MOD_SHADER.category.shader_name                                  \
        : &(custom)->program->category.shader_name

#define DECL_SHADER_SELECT_INDEXED(type, category, shader_name, custom, index)  \
    type* shader_name = ((custom) == NULL)                                      \
        ? &R3D_MOD_SHADER.category.shader_name[index]                           \
        : &(custom)->program->category.shader_name[index]

#define LOAD_SHADER(shader_name, vsCode, fsCode)                                \
do {                                                                            \
    shader_name->id = load_shader((vsCode), (fsCode));                          \
    if (shader_name->id == 0) {                                                 \
        R3D_TRACELOG(LOG_ERROR, "Failed to load shader '" #shader_name "'");    \
        return false;                                                           \
    }                                                                           \
} while(0)

#define LOAD_SHADER_EX(shader_name, desc)                                       \
do {                                                                            \
    R3D_STACK_SCOPE(&R3D.stack, shader_source_reserve(&(desc)))                 \
    {                                                                           \
        const char *vsCode = NULL, *fsCode = NULL;                              \
        if (!shader_source_build(&vsCode, &fsCode, &R3D.stack, &(desc)))        \
        {                                                                       \
            R3D_TRACELOG(LOG_ERROR, "Failed to build '" #shader_name "' shader sources"); \
            R3D_STACK_SCOPE_EXIT(R3D.stack);                                    \
        }                                                                       \
        shader_name->id = load_shader(vsCode, fsCode);                          \
        if (shader_name->id == 0)                                               \
        {                                                                       \
            R3D_TRACELOG(LOG_ERROR, "Failed to load shader '" #shader_name "'");\
            R3D_STACK_SCOPE_EXIT(R3D.stack);                                    \
        }                                                                       \
    }                                                                           \
    if (shader_name->id == 0) return false;                                     \
} while(0)

#define USE_SHADER(shader_name)                                                 \
do {                                                                            \
    glUseProgram(shader_name->id);                                              \
} while(0)                                                                      \

#define GET_LOCATION(shader_name, uniform)                                      \
do {                                                                            \
    shader_name->uniform.loc = glGetUniformLocation(                            \
        shader_name->id, #uniform                                               \
    );                                                                          \
} while(0)

#define SET_SAMPLER(shader_name, uniform, value)                                \
do {                                                                            \
    GLint loc = glGetUniformLocation(shader_name->id, #uniform);                \
    glUniform1i(loc, (int)(value));                                             \
    shader_name->uniform.slot = (int)(value);                                   \
} while(0)

#define SET_UNIFORM_BUFFER(shader_name, uniform, slot)                          \
do {                                                                            \
    GLuint idx = glGetUniformBlockIndex(shader_name->id, #uniform);             \
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(shader_name->id, idx, slot); \
} while(0)                                                                      \

#define UNLOAD_SHADER(shader_name)                                              \
do {                                                                            \
    if (R3D_MOD_SHADER.shader_name.id != 0)                                     \
    {                                                                           \
        glDeleteProgram(R3D_MOD_SHADER.shader_name.id);                         \
    }                                                                           \
} while(0)

#define UNLOAD_SHADERS(shader_name)                                             \
do {                                                                            \
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(R3D_MOD_SHADER.shader_name); i++)   \
    {                                                                           \
        if (R3D_MOD_SHADER.shader_name[i].id != 0)                              \
        {                                                                       \
            glDeleteProgram(R3D_MOD_SHADER.shader_name[i].id);                  \
        }                                                                       \
    }                                                                           \
} while(0)

// ========================================
// INTERNAL STRUCTURES
// ========================================

typedef struct {
    const char* vsTemplate; // Vertex shader template source (mandatory, must not be NULL)
    const char** vsDefines; // Vertex shader defines (may be NULL)
    int vsDefineCount;      // Number of vertex defines (ignored if vsDefines is NULL)

    const char* fsTemplate; // Fragment shader template source (mandatory, must not be NULL)
    const char** fsDefines; // Fragment shader defines (may be NULL)
    int fsDefineCount;      // Number of fragment defines (ignored if fsDefines is NULL)

    const char* userCode;   // Optional user code to inject (NULL if none)
} shader_source_desc_t;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/*
 * Returns the total allocation size required to build the vertex and fragment shader sources.
 */
static size_t shader_source_reserve(const shader_source_desc_t* desc);

/*
 * Builds the vertex and fragment shader sources.
 * May return the original template if no changes are needed, or NULL on failure.
 */
static bool shader_source_build(const char** vsOut, const char** fsOut, r3d_stack_t** stack, const shader_source_desc_t* desc);

/**
 * Initializes the sampler locations for the given shader program.
 */
static void set_custom_samplers(GLuint id, r3d_shader_custom_t* custom);

// ========================================
// SHADER COMPLING / LINKING FUNCTIONS
// ========================================

static GLuint compile_shader(const char* source, GLenum shaderType)
{
    GLuint shader = glCreateShader(shaderType);
    if (shader == 0)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to create shader object");
        return 0;
    }

    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);

    int success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        char infoLog[512];
        glGetShaderInfoLog(shader, 512, NULL, infoLog);
        const char* type_str = (shaderType == GL_VERTEX_SHADER) ? "vertex" : "fragment";
        R3D_TRACELOG(LOG_ERROR, "%s shader compilation failed: %s", type_str, infoLog);
        glDeleteShader(shader);
        return 0;
    }

    return shader;
}

static GLuint link_shader(GLuint vertShader, GLuint fragShader)
{
    GLuint program = glCreateProgram();
    if (program == 0)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to create shader program");
        return 0;
    }

    glAttachShader(program, vertShader);
    glAttachShader(program, fragShader);
    glLinkProgram(program);

    int success;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success)
    {
        char infoLog[512];
        glGetProgramInfoLog(program, 512, NULL, infoLog);
        R3D_TRACELOG(LOG_ERROR, "Shader program linking failed: %s", infoLog);
        glDeleteProgram(program);
        return 0;
    }

    glDetachShader(program, vertShader);
    glDetachShader(program, fragShader);

    return program;
}

/*
 * Binds every built-in uniform block used by the program to its slot.
 */
static void bind_uniform_blocks(GLuint program)
{
    static const struct { const char* name; int slot; } BLOCKS[] = {
        {"FrameBlock",      R3D_SHADER_BLOCK_SLOT_FRAME},
        {"ViewBlock",       R3D_SHADER_BLOCK_SLOT_VIEW},
        {"EnvBlock",        R3D_SHADER_BLOCK_SLOT_ENV},
        {"FxBlock",         R3D_SHADER_BLOCK_SLOT_FX},
        {"LightBlock",      R3D_SHADER_BLOCK_SLOT_LIGHT},
        {"TemporalBlock",   R3D_SHADER_BLOCK_SLOT_TEMPORAL},
        {"UserBlock",       R3D_SHADER_BLOCK_SLOT_USER},
    };

    for (int i = 0; i < (int)R3D_ARRAY_SIZE(BLOCKS); i++)
    {
        GLuint idx = glGetUniformBlockIndex(program, BLOCKS[i].name);
        if (idx != GL_INVALID_INDEX) glUniformBlockBinding(program, idx, BLOCKS[i].slot);
    }
}

/*
 * Binds the samplers shared by every program to their slot.
 */
static void bind_shared_samplers(GLuint program)
{
    static const struct { const char* name; int slot; } SAMPLERS[] = {
        {"uLightDataTex",       R3D_SHADER_SAMPLER_LIGHT_DATA},
        {"uLightClusterTex",    R3D_SHADER_SAMPLER_LIGHT_CLUSTERS},
        {"uLightIndexTex",      R3D_SHADER_SAMPLER_LIGHT_INDICES},
    };

    glUseProgram(program);

    for (int i = 0; i < (int)R3D_ARRAY_SIZE(SAMPLERS); i++)
    {
        GLint loc = glGetUniformLocation(program, SAMPLERS[i].name);
        if (loc >= 0) glUniform1i(loc, SAMPLERS[i].slot);
    }
}

static GLuint load_shader(const char* vsCode, const char* fsCode)
{
    GLuint vs = compile_shader(vsCode, GL_VERTEX_SHADER);
    if (vs == 0) return 0;

    GLuint fs = compile_shader(fsCode, GL_FRAGMENT_SHADER);
    if (fs == 0)
    {
        glDeleteShader(vs);
        return 0;
    }

    GLuint program = link_shader(vs, fs);

    glDeleteShader(vs);
    glDeleteShader(fs);

    if (program != 0)
    {
        bind_uniform_blocks(program);
        bind_shared_samplers(program);
    }

    return program;
}

// ========================================
// SHADER LOADING FUNCTIONS
// ========================================

bool r3d_shader_load_prepare_blur_down(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_blur_down_t, prepare, blurDown);
    LOAD_SHADER(blurDown, SCREEN_VERT, BLUR_DOWN_FRAG);

    USE_SHADER(blurDown);
    SET_SAMPLER(blurDown, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_prepare_blur_up(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_blur_up_t, prepare, blurUp);
    LOAD_SHADER(blurUp, SCREEN_VERT, BLUR_UP_FRAG);

    USE_SHADER(blurUp);
    SET_SAMPLER(blurUp, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_prepare_pyramid(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"PYRAMID"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = PYRAMID_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_pyramid_t, prepare, pyramid);
    LOAD_SHADER_EX(pyramid, desc);

    SET_UNIFORM_BUFFER(pyramid, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    USE_SHADER(pyramid);
    SET_SAMPLER(pyramid, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_prepare_downsample(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"DOWNSAMPLE"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = PYRAMID_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };


    DECL_SHADER(r3d_shader_prepare_downsample_t, prepare, downsample);
    LOAD_SHADER_EX(downsample, desc);

    USE_SHADER(downsample);
    SET_SAMPLER(downsample, uSelectorTex, R3D_SHADER_SAMPLER_BUFFER_SELECTOR);
    SET_SAMPLER(downsample, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_prepare_ssao_depth(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"DEPTH_MIP"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSAO_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_ssao_depth_t, prepare, ssaoDepth);
    LOAD_SHADER_EX(ssaoDepth, desc);

    SET_UNIFORM_BUFFER(ssaoDepth, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(ssaoDepth, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(ssaoDepth);
    SET_SAMPLER(ssaoDepth, uDepthTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

static bool load_prepare_ssao(r3d_shader_custom_t* custom, int temporal)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"OCCLUSION", "TEMPORAL"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSAO_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = 1 + temporal,
        .userCode      = NULL,
    };

    DECL_SHADER_INDEXED(r3d_shader_prepare_ssao_t, prepare, ssao, temporal);
    LOAD_SHADER_EX(ssao, desc);

    SET_UNIFORM_BUFFER(ssao, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(ssao, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(ssao, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    GET_LOCATION(ssao, uMaxLevel);

    USE_SHADER(ssao);
    SET_SAMPLER(ssao, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);
    SET_SAMPLER(ssao, uDepthTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_prepare_ssao(r3d_shader_custom_t* custom)
{
    return load_prepare_ssao(custom, 0);
}

bool r3d_shader_load_prepare_ssao_temporal(r3d_shader_custom_t* custom)
{
    return load_prepare_ssao(custom, 1);
}

static bool load_prepare_ssao_denoise(r3d_shader_custom_t* custom, int temporal)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"DENOISE", "TEMPORAL"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSAO_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = 1 + temporal,
        .userCode      = NULL,
    };

    DECL_SHADER_INDEXED(r3d_shader_prepare_ssao_denoise_t, prepare, ssaoDenoise, temporal);
    LOAD_SHADER_EX(ssaoDenoise, desc);

    SET_UNIFORM_BUFFER(ssaoDenoise, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    GET_LOCATION(ssaoDenoise, uBlurBeta);
    GET_LOCATION(ssaoDenoise, uFinalApply);

    USE_SHADER(ssaoDenoise);
    SET_SAMPLER(ssaoDenoise, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(ssaoDenoise, uDepthTex, R3D_SHADER_SAMPLER_SOURCE_2D_1);

    return true;
}

bool r3d_shader_load_prepare_ssao_denoise(r3d_shader_custom_t* custom)
{
    return load_prepare_ssao_denoise(custom, 0);
}

bool r3d_shader_load_prepare_ssao_denoise_temporal(r3d_shader_custom_t* custom)
{
    return load_prepare_ssao_denoise(custom, 1);
}

bool r3d_shader_load_prepare_ssao_accumulate(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"ACCUMULATE"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSAO_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_ssao_accumulate_t, prepare, ssaoAccumulate);
    LOAD_SHADER_EX(ssaoAccumulate, desc);

    GET_LOCATION(ssaoAccumulate, uHistoryValid);

    USE_SHADER(ssaoAccumulate);
    SET_SAMPLER(ssaoAccumulate, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(ssaoAccumulate, uDepthTex, R3D_SHADER_SAMPLER_SOURCE_2D_1);
    SET_SAMPLER(ssaoAccumulate, uHistoryTex, R3D_SHADER_SAMPLER_SOURCE_2D_2);
    SET_SAMPLER(ssaoAccumulate, uVelocityTex, R3D_SHADER_SAMPLER_BUFFER_VELOCITY);
    SET_SAMPLER(ssaoAccumulate, uSelectorTex, R3D_SHADER_SAMPLER_BUFFER_SELECTOR);

    return true;
}

bool r3d_shader_load_prepare_ssgi(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"INTEGRATE"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSGI_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_ssgi_t, prepare, ssgi);
    LOAD_SHADER_EX(ssgi, desc);

    SET_UNIFORM_BUFFER(ssgi, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(ssgi, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    GET_LOCATION(ssgi, uMaxLevel);
    GET_LOCATION(ssgi, uRadianceMaxLevel);

    USE_SHADER(ssgi);
    SET_SAMPLER(ssgi, uRadianceTex, R3D_SHADER_SAMPLER_BUFFER_RADIANCE);
    SET_SAMPLER(ssgi, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_HALF);
    SET_SAMPLER(ssgi, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);

    return true;
}

bool r3d_shader_load_prepare_ssgi_resolve(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"RESOLVE"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSGI_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_ssgi_resolve_t, prepare, ssgiResolve);
    LOAD_SHADER_EX(ssgiResolve, desc);

    SET_UNIFORM_BUFFER(ssgiResolve, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    USE_SHADER(ssgiResolve);
    SET_SAMPLER(ssgiResolve, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(ssgiResolve, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_HALF);
    SET_SAMPLER(ssgiResolve, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);

    return true;
}

bool r3d_shader_load_prepare_ssgi_blur(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    const char* FS_DEFINES[] = {"BLUR"};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .vsDefines     = NULL,
        .vsDefineCount = 0,
        .fsTemplate    = SSGI_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER(r3d_shader_prepare_ssgi_blur_t, prepare, ssgiBlur);
    LOAD_SHADER_EX(ssgiBlur, desc);

    SET_UNIFORM_BUFFER(ssgiBlur, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    GET_LOCATION(ssgiBlur, uStepWidth);

    USE_SHADER(ssgiBlur);
    SET_SAMPLER(ssgiBlur, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(ssgiBlur, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_HALF);
    SET_SAMPLER(ssgiBlur, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);

    return true;
}

bool r3d_shader_load_prepare_ssr(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_ssr_t, prepare, ssr);
    LOAD_SHADER(ssr, SCREEN_VERT, SSR_FRAG);

    SET_UNIFORM_BUFFER(ssr, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(ssr, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(ssr);

    SET_SAMPLER(ssr, uRadianceTex, R3D_SHADER_SAMPLER_BUFFER_RADIANCE);
    SET_SAMPLER(ssr, uSpecularTex, R3D_SHADER_SAMPLER_BUFFER_SPECULAR);
    SET_SAMPLER(ssr, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);
    SET_SAMPLER(ssr, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_prepare_dof_coc(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_dof_coc_t, prepare, dofCoc);
    LOAD_SHADER(dofCoc, SCREEN_VERT, DOF_COC_FRAG);

    SET_UNIFORM_BUFFER(dofCoc, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(dofCoc);
    SET_SAMPLER(dofCoc, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_prepare_dof_down(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_dof_down_t, prepare, dofDown);
    LOAD_SHADER(dofDown, SCREEN_VERT, DOF_DOWN_FRAG);

    USE_SHADER(dofDown);
    SET_SAMPLER(dofDown, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(dofDown, uCoCTex, R3D_SHADER_SAMPLER_BUFFER_DOF_COC);

    return true;
}

bool r3d_shader_load_prepare_dof_blur(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_dof_blur_t, prepare, dofBlur);
    LOAD_SHADER(dofBlur, SCREEN_VERT, DOF_BLUR_FRAG);

    SET_UNIFORM_BUFFER(dofBlur, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(dofBlur);
    SET_SAMPLER(dofBlur, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_DOF);     //< RGB: Color | A: CoC
    SET_SAMPLER(dofBlur, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_prepare_bloom_down(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_bloom_down_t, prepare, bloomDown);
    LOAD_SHADER(bloomDown, SCREEN_VERT, BLOOM_DOWN_FRAG);

    SET_UNIFORM_BUFFER(bloomDown, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    GET_LOCATION(bloomDown, uTexelSize);
    GET_LOCATION(bloomDown, uFirstPass);

    USE_SHADER(bloomDown);
    SET_SAMPLER(bloomDown, uTexture, R3D_SHADER_SAMPLER_BUFFER_BLOOM);

    return true;
}

bool r3d_shader_load_prepare_bloom_up(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_bloom_up_t, prepare, bloomUp);
    LOAD_SHADER(bloomUp, SCREEN_VERT, BLOOM_UP_FRAG);

    GET_LOCATION(bloomUp, uTexelSize);
    GET_LOCATION(bloomUp, uWeight);

    USE_SHADER(bloomUp);
    SET_SAMPLER(bloomUp, uTexture, R3D_SHADER_SAMPLER_BUFFER_BLOOM);

    return true;
}

bool r3d_shader_load_prepare_luminance(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_luminance_t, prepare, luminance);
    LOAD_SHADER(luminance, SCREEN_VERT, LUMINANCE_FRAG);

    USE_SHADER(luminance);
    SET_SAMPLER(luminance, uSourceTex, R3D_SHADER_SAMPLER_BUFFER_LUMINANCE);

    return true;
}

bool r3d_shader_load_prepare_exposure_adapt(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_exposure_adapt_t, prepare, exposureAdapt);

    LOAD_SHADER(exposureAdapt, SCREEN_VERT, EXPOSURE_ADAPT_FRAG);

    GET_LOCATION(exposureAdapt, uDeltaTime);
    GET_LOCATION(exposureAdapt, uMinLogLum);
    GET_LOCATION(exposureAdapt, uMaxLogLum);
    GET_LOCATION(exposureAdapt, uSpeedUp);
    GET_LOCATION(exposureAdapt, uSpeedDown);
    GET_LOCATION(exposureAdapt, uExposureCompLog);

    USE_SHADER(exposureAdapt);
    SET_SAMPLER(exposureAdapt, uMeasuredLogLumTex, R3D_SHADER_SAMPLER_BUFFER_LUMINANCE);
    SET_SAMPLER(exposureAdapt, uPrevAutoExposureTex, R3D_SHADER_SAMPLER_BUFFER_EXPOSURE);

    return true;
}

static bool load_prepare_smaa_edge_detection(r3d_shader_custom_t* custom, int index)
{
    R3D_UNUSED(custom);

    char defQualityPreset[32] = {0};
    r3d_string_format(defQualityPreset, sizeof(defQualityPreset), "QUALITY_PRESET %i", index);

    const char* VS_DEFINES[] = {defQualityPreset};
    const char* FS_DEFINES[] = {defQualityPreset};

    shader_source_desc_t desc = {
        .vsTemplate    = SMAA_EDGE_DETECTION_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = SMAA_EDGE_DETECTION_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER_INDEXED(r3d_shader_prepare_smaa_edge_detection_t, prepare, smaaEdgeDetection, index);
    LOAD_SHADER_EX(smaaEdgeDetection, desc);

    SET_UNIFORM_BUFFER(smaaEdgeDetection, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    USE_SHADER(smaaEdgeDetection);
    SET_SAMPLER(smaaEdgeDetection, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);

    return true;
}

bool r3d_shader_load_prepare_smaa_edge_detection_low(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_edge_detection(custom, R3D_ANTI_ALIASING_PRESET_LOW);
}

bool r3d_shader_load_prepare_smaa_edge_detection_medium(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_edge_detection(custom, R3D_ANTI_ALIASING_PRESET_MEDIUM);
}

bool r3d_shader_load_prepare_smaa_edge_detection_high(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_edge_detection(custom, R3D_ANTI_ALIASING_PRESET_HIGH);
}

bool r3d_shader_load_prepare_smaa_edge_detection_ultra(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_edge_detection(custom, R3D_ANTI_ALIASING_PRESET_ULTRA);
}

static bool load_prepare_smaa_blending_weights(r3d_shader_custom_t* custom, int index)
{
    R3D_UNUSED(custom);

    char defQualityPreset[32] = {0};
    r3d_string_format(defQualityPreset, sizeof(defQualityPreset), "QUALITY_PRESET %i", index);

    const char* VS_DEFINES[] = {defQualityPreset};
    const char* FS_DEFINES[] = {defQualityPreset};

    shader_source_desc_t desc = {
        .vsTemplate    = SMAA_BLENDING_WEIGTHS_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = SMAA_BLENDING_WEIGTHS_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = NULL,
    };

    DECL_SHADER_INDEXED(r3d_shader_prepare_smaa_blending_weights_t, prepare, smaaBlendingWeights, index);
    LOAD_SHADER_EX(smaaBlendingWeights, desc);

    SET_UNIFORM_BUFFER(smaaBlendingWeights, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    USE_SHADER(smaaBlendingWeights);
    SET_SAMPLER(smaaBlendingWeights, uEdgesTex, R3D_SHADER_SAMPLER_BUFFER_SMAA_EDGES);
    SET_SAMPLER(smaaBlendingWeights, uAreaTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(smaaBlendingWeights, uSearchTex, R3D_SHADER_SAMPLER_SOURCE_2D_1);

    return true;
}

bool r3d_shader_load_prepare_smaa_blending_weights_low(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_blending_weights(custom, R3D_ANTI_ALIASING_PRESET_LOW);
}

bool r3d_shader_load_prepare_smaa_blending_weights_medium(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_blending_weights(custom, R3D_ANTI_ALIASING_PRESET_MEDIUM);
}

bool r3d_shader_load_prepare_smaa_blending_weights_high(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_blending_weights(custom, R3D_ANTI_ALIASING_PRESET_HIGH);
}

bool r3d_shader_load_prepare_smaa_blending_weights_ultra(r3d_shader_custom_t* custom)
{
    return load_prepare_smaa_blending_weights(custom, R3D_ANTI_ALIASING_PRESET_ULTRA);
}

bool r3d_shader_load_prepare_cubemap_from_equirectangular(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_cubemap_from_equirectangular_t, prepare, cubemapFromEquirectangular);
    LOAD_SHADER(cubemapFromEquirectangular, CUBEMAP_VERT, CUBEMAP_FROM_EQUIRECTANGULAR_FRAG);

    GET_LOCATION(cubemapFromEquirectangular, uMatProj);
    GET_LOCATION(cubemapFromEquirectangular, uMatView);

    USE_SHADER(cubemapFromEquirectangular);
    SET_SAMPLER(cubemapFromEquirectangular, uPanoramaTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_prepare_cubemap_irradiance(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_cubemap_irradiance_t, prepare, cubemapIrradiance);
    LOAD_SHADER(cubemapIrradiance, CUBEMAP_VERT, CUBEMAP_IRRADIANCE_FRAG);

    GET_LOCATION(cubemapIrradiance, uMatProj);
    GET_LOCATION(cubemapIrradiance, uMatView);
    GET_LOCATION(cubemapIrradiance, uSourceLevel);
    GET_LOCATION(cubemapIrradiance, uSourceLevelSize);

    USE_SHADER(cubemapIrradiance);
    SET_SAMPLER(cubemapIrradiance, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_CUBE_0);

    return true;
}

bool r3d_shader_load_prepare_cubemap_prefilter(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_cubemap_prefilter_t, prepare, cubemapPrefilter);
    LOAD_SHADER(cubemapPrefilter, CUBEMAP_VERT, CUBEMAP_PREFILTER_FRAG);

    GET_LOCATION(cubemapPrefilter, uMatProj);
    GET_LOCATION(cubemapPrefilter, uMatView);
    GET_LOCATION(cubemapPrefilter, uSourceNumLevels);
    GET_LOCATION(cubemapPrefilter, uSourceFaceSize);
    GET_LOCATION(cubemapPrefilter, uRoughness);
    GET_LOCATION(cubemapPrefilter, uSampleCount);

    USE_SHADER(cubemapPrefilter);
    SET_SAMPLER(cubemapPrefilter, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_CUBE_0);

    return true;
}

bool r3d_shader_load_prepare_cubemap_procedural_sky(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_prepare_cubemap_procedural_sky_t, prepare, cubemapProceduralSky);
    LOAD_SHADER(cubemapProceduralSky, CUBEMAP_VERT, CUBEMAP_PROCEDURAL_SKY_FRAG);

    GET_LOCATION(cubemapProceduralSky, uMatProj);
    GET_LOCATION(cubemapProceduralSky, uMatView);
    GET_LOCATION(cubemapProceduralSky, uSkyTopColor);
    GET_LOCATION(cubemapProceduralSky, uSkyHorizonColor);
    GET_LOCATION(cubemapProceduralSky, uSkyHorizonCurve);
    GET_LOCATION(cubemapProceduralSky, uSkyEnergy);
    GET_LOCATION(cubemapProceduralSky, uGroundBottomColor);
    GET_LOCATION(cubemapProceduralSky, uGroundHorizonColor);
    GET_LOCATION(cubemapProceduralSky, uGroundHorizonCurve);
    GET_LOCATION(cubemapProceduralSky, uGroundEnergy);
    GET_LOCATION(cubemapProceduralSky, uSunDirection);
    GET_LOCATION(cubemapProceduralSky, uSunColor);
    GET_LOCATION(cubemapProceduralSky, uSunSize);
    GET_LOCATION(cubemapProceduralSky, uSunCurve);
    GET_LOCATION(cubemapProceduralSky, uSunEnergy);

    USE_SHADER(cubemapProceduralSky);

    return true;
}

bool r3d_shader_load_prepare_cubemap_custom_sky(r3d_shader_custom_t* custom)
{
    R3D_ASSERT(custom != NULL);

    if (strstr(custom->program->userCode, "void fragment()") == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Compiling a sky shader without 'fragment()' entry point");
        return false;
    }

    shader_source_desc_t desc = {
        .vsTemplate = CUBEMAP_VERT,
        .fsTemplate = CUBEMAP_CUSTOM_SKY_FRAG,
        .userCode   = custom->program->userCode,
    };

    r3d_shader_prepare_cubemap_custom_sky_t* cubemapCustomSky = &custom->program->prepare.cubemapCustomSky;
    LOAD_SHADER_EX(cubemapCustomSky, desc);

    SET_UNIFORM_BUFFER(cubemapCustomSky, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    if (strstr(custom->program->userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(cubemapCustomSky, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(cubemapCustomSky, uMatProj);
    GET_LOCATION(cubemapCustomSky, uMatView);

    USE_SHADER(cubemapCustomSky);
    set_custom_samplers(cubemapCustomSky->id, custom);

    return true;
}

static bool load_scene_geometry(r3d_shader_custom_t* custom, r3d_shader_geometry_variant_t variant)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "GEOMETRY", "MOTION", NULL};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "GEOMETRY", "MOTION"};

    const char* userCode = custom ? custom->program->userCode : NULL;
    bool motion = (variant == R3D_SHADER_GEOMETRY_MOTION);

    // Previous position of a user vertex stage: evaluated again (#pragma motion vertex), or same offset as now
    int vsDefineCount = 2 + motion;
    if (motion && userCode && strstr(userCode, "void vertex()"))
    {
        VS_DEFINES[vsDefineCount++] = custom->program->motionVertex ? "MOTION_USER_PREVIOUS" : "MOTION_USER_OFFSET";
    }

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = vsDefineCount,
        .fsTemplate    = GEOMETRY_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES) - !motion,
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT_INDEXED(r3d_shader_scene_geometry_t, scene, geometry, custom, variant);
    LOAD_SHADER_EX(geometry, desc);

    SET_UNIFORM_BUFFER(geometry, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(geometry, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(geometry, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(geometry, uMatNormal);
    GET_LOCATION(geometry, uMatModel);
    GET_LOCATION(geometry, uAlbedoColor);
    GET_LOCATION(geometry, uEmissionEnergy);
    GET_LOCATION(geometry, uEmissionColor);
    GET_LOCATION(geometry, uTexCoordOffset);
    GET_LOCATION(geometry, uTexCoordScale);
    GET_LOCATION(geometry, uInstancing);
    GET_LOCATION(geometry, uSkinning);
    GET_LOCATION(geometry, uBillboard);
    GET_LOCATION(geometry, uAlphaCutoff);
    GET_LOCATION(geometry, uNormalScale);
    GET_LOCATION(geometry, uOcclusion);
    GET_LOCATION(geometry, uRoughness);
    GET_LOCATION(geometry, uMetalness);
    GET_LOCATION(geometry, uSpecular);

    USE_SHADER(geometry);

    SET_SAMPLER(geometry, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(geometry, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);
    SET_SAMPLER(geometry, uNormalMap, R3D_SHADER_SAMPLER_MAP_NORMAL);
    SET_SAMPLER(geometry, uEmissionMap, R3D_SHADER_SAMPLER_MAP_EMISSION);
    SET_SAMPLER(geometry, uOrmMap, R3D_SHADER_SAMPLER_MAP_ORM);

    if (motion)
    {
        SET_SAMPLER(geometry, uPrevBoneMatricesTex, R3D_SHADER_SAMPLER_PREV_BONE_MATRICES);
        GET_LOCATION(geometry, uMatPrevModel);
    }

    if (custom != NULL)
    {
        set_custom_samplers(geometry->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_geometry(r3d_shader_custom_t* custom)
{
    return load_scene_geometry(custom, R3D_SHADER_GEOMETRY_BASE);
}

bool r3d_shader_load_scene_geometry_motion(r3d_shader_custom_t* custom)
{
    return load_scene_geometry(custom, R3D_SHADER_GEOMETRY_MOTION);
}

bool r3d_shader_load_scene_forward(r3d_shader_custom_t* custom)
{
    char defNumIlluminationProbes[32] = {0};
    char defNumReflectionProbes[32]   = {0};

    r3d_string_format(defNumIlluminationProbes, sizeof(defNumIlluminationProbes), "MAX_ILLUMINATION_PROBES %i", R3D_SHADER_PROBE_ILLUMINATION_UBO_CAP);
    r3d_string_format(defNumReflectionProbes, sizeof(defNumReflectionProbes), "MAX_REFLECTION_PROBES %i", R3D_SHADER_PROBE_REFLECTION_UBO_CAP);

    const char* VS_DEFINES[] = {"STAGE_VERT", "FORWARD"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "FORWARD", defNumIlluminationProbes, defNumReflectionProbes};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = FORWARD_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_forward_t, scene, forward, custom);
    LOAD_SHADER_EX(forward, desc);

    SET_UNIFORM_BUFFER(forward, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(forward, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(forward, EnvBlock, R3D_SHADER_BLOCK_SLOT_ENV);
    SET_UNIFORM_BUFFER(forward, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(forward, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(forward, uMatNormal);
    GET_LOCATION(forward, uMatModel);
    GET_LOCATION(forward, uAlbedoColor);
    GET_LOCATION(forward, uEmissionColor);
    GET_LOCATION(forward, uEmissionEnergy);
    GET_LOCATION(forward, uTexCoordOffset);
    GET_LOCATION(forward, uTexCoordScale);
    GET_LOCATION(forward, uInstancing);
    GET_LOCATION(forward, uSkinning);
    GET_LOCATION(forward, uBillboard);
    GET_LOCATION(forward, uAlphaCutoff);
    GET_LOCATION(forward, uCutoffSign);
    GET_LOCATION(forward, uNormalScale);
    GET_LOCATION(forward, uOcclusion);
    GET_LOCATION(forward, uRoughness);
    GET_LOCATION(forward, uMetalness);
    GET_LOCATION(forward, uSpecular);
    GET_LOCATION(forward, uViewPosition);

    USE_SHADER(forward);

    SET_SAMPLER(forward, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(forward, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);
    SET_SAMPLER(forward, uEmissionMap, R3D_SHADER_SAMPLER_MAP_EMISSION);
    SET_SAMPLER(forward, uNormalMap, R3D_SHADER_SAMPLER_MAP_NORMAL);
    SET_SAMPLER(forward, uOrmMap, R3D_SHADER_SAMPLER_MAP_ORM);
    SET_SAMPLER(forward, uShadowDirTex, R3D_SHADER_SAMPLER_SHADOW_DIR);
    SET_SAMPLER(forward, uShadowSpotTex, R3D_SHADER_SAMPLER_SHADOW_SPOT);
    SET_SAMPLER(forward, uShadowOmniTex, R3D_SHADER_SAMPLER_SHADOW_OMNI);
    SET_SAMPLER(forward, uIrradianceTex, R3D_SHADER_SAMPLER_IBL_IRRADIANCE);
    SET_SAMPLER(forward, uPrefilterTex, R3D_SHADER_SAMPLER_IBL_PREFILTER);
    SET_SAMPLER(forward, uBrdfLutTex, R3D_SHADER_SAMPLER_IBL_BRDF_LUT);

    if (custom != NULL)
    {
        set_custom_samplers(forward->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_unlit(r3d_shader_custom_t *custom)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "UNLIT"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "UNLIT"};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = UNLIT_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_unlit_t, scene, unlit, custom);
    LOAD_SHADER_EX(unlit, desc);

    SET_UNIFORM_BUFFER(unlit, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(unlit, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(unlit, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(unlit, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(unlit, uMatNormal);
    GET_LOCATION(unlit, uMatModel);
    GET_LOCATION(unlit, uAlbedoColor);
    GET_LOCATION(unlit, uTexCoordOffset);
    GET_LOCATION(unlit, uTexCoordScale);
    GET_LOCATION(unlit, uInstancing);
    GET_LOCATION(unlit, uSkinning);
    GET_LOCATION(unlit, uBillboard);
    GET_LOCATION(unlit, uAlphaCutoff);
    GET_LOCATION(unlit, uCutoffSign);

    USE_SHADER(unlit);

    SET_SAMPLER(unlit, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(unlit, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);

    if (custom != NULL)
    {
        set_custom_samplers(unlit->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_background(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_scene_background_t, scene, background);
    LOAD_SHADER(background, SCREEN_VERT, COLOR_FRAG);
    GET_LOCATION(background, uColor);

    return true;
}

bool r3d_shader_load_scene_skybox(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_scene_skybox_t, scene, skybox);
    LOAD_SHADER(skybox, SKYBOX_VERT, SKYBOX_FRAG);

    GET_LOCATION(skybox, uMatInvView);
    GET_LOCATION(skybox, uMatInvProj);
    GET_LOCATION(skybox, uRotation);
    GET_LOCATION(skybox, uEnergy);
    GET_LOCATION(skybox, uLod);

    USE_SHADER(skybox);

    SET_SAMPLER(skybox, uSkyMap, R3D_SHADER_SAMPLER_SOURCE_CUBE_0);

    return true;
}

bool r3d_shader_load_scene_depth(r3d_shader_custom_t* custom)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "DEPTH"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "DEPTH"};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = DEPTH_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_depth_t, scene, depth, custom);
    LOAD_SHADER_EX(depth, desc);

    SET_UNIFORM_BUFFER(depth, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(depth, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(depth, uMatModel);
    GET_LOCATION(depth, uMatInvView);
    GET_LOCATION(depth, uMatViewProj);
    GET_LOCATION(depth, uAlbedoColor);
    GET_LOCATION(depth, uTexCoordOffset);
    GET_LOCATION(depth, uTexCoordScale);
    GET_LOCATION(depth, uInstancing);
    GET_LOCATION(depth, uSkinning);
    GET_LOCATION(depth, uBillboard);
    GET_LOCATION(depth, uAlphaCutoff);

    USE_SHADER(depth);

    SET_SAMPLER(depth, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(depth, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);

    if (custom != NULL)
    {
        set_custom_samplers(depth->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_depth_cube(r3d_shader_custom_t* custom)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "DEPTH_CUBE"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "DEPTH_CUBE"};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = DEPTH_CUBE_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_depth_cube_t, scene, depthCube, custom);
    LOAD_SHADER_EX(depthCube, desc);

    SET_UNIFORM_BUFFER(depthCube, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(depthCube, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(depthCube, uMatModel);
    GET_LOCATION(depthCube, uMatInvView);
    GET_LOCATION(depthCube, uMatViewProj);
    GET_LOCATION(depthCube, uAlbedoColor);
    GET_LOCATION(depthCube, uTexCoordOffset);
    GET_LOCATION(depthCube, uTexCoordScale);
    GET_LOCATION(depthCube, uInstancing);
    GET_LOCATION(depthCube, uSkinning);
    GET_LOCATION(depthCube, uBillboard);
    GET_LOCATION(depthCube, uAlphaCutoff);
    GET_LOCATION(depthCube, uViewPosition);
    GET_LOCATION(depthCube, uFar);

    USE_SHADER(depthCube);

    SET_SAMPLER(depthCube, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(depthCube, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);

    if (custom != NULL)
    {
        set_custom_samplers(depthCube->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_probe_forward(r3d_shader_custom_t* custom)
{
    char defNumIlluminationProbes[32] = {0};
    char defNumReflectionProbes[32]   = {0};

    r3d_string_format(defNumIlluminationProbes, sizeof(defNumIlluminationProbes), "MAX_ILLUMINATION_PROBES %i", R3D_SHADER_PROBE_ILLUMINATION_UBO_CAP);
    r3d_string_format(defNumReflectionProbes, sizeof(defNumReflectionProbes), "MAX_REFLECTION_PROBES %i", R3D_SHADER_PROBE_REFLECTION_UBO_CAP);

    const char* VS_DEFINES[] = {"STAGE_VERT", "PROBE", "PROBE_FORWARD"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "PROBE", "PROBE_FORWARD", defNumIlluminationProbes, defNumReflectionProbes};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = FORWARD_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_probe_forward_t, scene, probeForward, custom);
    LOAD_SHADER_EX(probeForward, desc);

    SET_UNIFORM_BUFFER(probeForward, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(probeForward, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(probeForward, EnvBlock, R3D_SHADER_BLOCK_SLOT_ENV);
    SET_UNIFORM_BUFFER(probeForward, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(probeForward, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(probeForward, uMatNormal);
    GET_LOCATION(probeForward, uMatModel);
    GET_LOCATION(probeForward, uMatView);
    GET_LOCATION(probeForward, uMatInvView);
    GET_LOCATION(probeForward, uMatViewProj);
    GET_LOCATION(probeForward, uAlbedoColor);
    GET_LOCATION(probeForward, uEmissionColor);
    GET_LOCATION(probeForward, uEmissionEnergy);
    GET_LOCATION(probeForward, uTexCoordOffset);
    GET_LOCATION(probeForward, uTexCoordScale);
    GET_LOCATION(probeForward, uInstancing);
    GET_LOCATION(probeForward, uSkinning);
    GET_LOCATION(probeForward, uBillboard);
    GET_LOCATION(probeForward, uAlphaCutoff);
    GET_LOCATION(probeForward, uCutoffSign);
    GET_LOCATION(probeForward, uNormalScale);
    GET_LOCATION(probeForward, uOcclusion);
    GET_LOCATION(probeForward, uRoughness);
    GET_LOCATION(probeForward, uMetalness);
    GET_LOCATION(probeForward, uSpecular);
    GET_LOCATION(probeForward, uViewPosition);
    GET_LOCATION(probeForward, uProbeInterior);

    USE_SHADER(probeForward);

    SET_SAMPLER(probeForward, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(probeForward, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);
    SET_SAMPLER(probeForward, uEmissionMap, R3D_SHADER_SAMPLER_MAP_EMISSION);
    SET_SAMPLER(probeForward, uNormalMap, R3D_SHADER_SAMPLER_MAP_NORMAL);
    SET_SAMPLER(probeForward, uOrmMap, R3D_SHADER_SAMPLER_MAP_ORM);
    SET_SAMPLER(probeForward, uShadowDirTex, R3D_SHADER_SAMPLER_SHADOW_DIR);
    SET_SAMPLER(probeForward, uShadowSpotTex, R3D_SHADER_SAMPLER_SHADOW_SPOT);
    SET_SAMPLER(probeForward, uShadowOmniTex, R3D_SHADER_SAMPLER_SHADOW_OMNI);
    SET_SAMPLER(probeForward, uIrradianceTex, R3D_SHADER_SAMPLER_IBL_IRRADIANCE);
    SET_SAMPLER(probeForward, uPrefilterTex, R3D_SHADER_SAMPLER_IBL_PREFILTER);
    SET_SAMPLER(probeForward, uBrdfLutTex, R3D_SHADER_SAMPLER_IBL_BRDF_LUT);

    if (custom != NULL)
    {
        set_custom_samplers(probeForward->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_probe_unlit(r3d_shader_custom_t *custom)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "PROBE", "PROBE_UNLIT"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "PROBE", "PROBE_UNLIT"};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = UNLIT_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_probe_unlit_t, scene, probeUnlit, custom);
    LOAD_SHADER_EX(probeUnlit, desc);

    SET_UNIFORM_BUFFER(probeUnlit, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(probeUnlit, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(probeUnlit, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(probeUnlit, uMatNormal);
    GET_LOCATION(probeUnlit, uMatModel);
    GET_LOCATION(probeUnlit, uMatView);
    GET_LOCATION(probeUnlit, uMatInvView);
    GET_LOCATION(probeUnlit, uMatViewProj);
    GET_LOCATION(probeUnlit, uAlbedoColor);
    GET_LOCATION(probeUnlit, uTexCoordOffset);
    GET_LOCATION(probeUnlit, uTexCoordScale);
    GET_LOCATION(probeUnlit, uInstancing);
    GET_LOCATION(probeUnlit, uSkinning);
    GET_LOCATION(probeUnlit, uBillboard);
    GET_LOCATION(probeUnlit, uAlphaCutoff);
    GET_LOCATION(probeUnlit, uCutoffSign);

    USE_SHADER(probeUnlit);

    SET_SAMPLER(probeUnlit, uBoneMatricesTex, R3D_SHADER_SAMPLER_BONE_MATRICES);
    SET_SAMPLER(probeUnlit, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);

    if (custom != NULL)
    {
        set_custom_samplers(probeUnlit->id, custom);
    }

    return true;
}

bool r3d_shader_load_scene_decal(r3d_shader_custom_t* custom)
{
    const char* VS_DEFINES[] = {"STAGE_VERT", "DECAL"};
    const char* FS_DEFINES[] = {"STAGE_FRAG", "DECAL"};

    const char* userCode = custom ? custom->program->userCode : NULL;

    shader_source_desc_t desc = {
        .vsTemplate    = SCENE_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = DECAL_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
        .userCode      = userCode,
    };

    DECL_SHADER_SELECT(r3d_shader_scene_decal_t, scene, decal, custom);
    LOAD_SHADER_EX(decal, desc);

    SET_UNIFORM_BUFFER(decal, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(decal, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    if (userCode && strstr(userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(decal, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    GET_LOCATION(decal, uMatNormal);
    GET_LOCATION(decal, uMatModel);
    GET_LOCATION(decal, uAlbedoColor);
    GET_LOCATION(decal, uEmissionEnergy);
    GET_LOCATION(decal, uEmissionColor);
    GET_LOCATION(decal, uTexCoordOffset);
    GET_LOCATION(decal, uTexCoordScale);
    GET_LOCATION(decal, uInstancing);
    GET_LOCATION(decal, uAlphaCutoff);
    GET_LOCATION(decal, uNormalScale);
    GET_LOCATION(decal, uOcclusion);
    GET_LOCATION(decal, uRoughness);
    GET_LOCATION(decal, uMetalness);
    GET_LOCATION(decal, uSpecular);
    GET_LOCATION(decal, uNormalThreshold);
    GET_LOCATION(decal, uFadeWidth);
    GET_LOCATION(decal, uApplyColor);

    USE_SHADER(decal);

    SET_SAMPLER(decal, uAlbedoMap, R3D_SHADER_SAMPLER_MAP_ALBEDO);
    SET_SAMPLER(decal, uNormalMap, R3D_SHADER_SAMPLER_MAP_NORMAL);
    SET_SAMPLER(decal, uEmissionMap, R3D_SHADER_SAMPLER_MAP_EMISSION);
    SET_SAMPLER(decal, uOrmMap, R3D_SHADER_SAMPLER_MAP_ORM);
    SET_SAMPLER(decal, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(decal, uGeomNormalTex, R3D_SHADER_SAMPLER_BUFFER_GEOM_NORMAL);

    if (custom != NULL)
    {
        set_custom_samplers(decal->id, custom);
    }

    return true;
}

bool r3d_shader_load_deferred_ambient(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    char defNumIlluminationProbes[32] = {0};
    char defNumReflectionProbes[32]   = {0};

    r3d_string_format(defNumIlluminationProbes, sizeof(defNumIlluminationProbes), "MAX_ILLUMINATION_PROBES %i", R3D_SHADER_PROBE_ILLUMINATION_UBO_CAP);
    r3d_string_format(defNumReflectionProbes, sizeof(defNumReflectionProbes), "MAX_REFLECTION_PROBES %i", R3D_SHADER_PROBE_REFLECTION_UBO_CAP);

    const char* FS_DEFINES[] = {defNumIlluminationProbes, defNumReflectionProbes};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .fsTemplate    = AMBIENT_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
    };

    DECL_SHADER(r3d_shader_deferred_ambient_t, deferred, ambient);
    LOAD_SHADER_EX(ambient, desc);

    SET_UNIFORM_BUFFER(ambient, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(ambient, EnvBlock, R3D_SHADER_BLOCK_SLOT_ENV);
    SET_UNIFORM_BUFFER(ambient, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(ambient);

    SET_SAMPLER(ambient, uAlbedoTex, R3D_SHADER_SAMPLER_BUFFER_ALBEDO);
    SET_SAMPLER(ambient, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);
    SET_SAMPLER(ambient, uGeomNormalTex, R3D_SHADER_SAMPLER_BUFFER_GEOM_NORMAL);
    SET_SAMPLER(ambient, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(ambient, uDepthHalfTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_HALF);
    SET_SAMPLER(ambient, uNormalHalfTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(ambient, uSsaoTex, R3D_SHADER_SAMPLER_BUFFER_SSAO);
    SET_SAMPLER(ambient, uSsgiTex, R3D_SHADER_SAMPLER_BUFFER_SSGI);
    SET_SAMPLER(ambient, uOrmTex, R3D_SHADER_SAMPLER_BUFFER_ORM);

    SET_SAMPLER(ambient, uIrradianceTex, R3D_SHADER_SAMPLER_IBL_IRRADIANCE);
    SET_SAMPLER(ambient, uPrefilterTex, R3D_SHADER_SAMPLER_IBL_PREFILTER);
    SET_SAMPLER(ambient, uBrdfLutTex, R3D_SHADER_SAMPLER_IBL_BRDF_LUT);

    return true;
}

bool r3d_shader_load_deferred_lighting(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_lighting_t, deferred, lighting);
    LOAD_SHADER(lighting, SCREEN_VERT, LIGHTING_FRAG);

    SET_UNIFORM_BUFFER(lighting, LightBlock, R3D_SHADER_BLOCK_SLOT_LIGHT);
    SET_UNIFORM_BUFFER(lighting, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    USE_SHADER(lighting);

    SET_SAMPLER(lighting, uAlbedoTex, R3D_SHADER_SAMPLER_BUFFER_ALBEDO);
    SET_SAMPLER(lighting, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);
    SET_SAMPLER(lighting, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(lighting, uOrmTex, R3D_SHADER_SAMPLER_BUFFER_ORM);

    SET_SAMPLER(lighting, uShadowDirTex, R3D_SHADER_SAMPLER_SHADOW_DIR);
    SET_SAMPLER(lighting, uShadowSpotTex, R3D_SHADER_SAMPLER_SHADOW_SPOT);
    SET_SAMPLER(lighting, uShadowOmniTex, R3D_SHADER_SAMPLER_SHADOW_OMNI);

    return true;
}

bool r3d_shader_load_deferred_compose(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_compose_t, deferred, compose);
    LOAD_SHADER(compose, SCREEN_VERT, COMPOSE_FRAG);

    GET_LOCATION(compose, uSsrNumLevels);

    USE_SHADER(compose);

    SET_SAMPLER(compose, uAlbedoTex, R3D_SHADER_SAMPLER_BUFFER_ALBEDO);
    SET_SAMPLER(compose, uRadianceTex, R3D_SHADER_SAMPLER_BUFFER_RADIANCE);
    SET_SAMPLER(compose, uSpecularTex, R3D_SHADER_SAMPLER_BUFFER_SPECULAR);
    SET_SAMPLER(compose, uOrmTex, R3D_SHADER_SAMPLER_BUFFER_ORM);
    SET_SAMPLER(compose, uSsrTex, R3D_SHADER_SAMPLER_BUFFER_SSR);

    return true;
}

bool r3d_shader_load_deferred_fog(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_fog_t, deferred, fog);
    LOAD_SHADER(fog, SCREEN_VERT, FOG_FRAG);

    SET_UNIFORM_BUFFER(fog, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);
    SET_UNIFORM_BUFFER(fog, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    USE_SHADER(fog);
    SET_SAMPLER(fog, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_deferred_vfog_transmittance(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_vfog_transmittance_t, deferred, vfogTransmittance);
    LOAD_SHADER(vfogTransmittance, SCREEN_VERT, VFOG_TRANSMITTANCE_FRAG);

    SET_UNIFORM_BUFFER(vfogTransmittance, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(vfogTransmittance, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(vfogTransmittance);
    SET_SAMPLER(vfogTransmittance, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_deferred_vfog_radiance(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_vfog_radiance_t, deferred, vfogRadiance);
    LOAD_SHADER(vfogRadiance, SCREEN_VERT, VFOG_RADIANCE_FRAG);

    SET_UNIFORM_BUFFER(vfogRadiance, LightBlock, R3D_SHADER_BLOCK_SLOT_LIGHT);
    SET_UNIFORM_BUFFER(vfogRadiance, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);
    SET_UNIFORM_BUFFER(vfogRadiance, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(vfogRadiance);
    SET_SAMPLER(vfogRadiance, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(vfogRadiance, uShadowDirTex, R3D_SHADER_SAMPLER_SHADOW_DIR);
    SET_SAMPLER(vfogRadiance, uShadowSpotTex, R3D_SHADER_SAMPLER_SHADOW_SPOT);
    SET_SAMPLER(vfogRadiance, uShadowOmniTex, R3D_SHADER_SAMPLER_SHADOW_OMNI);

    return true;
}

bool r3d_shader_load_deferred_vfog_compose(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_deferred_vfog_compose_t, deferred, vfogCompose);
    LOAD_SHADER(vfogCompose, SCREEN_VERT, VFOG_COMPOSE_FRAG);

    USE_SHADER(vfogCompose);
    SET_SAMPLER(vfogCompose, uRadianceTex, R3D_SHADER_SAMPLER_BUFFER_VFOG_RAD);
    SET_SAMPLER(vfogCompose, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(vfogCompose, uDepthHalfTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_HALF);

    return true;
}

bool r3d_shader_load_post_dof(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_dof_t, post, dof);
    LOAD_SHADER(dof, SCREEN_VERT, DOF_FRAG);

    USE_SHADER(dof);
    SET_SAMPLER(dof, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(dof, uBlurTex, R3D_SHADER_SAMPLER_BUFFER_DOF);

    return true;
}

bool r3d_shader_load_post_bloom(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_bloom_t, post, bloom);
    LOAD_SHADER(bloom, SCREEN_VERT, BLOOM_FRAG);

    SET_UNIFORM_BUFFER(bloom, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(bloom);

    SET_SAMPLER(bloom, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(bloom, uBloomTex, R3D_SHADER_SAMPLER_BUFFER_BLOOM);

    return true;
}

bool r3d_shader_load_post_auto_exposure(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_auto_exposure_t, post, autoExposure);
    LOAD_SHADER(autoExposure, SCREEN_VERT, AUTO_EXPOSURE_FRAG);

    USE_SHADER(autoExposure);
    SET_SAMPLER(autoExposure, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(autoExposure, uExposureTex, R3D_SHADER_SAMPLER_BUFFER_EXPOSURE);

    return true;
}

bool r3d_shader_load_post_screen(r3d_shader_custom_t* custom)
{
    R3D_ASSERT(custom != NULL);

    if (strstr(custom->program->userCode, "void fragment()") == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Compiling a screen shader without 'fragment()' entry point");
    }

    shader_source_desc_t desc = {
        .vsTemplate = SCREEN_VERT,
        .fsTemplate = SCREEN_FRAG,
        .userCode   = custom->program->userCode,
    };

    r3d_shader_post_screen_t* screen = &custom->program->post.screen;
    LOAD_SHADER_EX(screen, desc);

    SET_UNIFORM_BUFFER(screen, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);
    SET_UNIFORM_BUFFER(screen, ViewBlock, R3D_SHADER_BLOCK_SLOT_VIEW);

    GET_LOCATION(screen, uPassSize);
    GET_LOCATION(screen, uSceneSize);

    if (strstr(custom->program->userCode, "UserBlock") != NULL)
    {
        SET_UNIFORM_BUFFER(screen, UserBlock, R3D_SHADER_BLOCK_SLOT_USER);
    }

    USE_SHADER(screen);
    SET_SAMPLER(screen, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(screen, uAlbedoTex, R3D_SHADER_SAMPLER_BUFFER_ALBEDO);
    SET_SAMPLER(screen, uNormalTex, R3D_SHADER_SAMPLER_BUFFER_NORMAL);
    SET_SAMPLER(screen, uOrmTex, R3D_SHADER_SAMPLER_BUFFER_ORM);
    SET_SAMPLER(screen, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);
    SET_SAMPLER(screen, uDepthStencilTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_STENCIL);
    SET_SAMPLER(screen, uVelocityTex, R3D_SHADER_SAMPLER_BUFFER_VELOCITY);

    set_custom_samplers(screen->id, custom);

    return true;
}

bool r3d_shader_load_post_output(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_output_t, post, output);
    LOAD_SHADER(output, SCREEN_VERT, OUTPUT_FRAG);

    SET_UNIFORM_BUFFER(output, FxBlock, R3D_SHADER_BLOCK_SLOT_FX);

    USE_SHADER(output);
    SET_SAMPLER(output, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);

    return true;
}

static bool load_post_fxaa(r3d_shader_custom_t* custom, int index)
{
    R3D_UNUSED(custom);

    char defQualityPreset[32] = {0};
    r3d_string_format(defQualityPreset, sizeof(defQualityPreset), "QUALITY_PRESET %i", index);

    const char* FS_DEFINES[] = {defQualityPreset};

    shader_source_desc_t desc = {
        .vsTemplate    = SCREEN_VERT,
        .fsTemplate    = FXAA_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
    };

    DECL_SHADER_INDEXED(r3d_shader_post_fxaa_t, post, fxaa, index);
    LOAD_SHADER_EX(fxaa, desc);

    SET_UNIFORM_BUFFER(fxaa, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    USE_SHADER(fxaa);
    SET_SAMPLER(fxaa, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(fxaa, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_post_fxaa_low(r3d_shader_custom_t* custom)
{
    return load_post_fxaa(custom, R3D_ANTI_ALIASING_PRESET_LOW);
}

bool r3d_shader_load_post_fxaa_medium(r3d_shader_custom_t* custom)
{
    return load_post_fxaa(custom, R3D_ANTI_ALIASING_PRESET_MEDIUM);
}

bool r3d_shader_load_post_fxaa_high(r3d_shader_custom_t* custom)
{
    return load_post_fxaa(custom, R3D_ANTI_ALIASING_PRESET_HIGH);
}

bool r3d_shader_load_post_fxaa_ultra(r3d_shader_custom_t* custom)
{
    return load_post_fxaa(custom, R3D_ANTI_ALIASING_PRESET_ULTRA);
}

static bool load_post_smaa(r3d_shader_custom_t* custom, int index)
{
    R3D_UNUSED(custom);

    char defQualityPreset[32] = {0};
    r3d_string_format(defQualityPreset, sizeof(defQualityPreset), "QUALITY_PRESET %i", index);

    const char* VS_DEFINES[] = {defQualityPreset};
    const char* FS_DEFINES[] = {defQualityPreset};

    shader_source_desc_t desc = {
        .vsTemplate    = SMAA_VERT,
        .vsDefines     = VS_DEFINES,
        .vsDefineCount = R3D_ARRAY_SIZE(VS_DEFINES),
        .fsTemplate    = SMAA_FRAG,
        .fsDefines     = FS_DEFINES,
        .fsDefineCount = R3D_ARRAY_SIZE(FS_DEFINES),
    };

    DECL_SHADER_INDEXED(r3d_shader_post_smaa_t, post, smaa, index);
    LOAD_SHADER_EX(smaa, desc);

    SET_UNIFORM_BUFFER(smaa, FrameBlock, R3D_SHADER_BLOCK_SLOT_FRAME);

    USE_SHADER(smaa);
    SET_SAMPLER(smaa, uSceneTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);
    SET_SAMPLER(smaa, uBlendTex, R3D_SHADER_SAMPLER_BUFFER_SMAA_BLEND);
    SET_SAMPLER(smaa, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_post_smaa_low(r3d_shader_custom_t* custom)
{
    return load_post_smaa(custom, R3D_ANTI_ALIASING_PRESET_LOW);
}

bool r3d_shader_load_post_smaa_medium(r3d_shader_custom_t* custom)
{
    return load_post_smaa(custom, R3D_ANTI_ALIASING_PRESET_MEDIUM);
}

bool r3d_shader_load_post_smaa_high(r3d_shader_custom_t* custom)
{
    return load_post_smaa(custom, R3D_ANTI_ALIASING_PRESET_HIGH);
}

bool r3d_shader_load_post_smaa_ultra(r3d_shader_custom_t* custom)
{
    return load_post_smaa(custom, R3D_ANTI_ALIASING_PRESET_ULTRA);
}

bool r3d_shader_load_post_taa(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_taa_t, post, taa);
    LOAD_SHADER(taa, SCREEN_VERT, TAA_FRAG);

    GET_LOCATION(taa, uHistoryScale);
    GET_LOCATION(taa, uUpscale);
    GET_LOCATION(taa, uHistoryValid);

    USE_SHADER(taa);
    SET_SAMPLER(taa, uSceneTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(taa, uHistoryTex, R3D_SHADER_SAMPLER_SOURCE_2D_1);
    SET_SAMPLER(taa, uVelocityTex, R3D_SHADER_SAMPLER_BUFFER_VELOCITY);
    SET_SAMPLER(taa, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH_STENCIL);

    return true;
}

bool r3d_shader_load_post_visualizer(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_post_visualizer_t, post, visualizer);
    LOAD_SHADER(visualizer, SCREEN_VERT, VISUALIZER_FRAG);

    GET_LOCATION(visualizer, uOutputMode);

    USE_SHADER(visualizer);
    SET_SAMPLER(visualizer, uSourceTex, R3D_SHADER_SAMPLER_BUFFER_SCENE);

    return true;
}

bool r3d_shader_load_blit_common_copy(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_common_copy_t, blit, commonCopy);
    LOAD_SHADER(commonCopy, SCREEN_VERT, COMMON_COPY_FRAG);

    GET_LOCATION(commonCopy, uSourceSize);

    USE_SHADER(commonCopy);
    SET_SAMPLER(commonCopy, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(commonCopy, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_common_nearest(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_common_nearest_t, blit, commonNearest);
    LOAD_SHADER(commonNearest, SCREEN_VERT, COMMON_NEAREST_FRAG);

    USE_SHADER(commonNearest);
    SET_SAMPLER(commonNearest, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(commonNearest, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_common_linear(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_common_linear_t, blit, commonLinear);
    LOAD_SHADER(commonLinear, SCREEN_VERT, COMMON_LINEAR_FRAG);

    USE_SHADER(commonLinear);
    SET_SAMPLER(commonLinear, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(commonLinear, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_up_bicubic(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_up_bicubic_t, blit, upBicubic);
    LOAD_SHADER(upBicubic, SCREEN_VERT, UP_BICUBIC_FRAG);

    USE_SHADER(upBicubic);
    SET_SAMPLER(upBicubic, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(upBicubic, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_up_fsr_easu(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_up_fsr_easu_t, blit, upFsrEasu);
    LOAD_SHADER(upFsrEasu, SCREEN_VERT, UP_FSR_EASU_FRAG);

    GET_LOCATION(upFsrEasu, uOutputSize);

    USE_SHADER(upFsrEasu);
    SET_SAMPLER(upFsrEasu, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);

    return true;
}

bool r3d_shader_load_blit_up_fsr_rcas(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_up_fsr_rcas_t, blit, upFsrRcas);
    LOAD_SHADER(upFsrRcas, SCREEN_VERT, UP_FSR_RCAS_FRAG);

    GET_LOCATION(upFsrRcas, uOutputSize);

    USE_SHADER(upFsrRcas);
    SET_SAMPLER(upFsrRcas, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(upFsrRcas, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_down_rgss(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_down_rgss_t, blit, downRgss);
    LOAD_SHADER(downRgss, SCREEN_VERT, DOWN_RGSS_FRAG);

    GET_LOCATION(downRgss, uDestTexel);

    USE_SHADER(downRgss);
    SET_SAMPLER(downRgss, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(downRgss, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

bool r3d_shader_load_blit_down_pdss(r3d_shader_custom_t* custom)
{
    R3D_UNUSED(custom);

    DECL_SHADER(r3d_shader_blit_down_pdss_t, blit, downPdss);
    LOAD_SHADER(downPdss, SCREEN_VERT, DOWN_PDSS_FRAG);

    GET_LOCATION(downPdss, uDestTexel);

    USE_SHADER(downPdss);
    SET_SAMPLER(downPdss, uSourceTex, R3D_SHADER_SAMPLER_SOURCE_2D_0);
    SET_SAMPLER(downPdss, uDepthTex, R3D_SHADER_SAMPLER_BUFFER_DEPTH);

    return true;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_shader_init(void)
{
    memset(&R3D_MOD_SHADER, 0, sizeof(R3D_MOD_SHADER));

    glGenBuffers(R3D_SHADER_BLOCK_COUNT, R3D_MOD_SHADER.uniformBuffers);
    for (int i = 0; i < R3D_SHADER_BLOCK_COUNT; i++)
    {
        glBindBuffer(GL_UNIFORM_BUFFER, R3D_MOD_SHADER.uniformBuffers[i]);
        glBufferData(GL_UNIFORM_BUFFER, R3D_SHADER_BLOCK_SIZES[i], NULL, GL_DYNAMIC_DRAW);
    }

    memcpy(R3D_MOD_SHADER.samplerTargets, R3D_MOD_SHADER_SAMPLER_TYPES, sizeof(R3D_MOD_SHADER_SAMPLER_TYPES));
    for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS; ++i)
    {
        R3D_MOD_SHADER.samplerTargets[R3D_SHADER_SAMPLER_CUSTOM_1D + i] = GL_TEXTURE_1D;
        R3D_MOD_SHADER.samplerTargets[R3D_SHADER_SAMPLER_CUSTOM_2D + i] = GL_TEXTURE_2D;
        R3D_MOD_SHADER.samplerTargets[R3D_SHADER_SAMPLER_CUSTOM_3D + i] = GL_TEXTURE_3D;
        R3D_MOD_SHADER.samplerTargets[R3D_SHADER_SAMPLER_CUSTOM_CUBE + i] = GL_TEXTURE_CUBE_MAP;
    }

    return true;
}

void r3d_shader_quit(void)
{
    glDeleteBuffers(R3D_SHADER_BLOCK_COUNT, R3D_MOD_SHADER.uniformBuffers);

    UNLOAD_SHADER(prepare.blurDown);
    UNLOAD_SHADER(prepare.blurUp);
    UNLOAD_SHADER(prepare.pyramid);
    UNLOAD_SHADER(prepare.downsample);
    UNLOAD_SHADER(prepare.ssaoDepth);
    UNLOAD_SHADERS(prepare.ssao);
    UNLOAD_SHADERS(prepare.ssaoDenoise);
    UNLOAD_SHADER(prepare.ssaoAccumulate);
    UNLOAD_SHADER(prepare.ssgi);
    UNLOAD_SHADER(prepare.ssgiResolve);
    UNLOAD_SHADER(prepare.ssgiBlur);
    UNLOAD_SHADER(prepare.ssr);
    UNLOAD_SHADER(prepare.dofCoc);
    UNLOAD_SHADER(prepare.dofDown);
    UNLOAD_SHADER(prepare.dofBlur);
    UNLOAD_SHADER(prepare.bloomDown);
    UNLOAD_SHADER(prepare.bloomUp);
    UNLOAD_SHADER(prepare.luminance);
    UNLOAD_SHADER(prepare.exposureAdapt);
    UNLOAD_SHADERS(prepare.smaaEdgeDetection);
    UNLOAD_SHADERS(prepare.smaaBlendingWeights);
    UNLOAD_SHADER(prepare.cubemapFromEquirectangular);
    UNLOAD_SHADER(prepare.cubemapIrradiance);
    UNLOAD_SHADER(prepare.cubemapPrefilter);
    UNLOAD_SHADER(prepare.cubemapProceduralSky);

    UNLOAD_SHADERS(scene.geometry);
    UNLOAD_SHADER(scene.forward);
    UNLOAD_SHADER(scene.unlit);
    UNLOAD_SHADER(scene.background);
    UNLOAD_SHADER(scene.skybox);
    UNLOAD_SHADER(scene.depth);
    UNLOAD_SHADER(scene.depthCube);
    UNLOAD_SHADER(scene.probeForward);
    UNLOAD_SHADER(scene.probeUnlit);
    UNLOAD_SHADER(scene.decal);

    UNLOAD_SHADER(deferred.ambient);
    UNLOAD_SHADER(deferred.lighting);
    UNLOAD_SHADER(deferred.compose);
    UNLOAD_SHADER(deferred.fog);
    UNLOAD_SHADER(deferred.vfogTransmittance);
    UNLOAD_SHADER(deferred.vfogRadiance);
    UNLOAD_SHADER(deferred.vfogCompose);

    UNLOAD_SHADER(post.dof);
    UNLOAD_SHADER(post.bloom);
    UNLOAD_SHADER(post.autoExposure);
    UNLOAD_SHADER(post.output);
    UNLOAD_SHADERS(post.fxaa);
    UNLOAD_SHADERS(post.smaa);
    UNLOAD_SHADER(post.taa);
    UNLOAD_SHADER(post.visualizer);

    UNLOAD_SHADER(blit.commonCopy);
    UNLOAD_SHADER(blit.commonNearest);
    UNLOAD_SHADER(blit.commonLinear);
    UNLOAD_SHADER(blit.upBicubic);
    UNLOAD_SHADER(blit.upFsrEasu);
    UNLOAD_SHADER(blit.upFsrRcas);
    UNLOAD_SHADER(blit.downRgss);
    UNLOAD_SHADER(blit.downPdss);
}

bool r3d_shader_use_program(GLuint* id, r3d_shader_loader_func loader, r3d_shader_custom_t* custom)
{
    if (custom != NULL && custom->program->failed)
    {
        return false;
    }

    if (*id == 0)
    {
        if (!loader(custom))
        {
            R3D_ASSERT(custom != NULL); //< Built-in shaders must compile

            // Logged once, the shader is then skipped silently
            if (custom != NULL)
            {
                R3D_TRACELOG(LOG_ERROR, "A custom shader failed to compile, everything using it is ignored");
                custom->program->failed = true;
            }
            return false;
        }
    }

    if (R3D_MOD_SHADER.currentProgram != *id)
    {
        R3D_MOD_SHADER.currentProgram = *id;
        glUseProgram(*id);
    }

    if (custom != NULL)
    {
        r3d_shader_custom_bind_samplers(custom);
        r3d_shader_custom_bind_uniforms(custom);
    }

    return true;
}

void r3d_shader_bind_sampler(r3d_shader_sampler_t sampler, GLuint texture)
{
    R3D_ASSERT(R3D_MOD_SHADER.samplerTargets[sampler] != GL_NONE);

    if (texture != R3D_MOD_SHADER.samplerBindings[sampler])
    {
        glActiveTexture(GL_TEXTURE0 + sampler);
        glBindTexture(R3D_MOD_SHADER.samplerTargets[sampler], texture);
        R3D_MOD_SHADER.samplerBindings[sampler] = texture;
        glActiveTexture(GL_TEXTURE0);
    }
}

void r3d_shader_forget_texture(GLuint texture)
{
    for (int i = 0; i < R3D_SHADER_SAMPLER_COUNT; i++)
    {
        if (R3D_MOD_SHADER.samplerBindings[i] == texture) R3D_MOD_SHADER.samplerBindings[i] = 0;
    }
}

void r3d_shader_set_uniform_block(r3d_shader_block_t block, const void* data, bool orphan)
{
    R3D_ASSERT(block < R3D_SHADER_BLOCK_COUNT);

    GLuint ubo = R3D_MOD_SHADER.uniformBuffers[block];
    int blockSlot = R3D_SHADER_BLOCK_SLOTS[block];
    int blockSize = R3D_SHADER_BLOCK_SIZES[block];

    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    if (orphan)
    {
        glBufferData(GL_UNIFORM_BUFFER, blockSize, NULL, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_UNIFORM_BUFFER, 0, blockSize, data);

    if (R3D_MOD_SHADER.uniformBindings[block] != ubo)
    {
        glBindBufferBase(GL_UNIFORM_BUFFER, blockSlot, ubo);
        R3D_MOD_SHADER.uniformBindings[block] = ubo;
    }
}

void r3d_shader_bind_uniform_block(r3d_shader_block_t block)
{
    R3D_ASSERT(block < R3D_SHADER_BLOCK_COUNT);

    GLuint ubo = R3D_MOD_SHADER.uniformBuffers[block];
    int blockSlot = R3D_SHADER_BLOCK_SLOTS[block];

    if (R3D_MOD_SHADER.uniformBindings[block] != ubo)
    {
        glBindBufferBase(GL_UNIFORM_BUFFER, blockSlot, ubo);
        R3D_MOD_SHADER.uniformBindings[block] = ubo;
    }
}

r3d_shader_custom_t* r3d_shader_custom_alloc(r3d_shader_custom_kind_t kind)
{
    size_t programOffset = (sizeof(r3d_shader_custom_t) + alignof(r3d_shader_custom_program_t) - 1) & ~(alignof(r3d_shader_custom_program_t) - 1);
    size_t size = programOffset + sizeof(r3d_shader_custom_program_t);

    r3d_shader_custom_t* shader = r3d_zalloc(size);
    uintptr_t programAddress = (uintptr_t)shader + programOffset;

    shader->program = (r3d_shader_custom_program_t*)programAddress;
    shader->program->kind = kind;
    shader->programOwner = true;

    return shader;
}

r3d_shader_custom_t* r3d_shader_custom_clone(r3d_shader_custom_t* custom)
{
    r3d_shader_custom_t* clone = r3d_zalloc(sizeof(r3d_shader_custom_t));

    clone->program = custom->program;
    clone->programOwner = false;

    memcpy(clone->data.samplers, custom->data.samplers, sizeof(custom->data.samplers));
    clone->data.output = custom->data.output;

    if (custom->data.uniforms.bufferId != 0)
    {
        int size = custom->program->uniforms.size;
        clone->data.uniforms.data = r3d_realloc(NULL, size);
        memcpy(clone->data.uniforms.data, custom->data.uniforms.data, size);

        glGenBuffers(1, &clone->data.uniforms.bufferId);
        glBindBuffer(GL_UNIFORM_BUFFER, clone->data.uniforms.bufferId);
        glBufferData(GL_UNIFORM_BUFFER, size, clone->data.uniforms.data, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    return clone;
}

void r3d_shader_custom_free(r3d_shader_custom_t* custom)
{
#define DELETE_PROGRAM(id) \
    do { if ((id) != 0) glDeleteProgram((id)); } while(0)

    if (custom == NULL) return;

    if (custom->data.uniforms.bufferId != 0)
    {
        glDeleteBuffers(1, &custom->data.uniforms.bufferId);
    }
    r3d_free(custom->data.uniforms.data);

    if (custom->programOwner)
    {
        r3d_free(custom->program->uniforms.entries);
        r3d_free(custom->program->uniforms.names);

        // The programs share a union, only the members of this kind are valid
        switch (custom->program->kind)
        {
        case R3D_SHADER_CUSTOM_SKY:
            DELETE_PROGRAM(custom->program->prepare.cubemapCustomSky.id);
            break;
        case R3D_SHADER_CUSTOM_SURFACE:
            DELETE_PROGRAM(custom->program->scene.geometry[R3D_SHADER_GEOMETRY_BASE].id);
            DELETE_PROGRAM(custom->program->scene.geometry[R3D_SHADER_GEOMETRY_MOTION].id);
            DELETE_PROGRAM(custom->program->scene.forward.id);
            DELETE_PROGRAM(custom->program->scene.unlit.id);
            DELETE_PROGRAM(custom->program->scene.depth.id);
            DELETE_PROGRAM(custom->program->scene.depthCube.id);
            DELETE_PROGRAM(custom->program->scene.probeForward.id);
            DELETE_PROGRAM(custom->program->scene.probeUnlit.id);
            DELETE_PROGRAM(custom->program->scene.decal.id);
            break;
        case R3D_SHADER_CUSTOM_SCREEN:
            DELETE_PROGRAM(custom->program->post.screen.id);
            break;
        }
    }

    r3d_free(custom);

#undef DELETE_PROGRAM
}

void r3d_shader_custom_init_uniforms(r3d_shader_custom_t* custom)
{
    r3d_rshade_uniform_layout_t* layout = &custom->program->uniforms;
    r3d_rshade_uniform_buffer_t* uniforms = &custom->data.uniforms;
    if (layout->count == 0) return;

    // std140 rounds the block size to 16 bytes
    int size = r3d_align_offset(layout->size, 16);
    uniforms->data = r3d_realloc(uniforms->data, size);
    memset(uniforms->data + layout->size, 0, size - layout->size);
    layout->size = size;
    uniforms->dirty = false;

    glGenBuffers(1, &uniforms->bufferId);
    glBindBuffer(GL_UNIFORM_BUFFER, uniforms->bufferId);
    glBufferData(GL_UNIFORM_BUFFER, size, uniforms->data, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

bool r3d_shader_custom_set_uniform(r3d_shader_custom_t* shader, const char* name, const void* value)
{
    R3D_ASSERT(shader != NULL);

    // 'name[i]' targets a single element of an array
    const char* bracket = strchr(name, '[');
    size_t nameLen = bracket ? (size_t)(bracket - name) : strlen(name);
    long index = -1;

    if (bracket)
    {
        char* end = NULL;
        index = strtol(bracket + 1, &end, 10);
        if (end == bracket + 1 || end[0] != ']' || end[1] != '\0' || index < 0) return false;
    }

    const r3d_rshade_uniform_layout_t* layout = &shader->program->uniforms;

    for (int i = 0; i < layout->count; i++)
    {
        const r3d_rshade_uniform_t* u = &layout->entries[i];
        const char* uName = layout->names + u->name;
        if (strncmp(uName, name, nameLen) != 0 || uName[nameLen] != '\0') continue;

        // Values are read tightly packed, std140 spaces out array elements and matrix columns
        int size = r3d_rshade_get_packed_size(u->type);
        int stride = r3d_rshade_get_uniform_stride(u);
        uint8_t* dst = shader->data.uniforms.data + u->offset;

        if (bracket)
        {
            if (index >= u->count) return false;
            r3d_rshade_write_value(dst + index * stride, value, u->type);
        }
        else
        {
            int count = (u->count > 0) ? u->count : 1;
            for (int e = 0; e < count; e++)
            {
                r3d_rshade_write_value(dst + e * stride, (const uint8_t*)value + e * size, u->type);
            }
        }

        shader->data.uniforms.dirty = true;
        return true;
    }

    return false;
}

bool r3d_shader_custom_set_sampler(r3d_shader_custom_t* shader, const char* name, Texture texture)
{
    R3D_ASSERT(shader != NULL);

    for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS && shader->data.samplers[i].name[0] != '\0'; i++)
    {
        if (strcmp(shader->data.samplers[i].name, name) == 0)
        {
            shader->data.samplers[i].texture = texture.id;
            shader->data.samplers[i].buffer = NULL;
            return true;
        }
    }
    return false;
}

void r3d_shader_custom_bind_uniforms(r3d_shader_custom_t* shader)
{
    R3D_ASSERT(shader != NULL);

    if (shader->data.uniforms.bufferId == 0) return;

    if (shader->data.uniforms.dirty)
    {
        glBindBuffer(GL_UNIFORM_BUFFER, shader->data.uniforms.bufferId);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, shader->program->uniforms.size, shader->data.uniforms.data);
        shader->data.uniforms.dirty = false;
    }

    if (R3D_MOD_SHADER.uniformBindings[R3D_SHADER_BLOCK_USER] != shader->data.uniforms.bufferId)
    {
        glBindBufferBase(GL_UNIFORM_BUFFER, R3D_SHADER_BLOCK_SLOT_USER, shader->data.uniforms.bufferId);
        R3D_MOD_SHADER.uniformBindings[R3D_SHADER_BLOCK_USER] = shader->data.uniforms.bufferId;
    }
}

void r3d_shader_custom_bind_samplers(r3d_shader_custom_t* shader)
{
    R3D_ASSERT(shader != NULL);

    for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS && shader->data.samplers[i].name[0] != '\0'; i++)
    {
        // Screen buffers are bound by the screen pass, their texture depends on the viewport
        if (shader->data.samplers[i].buffer != NULL) continue;

        r3d_shader_sampler_t sampler = R3D_SHADER_SAMPLER_CUSTOM_2D;

        switch (shader->data.samplers[i].target)
        {
        case GL_TEXTURE_1D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_1D;
            break;
        case GL_TEXTURE_2D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_2D;
            break;
        case GL_TEXTURE_3D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_3D;
            break;
        case GL_TEXTURE_CUBE_MAP:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_CUBE;
            break;
        default:
            R3D_ASSERT(false);
            break;
        }

        r3d_shader_bind_sampler(sampler + i, shader->data.samplers[i].texture);
    }
}

void r3d_shader_invalidate_cache(void)
{
    // Disable current program shader
    R3D_MOD_SHADER.currentProgram = 0;
    glUseProgram(0);

    // Unbind all textures
    for (int iSampler = 0; iSampler < R3D_SHADER_SAMPLER_COUNT; iSampler++)
    {
        if (R3D_MOD_SHADER.samplerBindings[iSampler] != 0)
        {
            glActiveTexture(GL_TEXTURE0 + iSampler);
            glBindTexture(R3D_MOD_SHADER.samplerTargets[iSampler], 0);
            R3D_MOD_SHADER.samplerBindings[iSampler] = 0;
        }
    }
    glActiveTexture(GL_TEXTURE0);

    // Only reset current UBO binding state
    memset(&R3D_MOD_SHADER.uniformBindings, 0, sizeof(R3D_MOD_SHADER.uniformBindings));
}

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static size_t shader_inject_defines(char* dest, size_t destCap, const char* code, const char* defines[], int count)
{
    if (!code || count < 0) return 0;

    const char* versionStart = strstr(code, "#version");
    R3D_ASSERT(versionStart && "Shader must have version");

    const char* versionEnd = strchr(versionStart, '\n');
    if (!versionEnd) versionEnd = versionStart + strlen(versionStart);
    else versionEnd++;

    static const char DEFINE_PREFIX[] = "#define ";
    static const size_t DEFINE_PREFIX_LEN = sizeof(DEFINE_PREFIX) - 1;

    size_t prefixLen = versionEnd - code;
    size_t definesLen = 0;
    for (int i = 0; i < count; i++)
    {
        if (defines[i]) definesLen += DEFINE_PREFIX_LEN + strlen(defines[i]) + 1;
    }
    size_t suffixLen = strlen(versionEnd);
    size_t newLen = prefixLen + definesLen + suffixLen;

    if (!dest) return newLen;
    R3D_ASSERT(destCap > newLen && "shader_inject_defines: destination buffer too small");

    char* d = dest;
    memcpy(d, code, prefixLen); d += prefixLen;

    for (int i = 0; i < count; i++)
    {
        if (defines[i])
        {
            memcpy(d, DEFINE_PREFIX, DEFINE_PREFIX_LEN); d += DEFINE_PREFIX_LEN;
            size_t defineLen = strlen(defines[i]);
            memcpy(d, defines[i], defineLen); d += defineLen;
            *d++ = '\n';
        }
    }

    memcpy(d, versionEnd, suffixLen); d += suffixLen;
    *d = '\0';

    return newLen;
}

static size_t shader_inject_content(char* dest, size_t destCap, const char* source, const char* content, const char* marker, int mode)
{
    if (!source || !content || !marker) return 0;

    const char* markerPos = strstr(source, marker);
    if (!markerPos) return 0;

    size_t markerLen = strlen(marker);
    size_t contentLen = strlen(content);
    size_t sourceLen = strlen(source);
    size_t prefixLen = markerPos - source;

    size_t newLen = (mode == 0)
        ? sourceLen - markerLen + contentLen
        : sourceLen + contentLen;

    if (!dest) return newLen;
    R3D_ASSERT(destCap > newLen && "shader_inject_content: destination buffer too small");

    char* ptr = dest;

    if (mode < 0)
    {
        // [prefix][content][marker][suffix]
        memcpy(ptr, source, prefixLen); ptr += prefixLen;
        memcpy(ptr, content, contentLen); ptr += contentLen;
        memcpy(ptr, markerPos, sourceLen - prefixLen); ptr += sourceLen - prefixLen;
    }
    else if (mode == 0)
    {
        // [prefix][content][suffix]
        memcpy(ptr, source, prefixLen); ptr += prefixLen;
        memcpy(ptr, content, contentLen); ptr += contentLen;
        size_t suffixLen = sourceLen - prefixLen - markerLen;
        memcpy(ptr, markerPos + markerLen, suffixLen); ptr += suffixLen;
    }
    else
    {
        // [prefix][marker][content][suffix]
        size_t upToMarkerEnd = prefixLen + markerLen;
        memcpy(ptr, source, upToMarkerEnd); ptr += upToMarkerEnd;
        memcpy(ptr, content, contentLen); ptr += contentLen;
        size_t suffixLen = sourceLen - upToMarkerEnd;
        memcpy(ptr, markerPos + markerLen, suffixLen); ptr += suffixLen;
    }

    *ptr = '\0';
    return newLen;
}

static inline bool shader_stage_needs_processing(const char* tmpl, const char** defines, int defineCount, const char* userCode, const char* funcSig)
{
    R3D_ASSERT(tmpl && "shader stage template must not be NULL");
    bool hasDefines = (defines && defineCount > 0);
    bool hasUserFunc = (userCode && strstr(userCode, funcSig) != NULL);
    return hasDefines || hasUserFunc;
}

static size_t shader_stage_reserve(const char* tmpl, const char** defines, int defineCount, const char* userCode, const char* funcSig)
{
    if (!shader_stage_needs_processing(tmpl, defines, defineCount, userCode, funcSig)) return 0;

    size_t len = shader_inject_defines(NULL, 0, tmpl, defines, defines ? defineCount : 0);
    size_t reserve = len + 1;

    if (userCode && strstr(userCode, funcSig))
    {
        reserve += len + strlen(userCode) + 1; // worst case for replace-mode injection
    }

    return reserve;
}

static const char* shader_stage_build(r3d_stack_t** stack, const char* tmpl, const char** defines, int defineCount, const char* userCode, const char* funcSig, const char* marker)
{
    if (!shader_stage_needs_processing(tmpl, defines, defineCount, userCode, funcSig)) return tmpl;

    size_t len = shader_inject_defines(NULL, 0, tmpl, defines, defines ? defineCount : 0);
    char* code = r3d_stack_alloc(stack, len + 1);
    if (!code) return NULL;
    shader_inject_defines(code, len + 1, tmpl, defines, defines ? defineCount : 0);

    if (userCode && strstr(userCode, funcSig))
    {
        size_t userLen = shader_inject_content(NULL, 0, code, userCode, marker, 0);
        if (userLen > 0) // marker actually present in 'code'
        {
            char* buf = r3d_stack_alloc(stack, userLen + 1);
            if (!buf) return NULL;
            shader_inject_content(buf, userLen + 1, code, userCode, marker, 0);
            code = buf;
        }
    }

    return code;
}

size_t shader_source_reserve(const shader_source_desc_t* desc)
{
    return shader_stage_reserve(desc->vsTemplate, desc->vsDefines, desc->vsDefineCount, desc->userCode, "void vertex()")
         + shader_stage_reserve(desc->fsTemplate, desc->fsDefines, desc->fsDefineCount, desc->userCode, "void fragment()");
}

bool shader_source_build(const char** vsOut, const char** fsOut, r3d_stack_t** stack, const shader_source_desc_t* desc)
{
    *vsOut = shader_stage_build(
        stack, desc->vsTemplate,
        desc->vsDefines, desc->vsDefineCount,
        desc->userCode, "void vertex()", "#define vertex()"
    );
    if (*vsOut == NULL) return false;

    *fsOut = shader_stage_build(
        stack, desc->fsTemplate,
        desc->fsDefines, desc->fsDefineCount,
        desc->userCode, "void fragment()", "#define fragment()"
    );
    if (*fsOut == NULL) return false;

    return true;
}

void set_custom_samplers(GLuint id, r3d_shader_custom_t* custom)
{
    for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS && custom->data.samplers[i].name[0] != '\0'; i++)
    {
        r3d_shader_sampler_t sampler = R3D_SHADER_SAMPLER_CUSTOM_2D;

        switch (custom->data.samplers[i].target)
        {
        case GL_TEXTURE_1D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_1D;
            break;
        case GL_TEXTURE_2D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_2D;
            break;
        case GL_TEXTURE_3D:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_3D;
            break;
        case GL_TEXTURE_CUBE_MAP:
            sampler = R3D_SHADER_SAMPLER_CUSTOM_CUBE;
            break;
        default:
            R3D_ASSERT(false);
            break;
        }

        GLint loc = glGetUniformLocation(id, custom->data.samplers[i].name);
        glUniform1i(loc, sampler + i);
    }
}
