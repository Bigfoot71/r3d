/* r3d_core_state.h -- Internal R3D Core State
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_CORE_STATE_H
#define R3D_CORE_STATE_H

#include <r3d/r3d_screen_shader.h>
#include <r3d/r3d_environment.h>
#include <r3d/r3d_material.h>
#include <r3d/r3d_viewport.h>
#include <r3d/r3d_frustum.h>
#include <r3d/r3d_camera.h>
#include <r3d/r3d_core.h>
#include <r3d_config.h>
#include <raylib.h>

#include "./modules/r3d_target.h"
#include "./common/r3d_stack.h"

// ========================================
// HELPER MACROS
// ========================================

#define R3D_HINT(hint) (R3D.hints[hint].value)

/* Resolves NULL to the default viewport */
#define R3D_VIEWPORT(vp) ((vp) ? (vp) : R3D.defaultViewport)

// ========================================
// CORE STATE
// ========================================

/*
 * Storage for a single hint value.
 */
typedef struct {
    int value;      //< Effective value (user-provided if overridden, default otherwise)
    bool override;  //< True if explicitly set by the user via R3D_SetHint()
} r3d_hint_t;

/*
 * Viewport: targets, history and presentation settings of an independent rendering.
 */
struct R3D_Viewport {
    R3D_ViewportSettings settings;  //< Presentation settings
    r3d_target_set_t* targets;      //< Render targets at the viewport capacity
    double lastRenderTime;          //< Time of the last R3D_End(), 0 if never rendered
    int frameIndex;                 //< Number of frames rendered
    bool exposureSwap;              //< Auto exposure history ping-pong state
    bool clampWarned;               //< Render size clamp already reported
    R3D_Viewport* next;             //< Next viewport in the list of loaded viewports
};

/*
 * Current view state including view frustum and transforms.
 */
typedef struct {
    R3D_Camera camera;      //< Complete camera data
    Rectangle outputRect;   //< Area of the target to present into (top-left origin)
    R3D_Frustum frustum;    //< View frustum for culling
    Matrix view, invView;   //< View matrix and its inverse
    Matrix proj, invProj;   //< Projection matrix and its inverse
    Matrix viewProj;        //< Combined view-projection matrix
    double aspect;          //< Projection aspect
} r3d_core_view_t;

/*
 * Core state shared between all public modules.
 */
extern struct r3d_core_state {
    R3D_Viewport* defaultViewport;      //< Viewport used when NULL is given
    R3D_Viewport* viewports;            //< List of all loaded viewports, including the default one
    R3D_Viewport* viewport;             //< Viewport being rendered, NULL outside R3D_Begin*()/R3D_End()
    RenderTexture screen;               //< Texture target (screen if null id)
    int renderWidth, renderHeight;      //< Render size of the current viewport
    R3D_ScreenShader* screenShaders     //< Chain of screen shaders
        [R3D_SCREEN_SHADER_STAGE_COUNT]
        [R3D_MAX_SCREEN_SHADERS];
    R3D_Environment environment;        //< Current environment settings
    R3D_Material material;              //< Default material to use
    r3d_core_view_t viewState;          //< Current view state
    TextureFilter textureFilter;        //< Default texture filter for model loading
    TextureWrap textureWrap;            //< Default texture wrap for material map loading
    Matrix matCubeViews[6];             //< Pre-computed view matrices for cubemap faces
    r3d_hint_t hints[R3D_HINT_COUNT];   //< User-configurable hints, resolved at R3D_Init()
    r3d_stack_t* stack;                 //< Main thread stack allocator
    bool initialized;                   //< Indicates if R3D has been initialized successfully
} R3D;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Destroys every loaded viewport, including the default one */
void r3d_viewport_unload_all(void);

#endif // R3D_CORE_STATE_H
