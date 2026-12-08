/* r3d_screen_shader.c -- R3D Screen Shader Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_screen_shader.h>
#include <r3d_config.h>
#include <raylib.h>
#include <string.h>
#include <glad.h>

#include "./modules/r3d_viewport.h"
#include "./modules/r3d_shader.h"
#include "./common/r3d_rshade.h"
#include "./common/r3d_helper.h"
#include "./common/r3d_array.h"
#include "./r3d_core_state.h"

// ========================================
// MODULE STATE
// ========================================

/* Loaded shaders and aliases, to unbind an unloaded buffer */
static R3D_ARRAY(R3D_ScreenShader*) loadedShaders;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static bool compile_shader(R3D_ScreenShader* shader);
static void register_shader(R3D_ScreenShader* shader);
static void unregister_shader(R3D_ScreenShader* shader);

// ========================================
// PUBLIC API
// ========================================

R3D_ScreenShader* R3D_LoadScreenShader(const char* filePath)
{
    char* code = LoadFileText(filePath);
    if (code == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load screen shader; Unable to load shader file");
        return NULL;
    }

    R3D_ScreenShader* shader = R3D_LoadScreenShaderFromMemory(code);
    UnloadFileText(code);

    return shader;
}

R3D_ScreenShader* R3D_LoadScreenShaderFromMemory(const char* code)
{
    size_t userCodeLen = strlen(code);
    if (userCodeLen > R3D_MAX_SHADER_CODE_LENGTH)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load screen shader; User code too long");
        return NULL;
    }

    if (!strstr(code, "void fragment()"))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load screen shader; Missing fragment() entry point");
        return NULL;
    }

    R3D_ScreenShader* shader = r3d_shader_custom_alloc(R3D_SHADER_CUSTOM_SCREEN);
    if (!shader)
    {
        R3D_TRACELOG(LOG_ERROR, "Bad alloc during screen shader loading");
        return NULL;
    }

    int samplerCount = 0;

    r3d_rshade_parsed_function_t fragmentFunc = {0};

    /* --- PHASE 1: Parse user code and collect metadata --- */

    const char* ptr = code;

    while (*ptr)
    {
        r3d_rshade_skip_whitespace_and_comments(&ptr);
        if (!*ptr) break;

        // Parse uniform declarations
        if (r3d_rshade_match_keyword(ptr, "uniform", 7))
        {
            ptr += 7;
            bool valid = r3d_rshade_parse_uniform(&ptr,
                shader->data.samplers, &samplerCount, R3D_MAX_SHADER_SAMPLERS,
                &shader->program->uniforms, &shader->data.uniforms
            );
            if (!valid)
            {
                R3D_TRACELOG(LOG_ERROR, "Failed to load screen shader; Unsupported uniform declaration");
                r3d_shader_custom_free(shader);
                return NULL;
            }
            continue;
        }

        // Parse fragment() function
        r3d_rshade_parsed_function_t* func = r3d_rshade_check_shader_entry(ptr, NULL, &fragmentFunc);
        if (func)
        {
            r3d_rshade_skip_to_brace(&ptr);
            if (*ptr == '{')
            {
                func->bodyStart = ptr;
                r3d_rshade_skip_to_matching_brace(&ptr);
                func->bodyEnd = ptr;
            }
            continue;
        }

        ptr++;
    }

    /* --- PHASE 2: Generate transformed shader code --- */

    r3d_rshade_writer_t writer = {
        .ptr       = shader->program->userCode,
        .remaining = R3D_MAX_SHADER_CODE_LENGTH,
        .overflow  = false,
    };

    // Write uniform block and samplers
    r3d_rshade_write_uniform_block(&writer, &shader->program->uniforms);
    r3d_rshade_write_samplers(&writer, shader->data.samplers, samplerCount);

    // Copy global code (excluding comments, uniforms, fragment()) then write fragment stage section
    r3d_rshade_copy_global_code(&writer, code, false, NULL, &fragmentFunc);
    r3d_rshade_write_shader_function(&writer, "fragment", &fragmentFunc);

    if (writer.overflow)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load screen shader; Transformed code too long");
        r3d_shader_custom_free(shader);
        return NULL;
    }

    *writer.ptr = '\0';

    /* --- PHASE 3: Compile shader --- */

    if (!compile_shader(shader))
    {
        R3D_UnloadScreenShader(shader);
        return NULL;
    }

    /* --- PHASE 4: Initialize uniform buffer --- */

    r3d_shader_custom_init_uniforms(shader);

    R3D_TRACELOG(LOG_INFO, "Screen shader loaded successfully");
    R3D_TRACELOG(LOG_INFO, "    > Sampler count: %i", samplerCount);
    R3D_TRACELOG(LOG_INFO, "    > Uniform count: %i", shader->program->uniforms.count);

    register_shader(shader);

    return shader;
}

R3D_ScreenShader* R3D_LoadScreenShaderAlias(R3D_ScreenShader* shader)
{
    if (shader == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Cannot create an alias of a NULL screen shader");
        return NULL;
    }

    R3D_ScreenShader* alias = r3d_shader_custom_clone(shader);
    if (!alias)
    {
        R3D_TRACELOG(LOG_ERROR, "Bad alloc during screen shader alias loading");
        return NULL;
    }

    register_shader(alias);

    return alias;
}

void R3D_UnloadScreenShader(R3D_ScreenShader* shader)
{
    if (shader == NULL) return;

    unregister_shader(shader);
    r3d_viewport_remove_screen_shader(shader);
    r3d_shader_custom_free(shader);
}

