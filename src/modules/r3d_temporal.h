/* r3d_temporal.h -- Internal R3D temporal module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_TEMPORAL_H
#define R3D_MODULE_TEMPORAL_H

#include <r3d/r3d_viewport.h>
#include <r3d/r3d_instance.h>
#include <raylib.h>
#include <stdint.h>
#include <glad.h>

#include "../common/r3d_array.h"

// ========================================
// MODULE ENUMS
// ========================================

/* Temporal pass of a frame */
typedef enum {
    R3D_TEMPORAL_OFF,       //< No temporal pass, nothing is jittered
    R3D_TEMPORAL_NATIVE,    //< TAA at the render size
    R3D_TEMPORAL_UPSCALE,   //< TAA at the output size, with the nearest upscaling
} r3d_temporal_mode_t;

// ========================================
// MODULE STRUCTS
// ========================================

/* Previous content of a skin texture or of the position, rotation and scale buffers of instances */
typedef struct {
    GLuint key;             //< Skin texture, or first instance buffer
    GLuint current[3];
    GLuint previous[3];
    GLint sizes[3];         //< Size of the previous buffers, or width of the skin texture
    bool used;              //< Drawn this frame
    bool valid;             //< Holds the content of the previous frame
} r3d_temporal_history_t;

/* Transforms of an object identified by a motion key */
typedef struct {
    uint64_t key;
    Matrix previous;        //< Transform of the previous frame
    Matrix current;         //< Transform of this frame
    bool used;              //< Drawn this frame
} r3d_temporal_object_t;

/* Temporal state of a viewport */
typedef struct {
    r3d_temporal_mode_t mode;           //< Temporal pass of the current frame
    bool motion;                        //< The velocity is rendered this frame
    Vector2 jitter;                     //< Jitter of the current frame, in render pixels
    Matrix viewProj;                    //< Unjittered view projection of the current frame
    Matrix prevViewProj;                //< Unjittered view projection of the previous frame
    bool historyValid;                  //< The history of the temporal pass can be used this frame
    bool resolved;                      //< The temporal pass ran this frame
    int history;                        //< Index of the history written by the last resolve
    int motionFrame;                    //< Frame index of the last motion, -1 if none
    int lastFrame;                      //< Frame index of the last resolve, -1 if none
    int ssaoFrame;                      //< Frame index of the last SSAO history, -1 if none
    r3d_temporal_mode_t lastMode;
    int lastRenderW, lastRenderH;
    int lastOutputW, lastOutputH;
    GLuint upscaleHistory[2];           //< Output size history of the upscaling
    int upscaleW, upscaleH;
    R3D_ARRAY(r3d_temporal_history_t) skins;
    R3D_ARRAY(r3d_temporal_history_t) instances;
    R3D_ARRAY(r3d_temporal_object_t) objects;
    uint32_t* objectSlots;              //< Open addressing table of the objects, 1 + index, 0 if empty
    uint32_t objectSlotCount;           //< Power of two
} r3d_temporal_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initializes the state of a new viewport */
void r3d_temporal_init(r3d_temporal_t* temporal);

/* Mode of a frame from the viewport settings and sizes */
r3d_temporal_mode_t r3d_temporal_select_mode(const R3D_ViewportSettings* settings, int renderW, int renderH, int outputW, int outputH);

/*
 * Starts a frame from its unjittered view projection, the motion is rendered with a temporal pass or when requested.
 * Returns the jitter to apply to the projection, in render pixels (zero when off).
 * Without motion, all the resources are released.
 */
Vector2 r3d_temporal_begin(r3d_temporal_t* temporal, r3d_temporal_mode_t mode, bool motion, int frameIndex,
                           const Matrix* viewProj, int renderW, int renderH, int outputW, int outputH);

/* Previous skin texture, the current one when there is none yet */
GLuint r3d_temporal_prev_skin(r3d_temporal_t* temporal, GLuint skinTexture);

/* Previous position, rotation and scale buffers, the current ones when there are none yet */
const GLuint* r3d_temporal_prev_instances(r3d_temporal_t* temporal, const R3D_InstanceBuffer* instances);

/*
 * Registers the transform of an object for this frame, returns its handle, 0 if it has no motion.
 * An object drawn twice in a frame only moves with its first draw.
 */
int r3d_temporal_object(r3d_temporal_t* temporal, uint64_t key, const Matrix* transform);

/* Previous transform of an object from its handle */
static inline const Matrix* r3d_temporal_object_prev(const r3d_temporal_t* temporal, int object)
{
    return &temporal->objects.data[object - 1].previous;
}

/* Returns an output size history texture, (re)allocated at the given size */
GLuint r3d_temporal_upscale_history(r3d_temporal_t* temporal, int index, int width, int height);

/* Ends a frame, saves what was drawn for the next one */
void r3d_temporal_end(r3d_temporal_t* temporal, int frameIndex);

/* Releases the resources shared by all viewports (called once during R3D_Close) */
void r3d_temporal_quit(void);

/* Releases all the resources, the history restarts */
void r3d_temporal_release(r3d_temporal_t* temporal);

#endif // R3D_MODULE_TEMPORAL_H
