/* r3d_temporal.c -- Internal R3D temporal module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_temporal.h"
#include <r3d_config.h>
#include <string.h>
#include <math.h>

#include "../common/r3d_helper.h"
#include "./r3d_framebuffer.h"
#include "./r3d_shader.h"

// ========================================
// MODULE STATE
// ========================================

static struct {
    GLuint fbo;  //< Reads the skin textures to copy them
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static float halton(int index, int base)
{
    float f = 1.0f, r = 0.0f;
    while (index > 0)
    {
        f /= (float)base;
        r += f * (float)(index % base);
        index /= base;
    }
    return r;
}

static void delete_texture(GLuint* texture)
{
    if (*texture == 0) return;

    // Deleted names are reused, the caches must not keep them
    r3d_framebuffer_forget_texture(*texture);
    r3d_shader_forget_texture(*texture);
    glDeleteTextures(1, texture);
    *texture = 0;
}

static void release_history(r3d_temporal_history_t* h, bool skin)
{
    if (skin)
    {
        delete_texture(&h->previous[0]);
    }
    else
    {
        for (int i = 0; i < 3; i++)
        {
            if (h->previous[i] != 0) glDeleteBuffers(1, &h->previous[i]);
        }
    }
    memset(h, 0, sizeof(*h));
}

static void release_histories(r3d_temporal_t* temporal)
{
    R3D_ARRAY_FOR_EACH(temporal->skins, r3d_temporal_history_t, h)
    {
        release_history(h, true);
    }

    R3D_ARRAY_FOR_EACH(temporal->instances, r3d_temporal_history_t, h)
    {
        release_history(h, false);
    }

    R3D_ARRAY_FREE(temporal->skins);
    R3D_ARRAY_FREE(temporal->instances);
    R3D_ARRAY_FREE(temporal->objects);

    r3d_free(temporal->objectSlots);
    temporal->objectSlots = NULL;
    temporal->objectSlotCount = 0;
}

static void release_upscale_histories(r3d_temporal_t* temporal)
{
    delete_texture(&temporal->upscaleHistory[0]);
    delete_texture(&temporal->upscaleHistory[1]);
    temporal->upscaleW = temporal->upscaleH = 0;
}

static bool has_resources(const r3d_temporal_t* temporal)
{
    return temporal->skins.count > 0 || temporal->instances.count > 0
        || temporal->objectSlots != NULL || temporal->upscaleHistory[0] != 0;
}

/* Murmur3 finalizer, keys are often addresses whose low bits do not vary */
static uint32_t hash_key(uint64_t key)
{
    key ^= key >> 33;
    key *= 0xff51afd7ed558ccdULL;
    key ^= key >> 33;
    return (uint32_t)key;
}

static uint32_t* find_object_slot(r3d_temporal_t* temporal, uint64_t key)
{
    uint32_t mask = temporal->objectSlotCount - 1;
    uint32_t i = hash_key(key) & mask;

    while (temporal->objectSlots[i] != 0 && temporal->objects.data[temporal->objectSlots[i] - 1].key != key)
    {
        i = (i + 1) & mask;
    }

    return &temporal->objectSlots[i];
}

/* Reallocates the slots for at least 'count' objects and inserts the current ones */
static void rebuild_object_slots(r3d_temporal_t* temporal, size_t count)
{
    uint32_t slotCount = 64;
    while (slotCount < 2 * count) slotCount *= 2;

    if (slotCount != temporal->objectSlotCount)
    {
        temporal->objectSlots = r3d_realloc(temporal->objectSlots, slotCount * sizeof(uint32_t));
        temporal->objectSlotCount = slotCount;
    }

    memset(temporal->objectSlots, 0, slotCount * sizeof(uint32_t));

    for (size_t i = 0; i < temporal->objects.count; i++)
    {
        *find_object_slot(temporal, temporal->objects.data[i].key) = (uint32_t)i + 1;
    }
}

/* Keeps the objects drawn this frame, their transform becomes the previous one */
static void end_objects(r3d_temporal_t* temporal)
{
    if (temporal->objectSlots == NULL) return;

    size_t kept = 0;

    for (size_t i = 0; i < temporal->objects.count; i++)
    {
        r3d_temporal_object_t o = temporal->objects.data[i];
        if (!o.used) continue;

        o.previous = o.current;
        o.used = false;
        temporal->objects.data[kept++] = o;
    }

    temporal->objects.count = kept;

    // Room for as many objects next frame without growing
    rebuild_object_slots(temporal, 2 * kept);
}

