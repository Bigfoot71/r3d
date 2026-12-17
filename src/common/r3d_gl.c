/* r3d_gl.c -- Common R3D OpenGL utilities.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_gl.h"
#include <r3d_config.h>
#include <raylib.h>
#include <string.h>
#include <glad.h>

// ========================================
// EXTENSIONS
// ========================================

#define EXT_CACHE_SIZE 16
#define EXT_NAME_MAX   64

static struct {
    char name[EXT_NAME_MAX];
    bool supported;
} G_extCache[EXT_CACHE_SIZE];

static int G_extCount = 0;

static bool query_extension(const char* name)
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);

    for (GLint i = 0; i < count; i++)
    {
        const char* ext = (const char*)glGetStringi(GL_EXTENSIONS, i);
        if (ext && strcmp(ext, name) == 0) return true;
    }

    return false;
}

bool r3d_gl_has_extension(const char* name)
{
    for (int i = 0; i < G_extCount; i++)
    {
        if (strcmp(G_extCache[i].name, name) == 0) return G_extCache[i].supported;
    }

    bool supported = query_extension(name);

    if (G_extCount < EXT_CACHE_SIZE && strlen(name) < EXT_NAME_MAX)
    {
        strcpy(G_extCache[G_extCount].name, name);
        G_extCache[G_extCount].supported = supported;
        G_extCount++;
    }

    return supported;
}

bool r3d_gl_has_anisotropy(float* max)
{
    bool supported = r3d_gl_has_extension("GL_EXT_texture_filter_anisotropic");

    if (max)
    {
        *max = 1.0f;
        if (supported) glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, max);
    }

    return supported;
}

// ========================================
// ERRORS
// ========================================

void r3d_gl_clear_errors(void)
{
    while (glGetError() != GL_NO_ERROR);
}

bool r3d_gl_check_error(const char* msg)
{
    GLenum err = glGetError();
    if (err == GL_NO_ERROR) return false;

    R3D_TRACELOG(LOG_ERROR, "OpenGL error (%s): 0x%04x", msg, err);
    return true;
}

// ========================================
// STREAM TEXTURES
// ========================================

#define STREAM_MIN_CAPACITY 4096

void r3d_gl_stream_texture_create(r3d_gl_stream_texture_t* st, GLenum format)
{
    st->capacity = STREAM_MIN_CAPACITY;

    glGenBuffers(1, &st->buffer);
    glBindBuffer(GL_TEXTURE_BUFFER, st->buffer);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)st->capacity, NULL, GL_STREAM_DRAW);

    glGenTextures(1, &st->texture);
    glBindTexture(GL_TEXTURE_BUFFER, st->texture);
    glTexBuffer(GL_TEXTURE_BUFFER, format, st->buffer);

    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

void r3d_gl_stream_texture_destroy(r3d_gl_stream_texture_t* st)
{
    glDeleteTextures(1, &st->texture);
    glDeleteBuffers(1, &st->buffer);
    st->buffer = st->texture = 0;
    st->capacity = 0;
}

void r3d_gl_stream_texture_upload(r3d_gl_stream_texture_t* st, const void* data, size_t size)
{
    if (size == 0) return;

    while (st->capacity < size) st->capacity *= 2;

    // Orphaning, so the frames in flight keep the previous storage
    glBindBuffer(GL_TEXTURE_BUFFER, st->buffer);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)st->capacity, NULL, GL_STREAM_DRAW);
    glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)size, data);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

// ========================================
// TIMER
// ========================================

static GLuint G_timerQuery = 0;
static const char* G_timerLabel = NULL;

void r3d_gl_timer_start(const char* label)
{
    if (G_timerQuery == 0) glGenQueries(1, &G_timerQuery);
    G_timerLabel = label;
    glBeginQuery(GL_TIME_ELAPSED, G_timerQuery);
}

double r3d_gl_timer_stop(void)
{
    glEndQuery(GL_TIME_ELAPSED);

    GLuint64 elapsed = 0;
    glGetQueryObjectui64v(G_timerQuery, GL_QUERY_RESULT, &elapsed);

    double ms = (double)elapsed / 1e6;
    if (G_timerLabel) R3D_TRACELOG(LOG_INFO, "[TIMER] %s: %.3f ms", G_timerLabel, ms);

    return ms;
}