void R3D_SetScreenShaderUniform(R3D_ScreenShader* shader, const char* name, const void* value)
{
    if (!shader)
    {
        R3D_TRACELOG(LOG_WARNING, "Cannot set uniform '%s' on NULL screen shader", name);
        return;
    }

    if (!r3d_shader_custom_set_uniform(shader, name, value))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to set custom uniform '%s'", name);
    }
}

void R3D_SetScreenShaderSampler(R3D_ScreenShader* shader, const char* name, Texture texture)
{
    if (!shader)
    {
        R3D_TRACELOG(LOG_WARNING, "Cannot set sampler '%s' on NULL screen shader", name);
        return;
    }

    if (!r3d_shader_custom_set_sampler(shader, name, texture))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to set custom sampler '%s'", name);
    }
}

void R3D_SetScreenShaderChain(R3D_Viewport* viewport, R3D_ScreenShaderStage stage, R3D_ScreenShader** shaders, int count)
{
    if (stage < 0 || stage >= R3D_SCREEN_SHADER_STAGE_COUNT)
    {
        R3D_TRACELOG(LOG_WARNING, "Invalid screen shader stage: %d", stage);
        return;
    }

    viewport = R3D_VIEWPORT(viewport);
    R3D_ARRAY_RESIZE(viewport->screenShaders[stage], 0);
    if (shaders == NULL || count <= 0) return;

    R3D_ARRAY_RESERVE(viewport->screenShaders[stage], count);
    for (int i = 0; i < count; i++)
    {
        if (shaders[i] != NULL)
        {
            R3D_ARRAY_PUSH(viewport->screenShaders[stage], shaders[i]);
        }
    }
}

void R3D_SetScreenShaderOutput(R3D_ScreenShader* shader, R3D_ScreenBuffer* buffer)
{
    if (!shader)
    {
        R3D_TRACELOG(LOG_WARNING, "Cannot set the output of a NULL screen shader");
        return;
    }

    shader->data.output = buffer;
}

void R3D_SetScreenShaderBuffer(R3D_ScreenShader* shader, const char* name, R3D_ScreenBuffer* buffer)
{
    if (!shader)
    {
        R3D_TRACELOG(LOG_WARNING, "Cannot set buffer '%s' on NULL screen shader", name);
        return;
    }

    for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS && shader->data.samplers[i].name[0] != '\0'; i++)
    {
        r3d_rshade_sampler_t* sampler = &shader->data.samplers[i];
        if (strcmp(sampler->name, name) != 0) continue;

        if (sampler->target != GL_TEXTURE_2D)
        {
            R3D_TRACELOG(LOG_WARNING, "Failed to set buffer '%s'; A screen buffer needs a sampler2D", name);
            return;
        }

        sampler->buffer = buffer;
        sampler->texture = 0;
        return;
    }

    R3D_TRACELOG(LOG_WARNING, "Failed to set buffer '%s'; Sampler not found", name);
}

R3D_ScreenBuffer* R3D_LoadScreenBuffer(R3D_ScreenBufferScale scale, R3D_ScreenBufferFormat format, unsigned int flags)
{
    if (scale < R3D_SCREEN_BUFFER_SCALE_FULL || scale > R3D_SCREEN_BUFFER_SCALE_EIGHTH)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load screen buffer; Invalid scale: %d", scale);
        return NULL;
    }

    if (format < R3D_SCREEN_BUFFER_FORMAT_RGBA16F || format > R3D_SCREEN_BUFFER_FORMAT_R8)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load screen buffer; Invalid format: %d", format);
        return NULL;
    }

    R3D_ScreenBuffer* buffer = r3d_zalloc(sizeof(*buffer));
    if (!buffer)
    {
        R3D_TRACELOG(LOG_ERROR, "Bad alloc during screen buffer loading");
        return NULL;
    }

    buffer->scale = scale;
    buffer->format = format;
    buffer->flags = flags;

    return buffer;
}

void R3D_UnloadScreenBuffer(R3D_ScreenBuffer* buffer)
{
    if (buffer == NULL) return;

    // Unbinds it from the shaders, as output and as input
    R3D_ARRAY_FOR_EACH(loadedShaders, R3D_ScreenShader*, it)
    {
        R3D_ScreenShader* shader = *it;
        if (shader->data.output == buffer) shader->data.output = NULL;

        for (int i = 0; i < R3D_MAX_SHADER_SAMPLERS; i++)
        {
            if (shader->data.samplers[i].buffer == buffer) shader->data.samplers[i].buffer = NULL;
        }
    }

    r3d_viewport_remove_screen_buffer(buffer);
    r3d_free(buffer);
}

// ========================================
// INTERNAL FUNCTIONS
// ========================================

bool compile_shader(R3D_ScreenShader* shader)
{
    bool ok = R3D_MOD_SHADER_LOADER.post.screen(shader);
    if (!ok)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to compile screen shader");
    }
    return ok;
}

void register_shader(R3D_ScreenShader* shader)
{
    R3D_ARRAY_PUSH(loadedShaders, shader);
}

void unregister_shader(R3D_ScreenShader* shader)
{
    size_t kept = 0;
    R3D_ARRAY_FOR_EACH(loadedShaders, R3D_ScreenShader*, it)
    {
        if (*it != shader) loadedShaders.data[kept++] = *it;
    }
    loadedShaders.count = kept;

    // Nothing left behind once everything is unloaded
    if (loadedShaders.count == 0) R3D_ARRAY_FREE(loadedShaders);
}