static r3d_temporal_history_t* find_history(r3d_temporal_t* temporal, bool skin, GLuint key)
{
    if (skin)
    {
        R3D_ARRAY_FOR_EACH(temporal->skins, r3d_temporal_history_t, h)
        {
            if (h->key == key) return h;
        }
        R3D_ARRAY_PUSH(temporal->skins, (r3d_temporal_history_t) {.key = key});
        return &temporal->skins.data[temporal->skins.count - 1];
    }

    R3D_ARRAY_FOR_EACH(temporal->instances, r3d_temporal_history_t, h)
    {
        if (h->key == key) return h;
    }
    R3D_ARRAY_PUSH(temporal->instances, (r3d_temporal_history_t) {.key = key});
    return &temporal->instances.data[temporal->instances.count - 1];
}

/* Copies the skin texture into the previous one, read through a framebuffer to stay on the GPU */
static void save_skin(r3d_temporal_history_t* h)
{
    GLint width = 0;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_1D, h->current[0]);
    glGetTexLevelParameteriv(GL_TEXTURE_1D, 0, GL_TEXTURE_WIDTH, &width);

    if (width == 0)
    {
        glBindTexture(GL_TEXTURE_1D, 0);
        h->valid = false;
        return;
    }

    if (h->previous[0] == 0)
    {
        glGenTextures(1, &h->previous[0]);
    }

    glBindTexture(GL_TEXTURE_1D, h->previous[0]);

    if (h->sizes[0] != width)
    {
        glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA16F, width, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAX_LEVEL, 0);
        h->sizes[0] = width;
    }

    // Only the read binding changes, the draw binding cached by the framebuffer module stays valid
    GLint readFbo = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);

    if (G.fbo == 0)
    {
        glGenFramebuffers(1, &G.fbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, G.fbo);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    else
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, G.fbo);
    }

    glFramebufferTexture1D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_1D, h->current[0], 0);
    glCopyTexSubImage1D(GL_TEXTURE_1D, 0, 0, 0, 0, width);
    glFramebufferTexture1D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_1D, 0, 0);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)readFbo);
    glBindTexture(GL_TEXTURE_1D, 0);

    h->valid = true;
}

/* Copies the position, rotation and scale buffers into the previous ones */
static void save_instances(r3d_temporal_history_t* h)
{
    for (int i = 0; i < 3; i++)
    {
        if (h->current[i] == 0) continue;

        GLint size = 0;
        glBindBuffer(GL_COPY_READ_BUFFER, h->current[i]);
        glGetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size);

        if (h->previous[i] == 0) glGenBuffers(1, &h->previous[i]);
        glBindBuffer(GL_COPY_WRITE_BUFFER, h->previous[i]);

        if (h->sizes[i] != size)
        {
            glBufferData(GL_COPY_WRITE_BUFFER, size, NULL, GL_DYNAMIC_COPY);
            h->sizes[i] = size;
        }

        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, size);
    }

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);

    h->valid = true;
}

