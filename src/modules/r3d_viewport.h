/* r3d_viewport.h -- Internal R3D viewport module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_VIEWPORT_H
#define R3D_MODULE_VIEWPORT_H

#include <r3d/r3d_screen_shader.h>
#include <r3d/r3d_environment.h>
#include <r3d/r3d_viewport.h>
#include <raylib.h>
#include <stdint.h>
#include <glad.h>

#include "../common/r3d_array.h"
#include "./r3d_framebuffer.h"
#include "./r3d_temporal.h"

// ========================================
// HELPER MACROS
// ========================================

/* Resolves NULL to the default viewport */
#define R3D_VIEWPORT(vp) ((vp) ? (vp) : R3D_MOD_VIEWPORT.defaultViewport)

// ========================================
// RENDER TARGETS
// ========================================

/*
 * Render targets owned by each viewport,
 * allocated on first use at the viewport capacity,
 * only the region matching the render size is rendered.
 */
typedef enum {
    R3D_TARGET_NONE,            //< No target, ends attachment lists

    // Full resolution
    R3D_TARGET_SCENE_0,         //< RGBA16F
    R3D_TARGET_SCENE_1,         //< RGBA16F
    R3D_TARGET_ALBEDO,          //< RGB10_A2, linear
    R3D_TARGET_NORMAL,          //< RG16, octahedral
    R3D_TARGET_GEOM_NORMAL,     //< RG16, octahedral
    R3D_TARGET_ORM,             //< RGBA8
    R3D_TARGET_DEPTH,           //< R16F, linear depth
    R3D_TARGET_DEPTH_STENCIL,   //< D24S8, hardware depth
    R3D_TARGET_RADIANCE,        //< RGBA16F, alpha unused
    R3D_TARGET_SPECULAR,        //< RGBA16F, alpha unused
    R3D_TARGET_DOF_COC,         //< R16F
    R3D_TARGET_SMAA_EDGES,      //< RG8
    R3D_TARGET_SMAA_BLEND,      //< RGBA8
    R3D_TARGET_VELOCITY,        //< RG16F, screen UV motion since the previous frame, cleared to a value meaning unknown
    R3D_TARGET_TAA_0,           //< RGBA16F, history of the TAA at the render size
    R3D_TARGET_TAA_1,           //< RGBA16F, history of the TAA at the render size

    // Half resolution
    R3D_TARGET_DEPTH_PYRAMID,   //< R16F, mip chain of min linear depth
    R3D_TARGET_SKY_MASK,        //< D16, mip chain, 0 where there is geometry (used with GL_GREATER)
    R3D_TARGET_SELECTOR,        //< R8UI, which full resolution texel the pyramid kept
    R3D_TARGET_NORMAL_HALF,     //< RG16
    R3D_TARGET_RADIANCE_HALF,   //< RGBA16F, alpha unused
    R3D_TARGET_SPECULAR_HALF,   //< RGBA16F, alpha unused
    R3D_TARGET_VFOG_RAD,        //< R11G11B10F
    R3D_TARGET_SSAO_0,          //< RG8, visibility and packed edges
    R3D_TARGET_SSAO_1,          //< RG8, ping-pong of the denoiser
    R3D_TARGET_SSAO_DEPTH,      //< R16F, mip chain, linear depth filtered for the SSAO
    R3D_TARGET_SSAO_HISTORY_0,  //< RG16F, visibility accumulated by a temporal pass and linear depth
    R3D_TARGET_SSAO_HISTORY_1,  //< RG16F, ping-pong of the history
    R3D_TARGET_SSGI_0,          //< RGBA16F, tonemapped indirect light and visibility
    R3D_TARGET_SSGI_1,          //< RGBA16F, ping-pong of the denoiser
    R3D_TARGET_SSGI_RADIANCE,   //< R11G11B10F, mip chain, direct radiance sampled by the SSGI
    R3D_TARGET_SSGI_DEPTH,      //< R16F, mip chain, averaged linear depth sampled by the SSGI
    R3D_TARGET_SSR,             //< RGBA16F, mip chain
    R3D_TARGET_DOF_0,           //< RGBA16F
    R3D_TARGET_DOF_1,           //< RGBA16F
    R3D_TARGET_BLOOM,           //< RGBA16F, mip chain, alpha unused
    R3D_TARGET_LUMINANCE,       //< R16F, mip chain

    // 1x1
    R3D_TARGET_EXPOSURE_0,      //< RG32F
    R3D_TARGET_EXPOSURE_1,      //< RG32F

    R3D_TARGET_COUNT
} r3d_target_t;

/*
 * Attachment of a viewport target, the clear value comes from the target description.
 */
typedef struct {
    r3d_target_t target;        //< R3D_TARGET_NONE ends the color list
    int level;
    r3d_load_op_t load;
} r3d_target_attachment_t;

#define R3D_ATTACH_LOAD(target, level)  {(target), (level), R3D_LOAD_OP_LOAD}
#define R3D_ATTACH_CLEAR(target, level) {(target), (level), R3D_LOAD_OP_CLEAR}

/*
 * Viewport targets to render into, the render area is the rendered
 * region of the first attachment (color first, depth otherwise).
 */
typedef struct {
    r3d_target_attachment_t color[R3D_FRAMEBUFFER_MAX_COLORS];
    r3d_target_attachment_t depth;
    r3d_load_op_t stencilLoad;
} r3d_target_pass_t;

// ========================================
// SCREEN BUFFERS
// ========================================

/* Description of a screen buffer, each viewport owns its textures */
struct R3D_ScreenBuffer {
    R3D_ScreenBufferScale scale;
    R3D_ScreenBufferFormat format;
    unsigned int flags;
};