/* Saves the drawn histories, releases the others, returns the new count */
static size_t end_histories(r3d_temporal_history_t* list, size_t count, bool skin)
{
    size_t kept = 0;

    for (size_t i = 0; i < count; i++)
    {
        r3d_temporal_history_t h = list[i];

        if (!h.used)
        {
            release_history(&h, skin);
            continue;
        }

        if (skin) save_skin(&h);
        else save_instances(&h);

        h.used = false;
        list[kept++] = h;
    }

    return kept;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

void r3d_temporal_init(r3d_temporal_t* temporal)
{
    memset(temporal, 0, sizeof(*temporal));
    temporal->motionFrame = -1;
    temporal->lastFrame = -1;
    temporal->ssaoFrame = -1;
}

r3d_temporal_mode_t r3d_temporal_select_mode(const R3D_ViewportSettings* settings, int renderW, int renderH, int outputW, int outputH)
{
    if (settings->outputMode != R3D_OUTPUT_SCENE)
    {
        return R3D_TEMPORAL_OFF;
    }

    // Same test as the presentation for the upscaling
    if (settings->upscaleMode == R3D_UPSCALE_TEMPORAL && outputW * outputH > renderW * renderH)
    {
        return R3D_TEMPORAL_UPSCALE;
    }

    if (settings->antiAliasingMode == R3D_ANTI_ALIASING_MODE_TAA)
    {
        return R3D_TEMPORAL_NATIVE;
    }

    return R3D_TEMPORAL_OFF;
}

Vector2 r3d_temporal_begin(r3d_temporal_t* temporal, r3d_temporal_mode_t mode, bool motion, int frameIndex,
                           const Matrix* viewProj, int renderW, int renderH, int outputW, int outputH)
{
    temporal->mode = mode;
    temporal->motion = motion || (mode != R3D_TEMPORAL_OFF);
    temporal->jitter = (Vector2) {0};
    temporal->historyValid = false;
    temporal->resolved = false;

    if (!temporal->motion)
    {
        if (has_resources(temporal)) r3d_temporal_release(temporal);
        return temporal->jitter;
    }

    // The previous data is only usable if the previous frame rendered the motion too
    bool continued = (temporal->motionFrame >= 0 && temporal->motionFrame == frameIndex - 1);
    if (!continued)
    {
        release_histories(temporal);
    }

    temporal->prevViewProj = continued ? temporal->viewProj : *viewProj;
    temporal->viewProj = *viewProj;

    if (mode != R3D_TEMPORAL_UPSCALE)
    {
        release_upscale_histories(temporal);
    }

    if (mode == R3D_TEMPORAL_OFF)
    {
        return temporal->jitter;
    }

    temporal->historyValid = (temporal->lastFrame >= 0 && temporal->lastFrame == frameIndex - 1)
        && temporal->lastMode == mode && temporal->lastRenderW == renderW && temporal->lastRenderH == renderH
        && (mode != R3D_TEMPORAL_UPSCALE || (temporal->lastOutputW == outputW && temporal->lastOutputH == outputH));

    temporal->lastRenderW = renderW;
    temporal->lastRenderH = renderH;
    temporal->lastOutputW = outputW;
    temporal->lastOutputH = outputH;
    temporal->lastMode = mode;

    // Halton (2, 3), more phases when each render pixel covers more output pixels
    int phases = 8;
    if (mode == R3D_TEMPORAL_UPSCALE)
    {
        float ratio = (float)(outputW * outputH) / (float)(renderW * renderH);
        phases = R3D_CLAMP((int)ceilf(8.0f * ratio), 8, 64);
    }

    int index = (frameIndex % phases) + 1;
    temporal->jitter = (Vector2) {halton(index, 2) - 0.5f, halton(index, 3) - 0.5f};

    return temporal->jitter;
}

GLuint r3d_temporal_prev_skin(r3d_temporal_t* temporal, GLuint skinTexture)
{
    r3d_temporal_history_t* h = find_history(temporal, true, skinTexture);
    h->current[0] = skinTexture;
    h->used = true;

    return h->valid ? h->previous[0] : skinTexture;
}

const GLuint* r3d_temporal_prev_instances(r3d_temporal_t* temporal, const R3D_InstanceBuffer* instances)
{
    // Position, rotation and scale only, the first one present identifies the buffer
    const GLuint* buffers = instances->buffers;
    GLuint key = buffers[0] ? buffers[0] : (buffers[1] ? buffers[1] : buffers[2]);

    r3d_temporal_history_t* h = find_history(temporal, false, key);

    if (memcmp(h->current, buffers, sizeof(h->current)) != 0)
    {
        memcpy(h->current, buffers, sizeof(h->current));
        h->valid = false;
    }

    h->used = true;
    return h->valid ? h->previous : h->current;
}

int r3d_temporal_object(r3d_temporal_t* temporal, uint64_t key, const Matrix* transform)
{
    if (2 * (temporal->objects.count + 1) > temporal->objectSlotCount)
    {
        rebuild_object_slots(temporal, 2 * (temporal->objects.count + 1));
    }

    uint32_t* slot = find_object_slot(temporal, key);

    if (*slot == 0)
    {
        R3D_ARRAY_PUSH(temporal->objects, ((r3d_temporal_object_t) {key, *transform, *transform, true}));
        *slot = (uint32_t)temporal->objects.count;
        return (int)*slot;
    }

    r3d_temporal_object_t* o = &temporal->objects.data[*slot - 1];
    if (o->used) return 0;

    o->current = *transform;
    o->used = true;

    return (int)*slot;
}

GLuint r3d_temporal_upscale_history(r3d_temporal_t* temporal, int index, int width, int height)
{
    if (temporal->upscaleW != width || temporal->upscaleH != height)
    {
        delete_texture(&temporal->upscaleHistory[0]);
        delete_texture(&temporal->upscaleHistory[1]);
        temporal->upscaleW = width;
        temporal->upscaleH = height;
    }

    GLuint* texture = &temporal->upscaleHistory[index];
    if (*texture != 0) return *texture;

    glGenTextures(1, texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, *texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    return *texture;
}

void r3d_temporal_end(r3d_temporal_t* temporal, int frameIndex)
{
    if (!temporal->motion) return;

    temporal->skins.count = end_histories(temporal->skins.data, temporal->skins.count, true);
    temporal->instances.count = end_histories(temporal->instances.data, temporal->instances.count, false);
    end_objects(temporal);

    temporal->motionFrame = frameIndex;
    temporal->lastFrame = temporal->resolved ? frameIndex : -1;
}

void r3d_temporal_release(r3d_temporal_t* temporal)
{
    release_histories(temporal);
    release_upscale_histories(temporal);
    temporal->motionFrame = -1;
    temporal->lastFrame = -1;
    temporal->ssaoFrame = -1;
}

void r3d_temporal_quit(void)
{
    if (G.fbo != 0) glDeleteFramebuffers(1, &G.fbo);
    G.fbo = 0;
}