/* Textures of a screen buffer in a viewport */
typedef struct {
    const R3D_ScreenBuffer* buffer;
    GLuint textures[2];             //< The second one is allocated when a pass reads the buffer it writes
    int current;                    //< Index of the texture holding the content
    int renderWidth, renderHeight;  //< Render size of the content, reset to zero when it changes
} r3d_viewport_screen_buffer_t;

// ========================================
// VIEWPORT
// ========================================

struct R3D_Viewport {
    R3D_ViewportSettings settings;      //< Presentation settings
    R3D_Environment environment;        //< Background, lighting and effects
    R3D_ARRAY(R3D_ScreenShader*)        //< Screen shader chain of each stage, without NULL entries
        screenShaders[R3D_SCREEN_SHADER_STAGE_COUNT];
    R3D_ARRAY(r3d_viewport_screen_buffer_t) //< Screen buffers used by this viewport
        screenBuffers;
    GLuint targets[R3D_TARGET_COUNT];   //< Target textures, 0 until first use
    uint8_t readBase[R3D_TARGET_COUNT]; //< First sampled level of each target
    uint8_t readMax[R3D_TARGET_COUNT];  //< Last sampled level of each target
    int capacityWidth, capacityHeight;  //< Allocated size of the full resolution targets
    int renderWidth, renderHeight;      //< Render size of the current frame
    double lastRenderTime;              //< Time of the last R3D_End(), 0 if never rendered
    int frameIndex;                     //< Number of frames rendered
    r3d_temporal_t temporal;            //< Jitter and history of the temporal passes
    bool exposureSwap;                  //< Auto exposure history ping-pong state
    bool clampWarned;                   //< Render size clamp already reported
    R3D_Viewport* next;                 //< Next viewport in the list of loaded viewports
};

// ========================================
// MODULE STATE
// ========================================

extern struct r3d_viewport {
    R3D_Viewport* defaultViewport;      //< Viewport used when NULL is given
    R3D_Viewport* list;                 //< All loaded viewports, including the default one
    GLuint presentTextures[2];          //< Output size ping-pong of the presentation, shared by all viewports, 0 until needed
    int presentWidth[2];                //< Allocated width of each present texture
    int presentHeight[2];               //< Allocated height of each present texture
} R3D_MOD_VIEWPORT;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module and create the default viewport (called once during R3D_Init) */
bool r3d_viewport_init(void);

/* Deinitialize module and destroy all viewports (called once during R3D_Close) */
void r3d_viewport_quit(void);

/* Creates a viewport, the capacity is rounded up to a multiple of 16 */
R3D_Viewport* r3d_viewport_create(int capacityWidth, int capacityHeight);

/* Destroys a viewport and its targets */
void r3d_viewport_destroy(R3D_Viewport* viewport);

/* Seconds since the last render of a viewport, 0 if it was never rendered */
float r3d_viewport_delta_time(const R3D_Viewport* viewport);

/* Removes a screen shader from the chains of all viewports */
void r3d_viewport_remove_screen_shader(const R3D_ScreenShader* shader);

/* Releases the textures of a screen buffer in all viewports */
void r3d_viewport_remove_screen_buffer(const R3D_ScreenBuffer* buffer);

// ========================================
// TARGET FUNCTIONS
// ========================================

/* Returns the texture of a target, allocated on first use */
GLuint r3d_viewport_target(R3D_Viewport* viewport, r3d_target_t target);

/* Returns the texture of a target, 0 if never used */
GLuint r3d_viewport_target_if_exists(const R3D_Viewport* viewport, r3d_target_t target);

/* Size of the rendered region of a target level (whole size for targets always rendered entirely) */
void r3d_viewport_target_size(const R3D_Viewport* viewport, r3d_target_t target, int level, int* w, int* h);

/* Size of a texel of a target level, in texture coordinates */
Vector2 r3d_viewport_target_texel(const R3D_Viewport* viewport, r3d_target_t target, int level);

/* Number of levels of a target covered by the rendered region */
int r3d_viewport_target_levels(const R3D_Viewport* viewport, r3d_target_t target);

/* Restricts the sampling of a target to one level, required to read a level while writing the next one */
void r3d_viewport_target_read_level(R3D_Viewport* viewport, r3d_target_t target, int level);

/* Restores the sampling of all the levels of a target */
void r3d_viewport_target_read_all(R3D_Viewport* viewport, r3d_target_t target);

/* Generates the mipmaps of a target from its level 0 */
void r3d_viewport_target_gen_mipmaps(R3D_Viewport* viewport, r3d_target_t target);

/* Binds viewport targets as framebuffer */
void r3d_viewport_bind_targets(R3D_Viewport* viewport, const r3d_target_pass_t* pass);

/*
 * Returns a present texture (RGB10_A2), allocated or grown to at least the given size.
 * They hold the output size passes after the scaling, only the region of that size is used.
 */
GLuint r3d_viewport_present_texture(int index, int width, int height);

// ========================================
// SCREEN BUFFER FUNCTIONS
// ========================================

/*
 * Returns the index of a screen buffer in 'viewport->screenBuffers', created on first use.
 * Its current texture is allocated, and reset to zero if the render size changed.
 * An index is returned because the array can grow.
 */
int r3d_viewport_screen_buffer(R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer);

/* Size of the rendered region of a screen buffer */
void r3d_viewport_screen_buffer_size(const R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer, int* w, int* h);

/* Binds a screen buffer for writing, into its other texture with 'pingPong', returns the written texture index */
int r3d_viewport_screen_buffer_bind(R3D_Viewport* viewport, int index, bool pingPong);

/* Makes the written texture the current one and generates its mipmaps if requested */
void r3d_viewport_screen_buffer_commit(R3D_Viewport* viewport, int index, int written);

#endif // R3D_MODULE_VIEWPORT_H
